"""Thin ctypes binding to the system libhidapi-hidraw, plus interface discovery.

No third-party Python packages: libhidapi-hidraw.so is the only dependency
(Debian/Ubuntu: libhidapi-hidraw0; Arch: hidapi).
"""
import ctypes
import os

VID = 0x05AC
PID = 0x024F


class HidError(OSError):
    pass


class _HidDeviceInfo(ctypes.Structure):
    pass


_HidDeviceInfo._fields_ = [
    ("path", ctypes.c_char_p),
    ("vendor_id", ctypes.c_ushort),
    ("product_id", ctypes.c_ushort),
    ("serial_number", ctypes.c_wchar_p),
    ("release_number", ctypes.c_ushort),
    ("manufacturer_string", ctypes.c_wchar_p),
    ("product_string", ctypes.c_wchar_p),
    ("usage_page", ctypes.c_ushort),
    ("usage", ctypes.c_ushort),
    ("interface_number", ctypes.c_int),
    ("next", ctypes.POINTER(_HidDeviceInfo)),
]


_LIB_NAMES = (
    "libhidapi-hidraw.so.0", "libhidapi-hidraw.so",
    "libhidapi-libusb.so.0", "libhidapi-libusb.so",
)


def _load_library():
    for name in _LIB_NAMES:
        try:
            lib = ctypes.CDLL(name)
            break
        except OSError:
            continue
    else:
        raise HidError("libhidapi not found (install hidapi / libhidapi-hidraw0)")
    lib.hid_init.restype = ctypes.c_int
    lib.hid_exit.restype = ctypes.c_int
    lib.hid_enumerate.restype = ctypes.POINTER(_HidDeviceInfo)
    lib.hid_enumerate.argtypes = [ctypes.c_ushort, ctypes.c_ushort]
    lib.hid_free_enumeration.argtypes = [ctypes.POINTER(_HidDeviceInfo)]
    lib.hid_open_path.restype = ctypes.c_void_p
    lib.hid_open_path.argtypes = [ctypes.c_char_p]
    lib.hid_write.restype = ctypes.c_int
    lib.hid_write.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
    lib.hid_read_timeout.restype = ctypes.c_int
    lib.hid_read_timeout.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t, ctypes.c_int]
    lib.hid_send_feature_report.restype = ctypes.c_int
    lib.hid_send_feature_report.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
    lib.hid_get_feature_report.restype = ctypes.c_int
    lib.hid_get_feature_report.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
    lib.hid_close.argtypes = [ctypes.c_void_p]
    return lib


# --------------------------------------------------------------------------- sysfs info
def parse_descriptor(d):
    """Return {(kind, report_id): bits} for kind in in/out/feat from a raw HID report descriptor."""
    totals = {}
    i, n = 0, len(d)
    rsize = rcount = 0
    rid = 0
    stack = []
    while i < n:
        b = d[i]
        if b == 0xFE:  # long item
            sz = d[i + 1] if i + 1 < n else 0
            i += 3 + sz
            continue
        size = b & 3
        size = 4 if size == 3 else size
        typ = (b >> 2) & 3
        tag = b >> 4
        val = int.from_bytes(d[i + 1:i + 1 + size], "little") if size else 0
        i += 1 + size
        if typ == 1:  # global
            if tag == 0x7:
                rsize = val
            elif tag == 0x8:
                rid = val
            elif tag == 0x9:
                rcount = val
            elif tag == 0xA:
                stack.append((rsize, rcount, rid))
            elif tag == 0xB and stack:
                rsize, rcount, rid = stack.pop()
        elif typ == 0:  # main
            kind = {0x8: "in", 0x9: "out", 0xB: "feat"}.get(tag)
            if kind:
                totals[(kind, rid)] = totals.get((kind, rid), 0) + rsize * rcount
    return totals


def _sysfs_info(node):
    base = "/sys/class/hidraw/%s/device" % node
    info = {"name": "", "hid_id": "", "desc": None}
    try:
        with open(os.path.join(base, "uevent")) as f:
            for line in f:
                if line.startswith("HID_NAME="):
                    info["name"] = line.split("=", 1)[1].strip()
                elif line.startswith("HID_ID="):
                    info["hid_id"] = line.split("=", 1)[1].strip()
    except OSError:
        pass
    for cand in (os.path.join(base, "report_descriptor"),
                 os.path.join(base, "hidraw", node, "device", "report_descriptor")):
        try:
            with open(cand, "rb") as f:
                info["desc"] = f.read()
            break
        except OSError:
            continue
    return info


