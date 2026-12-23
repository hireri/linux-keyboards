#include "backend_process.h"

#include "definition_fetcher.h"
#include "hid_lock.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QStandardPaths>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/landlock.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#endif
#endif

namespace g70 {

namespace {

constexpr int kExpectedProtocolVersion = 1;

#ifdef __linux__
// Kernel-level driver sandbox applied in the child right before execv():
//   1. PR_SET_NO_NEW_PRIVS (blocks setuid / privilege escalation)
//   2. Landlock LSM (Linux 5.13+): restricts filesystem access to system libs,
//      /sys, /run/udev, /dev (for hidraw), the driver binary dir, and preset dirs.
//      Blocks all access to $HOME (~/.ssh, browser profiles, personal files).
//   3. Seccomp-BPF: denies socket(AF_INET, ...) and socket(AF_INET6, ...) with EPERM
//      so a driver process can never open IPv4/IPv6 network connections.
void applyDriverSandbox(const std::string &exePath,
                        const std::vector<std::string> &presetDirs) {
    ::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);

    // --- 1. Landlock filesystem sandbox (ABI v1: Linux 5.13+) ---
#ifdef SYS_landlock_create_ruleset
    {
        const long abi = ::syscall(SYS_landlock_create_ruleset, nullptr, 0, LANDLOCK_CREATE_RULESET_VERSION);
        if (abi >= 1) {
            constexpr uint64_t kHandledFs =
                LANDLOCK_ACCESS_FS_EXECUTE |
                LANDLOCK_ACCESS_FS_WRITE_FILE |
                LANDLOCK_ACCESS_FS_READ_FILE |
                LANDLOCK_ACCESS_FS_READ_DIR |
                LANDLOCK_ACCESS_FS_REMOVE_DIR |
                LANDLOCK_ACCESS_FS_REMOVE_FILE |
                LANDLOCK_ACCESS_FS_MAKE_CHAR |
                LANDLOCK_ACCESS_FS_MAKE_DIR |
                LANDLOCK_ACCESS_FS_MAKE_REG |
                LANDLOCK_ACCESS_FS_MAKE_SOCK |
                LANDLOCK_ACCESS_FS_MAKE_FIFO |
                LANDLOCK_ACCESS_FS_MAKE_BLOCK |
                LANDLOCK_ACCESS_FS_MAKE_SYM;

            landlock_ruleset_attr attr{};
            attr.handled_access_fs = kHandledFs;
            const int rulesetFd = int(::syscall(SYS_landlock_create_ruleset, &attr, sizeof(attr), 0));
            if (rulesetFd >= 0) {
                auto addPath = [&](const char *path, uint64_t access) {
                    const int fd = ::open(path, O_PATH | O_CLOEXEC);
                    if (fd < 0) return;
                    landlock_path_beneath_attr rule{};
                    rule.allowed_access = access;
                    rule.parent_fd = fd;
                    ::syscall(SYS_landlock_add_rule, rulesetFd, LANDLOCK_RULE_PATH_BENEATH, &rule, 0);
                    ::close(fd);
                };

                constexpr uint64_t kRoExec =
                    LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
                constexpr uint64_t kRo =
                    LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
                constexpr uint64_t kDevRw =
                    LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_READ_DIR;

                // System runtime & HID enumeration paths
                addPath("/usr", kRoExec);
                addPath("/lib", kRoExec);
                addPath("/lib64", kRoExec);
                addPath("/etc/ld.so.cache", LANDLOCK_ACCESS_FS_READ_FILE);
                addPath("/etc/ld.so.preload", LANDLOCK_ACCESS_FS_READ_FILE);
                addPath("/sys", kRo);
                addPath("/run/udev", kRo);
                addPath("/proc/self", kRo);
                addPath("/dev", kDevRw);

                // Driver binary itself + its directory
                const size_t slash = exePath.rfind('/');
                if (slash != std::string::npos && slash > 0) {
                    const std::string parent = exePath.substr(0, slash);
                    addPath(parent.c_str(), kRoExec);
                }
                addPath(exePath.c_str(), LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_READ_FILE);

                // Preset directories (manifest.json / layout.json)
                for (const std::string &p : presetDirs) {
                    if (!p.empty()) addPath(p.c_str(), kRo);
                }

                ::syscall(SYS_landlock_restrict_self, rulesetFd, 0);
                ::close(rulesetFd);
            }
        }
    }
#endif

