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


def crt(kind, exrom, game, chips):
    """A CRT image of hardware type KIND whose EXROM and GAME lines start as
    given (0 is low), with CHIPS of (bank, load address, ROM)."""
    image = bytearray(b"C64 CARTRIDGE   " + (64).to_bytes(4, "big") + b"\x01\x00" + kind.to_bytes(2, "big")
                      + bytes([exrom, game]) + bytes(6) + b"GO64 FIXTURE".ljust(32, b"\x00"))
    for bank, address, data in chips:
        image += (b"CHIP" + (16 + len(data)).to_bytes(4, "big") + bytes(2) + bank.to_bytes(2, "big")
                  + address.to_bytes(2, "big") + len(data).to_bytes(2, "big") + data)
    return bytes(image)


def rom(size, *parts):
    """SIZE bytes of erased ROM with PARTS of (offset, bytes) in it."""
    image = bytearray(b"\xff" * size)
    for offset, data in parts:
        image[offset:offset + len(data)] = data
    return bytes(image)


def border(color):
    """LDA #COLOR, STA $D020. Nothing else sets up the VIC: with the display
    off, the whole screen shows the border."""
    return bytes([0xa9, color, 0x8d, 0x20, 0xd0])


def stay(code, address):
    """CODE at ADDRESS, then a jump to itself."""
    return code + jump(address + len(code))


def jump(address):
    return bytes([0x4c, address & 0xff, address >> 8])


def autostart(code):
    """The start of a ROML the KERNAL runs at reset: cold and warm start at
    $8009, the CBM80 signature, then CODE at $8009."""
    return b"\x09\x80\x09\x80\xc3\xc2\xcd\x38\x30" + code


def cartridges(output):
    """Small cartridges whose programs set the border colour once they run
    where each mapper puts them; the host test and the QEMU smoke test
    check that colour."""
    # Normal 8K: ROML at $8000, started by the KERNAL. Green.
    (output / "normal8k.crt").write_bytes(crt(0, 0, 1, [
        (0, 0x8000, rom(0x2000, (0, autostart(stay(border(5), 0x8009)))))]))
    # Normal 16K: ROML jumps to ROMH at $A000. Yellow.
    (output / "normal16k.crt").write_bytes(crt(0, 0, 0, [
        (0, 0x8000, rom(0x4000, (0, autostart(jump(0xa000))), (0x2000, stay(border(7), 0xa000))))]))
    # Ultimax: ROMH at $E000 holds the reset vector; the VIC sees its upper
    # half ($5A first) at $3000. Cyan.
    (output / "ultimax.crt").write_bytes(crt(0, 1, 0, [
        (0, 0xe000, rom(0x2000, (0, stay(border(3), 0xe000)), (0x1000, b"\x5a"),
                        (0x1ffa, b"\x00\xe0" * 3)))]))
    # Ocean (as Ocean's games: header in 8K mode, run in 16K): bank 0 selects
    # bank 2, whose code at $800E (each bank's) sets the bank's colour, light
    # green for 2. Each bank ends with its number, seen at $BFFF too.
    colors = [9, 6, 13, 14]
    (output / "ocean.crt").write_bytes(crt(5, 0, 1, [
        (bank, 0x8000, rom(0x2000, (0, autostart(b"\xa9\x02\x8d\x00\xde") if bank == 0 else b""),
                           (0x0e, stay(border(colors[bank]), 0x800e)), (0x1fff, bytes([bank]))))
        for bank in range(4)]))
    # Magic Desk: bank 0 selects bank 1, which sets purple and switches the
    # cartridge off; the host test puts a loop in the RAM at $8018 below it.
    (output / "magicdesk.crt").write_bytes(crt(19, 0, 1, [
        (0, 0x8000, rom(0x2000, (0, autostart(b"\xa9\x01\x8d\x00\xde")))),
        (1, 0x8000, rom(0x2000, (0x0e, border(4) + b"\xa9\x80\x8d\x00\xde")))]))
    # EasyFlash boots in Ultimax mode from bank 0's ROMH, copies a routine to
    # its RAM at $DF00 and runs it there: it selects bank 1 and 16K mode and
    # jumps to bank 1's ROML, which sets light blue. Bank 1's ROMH starts
    # with $77.
    routine = b"\xa9\x01\x8d\x00\xde\xa9\x07\x8d\x02\xde" + jump(0x8000)
    boot = (bytes([0xa2, len(routine) - 1, 0xbd, 0x10, 0xe0, 0x9d, 0x00, 0xdf, 0xca, 0x10, 0xf7])
            + jump(0xdf00))
    (output / "easyflash.crt").write_bytes(crt(32, 1, 0, [
        (0, 0xe000, rom(0x2000, (0, boot), (0x10, routine), (0x1ffa, b"\x00\xe0" * 3))),
        (1, 0x8000, rom(0x2000, (0, stay(border(14), 0x8000)))),
        (1, 0xa000, rom(0x2000, (0, b"\x77")))]))
    # An Action Replay (type 1), and an Ocean image cut short.
    (output / "unsupported.crt").write_bytes(crt(1, 0, 0, [(0, 0x8000, rom(0x2000))]))
    (output / "truncated.crt").write_bytes((output / "ocean.crt").read_bytes()[:-100])


