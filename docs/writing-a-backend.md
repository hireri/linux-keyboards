# Writing a Keyboard Backend Driver

Linux Keyboards separates its UI and renderer from hardware protocols using the `g70::KeyboardBackend` interface in [`app/src/keyboard_device.h`](../app/src/keyboard_device.h).

The UI enables tabs and controls based on the capabilities reported by the active backend:

- `hasPerKeyRgb`: shows the Per-key tab
- `hasEffects`: shows the Effects tab (with live preview)
- `hasKeymap`: shows the Keymap tab (layer selector and keycode picker)
- `hasReadBack`: shows Read from keyboard in Per-key mode
- `hasBattery`: shows battery percentage and refresh button in the header
- `hasActuation`, `hasRapidTrigger`, `hasDeadzone`, `hasLiveTravel`, `hasSocd`: enables Hall-Effect controls (actuation point, rapid trigger, deadzone, live travel graph, SOCD/Snap Tap)
- `hasPollingRate`, `profileCount`: enables polling rate selector and onboard profile switcher

## 1. Check if you actually need a C++ backend

Before writing a driver, plug the keyboard in over USB and run:

```bash
./tools/probe_hid.sh
```

This prints the device's VID:PID, hidraw interfaces, usage pages, and report descriptors.

- If it exposes a VIA Raw HID interface (usage page `0xFF60`, usage `0x0061`, 32-byte reports), it works with `ViaBackend` already.
- If it uses the ByteTech/Beiying HE protocol (VID `372e:*`, Report ID 9, 64-byte reports), it works with `ByteTechHeBackend` already.

