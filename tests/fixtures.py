#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Generate small original C64 fixtures used by the host and QEMU checks."""

from pathlib import Path
import subprocess
import sys


def generate(output):
    output.mkdir(parents=True, exist_ok=True)
    # 10 POKE 53280,2 turns the border red and returns to BASIC.
    address = 0x0801
    line = b"\x0a\x00\x97 53280,2\x00"
    next_line = address + 2 + len(line)
    (output / "pilot.prg").write_bytes(address.to_bytes(2, "little") + next_line.to_bytes(2, "little")
                                       + line + b"\x00\x00")
    (output / "overflow.prg").write_bytes(b"\xff\xff\x00\x00")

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
