#include "hid_lock.h"

#include "keyboard_device.h"

#include <QDir>
#include <QStandardPaths>

#include <chrono>
#include <mutex>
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
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace g70 {

namespace {

#ifdef _WIN32
struct ProcessLockState {
    std::recursive_mutex mu;
    HANDLE mutexHandle = nullptr;
    int depth = 0;

    bool ensureOpen() {
        if (mutexHandle) return true;
        mutexHandle = ::CreateMutexW(nullptr, FALSE, L"Local\\linux-keyboards-hid-lock");
        return mutexHandle != nullptr;
    }
};

ProcessLockState &lockState() {
    static ProcessLockState state;
    return state;
}

bool acquireWinMutex(HANDLE h, DWORD waitMs) {
    const DWORD res = ::WaitForSingleObject(h, waitMs);
    return res == WAIT_OBJECT_0 || res == WAIT_ABANDONED;
}
#else
struct ProcessLockState {
    std::recursive_mutex mu;
    int fd = -1;
    int depth = 0;

    bool ensureOpen() {
        if (fd >= 0) return true;
        QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        if (dir.isEmpty()) {
            dir = QDir::tempPath();
        } else {
            QDir().mkpath(dir);
        }
        const QString lockPath = dir + QStringLiteral("/linux-keyboards-%1-hid.lock").arg(::getuid());
        fd = ::open(lockPath.toUtf8().constData(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        return fd >= 0;
    }
};

ProcessLockState &lockState() {
    static ProcessLockState state;
    return state;
}

bool tryAcquireFlock(int fd) {
    for (;;) {
        if (::flock(fd, LOCK_EX | LOCK_NB) == 0) return true;
        if (errno == EINTR) continue;
        return false;
    }
}
#endif

}  // namespace

HidBusLock::HidBusLock(int timeoutMs) {
    auto &st = lockState();
    st.mu.lock();

    if (st.depth > 0) {
        ++st.depth;
        locked_ = true;
        return;
    }

    if (!st.ensureOpen()) {
        ++st.depth;
        locked_ = true;
        return;
    }

#ifdef _WIN32
    if (acquireWinMutex(st.mutexHandle, timeoutMs > 0 ? DWORD(timeoutMs) : 0)) {
        ++st.depth;
        locked_ = true;
        return;
    }
    st.mu.unlock();
    throw DeviceError("Keyboard HID device is busy in another linux-keyboards process");
#else
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    for (;;) {
        if (tryAcquireFlock(st.fd)) {
            ++st.depth;
            locked_ = true;
            return;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            st.mu.unlock();
            throw DeviceError("Keyboard HID device is busy in another linux-keyboards process");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
#endif
}

HidBusLock::HidBusLock(TryTag) {
    auto &st = lockState();
    if (!st.mu.try_lock()) return;

    if (st.depth > 0) {
        ++st.depth;
        locked_ = true;
        return;
    }

    if (!st.ensureOpen()) {
        ++st.depth;
        locked_ = true;
        return;
    }

#ifdef _WIN32
    if (acquireWinMutex(st.mutexHandle, 0)) {
        ++st.depth;
        locked_ = true;
        return;
    }
#else
    if (tryAcquireFlock(st.fd)) {
        ++st.depth;
        locked_ = true;
        return;
    }
#endif

    st.mu.unlock();
}

HidBusLock HidBusLock::tryLock() {
    return HidBusLock(TryTag{});
}

HidBusLock::HidBusLock(HidBusLock &&other) noexcept
    : locked_(other.locked_) {
    other.locked_ = false;
}

HidBusLock &HidBusLock::operator=(HidBusLock &&other) noexcept {
    if (this != &other) {
        unlock();
        locked_ = other.locked_;
        other.locked_ = false;
    }
    return *this;
}

HidBusLock::~HidBusLock() {
    unlock();
}

void HidBusLock::unlock() {
    if (!locked_) return;
    locked_ = false;
    auto &st = lockState();
    if (st.depth > 0) {
        --st.depth;
        if (st.depth == 0) {
#ifdef _WIN32
            if (st.mutexHandle) ::ReleaseMutex(st.mutexHandle);
#else
            if (st.fd >= 0) ::flock(st.fd, LOCK_UN);
#endif
        }
    }
    st.mu.unlock();
}

}  // namespace g70
