# KoraOS Commodore 64 emulator

`go64` runs a PAL Commodore 64 as a KoraOS userland application. The pilot uses
the C64 core from `floooh/chips` and boots with MEGA65 Open ROMs. It opens a
separate 392×272 screen. [Core selection and firmware provenance](PROVENANCE.md)

## Try it in QEMU

Keep the kernel and emulator checkouts as siblings. Install Clang, LLD, LLVM
tools, CMake, mtools, Python 3, ripgrep, and `qemu-system-aarch64`. The kernel
revision in [kernel.rev](kernel.rev) is the baseline CI tests.

```sh
tools/build-port.sh ../koraos build/port --run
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

For standalone SD images, build the userfs with `tools/build-port.sh`, then
pass `build/port/image` as `--userfs-dir` to the kernel's Pi build and SD
image tools. This repository also provides the build, install, and startup
entry points used by Kora Distribution. [Kernel SD packaging guide](https://github.com/kora-os/kernel/blob/main/docs/developer-guide.md#raspberry-pi-deployment)

The pilot supports BASIC, keyboard input, SID audio, and PRG quickload.
Disk, tape, and cartridge images are candidates for the next core evaluation.

## Verify the port

```sh
cmake -S . -B build/host -DCMAKE_C_COMPILER=clang
cmake --build build/host --parallel
ctest --test-dir build/host --output-on-failure
tools/build-port.sh ../koraos build/port --smoke
```

CI checks the vendored code and firmware digests, builds the host harness,
verifies the AArch64 PIE, and runs the installed command in QEMU. The ROM
override test uses a small synthetic firmware set.
Commodore 64 emulator for KoraOS
