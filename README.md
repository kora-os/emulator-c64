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
to the Commodore key. QEMU `virt` runs silently. The frontend feeds 48 kHz
PCM to the KoraOS sound device when available. Use `--mute` to suppress it.

```text
go64 [--rom open|DIR] [--mute] [PROGRAM.prg]
```

## Bring your own ROMs and programs

The system `emulators` directory is available as `emulators:` in KoraOS.
Copy programs into `emulators/c64/images/` on the boot filesystem. A bare PRG
filename is tried in the current directory and then in that folder. A BASIC
PRG at `$0801` runs after loading. For other load addresses, use the program's
documented BASIC `SYS` address to start it.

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

The pilot supports BASIC, keyboard input, SID audio, and PRG quickload.
Disk, tape, and cartridge images are candidates for the next core evaluation.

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
synthetic firmware set. A change that needs one in the kernel, userland or
kora uses the same branch name in each of your forks: kora's system workflow
picks them up together.
Commodore 64 emulator for KoraOS
