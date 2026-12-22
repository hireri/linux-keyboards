# Linux Keyboards
> [!note]
> Partial **slop** ahead! Proceed with caution.<br>Code is generally reviewed before pushing, code quality is bad as of now.

A native Qt desktop app for controlling keyboard lighting, effects, keymaps, and hall-effect settings on Linux without proprietary vendor software.

![Linux Keyboards UI](app/screenshots/windows-ui.png)

I made this for me and my friends. **QMK/VIA** is built into the app; proprietary protocol drivers (`galaxy70`, `bytetech_he`, etc.), layouts, and art packs live in [linux-keyboard-presets](https://github.com/hireri/linux-keyboard-presets) and are fetched on demand (with a SHA-256 confirmation prompt for driver binaries).

I'm also not a super C++ dev and a good chunk of the frontend was slopped up (and reviewed)

## Installing

Grab the package for your distro from [releases](https://github.com/hireri/linux-keyboards/releases):

- **Arch based (pacman repo with automatic `pacman -Syu` updates):**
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
  Or you can install a single release directly with `sudo pacman -U linux-keyboards-*.pkg.tar.zst`, or build locally with [PKGBUILD](packaging/arch/PKGBUILD) (`cd packaging/arch && makepkg -si`).

- **Debian based (also Ubuntu / Mint / Pop!_OS):**
  ```bash
  sudo apt install ./linux-keyboards_*.deb
  ```

- **Fedora / SUSE:**
  ```bash
  sudo dnf install ./linux-keyboards-*.rpm
  ```

- **Other distros (with Qt 6) (oneliner user install into `~/.local`):**
  ```bash
  curl -fsSL https://raw.githubusercontent.com/hireri/linux-keyboards/main/install.sh | bash
  ```
> **Portable fallback (without Qt 6):** download the `.AppImage` from [releases](https://github.com/hireri/linux-keyboards/releases)<br>(bundles Qt Fusion with your desktop color scheme/font).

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

Art packs and layouts live in [linux-keyboard-presets](https://github.com/hireri/linux-keyboard-presets).<br>When a supported keyboard connects, the app fetches its preset on demand into `~/.local/share/linux-keyboards/keyboards/` (or you can manually refresh via **Fetch online** in Preset Lab). You can also install all presets locally (not recommended doe):
```bash
cd ../linux-keyboard-presets
./install.sh --all
```

## Relevant docs

- [Writing a backend](docs/writing-a-backend.md)
- [Creating a preset](https://github.com/hireri/linux-keyboard-presets/blob/main/docs/creating-a-preset.md)

## License

[MIT](LICENSE)
