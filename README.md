# KoraOS Commodore 64 emulator

`go64` runs a PAL Commodore 64 as a KoraOS userland application. The pilot uses
the C64 core from `floooh/chips` and boots with MEGA65 Open ROMs. It opens a
separate 392×272 screen. [Core selection and firmware provenance](PROVENANCE.md)

## Try it in QEMU

Install Clang, LLD, LLVM tools, CMake, mtools, Python 3, ripgrep, and
`qemu-system-aarch64`. The emulator builds with the kernel's SDK on a KoraOS
volume made by [kora](https://github.com/kora-os/kora), which holds this
repository as its `emulators/c64` submodule. In a kora checkout, after
`./build.sh --userfs-only` there:

```sh
tools/build-port.sh ../.. build/port --run    # from kora's emulators/c64
```

At the KoraCLI prompt, use `!go64` in Python or BASIC mode or `go64` in OS mode.
Use Meta+M to switch screens and Escape to close the emulator. F1 through F8
are the C64 function keys. Tab maps to RUN/STOP, Page Up to RESTORE, and Alt
to the Commodore key. The numeric keypad is a joystick in port 2 (`--joystick 1`
for port 1): 8, 4, 6 and 2 move, 7, 9, 1 and 3 move diagonally, and 0, 5 and
Enter fire. QEMU `virt` runs silently. The frontend feeds 48 kHz
PCM to the KoraOS sound device when available. Use `--mute` to suppress it.

```text
go64 [--rom open|DIR] [--joystick 1|2] [--mute] [PROGRAM.prg|DISK.d64|CARTRIDGE.crt]
```

## Bring your own ROMs and programs

The system `emulators` directory is available as `emulators:` in KoraOS.
Copy programs into `emulators/c64/images/` on the boot filesystem. A bare
filename is tried in the current directory and then in that folder. A `.prg`
loads as it is; a `.d64` disk image loads its first program. The program goes
into memory once BASIC has printed READY, and a BASIC program at `$0801`
runs. For other load addresses, use the program's documented BASIC `SYS`
address to start it.

The disk stays in drive 8 afterwards. `LOAD"$",8` and `LIST` show its
directory, and `LOAD"NAME",8,1` (or a program calling the KERNAL's `LOAD`)
reads a file from it: `*` and `?` match as on a 1541, and only programs
(PRG) load. That is enough for games that load their parts with the KERNAL.
The 1541 itself is not emulated, though: a game with its own fast loader,
which talks to the drive over the serial bus, stops when it loads, and
nothing can be saved to the disk.

A `.crt` cartridge image is plugged in before the machine starts, as on a
real C64: the KERNAL starts an 8K or 16K cartridge, and an Ultimax one
starts itself. go64 runs these hardware types (the CRT header says which):

| Type | Cartridge | Banking |
|------|-----------|---------|
| 0 | Normal: 8K, 16K or Ultimax | none |
| 5 | Ocean (up to 512K) | 8K banks, chosen at `$DE00` |
| 19 | Magic Desk (up to 1M) | 8K banks at `$DE00`, bit 7 switches it off |
| 32 | EasyFlash (up to 1M) | 16K banks at `$DE00`, mode at `$DE02`, 256 bytes of RAM at `$DF00` |

Other types (freezers such as Action Replay, and the rarer banking schemes)
are refused with their type number.

The default ROM set is `emulators:c64/roms/open/`. Put a compatible, licensed
set in a different directory and pass that path with `--rom`. A set comprises
`basic.rom` (8192 bytes), `kernal.rom` (8192 bytes), and `chargen.rom`
(4096 bytes). The override selects the whole set, so BASIC and KERNAL stay
paired. The repository bundles the Open ROMs set and its source.

```text
!go64 demo.prg
!go64 --rom emulators:c64/roms/my-set demo.prg
!go64 --rom open
```

Kora builds the emulator into every KoraOS image, and its SD image for Pi 3
and Pi 4 too (`./build.sh --sd-image` there). This repository provides the
build, install, and startup entry points kora uses.

The pilot supports BASIC, keyboard input, a keypad joystick, SID audio,
quickloading a PRG or a D64's first program, LOAD from a D64 in drive 8,
and cartridges. The 1541 and tapes are not emulated: the core's drive is a
stub. The core has no expansion port either; go64 adds one around it, and
the KERNAL LOAD trap (`src/core.c`, see [PROVENANCE.md](PROVENANCE.md)).

## Verify the port

```sh
cmake -S . -B build/host -DCMAKE_C_COMPILER=clang
cmake --build build/host --parallel
ctest --test-dir build/host --output-on-failure
tools/build-port.sh ../.. build/port --smoke    # from kora's emulators/c64
```

CI checks the vendored code and firmware digests, builds the host harness,
verifies the AArch64 PIE with the kernel's SDK, and runs kora's system
workflow with this change in its submodule, where the installed command runs
in QEMU (`./build.sh --smoke` there). The ROM override test uses a small
synthetic firmware set, and the cartridge tests small generated images, one
for each type and mode. A change that needs one in the kernel, userland or
kora uses the same branch name in each of your forks: kora's system workflow
picks them up together.
Commodore 64 emulator for KoraOS
