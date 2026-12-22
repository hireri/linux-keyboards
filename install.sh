#!/usr/bin/env bash
# Native user-level installer for Linux Keyboards.
# Usage:
#   curl -fsSL https://raw.githubusercontent.com/hireri/linux-keyboards/main/install.sh | bash
#   ./install.sh [--local] [--tag <tag>] [--no-udev] [--uninstall]
set -euo pipefail

REPO="${LINUX_KEYBOARDS_REPO:-hireri/linux-keyboards}"
TAG=""
USE_LOCAL=0
INSTALL_UDEV=1
UNINSTALL=0

while [[ $# -gt 0 ]]; do
    case "$1" in
        --local) USE_LOCAL=1; shift ;;
        --tag)
            if [[ $# -lt 2 ]]; then
                echo "Option --tag requires a value." >&2
                exit 1
            fi
            TAG="$2"
            shift 2
            ;;
        --no-udev) INSTALL_UDEV=0; shift ;;
        --uninstall) UNINSTALL=1; shift ;;
        -h|--help)
            cat <<EOF
Linux Keyboards installer

Options:
  --local       Install from a local repo checkout (builds if app/build/linux-keyboards is missing)
  --tag <tag>   Download a specific GitHub Release tag (default: latest, falling back to nightly)
  --no-udev     Skip installing /etc/udev/rules.d/70-linux-keyboards.rules
  --uninstall   Remove Linux Keyboards from ~/.local
EOF
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            exit 1
            ;;
    esac
done

BIN_DIR="${HOME}/.local/bin"
APP_DIR="${HOME}/.local/share/applications"
ICON_SVG_DIR="${HOME}/.local/share/icons/hicolor/scalable/apps"
ICON_PNG_DIR="${HOME}/.local/share/icons/hicolor/256x256/apps"
UDEV_DEST="/etc/udev/rules.d/70-linux-keyboards.rules"
DESKTOP_DEST="${APP_DIR}/org.linuxkeyboards.LinuxKeyboards.desktop"

refresh_desktop_caches() {
    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database -q "${APP_DIR}" 2>/dev/null || true
    fi
    if command -v gtk-update-icon-cache >/dev/null 2>&1; then
        gtk-update-icon-cache -q -t -f "${HOME}/.local/share/icons/hicolor" 2>/dev/null || true
    fi
}

install_desktop_entry() {
    local source_path="$1"
    local escaped_bin_dir="${BIN_DIR//\\/\\\\}"
    escaped_bin_dir="${escaped_bin_dir//&/\\&}"
    escaped_bin_dir="${escaped_bin_dir//|/\\|}"
    install -Dm644 "${source_path}" "${DESKTOP_DEST}"
    # Point desktop entry at ~/.local/bin/linux-keyboards so launchers find it even if PATH omits ~/.local/bin
    sed -i "s|^Exec=linux-keyboards|Exec=${escaped_bin_dir}/linux-keyboards|" "${DESKTOP_DEST}"
}

if [[ "${UNINSTALL}" -eq 1 ]]; then
    rm -f "${BIN_DIR}/linux-keyboards" \
          "${DESKTOP_DEST}" \
          "${ICON_SVG_DIR}/org.linuxkeyboards.LinuxKeyboards.svg" \
          "${ICON_PNG_DIR}/org.linuxkeyboards.LinuxKeyboards.png"
    refresh_desktop_caches
    echo "Removed Linux Keyboards from ~/.local."
    if [[ -f "${UDEV_DEST}" ]]; then
        echo "Note: udev rule left at ${UDEV_DEST} (remove with: sudo rm -f ${UDEV_DEST})"
    fi
    exit 0
fi

