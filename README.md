# Linux Keyboards

A native Qt desktop app for controlling keyboard lighting, effects, keymaps, and hall-effect settings on Linux without proprietary vendor software.

![Linux Keyboards UI](app/screenshots/windows-ui.png)

I made this for me and my friends. Support is limited to QMK/VIA, ByteTech/AULA Hall-Effect, and Epomaker Galaxy 70 — see [the presets repo](https://github.com/hireri/linux-keyboard-presets) for supported boards.


## Running it

Grab an AppImage or tarball from [GitHub Releases](https://github.com/hireri/linux-keyboards/releases), or build from source.

Dependencies on Arch:
```bash
sudo pacman -S cmake qt6-base qt6-declarative qt6-shadertools qt6-svg hidapi qqc2-desktop-style
```

Build and run:
```bash
./run.sh
```

For USB access without root:
```bash
sudo cp app/resources/packaging/70-linux-keyboards.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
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
