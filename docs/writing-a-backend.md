# Writing a Keyboard Backend Driver

Linux Keyboards decouples its UI and rendering engine from hardware protocols through the `g70::KeyboardBackend` interface in [`app/src/keyboard_device.h`](../app/src/keyboard_device.h).

The UI automatically adapts to whatever capabilities your backend reports:
- `hasPerKeyRgb` → shows the **Per-key** tab
- `hasEffects` → shows the **Effects** tab (with live preview)
- `hasKeymap` → shows the **Keymap** tab (with layer selector & keycode picker)
- `hasReadBack` → shows **Read from keyboard** in Per-key mode
- `hasBattery` → shows battery percentage + refresh button in the header

---

## 1. The `KeyboardBackend` interface

Every driver implements `g70::KeyboardBackend`:

```cpp
class KeyboardBackend {
public:
    virtual ~KeyboardBackend() = default;

    // Metadata, capabilities, and static layout / effects tables
    virtual DeviceInfo info() const = 0;
    virtual const std::vector<KeySpec> &layout() const = 0;
    virtual const std::vector<EffectSpec> &effects() const = 0;

    // Called from the background worker thread on startup and every ~1.5 s when idle.
    // Return true if the keyboard is currently connected and usable.
    virtual bool probe() = 0;
    virtual int readBattery() { return -1; }

    // Per-key RGB (vector aligned 1:1 with layout())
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
};
```

### `DeviceInfo` & `id` convention

`DeviceInfo::id` **must** be lowercase hex `vid_pid` (for example `"05ac_024f"` or `"3434_0361"`).
`ArtPack::resolve(info.id)` uses this exact string to look up `~/.local/share/linux-keyboards/keyboards/<vid>_<pid>/`.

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
};
```

- When an art pack is installed, `slot` links each key to its pixel region in `art_slot.png` and its bounding rect in `keyrects.json`.
- When no art pack is installed, `GenericKeyboard.qml` renders the board directly from `x, y, w, h, label`.

### `EffectSpec` flags

Each effect declares which sidebar controls apply to it so the UI cleanly disables unused ones:

```cpp
EffectSpec{
    /* id */            10,
    /* name */          "Scrolling",
    /* isOff */         false,
    /* alwaysRainbow */ false,
    /* usesSpeed */     true,
    /* usesDirection */ true,
    /* isReactive */    false,
};
```

---

## 2. Threading & error handling rules

- **All `probe()`, `apply*()`, `read*()`, and `setKeycode()` calls run on `Bridge`'s single background worker thread.** You never need to spawn your own HID thread.
- **Throw `g70::DeviceError("human readable message")`** on failure. `Bridge` catches it and displays it as a red toast at the bottom of the stage.
- **Keep `probe()` fast and non-blocking**: enumerate HID devices (`hid_enumerate`) without heavy I/O when nothing is plugged in.

---

## 3. Registering your backend

1. Add `src/backend_<name>.h` and `src/backend_<name>.cpp` to `BACKEND_SOURCES` in [`app/CMakeLists.txt`](../app/CMakeLists.txt).
2. Instantiate it inside `Bridge` ([`app/src/bridge.h`](../app/src/bridge.h) and [`app/src/bridge.cpp`](../app/src/bridge.cpp)) alongside `galaxy70_` and `via_`.
3. Add it to the probe chain in `Bridge::refresh()` and `Bridge::housekeeping()`:
   ```cpp
   if (galaxy70_->probe()) found = galaxy70_.get();
   else if (myBoard_->probe()) found = myBoard_.get();
   else if (via_->probe()) found = via_.get();
   ```
4. Test without hardware art first using:
   ```bash
   LINUX_KEYBOARDS_FORCE_GENERIC=1 ./run.sh
   ```

---

## 4. Reference implementations

- **Proprietary HID protocol (wired + wireless dongle)**: [`app/src/backend_galaxy70.cpp`](../app/src/backend_galaxy70.cpp)
- **Generic QMK / VIA Raw HID + KLE JSON loader**: [`app/src/backend_via.cpp`](../app/src/backend_via.cpp)
