# MEGA65 Open ROMs for Commodore 64

This directory contains the generic Open ROMs BASIC, KERNAL, and CHARGEN built
from MEGA65 Open ROMs revision `ad178dbe4d48cd6a317737a8e0e7e662f7e33d32`.
The corresponding source and pinned ACME assembler are in `source.tar.gz`.
The upstream notices are in [LICENSE](LICENSE), [COPYING](COPYING), and
[COPYING.LESSER](COPYING.LESSER). The Open ROMs code is LGPL-3.0-or-later,
with separately attributed MIT-licensed BASIC material as noted upstream.
[Open ROMs source](https://github.com/MEGA65/open-roms/tree/ad178dbe4d48cd6a317737a8e0e7e662f7e33d32)

To rebuild, extract the archive into an empty directory on a host with Make,
a C and C++ compiler, and libpng development headers. Run the targets below
and compare the resulting files to [SHA256SUMS](SHA256SUMS).

```sh
tar -xzf /path/to/source.tar.gz
make build/basic_generic.rom build/kernal_generic.rom build/chargen_openroms.rom \
  'CXX=c++ -include sstream'
```

On an Apple Silicon Mac with Homebrew libpng, also pass
`'CC=clang -I/opt/homebrew/opt/libpng/include -L/opt/homebrew/opt/libpng/lib'`.
The resulting `basic_generic.rom`, `kernal_generic.rom`, and
`chargen_openroms.rom` are installed as `basic.rom`, `kernal.rom`, and
`chargen.rom`. Use the generic BASIC and KERNAL as a matched pair.
