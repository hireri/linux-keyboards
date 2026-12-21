"""Galaxy 70 board layout: the 82 keys drawn by the UI and the HID-usage -> LED slot map.

Slot numbers are the keyboard's LED/matrix slots (row * 18 + column), the same
numbering the per-key colour table uses at index 0 of each 4-byte entry.
"""

KEY_CODE_TO_SLOT = {
    # Function row
    41: 1, 58: 2, 59: 3, 60: 4, 61: 5, 62: 6, 63: 7,
    64: 8, 65: 9, 66: 10, 67: 11, 68: 12, 69: 13, 70: 112,
    # Number row + navigation
    53: 19, 30: 20, 31: 21, 32: 22, 33: 23, 34: 24, 35: 25,
    36: 26, 37: 27, 38: 28, 39: 29, 45: 30, 46: 31, 42: 103,
    74: 117, 75: 118,
    # QWERTY row
    43: 37, 20: 38, 26: 39, 8: 40, 21: 41, 23: 42, 28: 43,
    24: 44, 12: 45, 18: 46, 19: 47, 47: 48, 48: 49, 49: 67,
    76: 119, 78: 121,
    # ASDF row
    57: 55, 4: 56, 22: 57, 7: 58, 9: 59, 10: 60, 11: 61,
    13: 62, 14: 63, 15: 64, 51: 65, 52: 66, 40: 85,
    # ZXCV row
    225: 73, 29: 74, 27: 75, 6: 76, 25: 77, 5: 78, 17: 79,
    16: 80, 54: 81, 55: 82, 56: 83, 229: 84, 82: 101,
    # Bottom row
    224: 91, 227: 92, 226: 93, 44: 94, 230: 95, 175: 96,
    228: 98, 80: 99, 81: 100, 79: 102,
}
ACTIVE_SLOTS = sorted(set(KEY_CODE_TO_SLOT.values()))

# ------------------------------------------------------------------ keyboard layout
# (label, HID usage code, x, y, w) in key units; slot comes from KEY_CODE_TO_SLOT.
K = KEY_CODE_TO_SLOT
ROW_Y = [0.0, 1.20, 2.40, 3.60, 4.80, 6.00]


def _build_layout():
    keys = []

    def add(label, code, x, y, w=1.0):
        keys.append({"label": label, "code": code, "slot": K[code], "x": x, "y": y, "w": w})

    # row 0: Esc, F1-F12, PrtSc
    add("Esc", 41, 0, ROW_Y[0])
    for i in range(12):
        add("F%d" % (i + 1), 58 + i, 1.25 + i, ROW_Y[0])
    add("PrtSc", 70, 15, ROW_Y[0])
    # row 1: number row
    add("~", 53, 0, ROW_Y[1])
    for i, lab in enumerate("1234567890"):
        add(lab, 30 + i, 1 + i, ROW_Y[1])
    add("-", 45, 11, ROW_Y[1]); add("=", 46, 12, ROW_Y[1])
    add("Backspace", 42, 13, ROW_Y[1], 2.0)
    add("Home", 74, 15, ROW_Y[1])
    # row 2: QWERTY
    add("Tab", 43, 0, ROW_Y[2], 1.5)
    for i, lab in enumerate("QWERTYUIOP"):
        add(lab, [20, 26, 8, 21, 23, 28, 24, 12, 18, 19][i], 1.5 + i, ROW_Y[2])
    add("[", 47, 11.5, ROW_Y[2]); add("]", 48, 12.5, ROW_Y[2])
    add("\\", 49, 13.5, ROW_Y[2], 1.5)
    add("PgUp", 75, 15, ROW_Y[2])
    # row 3: home row
    add("Caps", 57, 0, ROW_Y[3], 1.75)
    for i, lab in enumerate("ASDFGHJKL"):
        add(lab, [4, 22, 7, 9, 10, 11, 13, 14, 15][i], 1.75 + i, ROW_Y[3])
    add(";", 51, 10.75, ROW_Y[3]); add("'", 52, 11.75, ROW_Y[3])
    add("Enter", 40, 12.75, ROW_Y[3], 2.25)
    add("Del", 76, 15, ROW_Y[3])
    # row 4: bottom letters + Up
    add("Shift", 225, 0, ROW_Y[4], 2.25)
    for i, lab in enumerate("ZXCVBNM"):
        add(lab, [29, 27, 6, 25, 5, 17, 16][i], 2.25 + i, ROW_Y[4])
    add("<", 54, 9.25, ROW_Y[4]); add(">", 55, 10.25, ROW_Y[4]); add("?", 56, 11.25, ROW_Y[4])
    add("Shift", 229, 12.25, ROW_Y[4], 1.75)
    add("Up", 82, 14, ROW_Y[4])
    add("PgDn", 78, 15, ROW_Y[4])
    # row 5: modifiers, space, arrows
    add("Ctrl", 224, 0, ROW_Y[5], 1.25)
    add("Win", 227, 1.25, ROW_Y[5], 1.25)
    add("Alt", 226, 2.5, ROW_Y[5], 1.25)
    add("Space", 44, 3.75, ROW_Y[5], 6.25)
    add("Alt", 230, 10.0, ROW_Y[5], 1.0)
    add("Fn", 175, 11.0, ROW_Y[5], 1.0)
    add("Ctrl", 228, 12.0, ROW_Y[5], 1.0)
    add("Left", 79, 13, ROW_Y[5])
    add("Down", 81, 14, ROW_Y[5])
    add("Right", 80, 15, ROW_Y[5])
    return keys


LAYOUT = _build_layout()
assert len(LAYOUT) == 82, len(LAYOUT)
assert len({k["slot"] for k in LAYOUT}) == 82
