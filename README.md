# Linux Keyboards

A native Qt desktop app for controlling keyboard lighting, effects, keymaps, and hall-effect settings on Linux without proprietary vendor software.

![Linux Keyboards UI](app/screenshots/windows-ui.png)

I made this for me and my friends. **QMK/VIA** is built into the app; proprietary protocol drivers (`galaxy70`, `bytetech_he`, etc.), layouts, and art packs live in [linux-keyboard-presets](https://github.com/hireri/linux-keyboard-presets) and are fetched on demand (with a SHA-256 confirmation prompt for driver binaries).

I'm also not a super C++ dev and a good chunk of the frontend was slopped up (and reviewed)

## Installing

Native packages link against your system Qt 6 so your desktop Qt theme (Darkly, Breeze, `qt6ct`, `org.kde.desktop`), icons, taskbar entry, and USB udev rules all work out of the box.

Grab the package for your distro from [GitHub Releases](https://github.com/hireri/linux-keyboards/releases):

- **Arch / CachyOS / EndeavourOS (pacman repo with automatic `pacman -Syu` updates):**
  Add to `/etc/pacman.conf`:
  ```ini
  [linux-keyboards]
  SigLevel = Optional TrustAll
  Server = https://github.com/hireri/linux-keyboards/releases/download/arch-repo
  ```
  Then install (and update normally via `pacman -Syu` / `yay`):
  ```bash
  sudo pacman -Syu linux-keyboards
  ```
  Or install a single release directly with `sudo pacman -U linux-keyboards-*.pkg.tar.zst`, or build locally with [PKGBUILD](packaging/arch/PKGBUILD) (`cd packaging/arch && makepkg -si`).
- **Debian / Ubuntu / Mint / Pop!_OS:**
  ```bash
  sudo apt install ./linux-keyboards_*.deb
  ```
- **Fedora / openSUSE:**
  ```bash
  sudo dnf install ./linux-keyboards-*.rpm
  ```
- **Any Linux distro with Qt 6 (one-line user install into `~/.local`):**
  ```bash
  curl -fsSL https://raw.githubusercontent.com/hireri/linux-keyboards/main/install.sh | bash
  ```
- **Portable fallback (no system Qt 6 required):** download the `.AppImage` from [GitHub Releases](https://github.com/hireri/linux-keyboards/releases) (uses Qt Fusion with your desktop color scheme/font rather than host QStyle plugins).

## Building from source

Dependencies on Arch:
```bash
sudo pacman -S cmake ninja qt6-base qt6-declarative qt6-shadertools qt6-svg hidapi qqc2-desktop-style
```

Build and run:
```bash
./run.sh
```

Or install your local build into `~/.local` (binary, `.desktop`, icons, and udev rule):
```bash
./install.sh --local
```

## Presets

Art packs and layouts live in [linux-keyboard-presets](https://github.com/hireri/linux-keyboard-presets). When a supported keyboard connects, the app fetches only that board's preset on demand into `~/.cache/linux-keyboards/presets/` (or you can manually refresh via **Fetch online** in Preset Lab). You can also install all presets locally:
```bash
cd ../linux-keyboard-presets
./install.sh --all
```

Without a preset it falls back to a generic vector keyboard. You can force that with `LINUX_KEYBOARDS_FORCE_GENERIC=1 ./run.sh`.

## Relevant docs

- [Writing a backend](docs/writing-a-backend.md)
- [Creating a preset](https://github.com/hireri/linux-keyboard-presets/blob/main/docs/creating-a-preset.md)

## License

[MIT](LICENSE)