    // --- 2. Seccomp-BPF: block IPv4 (AF_INET) and IPv6 (AF_INET6) sockets ---
#if (defined(__x86_64__) || defined(__aarch64__)) && defined(SYS_socket)
    {
#if defined(__aarch64__)
        constexpr uint32_t kHostAuditArch = AUDIT_ARCH_AARCH64;
#else
        constexpr uint32_t kHostAuditArch = AUDIT_ARCH_X86_64;
#endif
        struct sock_filter filter[] = {
            // Verify host architecture
            BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)),
            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, kHostAuditArch, 1, 0),
            BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
            // Check syscall number == SYS_socket
            BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_socket, 0, 4),
            // Load arg0 (domain)
            BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[0])),
            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_INET, 1, 0),
            BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_INET6, 0, 1),
            BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA)),
            BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
        };
        struct sock_fprog prog{};
        prog.len = static_cast<unsigned short>(sizeof(filter) / sizeof(filter[0]));
        prog.filter = filter;
        ::prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog);
    }
#endif
}
#endif  // __linux__

// Drop entries under `prefix` from a colon-separated LD_LIBRARY_PATH value.
std::string filterLdLibraryPath(const std::string &ldPath, const std::string &prefix) {
    std::string filtered;
    const char *p = ldPath.c_str();
    while (*p) {
        const char *colon = std::strchr(p, ':');
        std::string seg = colon ? std::string(p, colon - p) : std::string(p);
        if (!seg.empty() && seg.rfind(prefix, 0) != 0) {
            if (!filtered.empty()) filtered.push_back(':');
            filtered += seg;
        }
        if (!colon) break;
        p = colon + 1;
    }
    return filtered;
}

QJsonArray rgbToJson(const Rgb &c) {
    QJsonArray rgb;
    rgb.append(int(c.r));
    rgb.append(int(c.g));
    rgb.append(int(c.b));
    return rgb;
}

QStringList driverSearchDirs() {
    QStringList dirs;
    dirs << DefinitionFetcher::installedDriversDir();
    const QString legacyCached = DefinitionFetcher::cachedDriversDir();
    if (QDir(legacyCached).exists()) {
        dirs << legacyCached;
    }
    const QString appDir = QCoreApplication::applicationDirPath();
    dirs << QDir::cleanPath(appDir + QStringLiteral("/../../../linux-keyboard-presets/drivers/build"));
    dirs << QDir::cleanPath(appDir + QStringLiteral("/../../linux-keyboard-presets/drivers/build"));
    return dirs;
}

PreviewKind previewKindFromInt(int v) {
    if (v < int(PreviewKind::None) || v > int(PreviewKind::GradientLR)) {
        return PreviewKind::None;
    }
    return static_cast<PreviewKind>(v);
}

DeviceInfo parseDeviceInfo(const QJsonObject &o, const std::string &fallbackBackend) {
    DeviceInfo d;
    d.id = o.value(QStringLiteral("id")).toString().toStdString();
    d.name = o.value(QStringLiteral("name")).toString().toStdString();
    d.vid = uint16_t(o.value(QStringLiteral("vid")).toInt(0));
    d.pid = uint16_t(o.value(QStringLiteral("pid")).toInt(0));
    d.backend = o.value(QStringLiteral("backend")).toString(QString::fromStdString(fallbackBackend)).toStdString();
    d.transport = o.value(QStringLiteral("transport")).toString(QStringLiteral("none")).toStdString();
    d.battery = o.value(QStringLiteral("battery")).toInt(-1);

    const QJsonObject c = o.value(QStringLiteral("caps")).toObject();
    d.caps.hasPerKeyRgb = c.value(QStringLiteral("hasPerKeyRgb")).toBool(false);
    d.caps.hasEffects = c.value(QStringLiteral("hasEffects")).toBool(false);
    d.caps.hasLightBar = c.value(QStringLiteral("hasLightBar")).toBool(false);
    d.caps.hasKeymap = c.value(QStringLiteral("hasKeymap")).toBool(false);
    d.caps.hasReadBack = c.value(QStringLiteral("hasReadBack")).toBool(false);
    d.caps.hasBattery = c.value(QStringLiteral("hasBattery")).toBool(false);
    d.caps.maxBrightness = c.value(QStringLiteral("maxBrightness")).toInt(5);
    d.caps.maxSpeed = c.value(QStringLiteral("maxSpeed")).toInt(5);
    d.caps.lightBarMaxBrightness = c.value(QStringLiteral("lightBarMaxBrightness")).toInt(4);
    d.caps.lightBarMaxSpeed = c.value(QStringLiteral("lightBarMaxSpeed")).toInt(5);
    d.caps.hasActuation = c.value(QStringLiteral("hasActuation")).toBool(false);
    d.caps.hasRapidTrigger = c.value(QStringLiteral("hasRapidTrigger")).toBool(false);
    d.caps.hasDeadzone = c.value(QStringLiteral("hasDeadzone")).toBool(false);
    d.caps.hasLiveTravel = c.value(QStringLiteral("hasLiveTravel")).toBool(false);
    d.caps.hasSocd = c.value(QStringLiteral("hasSocd")).toBool(false);
    d.caps.hasPollingRate = c.value(QStringLiteral("hasPollingRate")).toBool(false);
    d.caps.profileCount = c.value(QStringLiteral("profileCount")).toInt(0);
    d.caps.minTravelMm = c.value(QStringLiteral("minTravelMm")).toDouble(0.1);
    d.caps.maxTravelMm = c.value(QStringLiteral("maxTravelMm")).toDouble(3.4);
    d.caps.travelStepMm = c.value(QStringLiteral("travelStepMm")).toDouble(0.01);
    for (const QJsonValue &rv : c.value(QStringLiteral("pollingRates")).toArray()) {
        const int hz = rv.toInt(0);
        if (hz > 0) d.caps.pollingRates.push_back(hz);
    }
    return d;
}

}  // namespace

