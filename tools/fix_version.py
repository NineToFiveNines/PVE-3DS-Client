#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 NineToFiveNines — 2026-12-02T16:11:52Z
"""
    python3 fix_version.py FILE.cia [VERSION]   patch (VERSION defaults to APP_VERSION of source/config.h)
    python3 fix_version.py --check FILE.cia [VERSION]   verify only, exit 1 on mismatch
"""
import os
import re
import struct
import sys

SIG_PAD = {0x10000: 0x23C, 0x10001: 0x13C, 0x10002: 0x7C, 0x10003: 0x23C, 0x10004: 0x13C, 0x10005: 0x7C}
HDR = 0x2020


def a64(n):
    return (n + 63) & ~63


def code_of(ver):
    m = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)", ver)
    if not m:
        raise SystemExit("bad version %r (want MAJOR.MINOR.PATCH)" % ver)
    ma, mi, pa = map(int, m.groups())
    if ma > 63 or mi > 63 or pa > 15:
        raise SystemExit("version %s out of range" % ver)
    return (ma << 10) | (mi << 4) | pa


def name_of(code):
    return "%d.%d.%d" % (code >> 10, (code >> 4) & 63, code & 15)


def locate(buf):
    hdr = struct.unpack_from("<I", buf, 0)[0]
    cert, tik, tmd = struct.unpack_from("<III", buf, 8)
    if hdr != HDR or not tmd:
        raise SystemExit("not a CIA")
    t_off = a64(hdr) + a64(cert)
    m_off = t_off + a64(tik)
    out = []
    for off in (m_off, t_off):
        sig = struct.unpack_from(">I", buf, off)[0]
        if sig not in SIG_PAD:
            raise SystemExit("unknown signature type %#x" % sig)
        body = off + 4 + SIG_PAD[sig]
        out.append(body + (0x9C if off == m_off else 0xA6))
    return out[0], out[1]


def read_versions(buf):
    t, k = locate(buf)
    return struct.unpack_from(">H", buf, t)[0], struct.unpack_from(">H", buf, k)[0]


def app_version():
    cfg = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "source", "config.h")
    m = re.search(r'#define\s+APP_VERSION\s+"([0-9.]+)"', open(cfg).read())
    if not m:
        raise SystemExit("APP_VERSION not found in config.h")
    return m.group(1)


def main(argv):
    check = "--check" in argv
    args = [a for a in argv if a != "--check"]
    if not args:
        raise SystemExit(__doc__)
    path = args[0]
    want = code_of(args[1] if len(args) > 1 else app_version())
    buf = bytearray(open(path, "rb").read())
    if not check:
        t, k = locate(buf)
        struct.pack_into(">H", buf, t, want)
        struct.pack_into(">H", buf, k, want)
        open(path, "wb").write(buf)
    tmd, tik = read_versions(buf)
    ok = tmd == want and tik == want
    print("%s: TMD %s, ticket %s, expected %s -> %s" % (os.path.basename(path), name_of(tmd), name_of(tik), name_of(want), "ok" if ok else "MISMATCH"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
