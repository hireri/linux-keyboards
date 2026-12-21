"""Galaxy 70 wire protocol: pure encoders and decoders, no I/O.

Two transports of the same SONiX firmware family:

Wired (USB-C cable)  "sonix-feature"
    05ac:024f, interface 2, usage page 0xFF13 / usage 0x0001.
    Every command is a 64-byte HID FEATURE report, report id 0:

        04 <cmd> <sub> 00 00 00 00 00 <arg8> <arg9> 00...

    The ACK is the next GET_FEATURE: the same bytes echoed with byte 3 = 0x01.
    Byte 3 = 0xFF means busy (retry). 35 ms before every SET and GET.
    Sources: BakulBd/OpenKey docs/protocol/sonix-feature.md (MIT),
    VitalyArt/Aula-F75-Max-Driver (MIT), confirmed on the Galaxy 70.

2.4 GHz dongle  "sonix-dongle"
    05ac:024f, interface 3, usage page 0xFF60 / usage 0x0061.
    32-byte output report, byte 31 = (sum of bytes 0..30) & 0xFF.
    Per-key paint = PING, BEGIN, 20 x DATA, END (the "14" table stream).
    PING 20 01 is answered with the same two bytes and the battery in byte 3.
"""
from .layout import ACTIVE_SLOTS  # noqa: F401  (re-exported for convenience)

# --------------------------------------------------------------------------- common
EFFECTS = [
    (0x00, "LED off"), (0x01, "Static"), (0x02, "Single on"), (0x03, "Single off"),
    (0x04, "Glittering"), (0x05, "Falling"), (0x06, "Colourful"), (0x07, "Breath"),
    (0x08, "Spectrum"), (0x09, "Outward"), (0x0A, "Scrolling"), (0x0B, "Rolling"),
    (0x0C, "Rotating"), (0x0D, "Explode"), (0x0E, "Launch"), (0x0F, "Ripples"),
    (0x10, "Flowing"), (0x11, "Pulsating"), (0x12, "Tilt"), (0x13, "Shuttle"),
]
CUSTOM_EFFECT = 0x80          # lighting effect id that shows the per-key table
DIRECTIONS = [0, 1, 2, 3]     # left, right, up, down


# =========================================================================== wired
WIRED_USAGE_PAGE = 0xFF13
WIRED_USAGE = 0x0001
PACKET = 64                   # feature report payload
CMD_DELAY = 0.035             # seconds before each feature SET and GET
TRAILER = (0xAA, 0x55)

START, SAVE, FINISH = 0x18, 0x02, 0xF0
LIGHT_MODE = 0x13
PER_KEY_RGB = 0x23
READ_PER_KEY_RGB = 0xF5
REALTIME_RGB = 0x20
KEYMAP_BASE, KEYMAP_FN = 0x11, 0x27
MACRO_BEGIN, MACRO_DATA = 0x19, 0x15
SETTINGS, TIME = 0x17, 0x28
IMAGE = 0x72

TABLE_BYTES = 576             # 144 LED slots x [slot, r, g, b]
TABLE_PACKETS = TABLE_BYTES // PACKET
TABLE_SLOTS = TABLE_BYTES // 4


def command(cmd, sub=0, arg8=0, arg9=0):
    """64-byte command packet `04 cmd sub ... arg8 arg9 ...`."""
    p = bytearray(PACKET)
    p[0] = 0x04
    p[1] = cmd & 0xFF
    p[2] = sub & 0xFF
    p[8] = arg8 & 0xFF
    p[9] = arg9 & 0xFF
    return bytes(p)


def lighting_packet(effect, rgb=(0, 0, 0), brightness=5, speed=0, direction=0, colorful=False):
    """LIGHT_MODE data packet: [0]=effect [1..3]=RGB [8]=colorful [9]=brightness
    [10]=speed [11]=direction [14..15]=AA 55."""
    p = bytearray(PACKET)
    p[0] = effect & 0xFF
    p[1], p[2], p[3] = (int(c) & 0xFF for c in rgb)
    p[8] = 1 if colorful else 0
    p[9] = brightness & 0xFF
    p[10] = speed & 0xFF
    p[11] = direction & 0xFF
    p[14], p[15] = TRAILER
    return bytes(p)


