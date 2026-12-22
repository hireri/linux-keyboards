// Cross-process advisory lock for USB HID keyboard access.
// Prevents the GUI app's background polling and headless CLI commands
// (sync / watch / color / effect / status) from interleaving HID reports
// on the same device. Re-entrant on the same thread within a process.
#pragma once

namespace g70 {

class HidBusLock {
public:
    // Blocking acquisition with timeout (throws DeviceError if lock cannot be obtained).
    explicit HidBusLock(int timeoutMs = 6000);

    // Non-blocking acquisition for background housekeeping. Check `locked()` / `operator bool()`.
    static HidBusLock tryLock();

    ~HidBusLock();

    HidBusLock(const HidBusLock &) = delete;
    HidBusLock &operator=(const HidBusLock &) = delete;
    HidBusLock(HidBusLock &&other) noexcept;
    HidBusLock &operator=(HidBusLock &&other) noexcept;

    bool locked() const { return locked_; }
    explicit operator bool() const { return locked_; }

private:
    struct TryTag {};
    explicit HidBusLock(TryTag);
    void unlock();

    bool locked_ = false;
};

}  // namespace g70
