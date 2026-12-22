# Contributing to Linux Keyboards

## 1. Check which path fits your keyboard

Plug your keyboard in over USB and run:

```bash
./tools/probe_hid.sh
```

This dumps VID:PID, hidraw interfaces, usage pages, and report descriptors.

| Result | What to do |
|---|---|
| Matches VIA (`0xFF60:0x0061`, 32-byte reports) or ByteTech HE (`372e:*`, Report ID 9, 64-byte reports) | Open a preset PR in [`linux-keyboard-presets`](https://github.com/hireri/linux-keyboard-presets) with `manifest.json` + `layout.json` (or `via.json`). No C++ changes needed. |
| Uses a new protocol you can implement | Open a driver PR in this repo following the steps below. |
| Unknown protocol that needs reverse engineering | Open a `[Keyboard Support]` issue using the [issue template](.github/ISSUE_TEMPLATE/keyboard-support.yml) with the `tools/probe_hid.sh` output (also linked from the app's **Request keyboard support** button). |

## 2. Local overrides (no PR needed)

To test or customize a preset only on your machine, drop it into:

```text
~/.local/share/linux-keyboards/keyboards/<vid>_<pid>/
```

Local overrides take precedence over `linux-keyboard-presets`. You can inspect or revert them from Preset Lab (`Ctrl+L`).

## 3. Submitting a driver PR

1. Read [docs/writing-a-backend.md](docs/writing-a-backend.md) for the `KeyboardBackend` interface, Hall-Effect capabilities, and `PresetLoader`.
2. Add `app/src/backend_<name>.{h,cpp}`, register it in `app/CMakeLists.txt`, and wire it into `Bridge` (`app/src/bridge.{h,cpp}`).
3. If the protocol is shared by multiple keyboards, load board descriptors from `linux-keyboard-presets` via `PresetLoader` instead of hardcoding layouts in C++.
4. Build and test:
   ```bash
   cmake -S app -B app/build -DCMAKE_BUILD_TYPE=Release
   cmake --build app/build -j"$(nproc)"
   ./app/build/linux-keyboards
   ```
   Use `LINUX_KEYBOARDS_FORCE_GENERIC=1 ./run.sh` to verify geometry without an art pack.
5. Open a PR and fill out the hardware tested section.
