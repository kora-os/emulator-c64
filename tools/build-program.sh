#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

if [[ $# -ne 3 ]]; then
    echo 'Usage: tools/build-program.sh KORAOS_SOURCE KORAOS_LIBC OUTPUT_DIR' >&2
    exit 2
fi
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
kernel=$(cd "$1" && pwd)
if ! rg -q '^int screen_watch_focus\(' "$kernel/user/libscreen/screen.h"; then
    echo 'The selected KoraOS revision lacks libscreen focus events (kernel PR #156).' >&2
    exit 1
fi
if [[ "$(uname -s)" == Darwin ]] && command -v brew >/dev/null; then
    llvm_bin=$(brew --prefix llvm)/bin
    if [[ -x "$llvm_bin/llvm-readelf" ]]; then
        export PATH="$llvm_bin:$PATH"
    fi
fi
libc=$(cd "$(dirname "$2")" && pwd)/$(basename "$2")
mkdir -p "$3"
out=$(cd "$3" && pwd)
cmake -S "$repo" -B "$out" -DCMAKE_TOOLCHAIN_FILE="$repo/cmake/koraos.cmake" \
    -DKORAOS_SOURCE="$kernel" -DKORAOS_LIBC="$libc"
cmake --build "$out" --parallel 4

llvm-readelf -h -l -d "$out/go64.elf" > "$out/readelf.txt"
rg -q 'Machine:\s+AArch64' "$out/readelf.txt"
rg -q 'FLAGS_1.*PIE' "$out/readelf.txt"
rg -q '\(RELA\)' "$out/readelf.txt"
if rg -q '\(NEEDED\)|^\s*INTERP\s' "$out/readelf.txt"; then
    echo 'go64 has an unexpected dynamic loader dependency' >&2
    exit 1
fi
