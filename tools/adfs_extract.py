#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later
"""List/extract files of an Acorn ADFS E-format (new map, 800K) disc image."""
import os
import struct
import sys


class Disc:
    def __init__(self, data):
        self.data = data
        self.idlen = data[8]
        self.unit = 1 << data[9]
        self.secsize = 1 << data[4]
        self.frags = {}
        bits = int.from_bytes(data[0x40:self.secsize], "little")
        nbits = len(data) // self.unit
        pos = 0
        while pos < nbits:
            fid = (bits >> pos) & ((1 << self.idlen) - 1)
            end = pos + self.idlen
            while not (bits >> end) & 1:
                end += 1
            self.frags.setdefault(fid, []).append((pos * self.unit, (end + 1 - pos) * self.unit))
            pos = end + 1

    def read(self, sin, length):
        fid, share = sin >> 8, sin & 0xff
        blob = b"".join(self.data[a:a + n] for a, n in self.frags[fid])
        off = (share - 1) * self.secsize if share else 0
        return blob[off:off + length]

    def walk(self, block, path=""):
        assert block[1:5] == b"Nick", block[:8]
        pos = 5
        while block[pos]:
            e = block[pos:pos + 26]
            name = bytes(c & 0x7f for c in e[:10]).split(b"\r")[0].split(b"\0")[0].decode("latin1")
            load, exe, size = struct.unpack("<III", e[10:22])
            sin = int.from_bytes(e[22:25], "little")
            full = f"{path}{name}"
            if e[25] & 8:
                print(f"{full + '/':26} attr={e[25]:02x}")
                yield from self.walk(self.read(sin, 2048), full + "/")
            else:
                print(f"{full:26} load={load:08x} exec={exe:08x} size={size:6x} attr={e[25]:02x}")
                yield full, self.read(sin, size)
            pos += 26


def main():
    if len(sys.argv) < 2:
        sys.exit("usage: adfs_extract.py IMAGE [OUTDIR]")
    disc = Disc(open(sys.argv[1], "rb").read())
    for name, data in disc.walk(disc.data[0x800:0x1000]):
        if len(sys.argv) > 2:
            # Acorn names may not contain '/' or be '..', but do not rely on it
            parts = [p for p in name.split("/") if p not in ("", ".", "..")]
            out = os.path.join(sys.argv[2], *parts)
            os.makedirs(os.path.dirname(out), exist_ok=True)
            with open(out, "wb") as f:
                f.write(data)


main()
