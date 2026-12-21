# Linux Keyboards

A native Linux (Qt 6 / QML / C++) keyboard lighting and keymap studio that follows your desktop theme (Darkly, Breeze, Fusion, Matugen palettes) and renders either photorealistic per-keyboard art packs or an automatic geometry-based vector fallback.

![Linux Keyboards UI](app/screenshots/ui-shot-painted.png)

## Features

- **Hardware-agnostic backend architecture**: Pluggable `KeyboardBackend` interface with built-in support for:
  - **Epomaker Galaxy 70** — Sonix USB wired + 2.4 GHz dongle, per-key RGB, 20 built-in effects, read-back over USB, hotplug detection, and dongle battery polling.
  - **QMK / VIA keyboards** — VIA Raw HID protocol (v9–v12) with dynamic keymap layers, keycode remapping, QMK RGB Matrix controls, and VIA KLE `via.json` layout parsing.
- **Photorealistic shader + generic fallback**:
  - Uses external keyboard art packs from the companion [`linux-keyboard-presets`](../linux-keyboard-presets) repository (base render, pixel-aligned keycap slot map, 3-channel under-cap glow/bloom map, normal map, and a real-time blurred optical lightmap).
  - Automatically falls back to a clean vector keyboard rendered from the board's key geometry whenever no art pack is installed.
- **Live effect previews**: Built-in firmware effects animate live on the keyboard at 30 FPS (including click-to-trigger reactive effects).
- **Native desktop integration**: Uses `QApplication` + `org.kde.desktop` (`qqc2-desktop-style`) so buttons, tabs, sliders, and combos render natively in your active Qt style (e.g. Darkly via `qt6ct`).

## Supported Hardware

| Keyboard / Protocol | Transport | Per-key RGB | Effects | Keymap | Battery |
|---|---|---|---|---|---|
| Epomaker Galaxy 70 (`05ac:024f`) | USB wired + 2.4 GHz dongle | Yes | 20 built-in | — | Yes (dongle) |
| QMK / VIA boards (`0xFF60:0x0061`) | USB Raw HID | — | RGB Matrix | Dynamic layers | — |

Want to add support for your keyboard? See [Writing a Keyboard Backend Driver](docs/writing-a-backend.md).

## Building & Running

### Dependencies (Arch Linux)
```bash
sudo pacman -S cmake qt6-base qt6-declarative qt6-shadertools qt6-svg hidapi qqc2-desktop-style
```

### Build and run
```bash
./run.sh
```

Or build manually with CMake:
```bash
cmake -S app -B app/build -DCMAKE_BUILD_TYPE=Release
cmake --build app/build -j"$(nproc)"
./app/build/linux-keyboards
```

### Installing keyboard presets (art packs)
Linux Keyboards resolves presets in this order:
1. `$LINUX_KEYBOARDS_PRESETS_DIR/<vid>_<pid>/` (if set)
2. `~/.local/share/linux-keyboards/keyboards/<vid>_<pid>/`
3. `../linux-keyboard-presets/keyboards/<vid>_<pid>/` (sibling repo during development)

From the companion `linux-keyboard-presets` repo:
```bash
cd ../linux-keyboard-presets
./install.sh --all
```

To force the generic vector fallback keyboard (useful for testing):
```bash
LINUX_KEYBOARDS_FORCE_GENERIC=1 ./run.sh
```

## Permissions (udev)

To talk to HID keyboards without root, install the udev rule (or add your keyboard's `idVendor`/`idProduct`):
```bash
sudo cp app/resources/packaging/70-linux-keyboards.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
```

## Repository Layout

```text
linux-keyboards/
├── app/
│   ├── CMakeLists.txt
│   ├── qml/
│   │   ├── Main.qml             # Capability-driven UI (Per-key, Effects, Keymap)
│   │   ├── ArtKeyboard.qml      # ShaderEffect renderer for art packs
│   │   └── GenericKeyboard.qml  # Geometry fallback renderer
│   ├── shaders/
│   │   └── art.frag             # Under-keycap glow, blurred lightmap, normal bounce
│   ├── src/
│   │   ├── main.cpp             # QApplication + Darkly/org.kde.desktop setup
│   │   ├── bridge.{h,cpp}       # Worker thread, LUT/lightmap generator, effect preview
│   │   ├── keyboard_device.h    # Abstract KeyboardBackend interface
│   │   ├── backend_galaxy70.*   # Galaxy 70 backend (Sonix wired + 2.4 GHz dongle)
│   │   ├── backend_via.*        # QMK/VIA Raw HID backend
│   │   ├── art_pack.{h,cpp}     # External preset resolver
│   │   └── driver.{h,cpp}       # Low-level hidapi transport
│   ├── resources/
│   │   ├── icons/               # App icon
│   │   └── packaging/           # Desktop entry, AppStream metainfo, udev rules
│   └── tests/                   # Offscreen/Wayland screenshot & startup bench tools
├── docs/
│   └── writing-a-backend.md     # How to add support for a new keyboard protocol
└── run.sh
```

## Documentation

- [Writing a Keyboard Backend Driver](docs/writing-a-backend.md) — implementing `KeyboardBackend` for a new keyboard or protocol.
- [Creating Keyboard Art Packs & Presets](../linux-keyboard-presets/docs/creating-a-preset.md) — generating layers from a product photo and packaging them for `linux-keyboard-presets`.

## License

[MIT](LICENSE)
