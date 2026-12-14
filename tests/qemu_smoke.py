#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the installed go64 command and its C64 screen in QEMU virt."""

import argparse
import importlib.util
import json
from pathlib import Path
import socket
import time

WIDTH, HEIGHT = 392, 272


def load_harness(source):
    """kora's QEMU smoke test, whose Qemu class this test drives."""
    spec = importlib.util.spec_from_file_location("kora_qemu_smoke", source / "tests/run-qemu-smoke.py")
    harness = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(harness)
    return harness


def keyboard(qmp, events):
    with socket.socket(socket.AF_UNIX) as sock:
        sock.settimeout(10)
        sock.connect(str(qmp))
        with sock.makefile("rwb", buffering=0) as channel:
            json.loads(channel.readline())

            def execute(message):
                channel.write(json.dumps(message).encode() + b"\n")
                while True:
                    line = channel.readline()
                    if not line:
                        raise RuntimeError("QEMU closed the QMP socket")
                    answer = json.loads(line)
                    if "error" in answer:
                        raise RuntimeError(answer["error"])
                    if "return" in answer:
                        return

            execute({"execute": "qmp_capabilities"})
            args = [{"type": "key", "data": {"down": down, "key": {"type": "qcode", "data": name}}}
                    for name, down in events]
            execute({"execute": "input-send-event", "arguments": {"events": args}})


def wait_border(qemu, label, predicate):
    deadline = time.monotonic() + 15
    while time.monotonic() < deadline:
        width, height, rgb = qemu.screendump(label)
        scale = min(width // WIDTH, height // HEIGHT)
        x, y = width // 2, (height - HEIGHT * scale) // 2 + 5
        offset = (y * width + x) * 3
        pixel = tuple(rgb[offset:offset + 3])
        if predicate(pixel):
            return
        time.sleep(0.1)
    raise RuntimeError(f"{label}: unexpected C64 border {pixel}")


def run(q, qmp):
    q.expect(rb"KoraCLI on MicroPython [0-9.]+\. F1 for help\.")
    q.expect(rb">>> ")
    shell_front = rb"in front \(koracli\)"
    c64_front = rb"in front \(Commodore 64\)"

    def launch(command):
        q.send(command + "\r")
        q.expect(rb"open for Commodore 64 \(pid [0-9]+\), 392x272")
        q.expect(c64_front)

    def escape():
        q.key("esc")
        q.expect(rb"closed \(Commodore 64\), closed by its program")
        q.expect(shell_front)

    def switch(pattern):
        keyboard(qmp, [("meta_l", True), ("m", True), ("m", False), ("meta_l", False)])
        q.expect(pattern)

    launch("!go64")
    wait_border(q, "open-roms", any)
    switch(shell_front)
    switch(c64_front)
    # Type a real BASIC command through VirtIO, including a 0 and punctuation.
    for key in ("p", "o", "k", "e", "spc", "5", "3", "2", "8", "0", "comma", "5", "ret"):
        keyboard(qmp, [(key, True)])
        time.sleep(0.06)
        keyboard(qmp, [(key, False)])
        time.sleep(0.06)
    wait_border(q, "keyboard-basic", lambda pixel: pixel == (0x56, 0xac, 0x4d))
    escape()

    q.key("f2")
    q.expect(rb"\$ ")
    q.send("go64 --rom emulators:c64/roms/missing\r")
    q.expect(rb"expected a 8192-byte ROM at emulators:c64/roms/missing/basic\.rom")
    q.send("go64 overflow.prg\r")
    q.expect(rb"cannot load C64 image overflow\.prg")
    q.send("go64 unsupported.crt\r")
    q.expect(rb"unsupported\.crt is a cartridge of type 1")

    launch("go64 --rom emulators:c64/roms/override --mute")
    wait_border(q, "replacement-rom", lambda pixel: pixel == (0xed, 0xf1, 0x71))
    escape()
    launch("go64 pilot.prg")
    wait_border(q, "pilot-prg", lambda pixel: pixel == (0x81, 0x33, 0x38))
    escape()
    launch("go64 pilot.d64")  # the same program, the disk's first PRG
    wait_border(q, "pilot-d64", lambda pixel: pixel == (0x81, 0x33, 0x38))
    escape()
    # The disk stays in the drive: BOOT, run from it, loads PART through the
    # KERNAL, which sets a light red border.
    launch("go64 multi.d64")
    wait_border(q, "multi-d64", lambda pixel: pixel == (0xc4, 0x6c, 0x71))
    escape()
    # Bank-switched cartridges: Ocean's bank 2 sets light green, EasyFlash
    # boots in Ultimax mode and runs bank 1 in 16K mode, light blue.
    launch("go64 ocean.crt")
    wait_border(q, "ocean-crt", lambda pixel: pixel == (0xa9, 0xff, 0x9f))
    escape()
    launch("go64 easyflash.crt")
    wait_border(q, "easyflash-crt", lambda pixel: pixel == (0x70, 0x6d, 0xeb))
    escape()
    q.send("echo emulator-returned\r")
    q.expect(rb"\r?\nemulator-returned\r?\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True, help="a kora checkout (its tests/run-qemu-smoke.py)")
    parser.add_argument("--kernel", type=Path, required=True)
    parser.add_argument("--image", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--qemu", default="qemu-system-aarch64")
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    qmp = out / "go64.qmp"
    harness = load_harness(args.source.resolve())
    extra = ["-device", "ramfb", "-device", "virtio-keyboard-device",
             "-qmp", "unix:go64.qmp,server=on,wait=off",
             "-drive", f"if=none,id=root,format=raw,file={args.image.resolve()},readonly=on",
             "-device", "virtio-blk-device,drive=root"]
    qemu = harness.Qemu(args.qemu, str(args.kernel.resolve()), str(out), "virt", extra=extra)
    try:
        run(qemu, qmp)
    finally:
        qemu.close()
        qmp.unlink(missing_ok=True)
    print("go64 QEMU smoke passed")


if __name__ == "__main__":
    main()
