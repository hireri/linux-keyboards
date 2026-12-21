"""High-level galaxy 70 devices.

    Galaxy70Wired   USB-C cable. Control pipe FF13:0001, 64-byte feature reports.
                    lighting, per-key table read/write, keymap/macros/settings commands
                    (only the lighting paths are wrapped here for now).
    Galaxy70Dongle  2.4 GHz receiver. FF60:0061, 32-byte reports. battery ping and
                    the per-key paint stream (the same frames the Windows tool sends).

Both are context managers and are created through find() / open_wired() / open_dongle()
so the caller never touches hidapi paths or usage pages.
"""
import time

from . import hid
from . import protocol as P
from .layout import ACTIVE_SLOTS


class DeviceError(RuntimeError):
    pass


def list_interfaces(api=None):
    """Every HID interface of 05ac:024f on the machine, with report sizes."""
    own = api is None
    api = api or hid.HidApi()
    try:
        return api.enumerate(hid.VID, hid.PID)
    finally:
        if own:
            api.close()


def _open_first(api, match, label):
    for iface in api.enumerate(hid.VID, hid.PID):
        if match(iface):
            return iface
    return None


# =========================================================================== wired
class Galaxy70Wired:
    """Epomaker Galaxy 70 over the USB-C cable (SONiX sonix-feature protocol)."""

    kind = "wired"

    def __init__(self, api, interface):
        self.api = api
        self.interface = interface
        self.handle = api.open(interface)
        self._offset = 1          # payload starts at byte 1 of the 65-byte GET buffer on Linux
        self.verbose = False

    # ---- discovery ---------------------------------------------------------
    @classmethod
    def find(cls, api):
        def match(i):
            return (i.usage_page == P.WIRED_USAGE_PAGE and i.usage == P.WIRED_USAGE
                    and i.feat_bytes in (0, P.PACKET, P.PACKET + 1))
        iface = _open_first(api, match, "wired control pipe (FF13:0001)")
        if iface is None:
            return None
        return cls(api, iface)

    def close(self):
        if self.handle:
            self.handle.close()
            self.handle = None

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    # ---- low level ---------------------------------------------------------
    def _set(self, packet):
        assert len(packet) == P.PACKET
        time.sleep(P.CMD_DELAY)
        self.handle.feature_set(b"\x00" + packet)

    def _get_raw(self):
        time.sleep(P.CMD_DELAY)
        return self.handle.feature_get(P.PACKET)

    def _pick(self, raw, cmd):
        off = self._offset
        if len(raw) > off + 1 and raw[off] == 0x04 and raw[off + 1] == cmd:
            return raw[off:off + P.PACKET]
        alt = 1 - off
        if len(raw) > alt + 1 and raw[alt] == 0x04 and raw[alt + 1] == cmd:
            self._offset = alt
            return raw[alt:alt + P.PACKET]
        return raw[off:off + P.PACKET]

    def peek(self):
        """Passive GET_FEATURE: the echo of the last command (zeros after power-up)."""
        return self._get_raw()

    # ---- protocol ----------------------------------------------------------
    def handshake(self, cmd, sub=0, arg8=0, arg9=0, tries=3, require=True):
        """SET a command, GET its ack (echo of `04 <cmd>` with byte 3 = 0x01)."""
        pkt = P.command(cmd, sub, arg8, arg9)
        last = b"\x00" * P.PACKET
        for _ in range(tries):
            self._set(pkt)
            last = self._pick(self._get_raw(), cmd)
            if self.verbose:
                print("  cmd %02X -> ack %s" % (cmd, last[:8].hex(" ")))
            if P.ack_ok(last, cmd):
                return last
            if last[3] != 0xFF:   # 0xFF = busy -> one more try
                break
        if require:
            raise DeviceError("no acknowledgement for command %02X (got %s)"
                              % (cmd, last[:8].hex(" ")))
        return last

    def connect(self):
        """START handshake: verifies the board answers the protocol."""
        self.handshake(P.START)

    def _send_table(self, buf):
        assert len(buf) % P.PACKET == 0
        time.sleep(P.CMD_DELAY)
        for off in range(0, len(buf), P.PACKET):
            self._set(buf[off:off + P.PACKET])
            time.sleep(P.CMD_DELAY)

    def _read_table(self, cmd, packets=P.TABLE_PACKETS):
        time.sleep(P.CMD_DELAY)
        self._set(P.command(cmd, arg8=packets))
        payload = b""
        for _ in range(10):
            time.sleep(0.005)
            payload = self._pick(self._get_raw(), cmd)
            if P.ack_ok(payload, cmd):
                break
        else:
            raise DeviceError("read command %02X not acknowledged (%s)" % (cmd, payload[:8].hex(" ")))
        out = bytearray()
        for _ in range(packets):
            raw = self._get_raw()
            out += raw[self._offset:self._offset + P.PACKET]
        return bytes(out)

    # ---- lighting ----------------------------------------------------------
    def set_effect(self, effect, rgb=(255, 255, 255), brightness=5, speed=0,
                   direction=0, colorful=False):
        """Built-in effect (ids in protocol.EFFECTS; 0x80 = show the per-key table)."""
        self.handshake(P.START)
        self.handshake(P.LIGHT_MODE, arg8=1)
        self._set(P.lighting_packet(effect, rgb, brightness, speed, direction, colorful))
        self.handshake(P.SAVE)
        self.handshake(P.FINISH, require=False)

    def apply_per_key(self, slot_colors, brightness=5):
        """Paint {slot: rgb} and show it: switch to the per-key effect, upload the table."""
        self.set_effect(P.CUSTOM_EFFECT, brightness=brightness)
        self.upload_per_key_table(P.per_key_table(slot_colors), brightness=brightness, _already_in_mode=True)

    def upload_per_key_table(self, table, brightness=5, _already_in_mode=False):
        """Upload a raw 576-byte per-key table (e.g. one read back earlier)."""
        if len(table) != P.TABLE_BYTES:
            raise ValueError("per-key table must be %d bytes" % P.TABLE_BYTES)
        if not _already_in_mode:
            self.set_effect(P.CUSTOM_EFFECT, brightness=brightness)
        self.handshake(P.START)
        self.handshake(P.PER_KEY_RGB, arg8=P.TABLE_PACKETS)
        self._send_table(table)
        self.handshake(P.SAVE)
        self.handshake(P.FINISH, require=False)

    def read_per_key_table(self):
        """Read the raw 576-byte per-key table (command 0xF5)."""
        return self._read_table(P.READ_PER_KEY_RGB)

    def read_per_key(self):
        """{slot: (r, g, b)} for every valid entry of the table."""
        return P.slot_colors_from_table(self.read_per_key_table())

    def read_all(self):
        self.handshake(P.START)
        return self.read_per_key()