def disk(files, name=b"GO64 FIXTURE", disk_id=b"G6"):
    """A 35-track D64 with a BAM (NAME, DISK_ID) and FILES of (type, name,
    data) in its directory, each file on its own sectors from track 1."""
    image = bytearray(683 * 256)
    counts = [21] * 17 + [19] * 7 + [18] * 6 + [17] * 5
    used = {track: 0 for track in range(1, 36)}
    used[18] = 2
    directory = sector_offset(18, 1)
    image[directory:directory + 2] = b"\x00\xff"
    place = [1, 0]
    for index, (kind, file_name, data) in enumerate(files):
        chunks = [data[i:i + 254] for i in range(0, len(data), 254)] or [b""]
        sectors = []
        for _ in chunks:
            if place[1] == counts[place[0] - 1]:
                place = [place[0] + 1, 0]
            sectors.append(tuple(place))
            used[place[0]] += 1
            place[1] += 1
        for i, (chunk, (track, sector)) in enumerate(zip(chunks, sectors)):
            at = sector_offset(track, sector)
            link = bytes(sectors[i + 1]) if i + 1 < len(sectors) else bytes([0, len(chunk) + 1])
            image[at:at + 2] = link
            image[at + 2:at + 2 + len(chunk)] = chunk
        e = directory + 32 * index
        image[e + 2:e + 5] = bytes([kind, *sectors[0]])
        image[e + 5:e + 21] = file_name.ljust(16, b"\xa0")
        image[e + 30:e + 32] = len(sectors).to_bytes(2, "little")
    bam = sector_offset(18, 0)
    image[bam:bam + 4] = b"\x12\x01\x41\x00"
    for track in range(1, 36):
        image[bam + 4 * track] = counts[track - 1] - used[track]
    image[bam + 0x90:bam + 0xab] = (name.ljust(16, b"\xa0") + b"\xa0\xa0" + disk_id + b"\xa0" + b"2A"
                                   + b"\xa0" * 4)
    return bytes(image)


def loader(wanted):
    """A BASIC line, 10 SYS2061, then machine code that loads WANTED from
    device 8 through the KERNAL (SETNAM, SETLFS with secondary address 1,
    LOAD), keeps the end it returns at $FB, and jumps to $C000; on an error
    it sets a red border."""
    base = 0x0801
    stub = (0x080b).to_bytes(2, "little") + b"\x0a\x00\x9e2061\x00\x00\x00"
    code_at = base + len(stub)
    assert code_at == 2061
    error_at = code_at + 32
    name_at = error_at + 8
    code = (bytes([0xa9, len(wanted), 0xa2, name_at & 0xff, 0xa0, name_at >> 8, 0x20, 0xbd, 0xff,
                   0xa9, 0x01, 0xa2, 0x08, 0xa0, 0x01, 0x20, 0xba, 0xff,
                   0xa9, 0x00, 0x20, 0xd5, 0xff,
                   0xb0, 0x07, 0x86, 0xfb, 0x84, 0xfc])
            + jump(0xc000))
    assert code_at + len(code) == error_at
    code += stay(border(2), error_at)
    return base.to_bytes(2, "little") + stub + code + wanted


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
    cartridges(output)
    # BOOT loads PART, a program at $C000 that sets a light red border; a SEQ
    # file of the same name comes first, which LOAD passes over.
    part = (0xc000).to_bytes(2, "little") + stay(border(10), 0xc000).ljust(300, b"\xea")
    (output / "multi.d64").write_bytes(disk([(0x82, b"BOOT", loader(b"PART")), (0x81, b"PART", b"NOTES"),
                                             (0x82, b"PART", part)]))
    (output / "missing.d64").write_bytes(disk([(0x82, b"BOOT", loader(b"GONE"))]))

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