class Interface:
    """One hidraw interface of the device, with report sizes parsed from its descriptor."""

    def __init__(self, **kw):
        self.path = kw["path"]
        self.node = kw["node"]
        self.vid = kw["vid"]
        self.pid = kw["pid"]
        self.usage_page = kw["usage_page"]
        self.usage = kw["usage"]
        self.interface = kw["interface"]
        self.product = kw.get("product", "")
        self.name = kw.get("name", "")
        self.in_bytes = kw.get("in_bytes", 0)
        self.out_bytes = kw.get("out_bytes", 0)
        self.feat_bytes = kw.get("feat_bytes", 0)

    def __repr__(self):
        return "<Interface %s %#06x:%#06x if%d in=%dB out=%dB feat=%dB>" % (
            self.node, self.usage_page, self.usage, self.interface,
            self.in_bytes, self.out_bytes, self.feat_bytes)


class HidApi:
    """Owns the hidapi library handle for the lifetime of one operation set."""

    def __init__(self):
        self.lib = _load_library()
        self.lib.hid_init()
        self._closed = False

    def close(self):
        if not self._closed:
            self.lib.hid_exit()
            self._closed = True

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def enumerate(self, vid=VID, pid=PID):
        out = []
        head = self.lib.hid_enumerate(vid, pid)
        p = head
        while p:
            d = p.contents
            path = d.path.decode() if d.path else ""
            node = os.path.basename(path)
            si = _sysfs_info(node) if node else {"name": "", "hid_id": "", "desc": None}
            totals = parse_descriptor(si["desc"]) if si["desc"] else {}
            out.append(Interface(
                path=path, node=node, vid=d.vendor_id, pid=d.product_id,
                usage_page=d.usage_page, usage=d.usage, interface=d.interface_number,
                product=d.product_string or "", name=si["name"],
                in_bytes=sum(b for (k, _), b in totals.items() if k == "in") // 8,
                out_bytes=sum(b for (k, _), b in totals.items() if k == "out") // 8,
                feat_bytes=sum(b for (k, _), b in totals.items() if k == "feat") // 8,
            ))
            p = d.next
        if head:
            self.lib.hid_free_enumeration(head)
        return out

    def open(self, interface):
        h = self.lib.hid_open_path(interface.path.encode())
        if not h:
            raise HidError(
                "cannot open %s (permissions? add a udev rule for 05ac: "
                'SUBSYSTEM=="hidraw", ATTRS{idVendor}=="05ac", MODE="0660", TAG+="uaccess")'
                % interface.path)
        return Handle(self.lib, h)


class Handle:
    """An open hidraw handle. hidapi strips the report-ID byte on read and wants it on write."""

    def __init__(self, lib, ptr):
        self.lib = lib
        self.ptr = ptr

    def close(self):
        if self.ptr:
            self.lib.hid_close(self.ptr)
            self.ptr = None

    # -- feature reports (control pipe) ------------------------------------
    def feature_set(self, data):
        rc = self.lib.hid_send_feature_report(self.ptr, data, len(data))
        if rc < 0:
            raise HidError("hid_send_feature_report failed (%d)" % rc)

    def feature_get(self, size):
        buf = ctypes.create_string_buffer(size + 1)
        rc = self.lib.hid_get_feature_report(self.ptr, buf, size + 1)
        if rc < 0:
            raise HidError("hid_get_feature_report failed (%d)" % rc)
        return buf.raw[:rc]

    # -- interrupt / output reports (dongle pipe) --------------------------
    def write(self, data):
        rc = self.lib.hid_write(self.ptr, data, len(data))
        if rc < 0:
            raise HidError("hid_write failed (%d)" % rc)

    def read(self, size, timeout_ms=300):
        buf = ctypes.create_string_buffer(size)
        rc = self.lib.hid_read_timeout(self.ptr, buf, size, timeout_ms)
        if rc < 0:
            raise HidError("hid_read failed (%d)" % rc)
        return buf.raw[:rc]