# =========================================================================== dongle
class Galaxy70Dongle:
    """Epomaker Galaxy 70 via its 2.4 GHz receiver (32-byte reports on FF60:0061)."""

    kind = "dongle"
    REPLY_TIMEOUT_MS = 300

    def __init__(self, api, interface):
        self.api = api
        self.interface = interface
        self.handle = api.open(interface)

    @classmethod
    def find(cls, api):
        def match(i):
            return (i.usage_page == P.DONGLE_USAGE_PAGE and i.usage == P.DONGLE_USAGE
                    and i.out_bytes in (0, P.FRAME, P.FRAME + 1))
        iface = _open_first(api, match, "dongle command pipe (FF60:0061)")
        if iface is None:
            return None
        return cls(api, iface)

    def close(self):
        if self.handle:
            self.handle.close()
            self.handle = None

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def _xfer(self, frame, want_reply=False):
        self.handle.write(b"\x00" + frame)
        reply = self.handle.read(P.FRAME_WIRE, self.REPLY_TIMEOUT_MS) if want_reply else None
        return reply

    def battery(self):
        """Battery percent from the PING pong (byte 3), or None."""
        reply = self._xfer(P.ping_frame(), want_reply=True)
        return P.battery_from_pong(reply) if reply else None

    def apply_per_key(self, slot_colors, brightness=5):
        """Paint {slot: rgb} over the dongle (PING, BEGIN, 20 x DATA, END)."""
        seq = P.paint_frames(slot_colors, brightness)
        replies = []
        for i, frame in enumerate(seq):
            want = i in (0, 1, len(seq) - 1)
            r = self._xfer(frame, want_reply=want)
            if want:
                replies.append(r)
            time.sleep(0.005)
        return replies


# =========================================================================== helpers
def open_device(kind=None, api=None):
    """Return an open wired or dongle device. Prefers the USB cable.

    kind: "wired", "dongle" or None (auto).
    The caller owns `api` when it passes one; otherwise the device's .api must be closed.
    """
    api = api or hid.HidApi()
    if kind in (None, "wired"):
        dev = Galaxy70Wired.find(api)
        if dev:
            return dev
        if kind == "wired":
            raise DeviceError("Galaxy 70 not found on USB (no FF13:0001 control interface)")
    if kind in (None, "dongle"):
        dev = Galaxy70Dongle.find(api)
        if dev:
            return dev
        raise DeviceError("No Galaxy 70 dongle found (no FF60:0061 interface)")
    raise DeviceError("Galaxy 70 not found: no cable and no dongle interface on 05ac:024f")


def cursor_slots():
    return list(ACTIVE_SLOTS)