install_udev_rule() {
    local rule_source="$1"
    if [[ "${INSTALL_UDEV}" -ne 1 ]]; then
        return
    fi
    if [[ -f "${UDEV_DEST}" ]] && cmp -s "${rule_source}" "${UDEV_DEST}"; then
        echo "udev rule already up to date at ${UDEV_DEST}."
        return
    fi
    if command -v sudo >/dev/null 2>&1; then
        echo "Installing udev rule to ${UDEV_DEST} (for non-root USB access)..."
        if sudo install -Dm644 "${rule_source}" "${UDEV_DEST}"; then
            sudo udevadm control --reload-rules 2>/dev/null || true
            sudo udevadm trigger 2>/dev/null || true
        else
            echo "Skipped udev rule install. You can install it manually later:"
            echo "  sudo install -Dm644 '${rule_source}' '${UDEV_DEST}' && sudo udevadm control --reload-rules && sudo udevadm trigger"
        fi
    else
        echo "sudo not found; install udev rule as root:"
        echo "  install -Dm644 '${rule_source}' '${UDEV_DEST}' && udevadm control --reload-rules && udevadm trigger"
    fi
}

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" 2>/dev/null && pwd || true)"
# Install from the checkout when asked explicitly, or implicitly when running from a checkout with a built binary.
if [[ "${USE_LOCAL}" -eq 1 ]] || { [[ -z "${TAG}" ]] && [[ -f "${SCRIPT_DIR}/app/CMakeLists.txt" ]] && [[ -x "${SCRIPT_DIR}/app/build/linux-keyboards" ]]; }; then
    if [[ ! -f "${SCRIPT_DIR}/app/CMakeLists.txt" ]]; then
        echo "--local must be run from a Linux Keyboards repository checkout." >&2
        exit 1
    fi
    if [[ ! -x "${SCRIPT_DIR}/app/build/linux-keyboards" ]]; then
        echo "Building Linux Keyboards locally..."
        cmake -S "${SCRIPT_DIR}/app" -B "${SCRIPT_DIR}/app/build" -DCMAKE_BUILD_TYPE=Release
        cmake --build "${SCRIPT_DIR}/app/build" -j"$(nproc)"
    fi
    install -Dm755 "${SCRIPT_DIR}/app/build/linux-keyboards" "${BIN_DIR}/linux-keyboards"
    install_desktop_entry "${SCRIPT_DIR}/app/resources/packaging/org.linuxkeyboards.LinuxKeyboards.desktop"
    install -Dm644 "${SCRIPT_DIR}/app/resources/icons/org.linuxkeyboards.LinuxKeyboards.svg" \
        "${ICON_SVG_DIR}/org.linuxkeyboards.LinuxKeyboards.svg"
    install -Dm644 "${SCRIPT_DIR}/app/resources/icons/org.linuxkeyboards.LinuxKeyboards.png" \
        "${ICON_PNG_DIR}/org.linuxkeyboards.LinuxKeyboards.png"
    refresh_desktop_caches
    install_udev_rule "${SCRIPT_DIR}/app/resources/packaging/70-linux-keyboards.rules"
else
    WORK_DIR="$(mktemp -d)"
    trap 'rm -rf "${WORK_DIR}"' EXIT

    download_tarball() {
        local release_tag="$1"
        local url
        if [[ "${release_tag}" == "latest" ]]; then
            url="https://github.com/${REPO}/releases/latest/download/linux-keyboards-linux-x86_64.tar.gz"
        else
            url="https://github.com/${REPO}/releases/download/${release_tag}/linux-keyboards-${release_tag}-linux-x86_64.tar.gz"
        fi
        curl -fSL -o "${WORK_DIR}/pkg.tar.gz" "${url}"
    }

    if [[ -n "${TAG}" ]]; then
        echo "Downloading Linux Keyboards (${TAG})..."
        download_tarball "${TAG}"
    else
        echo "Downloading latest Linux Keyboards release..."
        if ! download_tarball "latest" 2>/dev/null; then
            echo "No stable release found, downloading nightly..."
            download_tarball "nightly"
        fi
    fi

    tar -C "${WORK_DIR}" -xzf "${WORK_DIR}/pkg.tar.gz"
    PKG_DIR=""
    for candidate in "${WORK_DIR}"/*/; do
        if [[ -d "${candidate}" ]]; then
            PKG_DIR="${candidate%/}"
            break
        fi
    done
    if [[ -z "${PKG_DIR}" || ! -x "${PKG_DIR}/bin/linux-keyboards" ]]; then
        echo "Downloaded archive did not contain bin/linux-keyboards." >&2
        exit 1
    fi

    install -Dm755 "${PKG_DIR}/bin/linux-keyboards" "${BIN_DIR}/linux-keyboards"
    install_desktop_entry "${PKG_DIR}/share/applications/org.linuxkeyboards.LinuxKeyboards.desktop"
    install -Dm644 "${PKG_DIR}/share/icons/hicolor/scalable/apps/org.linuxkeyboards.LinuxKeyboards.svg" \
        "${ICON_SVG_DIR}/org.linuxkeyboards.LinuxKeyboards.svg"
    if [[ -f "${PKG_DIR}/share/icons/hicolor/256x256/apps/org.linuxkeyboards.LinuxKeyboards.png" ]]; then
        install -Dm644 "${PKG_DIR}/share/icons/hicolor/256x256/apps/org.linuxkeyboards.LinuxKeyboards.png" \
            "${ICON_PNG_DIR}/org.linuxkeyboards.LinuxKeyboards.png"
    fi
    refresh_desktop_caches

    if [[ -f "${PKG_DIR}/lib/udev/rules.d/70-linux-keyboards.rules" ]]; then
        install_udev_rule "${PKG_DIR}/lib/udev/rules.d/70-linux-keyboards.rules"
    fi
fi

echo
echo "Installed Linux Keyboards to ${BIN_DIR}/linux-keyboards"
if [[ ":${PATH}:" != *":${BIN_DIR}:"* ]]; then
    echo "Note: add ${BIN_DIR} to your PATH to run 'linux-keyboards' from a terminal."
fi