QString ProcessBackend::findDriverBinary(const std::string &backend) {
    const QString name = QString::fromStdString(backend).trimmed().toLower();
    if (name.isEmpty()) return {};
#ifdef _WIN32
    const QString exeName = QStringLiteral("lk-driver-") + name + QStringLiteral(".exe");
#else
    const QString exeName = QStringLiteral("lk-driver-") + name;
#endif

    for (const QString &dir : driverSearchDirs()) {
        const QString direct = dir + QLatin1Char('/') + exeName;
        if (QFileInfo(direct).isExecutable()) return direct;
        const QString nested = dir + QLatin1Char('/') + name + QLatin1Char('/') + exeName;
        if (QFileInfo(nested).isExecutable()) return nested;
    }
    return {};
}

ProcessBackend::ProcessBackend(std::string backendName)
    : backendName_(std::move(backendName)) {
    info_.backend = backendName_;
}

ProcessBackend::~ProcessBackend() {
    stopProcess();
}

void ProcessBackend::setPresetsContext(const QString &presetDir, const QStringList &presetsRoots) {
    std::lock_guard<std::mutex> lk(rpcMu_);
    presetDir_ = presetDir;
    presetsRoots_ = presetsRoots;
}

DeviceInfo ProcessBackend::info() const {
    std::lock_guard<std::mutex> lk(rpcMu_);
    return info_;
}

void ProcessBackend::stopProcess() {
#ifdef _WIN32
    if (writeHandle_) { ::CloseHandle(static_cast<HANDLE>(writeHandle_)); writeHandle_ = nullptr; }
    if (readHandle_) { ::CloseHandle(static_cast<HANDLE>(readHandle_)); readHandle_ = nullptr; }
    if (procHandle_) {
        HANDLE h = static_cast<HANDLE>(procHandle_);
        if (::WaitForSingleObject(h, 120) == WAIT_TIMEOUT) {
            ::TerminateProcess(h, 1);
            ::WaitForSingleObject(h, 200);
        }
        ::CloseHandle(h);
        procHandle_ = nullptr;
    }
#else
    if (writeFd_ >= 0) { ::close(writeFd_); writeFd_ = -1; }
    if (readFd_ >= 0) { ::close(readFd_); readFd_ = -1; }
    if (pid_ > 0) {
        ::kill(pid_, SIGTERM);
        int status = 0;
        for (int i = 0; i < 10; ++i) {
            if (::waitpid(pid_, &status, WNOHANG) == pid_) { pid_ = -1; break; }
            ::usleep(10000);
        }
        if (pid_ > 0) {
            ::kill(pid_, SIGKILL);
            ::waitpid(pid_, &status, 0);
            pid_ = -1;
        }
    }
#endif
    readBuf_.clear();
}