def per_key_table(slot_colors):
    """{slot: (r, g, b)} -> 576-byte table, entry n at 4n..4n+3 as [n, r, g, b].

    The board's table has real entries for all 144 slots and no trailer. Slots
    left out stay [0, 0, 0, 0], which is what an empty slot looks like on read.
    """
    buf = bytearray(TABLE_BYTES)
    for slot, rgb in slot_colors.items():
        if 0 < slot < TABLE_SLOTS:
            off = slot * 4
            buf[off] = slot
            buf[off + 1:off + 4] = bytes(int(c) & 0xFF for c in rgb)
    return bytes(buf)


def decode_per_key_table(buf):
    """576-byte table -> {slot: (r, g, b)} for entries that are valid and not black."""
    if len(buf) != TABLE_BYTES:
        raise ValueError("per-key table must be %d bytes, got %d" % (TABLE_BYTES, len(buf)))
    out = {}
    for n in range(1, TABLE_SLOTS):
        slot, r, g, b = buf[n * 4:n * 4 + 4]
        if slot == n and (r or g or b):
            out[n] = (r, g, b)
    return out


def slot_colors_from_table(buf):
    """576-byte table -> {slot: (r, g, b)} for every valid entry (including black)."""
    out = {}
    for n in range(1, TABLE_SLOTS):
        slot, r, g, b = buf[n * 4:n * 4 + 4]
        if slot == n:
            out[n] = (r, g, b)
    return out


def ack_ok(payload, cmd):
    """True when a GET_FEATURE payload is the acknowledgement of `cmd`."""
    return len(payload) >= 4 and payload[0] == 0x04 and payload[1] == cmd and payload[3] == 0x01


# =========================================================================== dongle
DONGLE_USAGE_PAGE = 0xFF60
DONGLE_USAGE = 0x0061
FRAME = 32                    # payload bytes of every dongle report
FRAME_WIRE = 33               # report id 0x00 + 32-byte frame
DONGLE_BLOCKS = 20            # block 0 holds 6 slots, blocks 1..19 hold 7 slots each


def _seal(body31):
    frame = bytearray(FRAME)
    frame[:31] = body31
    frame[31] = sum(body31) & 0xFF
    return bytes(frame)


def ping_frame():
    body = bytearray(31)
    body[0], body[1] = 0x20, 0x01
    return _seal(body)


def begin_frame(brightness=5):
    body = bytearray(31)
    body[0], body[1], body[3], body[12], body[17], body[18] = 0x05, 0x10, 0x80, brightness & 0xFF, 0xAA, 0x55
    return _seal(body)


def end_frame(total_blocks=DONGLE_BLOCKS):
    body = bytearray(31)
    body[0], body[1], body[2], body[17], body[18] = 0x14, 0x10, total_blocks & 0xFF, 0xAA, 0x55
    return _seal(body)


def data_frame(block, slot_colors):
    body = bytearray(31)
    body[0], body[1], body[2] = 0x14, 0x1C, block & 0xFF
    if block == 0:
        start, count, off0 = 1, 6, 7
    else:
        start, count, off0 = 7 * block, 7, 3
    for s in range(count):
        rgb = slot_colors.get(start + s)
        if rgb is None:
            continue
        off = off0 + s * 4
        body[off] = (start + s) & 0xFF
        body[off + 1:off + 4] = bytes(int(c) & 0xFF for c in rgb)
    return _seal(body)


def paint_frames(slot_colors, brightness=5):
    """Complete dongle per-key paint stream: PING, BEGIN, 20 x DATA, END."""
    seq = [ping_frame(), begin_frame(brightness)]
    seq += [data_frame(b, slot_colors) for b in range(DONGLE_BLOCKS)]
    seq.append(end_frame())
    return seq


def battery_from_pong(reply):
    """Byte 3 of the PING answer is the battery percent; 0 means unknown."""
    if len(reply) >= 4 and reply[0] == 0x20 and reply[1] == 0x01:
        v = reply[3]
        return v if 0 < v <= 100 else None
    return None
