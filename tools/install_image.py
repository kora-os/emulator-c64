#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Install go64, its firmware, and the KoraCLI hook in a copied FAT32 userfs."""

import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
LAUNCH = (ROOT / "tools/startup.py").read_bytes()
C64 = "/emulators/c64"


def install(base, executable, output, fixtures):
    if base.resolve() == output.resolve():
        raise ValueError("choose an output separate from the input userfs image")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="go64-", dir=output.parent) as temp:
        scratch = Path(temp)
        image = scratch / "koraos.img"
        payload = scratch / "userfs"
        payload.mkdir()
        subprocess.run(["mcopy", "-s", "-i", base, "::/*", payload], check=True)
        sectors = max(64 * 2048, (base.stat().st_size + 32 * 1024 * 1024 + 511) // 512)
        subprocess.run(["mformat", "-C", "-i", image, "-T", str(sectors), "-F", "-v", "KORAOS", "::"],
                       check=True)
        subprocess.run(["mcopy", "-s", "-i", image, *sorted(payload.iterdir()), "::/"], check=True)

        def mtool(tool, *args, **kwargs):
            return subprocess.run([tool, "-i", image, *args], **kwargs)

        def put(source, target):
            mtool("mcopy", "-o", source, "::" + target, check=True)

        def directory(path):
            if mtool("mdir", "::" + path, capture_output=True).returncode:
                mtool("mmd", "::" + path, check=True)

        for folder in ("/s", "/emulators", C64, C64 + "/config", C64 + "/roms",
                       C64 + "/roms/open", C64 + "/images"):
            directory(folder)
        put(executable, C64 + "/go64")
        put(ROOT / "LICENSE", C64 + "/LICENSE")
        put(ROOT / "vendor/chips/LICENSE", C64 + "/LICENSE-chips")
        for name in ("basic.rom", "kernal.rom", "chargen.rom", "README.md", "LICENSE",
                     "COPYING", "COPYING.LESSER", "SHA256SUMS", "source.tar.gz"):
            put(ROOT / "firmware/open" / name, C64 + "/roms/open/" + name)

        if fixtures is not None:
            directory(C64 + "/roms/override")
            for name in ("basic.rom", "kernal.rom", "chargen.rom"):
                put(fixtures / "override" / name, C64 + "/roms/override/" + name)
            for name in ("pilot.prg", "overflow.prg", "pilot.d64", "multi.d64", "ocean.crt", "easyflash.crt",
                         "unsupported.crt"):
                put(fixtures / name, C64 + "/images/" + name)

        put(ROOT / "tools/go64_launch.py", "/python/go64_launch.py")
        startup = scratch / "startup.py"
        present = mtool("mdir", "::/s/startup.py", capture_output=True).returncode == 0
        if present:
            mtool("mcopy", "::/s/startup.py", startup, check=True)
        old = startup.read_bytes() if present else b""
        if LAUNCH not in old:
            startup.write_bytes(old.rstrip(b"\r\n") + (b"\n\n" if old else b"") + LAUNCH)
            put(startup, "/s/startup.py")
        image.replace(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path)
    parser.add_argument("executable", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--fixtures", type=Path)
    args = parser.parse_args()
    install(args.base, args.executable, args.output, args.fixtures)


if __name__ == "__main__":
    main()
