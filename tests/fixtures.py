#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Generate small original C64 fixtures used by the host and QEMU checks."""

from pathlib import Path
import subprocess
import sys


def sector_offset(track, sector):
    """A sector's place in a D64 image: 21 a track to 17, 19 to 24, 18 to
    30, 17 beyond."""
    counts = [21] * 17 + [19] * 7 + [18] * 6 + [17] * 10
    return (sum(counts[:track - 1]) + sector) * 256


def d64(program, loop=False):
    """A 35-track D64 whose directory holds a SEQ file, then PROGRAM as a
    PRG over two sectors: 254 bytes, then 10 (PROGRAM padded with zeros
    after its BASIC end). With LOOP, the second sector points back to the
    first, as a damaged disk might."""
    disk = bytearray(683 * 256)
    directory = sector_offset(18, 1)
    disk[directory:directory + 2] = b"\x00\xff"
    entries = [(0x81, b"NOTES", 5), (0x82, b"PILOT", 0)]  # a SEQ, then the PRG
    for i, (kind, name, sector) in enumerate(entries):
        e = directory + 32 * i
        disk[e + 2:e + 5] = bytes([kind, 17, sector])
        disk[e + 5:e + 21] = name.ljust(16, b"\xa0")
    data = program.ljust(264, b"\x00")
    first, second = sector_offset(17, 0), sector_offset(17, 1)
    disk[first:first + 2] = bytes([17, 1])
    disk[first + 2:first + 256] = data[:254]
    disk[second:second + 2] = bytes([17, 0]) if loop else bytes([0, 10 + 1])
    disk[second + 2:second + 12] = data[254:]
    return bytes(disk)


def generate(output):
    output.mkdir(parents=True, exist_ok=True)
    # 10 POKE 53280,2 turns the border red and returns to BASIC.
    address = 0x0801
    line = b"\x0a\x00\x97 53280,2\x00"
    next_line = address + 2 + len(line)
    (output / "pilot.prg").write_bytes(address.to_bytes(2, "little") + next_line.to_bytes(2, "little")
                                       + line + b"\x00\x00")
    (output / "overflow.prg").write_bytes(b"\xff\xff\x00\x00")
    pilot = (output / "pilot.prg").read_bytes()
    (output / "pilot.d64").write_bytes(d64(pilot))
    (output / "short.d64").write_bytes(d64(pilot)[:-256])
    (output / "loop.d64").write_bytes(d64(pilot, loop=True))

    # Synthetic replacement firmware proves the override reaches the CPU.
    # Its reset routine enables the VIC, sets a yellow border, and loops.
    override = output / "override"
    override.mkdir(exist_ok=True)
    kernal = bytearray(8192)
    routine = bytes.fromhex("78 a9 1b 8d 11 d0 a9 08 8d 16 d0 a9 14 8d 18 d0 "
                            "a9 07 8d 20 d0 8d 21 d0 4c 18 e0")
    kernal[:len(routine)] = routine
    kernal[-6:] = b"\x00\xe0" * 3
    (override / "kernal.rom").write_bytes(kernal)
    (override / "basic.rom").write_bytes(b"\x42" * 8192)
    (override / "chargen.rom").write_bytes(b"\x81" * 4096)


if __name__ == "__main__":
    path = Path(sys.argv[1])
    generate(path)
    if len(sys.argv) > 2:
        subprocess.run([sys.argv[2], Path(__file__).resolve().parents[1] / "firmware/open", path], check=True)
