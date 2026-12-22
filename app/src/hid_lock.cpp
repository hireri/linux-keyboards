#include "hid_lock.h"

#include "keyboard_device.h"

#include <QDir>
#include <QStandardPaths>

#include <cerrno>
#include <chrono>
#include <fcntl.h>
#include <mutex>
#include <sys/file.h>
#include <thread>
#include <unistd.h>

namespace g70 {

namespace {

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
        // If we somehow cannot open a lock file, still keep in-process serialization.
        ++st.depth;
        locked_ = true;
        return;
    }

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

    if (tryAcquireFlock(st.fd)) {
        ++st.depth;
        locked_ = true;
        return;
    }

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
        if (st.depth == 0 && st.fd >= 0) {
            ::flock(st.fd, LOCK_UN);
        }
    }
    st.mu.unlock();
}

}  // namespace g70
