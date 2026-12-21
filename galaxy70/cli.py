"""Command line front-end:  python3 -m galaxy70 <command> [options]"""
import argparse
import datetime
import json
import os
import sys

from . import DeviceError, Galaxy70Dongle, Galaxy70Wired, hid, list_interfaces, open_device
from . import protocol as P
from .layout import ACTIVE_SLOTS, KEY_CODE_TO_SLOT

DEFAULT_BACKUP = "galaxy70_perkey_backup.json"


def _parse_color(text):
    s = text.strip().lstrip("#")
    if len(s) != 6:
        raise SystemExit("colour must be RRGGBB, got %r" % text)
    return tuple(int(s[i:i + 2], 16) for i in (0, 2, 4))


def _print_interfaces():
    print("%-9s %-6s %-6s %5s  %4s %4s %5s  %s" % ("node", "upage", "usage", "iface", "in", "out", "feat", "name"))
    for i in list_interfaces():
        print("%-9s %#06x %#06x %5d  %4dB %4dB %5dB  %s" % (
            i.node, i.usage_page, i.usage, i.interface, i.in_bytes, i.out_bytes, i.feat_bytes,
            i.name or i.product))


def _demo_colors():
    colors = {s: (0, 0, 48) for s in ACTIVE_SLOTS}
    for code in (26, 4, 22, 7):       # W A S D
        colors[KEY_CODE_TO_SLOT[code]] = (255, 0, 0)
    return colors


def cmd_list(args):
    _print_interfaces()
    return 0


def cmd_info(args):
    _print_interfaces()
    api = hid.HidApi()
    try:
        if Galaxy70Wired.find(api):
            with Galaxy70Wired.find(api) as dev:
                dev.verbose = True
                dev.peek()
                dev.connect()
                print("wired: OK (FF13:0001, START acknowledged)")
            return 0
        if Galaxy70Dongle.find(api):
            with Galaxy70Dongle.find(api) as dev:
                print("dongle: OK, battery=%s%%" % dev.battery())
            return 0
        print("Galaxy 70 not found on 05ac:024f")
        return 2
    finally:
        api.close()


def cmd_battery(args):
    api = hid.HidApi()
    try:
        dev = Galaxy70Dongle.find(api)
        if not dev:
            print("No dongle (FF60:0061) present.")
            return 2
        with dev:
            b = dev.battery()
        if b is None:
            print("No pong - the keyboard may be asleep or unlinked.")
            return 3
        print("Battery: %d%%" % b)
        return 0
    finally:
        api.close()


def cmd_read(args):
    with open_device("wired") as dev:
        dev.connect()
        raw = dev.read_per_key_table()
    colors = P.decode_per_key_table(raw)
    print("read %d bytes, %d lit slots" % (len(raw), len(colors)))
    for slot in sorted(colors):
        r, g, b = colors[slot]
        print("  slot %3d  %3d %3d %3d  #%02X%02X%02X" % (slot, r, g, b, r, g, b))
    with open(args.backup, "w") as f:
        json.dump({"read_at": datetime.datetime.now().isoformat(timespec="seconds"),
                   "raw_table_hex": raw.hex(),
                   "slots_nonzero": {str(k): list(v) for k, v in colors.items()}}, f, indent=1)
    print("saved", args.backup)
    return 0


def cmd_paint(args):
    if args.off:
        colors = {s: (0, 0, 0) for s in ACTIVE_SLOTS}
    elif args.color:
        colors = {s: _parse_color(args.color) for s in ACTIVE_SLOTS}
    else:
        colors = _demo_colors()
    with open_device() as dev:
        if dev.kind == "wired":
            dev.connect()
            dev.apply_per_key(colors, brightness=args.brightness)
        else:
            dev.apply_per_key(colors, brightness=args.brightness)
    print("painted %d slots over %s" % (len(colors), dev.kind))
    return 0


def cmd_effect(args):
    if args.id not in [e[0] for e in P.EFFECTS]:
        print("effect id must be one of:", ", ".join("%d=%s" % e for e in P.EFFECTS))
        return 2
    rgb = _parse_color(args.color) if args.color else (255, 255, 255)
    with open_device("wired") as dev:
        dev.connect()
        dev.set_effect(args.id, rgb, brightness=args.brightness, speed=args.speed,
                       direction=args.direction, colorful=args.colorful)
    print("effect %d applied" % args.id)
    return 0


def cmd_restore(args):
    with open(args.backup) as f:
        raw = bytes.fromhex(json.load(f)["raw_table_hex"])
    with open_device("wired") as dev:
        dev.connect()
        dev.upload_per_key_table(raw, brightness=args.brightness)
    print("restored table from", args.backup)
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(prog="galaxy70", description="Epomaker Galaxy 70 driver CLI")
    sub = ap.add_subparsers(dest="cmd", required=True)

    sub.add_parser("list", help="list HID interfaces of 05ac:024f").set_defaults(fn=cmd_list)
    sub.add_parser("info", help="describe transports found and run the handshake").set_defaults(fn=cmd_info)
    sub.add_parser("battery", help="read battery percent over the dongle").set_defaults(fn=cmd_battery)

    p = sub.add_parser("read", help="read the per-key table (wired) and save a backup")
    p.add_argument("--backup", default=DEFAULT_BACKUP)
    p.set_defaults(fn=cmd_read)

    p = sub.add_parser("paint", help="per-key paint; works on the cable or the dongle")
    p.add_argument("--color", help="RRGGBB for every key")
    p.add_argument("--demo", action="store_true", help="W A S D red, the rest dim blue")
    p.add_argument("--off", action="store_true", help="all keys black")
    p.add_argument("--brightness", type=int, default=5, help="0-5")
    p.set_defaults(fn=cmd_paint)

    p = sub.add_parser("effect", help="built-in lighting effect (wired)")
    p.add_argument("id", type=lambda s: int(s, 0))
    p.add_argument("--color", default=None)
    p.add_argument("--brightness", type=int, default=5)
    p.add_argument("--speed", type=int, default=3)
    p.add_argument("--direction", type=int, default=0, choices=P.DIRECTIONS)
    p.add_argument("--colorful", action="store_true")
    p.set_defaults(fn=cmd_effect)

    p = sub.add_parser("restore", help="upload a raw table saved by `read` (wired)")
    p.add_argument("backup", nargs="?", default=DEFAULT_BACKUP)
    p.add_argument("--brightness", type=int, default=5)
    p.set_defaults(fn=cmd_restore)

    args = ap.parse_args(argv)
    try:
        return args.fn(args)
    except (DeviceError, hid.HidError, OSError, ValueError) as e:
        print("error:", e, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
