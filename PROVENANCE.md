# Source and firmware provenance

`vendor/chips` contains the unmodified C64 core and its header dependencies
from `floooh/chips` commit `7ef8776f637a6424ac615da64de6b968b06de791`.
The original zlib/libpng license accompanies the headers, and `SHA256SUMS`
records every imported file. KoraOS integration lives in `src/` and `tools/`.

The core has no expansion port: its memory map knows only the CPU port, and
it decodes nothing at I/O1 and I/O2 (`$DE00`-`$DFFF`). `src/core.c` compiles
the core (`CHIPS_IMPL`) and adds the port around it without changing the
vendored files. `go64_exec` is `c64_exec`'s loop over the core's static
`_c64_tick`, which hands the cartridge the CPU's accesses to I/O1 and I/O2
after each tick, and the CPU port's output callback lays the cartridge's ROM
over the core's map after the core's own `_c64_cpu_port_out`. This leans on
the core's internals (those two static functions, `c64_t` and `m6502_t`
fields), so a core update has to check them; patching the core instead would
make every update reapply the patch. The same loop catches the CPU fetching
the KERNAL's `LOAD` (`$FFD5`, `$F49E`) for device 8, serves the file from the
inserted D64, and returns to the caller with `m6502.h`'s prefetch, in place
of the 1541 the core does not emulate. In the same way `go64_start` sets the
VIC's border positions for the power-on value of `$D011` and `$D016`: the
core sets them only when those registers are written, and a cartridge that
starts before the KERNAL sets up the VIC would get no border.
[Pinned C64 source](https://github.com/floooh/chips/tree/7ef8776f637a6424ac615da64de6b968b06de791)

The bundled firmware is the generic MEGA65 Open ROMs set, built directly from
source. The exact assembler revision is `dbddab48a1eaaeee41333178a8964aec23e84961`.
Each image carries the firmware's license notices and source archive.
[Firmware build and notices](firmware/open/README.md)

VICE `x64sc` is the stronger option for disk, freezer cartridges, and advanced
timing compatibility. Its libretro port expects a broader POSIX environment and
C++ runtime, and its normal source import embeds Commodore ROMs. The
`floooh/chips` core builds on the current KoraOS C library, accepts explicit
ROM buffers, and lets this pilot exercise BASIC, keyboard input, PCM, and
PRG loading using the existing userland APIs. [VICE libretro source](https://github.com/libretro/vice-libretro/tree/9dba3735d988a857a596cabcc0281ad20bcc90e4)
