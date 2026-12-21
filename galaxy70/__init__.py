"""Galaxy 70 driver package (Epomaker Galaxy 70, SONiX `sonix-feature` family).

Layers, bottom to top:
    hid.py       ctypes binding to libhidapi-hidraw + HID interface listing
    protocol.py  pure encoders/decoders (no I/O): commands, packets, tables
    layout.py    the Galaxy 70 key layout and HID-usage -> LED slot table
    device.py    Galaxy70Wired (USB cable, FF13) and Galaxy70Dongle (2.4 GHz, FF60)
    cli.py       `python3 -m galaxy70 ...` command line

The QtQuick UI in ../ui only talks to this package.
"""
from .device import (
    DeviceError,
    Galaxy70Dongle,
    Galaxy70Wired,
    list_interfaces,
    open_device,
)
from .layout import ACTIVE_SLOTS, KEY_CODE_TO_SLOT, LAYOUT

__all__ = [
    "DeviceError",
    "Galaxy70Wired",
    "Galaxy70Dongle",
    "list_interfaces",
    "open_device",
    "LAYOUT",
    "ACTIVE_SLOTS",
    "KEY_CODE_TO_SLOT",
]
