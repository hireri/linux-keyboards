# Writing a Keyboard Backend Driver

Linux Keyboards separates its UI and renderer from hardware protocols using the `g70::KeyboardBackend` interface in [`app/src/keyboard_device.h`](../app/src/keyboard_device.h).

- **QMK/VIA** is built directly into the app ([`app/src/backend_via.cpp`](../app/src/backend_via.cpp)).
- **All other protocol drivers** (`galaxy70`, `bytetech_he`, `logitech_hidpp`, etc.) live in [`linux-keyboard-presets/drivers/<backend>/`](https://github.com/hireri/linux-keyboard-presets/tree/main/drivers) as standalone out-of-process binaries (`lk-driver-<backend>`) launched and sandboxed by [`app/src/backend_process.cpp`](../app/src/backend_process.cpp).

The UI enables tabs and controls based on the capabilities reported by the active backend:

- `hasPerKeyRgb`: shows the Per-key tab
- `hasEffects`: shows the Effects tab (with live preview)
- `hasLightBar`: shows the Keys / Light bar switcher inside the Effects tab
- `hasKeymap`: shows the Keymap tab (layer selector and keycode picker)
- `hasReadBack`: shows Read from keyboard in Per-key mode
- `hasBattery`: shows battery percentage and refresh button in the header
- `hasActuation`, `hasRapidTrigger`, `hasDeadzone`, `hasLiveTravel`, `hasSocd`: enables Hall-Effect controls (actuation point, rapid trigger, deadzone, live travel graph, SOCD/Snap Tap)
- `hasPollingRate`, `profileCount`: enables polling rate selector and onboard profile switcher

---

## 1. Check if you actually need a new C++ driver

Before writing a driver, plug the keyboard in over USB and run:

```bash
./tools/probe_hid.sh
```

This prints the device's VID:PID, hidraw interfaces, usage pages, and report descriptors.

- If it exposes a **VIA Raw HID** interface (usage page `0xFF60`, usage `0x0061`, 32-byte reports), it works with `ViaBackend` already.
- If it uses **ByteTech/Beiying HE** (VID `372e:*`, Report ID 9, 64-byte reports) or **Logitech HID++ 2.0** (VID `046d:*`), it works with the existing `bytetech_he` or `logitech_hidpp` driver already.

In those cases, you do not need to write C++. Add a preset (`manifest.json` plus `layout.json` or `via.json`) in [`linux-keyboard-presets`](https://github.com/hireri/linux-keyboard-presets).

If the protocol is unknown and needs reverse engineering, open a `[Keyboard Support]` issue using the [issue template](../.github/ISSUE_TEMPLATE/keyboard-support.yml) and paste the `tools/probe_hid.sh` output (also reachable from the in-app **Request keyboard support** button).

---

## 2. Out-of-process Driver Architecture (JSON-RPC v1)

External drivers are standalone C++17 executables named `lk-driver-<backend>` communicating with `ProcessBackend` via newline-delimited JSON-RPC v1 over `stdin`/`stdout`.

### Shared helper (`driver_rpc.hpp`)

In `linux-keyboard-presets/drivers/common/driver_rpc.hpp`, `lk_rpc` provides a zero-dependency JSON parser/serializer, `BoardPreset` / `layout.json` loader, and the stdio RPC server loop (`lk_rpc::runServer`).

### Required & optional RPC methods

| Method | Required | Purpose |
|---|---|---|
| `hello` | Built into `lk_rpc::runServer` | Returns `{ "protocolVersion": 1, "backend": "<name>" }` |
| `shutdown` | Built into `lk_rpc::runServer` | Clean exit |
| `probe` | Yes | Params: `{ presetDir, presetsRoots }`. Returns `{ connected: bool, info: DeviceInfo }` |
| `layout` | Yes | Returns array of `KeySpec` (`label, slot, row, col, x, y, w, h, hwPos`) |
| `effects` | Yes | Returns array of `EffectSpec` (`id, name, isOff, alwaysRainbow, usesSpeed, usesDirection, isReactive, preview`) |
| `readBattery` | If `hasBattery` | Returns `{ battery: int }` (`-1` if unavailable) |
| `applyPerKey` | If `hasPerKeyRgb` | Params: `{ colors: [[r,g,b], ...], brightness }` |
| `readPerKey` | If `hasReadBack` | Returns `{ colors: [[r,g,b], ...] }` |
| `apply_effect` | If `hasEffects` | Params: `{ effectId, color: [r,g,b], brightness, speed, direction, colorful }` |
| `light_bar_effects` | If `hasLightBar` | Returns array of `EffectSpec` for the secondary light bar |
| `read_light_bar` / `apply_light_bar` | If `hasLightBar` | Read/apply light bar state (`effectId, color, brightness, speed, colorful`) |
| `readActuationAll` / `applyActuation` | If `hasActuation` | Hall-Effect actuation, rapid trigger, and deadzone |
| `pollLiveTravel` / `stopLiveTravel` | If `hasLiveTravel` | Live per-key travel depth in mm |
| `readSocdPairs` / `setSocdPair` / `removeSocdKey` | If `hasSocd` | SOCD / Snap Tap pairs |
| `readPollingRate` / `setPollingRate` | If `hasPollingRate` | Polling rate in Hz |
| `readActiveProfile` / `setActiveProfile` | If `profileCount > 0` | Onboard profile slot |
| `readWinLock` / `setWinLock`, `readMacMode` / `setMacMode` | Optional | OS/game mode toggles |

### Sandboxing & integrity

Before spawning a downloaded driver binary, `ProcessBackend` ([`app/src/backend_process.cpp`](../app/src/backend_process.cpp)):
1. Verifies its SHA-256 against the user-approved hash recorded at install time.
2. Applies `PR_SET_NO_NEW_PRIVS`, a **Landlock** filesystem ruleset (read-only system libs, `/sys`, `/run/udev`, preset dirs, and read/write `/dev` — blocking `$HOME`), and **seccomp-BPF** (blocking `AF_INET`/`AF_INET6` sockets).
3. Serializes all RPC calls across GUI and CLI via `HidBusLock`.

Drivers must not rely on network access or writing to `$HOME`.

---

## 3. Data conventions

- **`DeviceInfo::id`**: lowercase hex `<vid>_<pid>` (e.g. `"05ac_024f"`, `"372e_103e"`). `ArtPack::resolve()` and `PresetLoader` use this string to locate presets under `~/.local/share/linux-keyboards/keyboards/<vid>_<pid>/`.
- **`KeySpec` geometry**: `x, y, w, h` in standard keycap units (`1U = 1.0`). `slot` (`1..143`) maps each key to `art_slot.png` and `keyrects.json`; `hwPos` holds OEM physical key indices.
- **`EffectSpec::preview`**: integer matching `g70::PreviewKind` in [`app/src/keyboard_device.h`](../app/src/keyboard_device.h) (`0 = None`, `1 = Off`, `2 = Solid`, etc.).

---

## 4. Adding & building a new driver

1. Create `linux-keyboard-presets/drivers/<backend>/CMakeLists.txt` and `main.cpp` (link against `LK::hidapi`). `drivers/CMakeLists.txt` auto-discovers every subdirectory containing a `CMakeLists.txt`.
2. Add at least one board preset under `linux-keyboard-presets/keyboards/<vid>_<pid>/` (`manifest.json` + `layout.json`) and register it in `index.json`.
3. Validate presets:
   ```bash
   python3 linux-keyboard-presets/tools/validate_presets.py
   ```
4. Build the driver locally:
   ```bash
   cmake -S linux-keyboard-presets/drivers -B linux-keyboard-presets/drivers/build -DCMAKE_BUILD_TYPE=Release
   cmake --build linux-keyboard-presets/drivers/build -j"$(nproc)"
   ```
   `ProcessBackend::findDriverBinary()` automatically checks the sibling `../linux-keyboard-presets/drivers/build` directory during development, as well as `~/.local/share/linux-keyboards/drivers/`.
5. Run the app (optionally with `LINUX_KEYBOARDS_FORCE_GENERIC=1 ./run.sh` to test without an art pack).

---

## 5. Reference implementations

- **Single-board wired + 2.4 GHz dongle RGB**: `linux-keyboard-presets/drivers/galaxy70/`
- **Preset-driven Hall-Effect (actuation, RT, deadzone, live travel, SOCD, polling rate)**: `linux-keyboard-presets/drivers/bytetech_he/`
- **Multi-device HID++ 2.0 + wireless receivers**: `linux-keyboard-presets/drivers/logitech_hidpp/`
- **Built-in QMK/VIA Raw HID**: [`app/src/backend_via.cpp`](../app/src/backend_via.cpp)
