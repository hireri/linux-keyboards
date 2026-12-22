#!/bin/sh
# Dump USB HID keyboard info (VID:PID, hidraw interfaces, and report descriptors)
# for adding a preset or opening a keyboard support issue.
set -e

echo "=== LSUSB ==="
if command -v lsusb >/dev/null 2>&1; then
    lsusb
else
    echo "(lsusb not installed)"
fi

echo
echo "=== HIDRAW INTERFACES ==="
for d in /sys/class/hidraw/hidraw*; do
    [ -d "$d" ] || continue
    echo "--- $d ---"
    cat "$d/device/uevent" 2>/dev/null || true
    if [ -r "$d/device/report_descriptor" ]; then
        printf "REPORT_DESC="
        if command -v xxd >/dev/null 2>&1; then
            xxd -p "$d/device/report_descriptor" | tr -d '\n'
        else
            od -An -tx1 -v "$d/device/report_descriptor" | tr -d ' \n'
        fi
        echo
    fi
done
