# Source and firmware provenance

`vendor/chips` contains the unmodified C64 core and its header dependencies
from `floooh/chips` commit `7ef8776f637a6424ac615da64de6b968b06de791`.
The original zlib/libpng license accompanies the headers, and `SHA256SUMS`
records every imported file. KoraOS integration lives in `src/` and `tools/`.
[Pinned C64 source](https://github.com/floooh/chips/tree/7ef8776f637a6424ac615da64de6b968b06de791)

The bundled firmware is the generic MEGA65 Open ROMs set, built directly from
source. The exact assembler revision is `dbddab48a1eaaeee41333178a8964aec23e84961`.
Each image carries the firmware's license notices and source archive.
[Firmware build and notices](firmware/open/README.md)

VICE `x64sc` is the stronger option for disk, cartridge, and advanced timing
compatibility. Its libretro port expects a broader POSIX environment and
C++ runtime, and its normal source import embeds Commodore ROMs. The
`floooh/chips` core builds on the current KoraOS C library, accepts explicit
ROM buffers, and lets this pilot exercise BASIC, keyboard input, PCM, and
PRG loading using the existing userland APIs. [VICE libretro source](https://github.com/libretro/vice-libretro/tree/9dba3735d988a857a596cabcc0281ad20bcc90e4)