bool ProcessBackend::ensureRunning() {
#ifdef _WIN32
    if (procHandle_) {
        DWORD code = 0;
        if (::GetExitCodeProcess(static_cast<HANDLE>(procHandle_), &code) && code == STILL_ACTIVE) {
            return true;
        }
        stopProcess();
    }
#else
    if (pid_ > 0) {
        int st = 0;
        if (::waitpid(pid_, &st, WNOHANG) == 0) return true;
        stopProcess();
    }
#endif

    binaryPath_ = findDriverBinary(backendName_);
    if (binaryPath_.isEmpty()) return false;

    // Launch-time integrity check: re-verify SHA-256 against the user-approved hash
    // for downloaded drivers (and any legacy cached driver) before spawning.
    const QString qBackend = QString::fromStdString(backendName_);
    const QString installedDir = DefinitionFetcher::installedDriversDir();
    const QString cachedDir = DefinitionFetcher::cachedDriversDir();
    const bool inLegacyCache = binaryPath_.startsWith(cachedDir + QLatin1Char('/'));
    const bool inInstalledWithApproval = binaryPath_.startsWith(installedDir + QLatin1Char('/'))
                                      && DefinitionFetcher::hasApprovedDriver(qBackend);
    if (inLegacyCache || inInstalledWithApproval) {
        if (!DefinitionFetcher::verifyApprovedDriver(qBackend, binaryPath_)) {
            return false;
        }
    }

#ifdef _WIN32
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE childInRd = nullptr, childInWr = nullptr;
    HANDLE childOutRd = nullptr, childOutWr = nullptr;
    if (!::CreatePipe(&childInRd, &childInWr, &sa, 0)) return false;
    if (!::CreatePipe(&childOutRd, &childOutWr, &sa, 0)) {
        ::CloseHandle(childInRd); ::CloseHandle(childInWr);
        return false;
    }
    ::SetHandleInformation(childInWr, HANDLE_FLAG_INHERIT, 0);
    ::SetHandleInformation(childOutRd, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = childInRd;
    si.hStdOutput = childOutWr;
    si.hStdError = ::GetStdHandle(STD_ERROR_HANDLE);

    PROCESS_INFORMATION pi{};
    const QString nativeExe = QDir::toNativeSeparators(binaryPath_);
    std::wstring cmdLine = L"\"" + nativeExe.toStdWString() + L"\"";
    const BOOL ok = ::CreateProcessW(
        nativeExe.toStdWString().c_str(),
        cmdLine.data(),
        nullptr,
        nullptr,
        TRUE,
        CREATE_NO_WINDOW,
        nullptr,
        nullptr,
        &si,
        &pi);

    ::CloseHandle(childInRd);
    ::CloseHandle(childOutWr);
    if (!ok) {
        ::CloseHandle(childInWr);
        ::CloseHandle(childOutRd);
        return false;
    }
    ::CloseHandle(pi.hThread);
    procHandle_ = pi.hProcess;
    writeHandle_ = childInWr;
    readHandle_ = childOutRd;
    readBuf_.clear();
#else
    std::vector<std::string> sandboxPresetDirs;
    if (!presetDir_.isEmpty()) sandboxPresetDirs.push_back(presetDir_.toStdString());
    for (const QString &r : presetsRoots_) {
        if (!r.isEmpty()) sandboxPresetDirs.push_back(r.toStdString());
    }

    int inPipe[2] = {-1, -1};
    int outPipe[2] = {-1, -1};
    if (::pipe(inPipe) != 0) return false;
    if (::pipe(outPipe) != 0) {
        ::close(inPipe[0]); ::close(inPipe[1]);
        return false;
    }

    const std::string exeUtf8 = binaryPath_.toStdString();
    const pid_t child = ::fork();
    if (child < 0) {
        ::close(inPipe[0]); ::close(inPipe[1]);
        ::close(outPipe[0]); ::close(outPipe[1]);
        return false;
    }

    if (child == 0) {
        ::dup2(inPipe[0], STDIN_FILENO);
        ::dup2(outPipe[1], STDOUT_FILENO);
        ::close(inPipe[0]); ::close(inPipe[1]);
        ::close(outPipe[0]); ::close(outPipe[1]);

        if (const char *appDir = std::getenv("APPDIR"); appDir && *appDir) {
            if (const char *ld = std::getenv("LD_LIBRARY_PATH"); ld && *ld) {
                const std::string filtered = filterLdLibraryPath(ld, appDir);
                if (filtered.empty()) ::unsetenv("LD_LIBRARY_PATH");
                else ::setenv("LD_LIBRARY_PATH", filtered.c_str(), 1);
            }
        }

#ifdef __linux__
        applyDriverSandbox(exeUtf8, sandboxPresetDirs);
#endif

        char *const argv[] = {const_cast<char *>(exeUtf8.c_str()), nullptr};
        ::execv(exeUtf8.c_str(), argv);
        ::_exit(127);
    }

    ::close(inPipe[0]);
    ::close(outPipe[1]);
    pid_ = int(child);
    writeFd_ = inPipe[1];
    readFd_ = outPipe[0];
    readBuf_.clear();
#endif

    // Handshake & protocol version check
    try {
        const QJsonObject hello = call(QStringLiteral("hello"), {}, 2000).toObject();
        if (hello.value(QStringLiteral("protocolVersion")).toInt(0) != kExpectedProtocolVersion) {
            stopProcess();
            return false;
        }
    } catch (...) {
        stopProcess();
        return false;
    }
    return true;
}

std::unique_lock<std::mutex> ProcessBackend::lockRunning() {
    std::unique_lock<std::mutex> lk(rpcMu_);
    if (!ensureRunning()) throw DeviceError("Driver not running");
    return lk;
}

QJsonValue ProcessBackend::call(const QString &method, const QJsonObject &params, int timeoutMs) {
#ifdef _WIN32
    if (!writeHandle_ || !readHandle_) {
        throw DeviceError("Driver process is not running");
    }
#else
    if (writeFd_ < 0 || readFd_ < 0) {
        throw DeviceError("Driver process is not running");
    }
#endif

    HidBusLock busLock;

    const int reqId = nextId_++;
    QJsonObject req;
    req.insert(QStringLiteral("id"), reqId);
    req.insert(QStringLiteral("method"), method);
    if (!params.isEmpty()) req.insert(QStringLiteral("params"), params);
    QByteArray line = QJsonDocument(req).toJson(QJsonDocument::Compact);
    line.append('\n');

    const char *ptr = line.constData();
    size_t rem = size_t(line.size());
#ifdef _WIN32
    while (rem > 0) {
        DWORD written = 0;
        if (!::WriteFile(static_cast<HANDLE>(writeHandle_), ptr, DWORD(rem), &written, nullptr) || written == 0) {
            stopProcess();
            throw DeviceError("Lost connection to driver process");
        }
        ptr += written;
        rem -= written;
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (true) {
        const size_t nl = readBuf_.find('\n');
        if (nl != std::string::npos) {
            std::string respLine = readBuf_.substr(0, nl);
            readBuf_.erase(0, nl + 1);
            if (!respLine.empty() && respLine.back() == '\r') respLine.pop_back();
            const QJsonDocument doc = QJsonDocument::fromJson(
                QByteArray::fromRawData(respLine.data(), int(respLine.size())));
            if (!doc.isObject()) throw DeviceError("Malformed JSON from driver process");
            const QJsonObject obj = doc.object();
            if (obj.contains(QStringLiteral("error"))) {
                throw DeviceError(obj.value(QStringLiteral("error")).toString().toStdString());
            }
            return obj.value(QStringLiteral("result"));
        }

        DWORD avail = 0;
        if (!::PeekNamedPipe(static_cast<HANDLE>(readHandle_), nullptr, 0, nullptr, &avail, nullptr)) {
            stopProcess();
            throw DeviceError("Driver process exited unexpectedly");
        }
        if (avail > 0) {
            char tmp[4096];
            DWORD toRead = avail < sizeof(tmp) ? avail : DWORD(sizeof(tmp));
            DWORD got = 0;
            if (!::ReadFile(static_cast<HANDLE>(readHandle_), tmp, toRead, &got, nullptr) || got == 0) {
                stopProcess();
                throw DeviceError("Driver process exited unexpectedly");
            }
            readBuf_.append(tmp, size_t(got));
            continue;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            throw DeviceError("Driver request timed out (" + method.toStdString() + ")");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
#else
    while (rem > 0) {
        const ssize_t n = ::write(writeFd_, ptr, rem);
        if (n < 0) {
            if (errno == EINTR) continue;
            stopProcess();
            throw DeviceError("Lost connection to driver process");
        }
        ptr += n;
        rem -= size_t(n);
    }

    // Read newline-terminated JSON response
    while (true) {
        const size_t nl = readBuf_.find('\n');
        if (nl != std::string::npos) {
            std::string respLine = readBuf_.substr(0, nl);
            readBuf_.erase(0, nl + 1);
            if (!respLine.empty() && respLine.back() == '\r') respLine.pop_back();
            const QJsonDocument doc = QJsonDocument::fromJson(
                QByteArray::fromRawData(respLine.data(), int(respLine.size())));
            if (!doc.isObject()) throw DeviceError("Malformed JSON from driver process");
            const QJsonObject obj = doc.object();
            if (obj.contains(QStringLiteral("error"))) {
                throw DeviceError(obj.value(QStringLiteral("error")).toString().toStdString());
            }
            return obj.value(QStringLiteral("result"));
        }

        pollfd pfd{};
        pfd.fd = readFd_;
        pfd.events = POLLIN;
        const int pr = ::poll(&pfd, 1, timeoutMs);
        if (pr == 0) {
            throw DeviceError("Driver request timed out (" + method.toStdString() + ")");
        }
        if (pr < 0) {
            if (errno == EINTR) continue;
            stopProcess();
            throw DeviceError("Driver pipe poll failed");
        }
        char tmp[4096];
        const ssize_t n = ::read(readFd_, tmp, sizeof(tmp));
        if (n <= 0) {
            stopProcess();
            throw DeviceError("Driver process exited unexpectedly");
        }
        readBuf_.append(tmp, size_t(n));
    }
#endif
}

void ProcessBackend::refreshStaticMetadata() {
    const QJsonArray layArr = call(QStringLiteral("layout")).toArray();
    layout_.clear();
    layout_.reserve(size_t(layArr.size()));
    for (const QJsonValue &v : layArr) {
        const QJsonObject o = v.toObject();
        KeySpec k;
        k.label = o.value(QStringLiteral("label")).toString().toStdString();
        k.slot = o.value(QStringLiteral("slot")).toInt(0);
        k.row = o.value(QStringLiteral("row")).toInt(0);
        k.col = o.value(QStringLiteral("col")).toInt(0);
        k.x = o.value(QStringLiteral("x")).toDouble(0.0);
        k.y = o.value(QStringLiteral("y")).toDouble(0.0);
        k.w = o.value(QStringLiteral("w")).toDouble(1.0);
        k.h = o.value(QStringLiteral("h")).toDouble(1.0);
        k.hwPos = o.value(QStringLiteral("hwPos")).toInt(0);
        layout_.push_back(std::move(k));
    }

    const QJsonArray effArr = call(QStringLiteral("effects")).toArray();
    effects_.clear();
    effects_.reserve(size_t(effArr.size()));
    for (const QJsonValue &v : effArr) {
        const QJsonObject o = v.toObject();
        EffectSpec e;
        e.id = o.value(QStringLiteral("id")).toInt(0);
        e.name = o.value(QStringLiteral("name")).toString().toStdString();
        e.isOff = o.value(QStringLiteral("isOff")).toBool(false);
        e.alwaysRainbow = o.value(QStringLiteral("alwaysRainbow")).toBool(false);
        e.usesSpeed = o.value(QStringLiteral("usesSpeed")).toBool(true);
        e.usesDirection = o.value(QStringLiteral("usesDirection")).toBool(false);
        e.isReactive = o.value(QStringLiteral("isReactive")).toBool(false);
        e.preview = previewKindFromInt(o.value(QStringLiteral("preview")).toInt(0));
        effects_.push_back(std::move(e));
    }

    lightBarEffects_.clear();
    if (info_.caps.hasLightBar) {
        try {
            const QJsonArray lbArr = call(QStringLiteral("light_bar_effects")).toArray();
            for (const QJsonValue &v : lbArr) {
                const QJsonObject o = v.toObject();
                EffectSpec e;
                e.id = o.value(QStringLiteral("id")).toInt(0);
                e.name = o.value(QStringLiteral("name")).toString().toStdString();
                e.isOff = o.value(QStringLiteral("isOff")).toBool(false);
                e.alwaysRainbow = o.value(QStringLiteral("alwaysRainbow")).toBool(false);
                e.usesSpeed = o.value(QStringLiteral("usesSpeed")).toBool(true);
                e.usesDirection = o.value(QStringLiteral("usesDirection")).toBool(false);
                e.isReactive = o.value(QStringLiteral("isReactive")).toBool(false);
                e.preview = previewKindFromInt(o.value(QStringLiteral("preview")).toInt(0));
                lightBarEffects_.push_back(std::move(e));
            }
        } catch (...) {
            // Older driver binary without light_bar_effects RPC.
        }
    }
    metadataLoaded_ = true;
}

bool ProcessBackend::probe() {
    std::lock_guard<std::mutex> lk(rpcMu_);
    if (!ensureRunning()) return false;
    try {
        QJsonObject params;
        if (!presetDir_.isEmpty()) params.insert(QStringLiteral("presetDir"), presetDir_);
        if (!presetsRoots_.isEmpty()) {
            QJsonArray arr;
            for (const QString &r : presetsRoots_) arr.append(r);
            params.insert(QStringLiteral("presetsRoots"), arr);
        }
        const QJsonObject res = call(QStringLiteral("probe"), params, 3000).toObject();
        const bool connected = res.value(QStringLiteral("connected")).toBool(false);
        const DeviceInfo newInfo = parseDeviceInfo(res.value(QStringLiteral("info")).toObject(), backendName_);
        const bool idChanged = (newInfo.id != info_.id);
        info_ = newInfo;
        if (connected && (!metadataLoaded_ || idChanged || layout_.empty())) {
            refreshStaticMetadata();
        }
        return connected;
    } catch (...) {
        return false;
    }
}

int ProcessBackend::readBattery() {
    std::lock_guard<std::mutex> lk(rpcMu_);
    if (!ensureRunning()) return -1;
    try {
        const int b = call(QStringLiteral("read_battery")).toObject().value(QStringLiteral("battery")).toInt(-1);
        info_.battery = b;
        return b;
    } catch (...) {
        return -1;
    }
}

void ProcessBackend::applyPerKey(const std::vector<Rgb> &colors, int brightness) {
    auto lk = lockRunning();
    QJsonArray arr;
    for (const auto &c : colors) arr.append(rgbToJson(c));
    QJsonObject params;
    params.insert(QStringLiteral("colors"), arr);
    params.insert(QStringLiteral("brightness"), brightness);
    call(QStringLiteral("apply_per_key"), params, 5000);
}

std::vector<Rgb> ProcessBackend::readPerKey() {
    auto lk = lockRunning();
    const QJsonArray arr = call(QStringLiteral("read_per_key"), {}, 5000).toObject().value(QStringLiteral("colors")).toArray();
    std::vector<Rgb> out;
    out.reserve(size_t(arr.size()));
    for (const QJsonValue &v : arr) {
        const QJsonArray c = v.toArray();
        if (c.size() >= 3) out.push_back({uint8_t(c[0].toInt()), uint8_t(c[1].toInt()), uint8_t(c[2].toInt())});
        else out.push_back({0, 0, 0});
    }
    return out;
}

void ProcessBackend::applyEffect(int effectId, Rgb color, int brightness, int speed,
                                 int direction, bool colorful) {
    auto lk = lockRunning();
    QJsonObject params;
    params.insert(QStringLiteral("effectId"), effectId);
    params.insert(QStringLiteral("color"), rgbToJson(color));
    params.insert(QStringLiteral("brightness"), brightness);
    params.insert(QStringLiteral("speed"), speed);
    params.insert(QStringLiteral("direction"), direction);
    params.insert(QStringLiteral("colorful"), colorful);
    call(QStringLiteral("apply_effect"), params, 4000);
}

LightBarState ProcessBackend::readLightBar() {
    auto lk = lockRunning();
    const QJsonObject o = call(QStringLiteral("read_light_bar"), {}, 4000).toObject();
    LightBarState st;
    st.effectId = o.value(QStringLiteral("effectId")).toInt(0);
    st.brightness = o.value(QStringLiteral("brightness")).toInt(4);
    st.speed = o.value(QStringLiteral("speed")).toInt(3);
    st.colorful = o.value(QStringLiteral("colorful")).toBool(false);
    const QJsonArray c = o.value(QStringLiteral("color")).toArray();
    if (c.size() >= 3) {
        st.color = {uint8_t(c[0].toInt(255)), uint8_t(c[1].toInt(255)), uint8_t(c[2].toInt(255))};
    }
    return st;
}

void ProcessBackend::applyLightBar(int effectId, Rgb color, int brightness, int speed, bool colorful) {
    auto lk = lockRunning();
    QJsonObject params;
    params.insert(QStringLiteral("effectId"), effectId);
    params.insert(QStringLiteral("color"), rgbToJson(color));
    params.insert(QStringLiteral("brightness"), brightness);
    params.insert(QStringLiteral("speed"), speed);
    params.insert(QStringLiteral("colorful"), colorful);
    call(QStringLiteral("apply_light_bar"), params, 4000);
}

std::vector<KeyActuation> ProcessBackend::readActuationAll() {
    auto lk = lockRunning();
    const QJsonArray keys = call(QStringLiteral("read_actuation"), {}, 6000).toObject().value(QStringLiteral("keys")).toArray();
    std::vector<KeyActuation> out;
    out.reserve(size_t(keys.size()));
    for (const QJsonValue &v : keys) {
        const QJsonObject o = v.toObject();
        KeyActuation a;
        a.actuationMm = o.value(QStringLiteral("actuationMm")).toDouble(1.6);
        a.rapidTrigger = o.value(QStringLiteral("rapidTrigger")).toBool(false);
        a.rtPressMm = o.value(QStringLiteral("rtPressMm")).toDouble(0.2);
        a.rtReleaseMm = o.value(QStringLiteral("rtReleaseMm")).toDouble(0.2);
        a.deadzoneTopMm = o.value(QStringLiteral("deadzoneTopMm")).toDouble(0.1);
        a.deadzoneBottomMm = o.value(QStringLiteral("deadzoneBottomMm")).toDouble(0.1);
        a.deadzoneEnabled = o.value(QStringLiteral("deadzoneEnabled")).toBool(false);
        out.push_back(a);
    }
    return out;
}

void ProcessBackend::applyActuation(const std::vector<int> &keyIndices, const KeyActuation &cfg) {
    auto lk = lockRunning();
    QJsonArray idx;
    for (int i : keyIndices) idx.append(i);
    QJsonObject c;
    c.insert(QStringLiteral("actuationMm"), cfg.actuationMm);
    c.insert(QStringLiteral("rapidTrigger"), cfg.rapidTrigger);
    c.insert(QStringLiteral("rtPressMm"), cfg.rtPressMm);
    c.insert(QStringLiteral("rtReleaseMm"), cfg.rtReleaseMm);
    c.insert(QStringLiteral("deadzoneTopMm"), cfg.deadzoneTopMm);
    c.insert(QStringLiteral("deadzoneBottomMm"), cfg.deadzoneBottomMm);
    c.insert(QStringLiteral("deadzoneEnabled"), cfg.deadzoneEnabled);
    QJsonObject params;
    params.insert(QStringLiteral("keyIndices"), idx);
    params.insert(QStringLiteral("cfg"), c);
    call(QStringLiteral("apply_actuation"), params, 6000);
}

std::vector<double> ProcessBackend::pollLiveTravel() {
    std::lock_guard<std::mutex> lk(rpcMu_);
    if (!ensureRunning()) return {};
    const QJsonArray arr = call(QStringLiteral("poll_live_travel"), {}, 1500).toObject().value(QStringLiteral("travel")).toArray();
    std::vector<double> out;
    out.reserve(size_t(arr.size()));
    for (const QJsonValue &v : arr) out.push_back(v.toDouble(0.0));
    return out;
}

void ProcessBackend::stopLiveTravel() {
    std::lock_guard<std::mutex> lk(rpcMu_);
#ifdef _WIN32
    if (!procHandle_) return;
#else
    if (pid_ <= 0) return;
#endif
    try { call(QStringLiteral("stop_live_travel"), {}, 1000); } catch (...) {}
}

std::vector<SocdPair> ProcessBackend::readSocdPairs() {
    std::lock_guard<std::mutex> lk(rpcMu_);
    if (!ensureRunning()) return {};
    const QJsonArray arr = call(QStringLiteral("read_socd")).toObject().value(QStringLiteral("pairs")).toArray();
    std::vector<SocdPair> out;
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        out.push_back({o.value(QStringLiteral("keyA")).toInt(-1),
                       o.value(QStringLiteral("keyB")).toInt(-1),
                       o.value(QStringLiteral("mode")).toInt(1)});
    }
    return out;
}

void ProcessBackend::setSocdPair(int keyA, int keyB, int mode) {
    auto lk = lockRunning();
    QJsonObject params;
    params.insert(QStringLiteral("keyA"), keyA);
    params.insert(QStringLiteral("keyB"), keyB);
    params.insert(QStringLiteral("mode"), mode);
    call(QStringLiteral("set_socd"), params);
}

void ProcessBackend::removeSocdKey(int keyIndex) {
    auto lk = lockRunning();
    QJsonObject params;
    params.insert(QStringLiteral("keyIndex"), keyIndex);
    call(QStringLiteral("remove_socd"), params);
}

int ProcessBackend::readPollingRate() {
    std::lock_guard<std::mutex> lk(rpcMu_);
    if (!ensureRunning()) return 1000;
    return call(QStringLiteral("read_device_settings")).toObject().value(QStringLiteral("pollingRate")).toInt(1000);
}

void ProcessBackend::setPollingRate(int hz) {
    auto lk = lockRunning();
    QJsonObject params;
    params.insert(QStringLiteral("hz"), hz);
    call(QStringLiteral("set_polling_rate"), params);
}

int ProcessBackend::readActiveProfile() {
    std::lock_guard<std::mutex> lk(rpcMu_);
    if (!ensureRunning()) return 0;
    return call(QStringLiteral("read_device_settings")).toObject().value(QStringLiteral("activeProfile")).toInt(0);
}

void ProcessBackend::setActiveProfile(int slot) {
    auto lk = lockRunning();
    QJsonObject params;
    params.insert(QStringLiteral("slot"), slot);
    call(QStringLiteral("set_active_profile"), params);
}

bool ProcessBackend::readWinLock() {
    std::lock_guard<std::mutex> lk(rpcMu_);
    if (!ensureRunning()) return false;
    return call(QStringLiteral("read_device_settings")).toObject().value(QStringLiteral("winLock")).toBool(false);
}

void ProcessBackend::setWinLock(bool locked) {
    auto lk = lockRunning();
    QJsonObject params;
    params.insert(QStringLiteral("locked"), locked);
    call(QStringLiteral("set_win_lock"), params);
}

bool ProcessBackend::readMacMode() {
    std::lock_guard<std::mutex> lk(rpcMu_);
    if (!ensureRunning()) return false;
    return call(QStringLiteral("read_device_settings")).toObject().value(QStringLiteral("macMode")).toBool(false);
}

void ProcessBackend::setMacMode(bool isMac) {
    auto lk = lockRunning();
    QJsonObject params;
    params.insert(QStringLiteral("isMac"), isMac);
    call(QStringLiteral("set_mac_mode"), params);
}

}  // namespace g70