In either case, you do not need to write C++. Add a preset (`manifest.json` plus `layout.json` or `via.json`) in [`linux-keyboard-presets`](https://github.com/hireri/linux-keyboard-presets).

If the protocol is unknown and needs reverse engineering, open a `[Keyboard Support]` issue using the [issue template](../.github/ISSUE_TEMPLATE/keyboard-support.yml) and paste the `tools/probe_hid.sh` output (you can also reach it from the in-app **Request keyboard support** button).

## 2. The `KeyboardBackend` interface

Every driver implements `g70::KeyboardBackend`:

```cpp
class KeyboardBackend {
public:
    virtual ~KeyboardBackend() = default;

    // Metadata, capabilities, and static layout / effects tables
    virtual DeviceInfo info() const = 0;
    virtual const std::vector<KeySpec> &layout() const = 0;
    virtual const std::vector<EffectSpec> &effects() const = 0;

    // Called from the background worker thread on startup and periodically when idle.
    // Return true if the keyboard is currently connected and usable.
    virtual bool probe() = 0;
    virtual int readBattery() { return -1; }

    // Per-key RGB (indexed 1:1 with layout())
    virtual void applyPerKey(const std::vector<Rgb> &colors, int brightness) {}
    virtual std::vector<Rgb> readPerKey() { return {}; }
    virtual std::vector<Rgb> defaultPerKeyColors() const;

    // Built-in firmware effects
    virtual void applyEffect(int effectId, Rgb color, int brightness, int speed,
                             int direction, bool colorful) {}

    // Dynamic keymap (e.g. QMK/VIA)
    virtual int layerCount() const { return 0; }
    virtual std::vector<uint16_t> readKeymapLayer(int layer) { return {}; }
    virtual void setKeycode(int layer, int row, int col, uint16_t keycode) {}

    // Hall-Effect actuation, rapid trigger, and deadzone (indexed 1:1 with layout())
    virtual std::vector<KeyActuation> readActuationAll() { return {}; }
    virtual void applyActuation(const std::vector<int> &keyIndices, const KeyActuation &cfg) {}

    // Live travel polling (returns travel in mm, aligned 1:1 with layout())
    virtual std::vector<double> pollLiveTravel() { return {}; }
    virtual void stopLiveTravel() {}

    // SOCD / Snap Tap pairs (mode: 0 Neutral, 1 Last Input, 2 Key A, 3 Key B)
    virtual std::vector<SocdPair> readSocdPairs() { return {}; }
    virtual void setSocdPair(int keyA, int keyB, int mode) {}
    virtual void removeSocdKey(int keyIndex) {}

    // Device settings
    virtual int readPollingRate() { return 0; }
    virtual void setPollingRate(int hz) {}
    virtual int readActiveProfile() { return 0; }
    virtual void setActiveProfile(int slot) {}
    virtual bool readWinLock() { return false; }
    virtual void setWinLock(bool locked) {}
    virtual bool readMacMode() { return false; }
    virtual void setMacMode(bool isMac) {}
};
```

### `DeviceInfo` and `id` convention

`DeviceInfo::id` must be lowercase hex `vid_pid` (for example `"05ac_024f"` or `"372e_103e"`). `ArtPack::resolve(info.id)` and `PresetLoader` use this exact string to look up `~/.local/share/linux-keyboards/keyboards/<vid>_<pid>/`.

### `Capabilities`

`Capabilities` in `app/src/keyboard_device.h` carries both lighting and Hall-Effect flags, plus travel bounds and polling rates:

```cpp
struct Capabilities {
    bool hasPerKeyRgb = false;
    bool hasEffects = false;
    bool hasKeymap = false;
    bool hasReadBack = false;
    bool hasBattery = false;
    int maxBrightness = 5;
    int maxSpeed = 5;

    bool hasActuation = false;
    bool hasRapidTrigger = false;
    bool hasDeadzone = false;
    bool hasLiveTravel = false;
    bool hasSocd = false;
    bool hasPollingRate = false;
    int profileCount = 0;
    double minTravelMm = 0.1;
    double maxTravelMm = 3.4;
    double travelStepMm = 0.01;
    std::vector<int> pollingRates;
};
```

### `KeySpec` geometry

Each entry in `layout()` describes one physical key in standard keycap units (`1U = 1.0`):

```cpp
struct KeySpec {
    std::string label;  // Legend displayed on GenericKeyboard and hover readout
    int slot = 0;       // LED slot index (1..143) matching art_slot.png / keyrects.json
    int row = 0;        // Switch matrix row (used by keymap backends)
    int col = 0;        // Switch matrix col (used by keymap backends)
    double x = 0.0;     // Left edge in keycap units
    double y = 0.0;     // Top edge in keycap units
    double w = 1.0;     // Width in keycap units (e.g. 2.25 for Enter, 6.25 for Space)
    double h = 1.0;     // Height in keycap units (e.g. 2.0 for vertical Numpad +)
    int hwPos = 0;      // Hardware physical key position (for HE / OEM protocols)
};
```

- When an art pack is installed, `slot` links each key to its pixel region in `art_slot.png` and its bounding rect in `keyrects.json`.
- When no art pack is installed, `GenericKeyboard.qml` renders the board directly from `x, y, w, h, label`.

### `EffectSpec` flags

Each effect declares which sidebar controls apply to it and which live preview animation to render:

```cpp
EffectSpec{
    /* id */            10,
    /* name */          "Scrolling",
    /* isOff */         false,
    /* alwaysRainbow */ false,
    /* usesSpeed */     true,
    /* usesDirection */ true,
    /* isReactive */    false,
    /* preview */       PreviewKind::ScrollingWave,
};
```

## 3. Preset-driven backends

For protocol families shared by multiple keyboards, avoid hardcoding per-board layouts and VID/PID lists in C++. Use `PresetLoader` ([`app/src/preset_loader.h`](../app/src/preset_loader.h)) to load `manifest.json` and `layout.json` from `linux-keyboard-presets`:

```cpp
auto presets = PresetLoader::loadForBackend("my_protocol", customPresetsDir_);
```

`PresetLoader` scans the custom presets directory (if set), `~/.local/share/linux-keyboards/keyboards/`, and the sibling `../linux-keyboard-presets/keyboards/` repo. See [`app/src/backend_bytetech_he.cpp`](../app/src/backend_bytetech_he.cpp) for a working example.

## 4. Threading and error handling

- All `probe()`, `apply*()`, `read*()`, `pollLiveTravel()`, `set*()`, and `removeSocdKey()` calls run on `Bridge`'s single background worker thread. Do not spawn your own HID thread.
- Throw `g70::DeviceError("human readable message")` on failure. `Bridge` catches it and shows it as an error toast.
- Keep `probe()` fast and non-blocking: use `hid_enumerate` without heavy I/O when nothing is plugged in.

## 5. Registering your backend

1. Add `src/backend_<name>.h` and `src/backend_<name>.cpp` to `BACKEND_SOURCES` in [`app/CMakeLists.txt`](../app/CMakeLists.txt).
2. Instantiate it inside `Bridge` ([`app/src/bridge.h`](../app/src/bridge.h) and [`app/src/bridge.cpp`](../app/src/bridge.cpp)) alongside `galaxy70_`, `bytetechHe_`, and `via_`.
3. Add it to the probe chain in `Bridge::refresh()` and `Bridge::housekeeping()`:
   ```cpp
   if (galaxy70_->probe()) chosen = galaxy70_.get();
   else if (bytetechHe_->probe()) chosen = bytetechHe_.get();
   else if (myBoard_->probe()) chosen = myBoard_.get();
   else if (via_->probe()) chosen = via_.get();
   ```
4. Test without hardware art first:
   ```bash
   LINUX_KEYBOARDS_FORCE_GENERIC=1 ./run.sh
   ```
5. Build in Release mode and test on hardware before opening a PR:
   ```bash
   cmake -S app -B app/build -DCMAKE_BUILD_TYPE=Release
   cmake --build app/build -j"$(nproc)"
   ```

## 6. Reference implementations

- Proprietary RGB protocol (wired + 2.4 GHz dongle): [`app/src/backend_galaxy70.cpp`](../app/src/backend_galaxy70.cpp)
- Preset-driven Hall-Effect protocol (actuation, RT, deadzone, live travel, SOCD, polling rate, profiles, Win Lock, Mac mode): [`app/src/backend_bytetech_he.cpp`](../app/src/backend_bytetech_he.cpp)
- QMK / VIA Raw HID + KLE JSON loader: [`app/src/backend_via.cpp`](../app/src/backend_via.cpp)
