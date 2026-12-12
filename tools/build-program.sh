#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

# KORAOS_LIBC, from the time before the kernel's SDK, is accepted and ignored:
# the SDK builds the libc it links.
if [[ $# -ne 2 && $# -ne 3 ]]; then
    echo 'Usage: tools/build-program.sh KORAOS_KERNEL OUTPUT_DIR' >&2
    exit 2
fi
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
kernel=$(cd "$1" && pwd)
if [[ ! -f "$kernel/cmake/koraos-sdk.cmake" ]]; then
    echo 'The selected KoraOS kernel has no SDK (cmake/koraos-sdk.cmake).' >&2
    exit 1
fi
if [[ "$(uname -s)" == Darwin ]] && command -v brew >/dev/null; then
    llvm_bin=$(brew --prefix llvm)/bin
    if [[ -x "$llvm_bin/llvm-readelf" ]]; then
        export PATH="$llvm_bin:$PATH"
    fi
fi
mkdir -p "${!#}"
out=$(cd "${!#}" && pwd)
cmake -S "$repo" -B "$out" -DCMAKE_TOOLCHAIN_FILE="$repo/cmake/koraos.cmake" \
    -DKORAOS_KERNEL="$kernel"
cmake --build "$out" --parallel 4

llvm-readelf -h -l -d "$out/go64.elf" > "$out/readelf.txt"
rg -q 'Machine:\s+AArch64' "$out/readelf.txt"
rg -q 'FLAGS_1.*PIE' "$out/readelf.txt"
rg -q '\(RELA\)' "$out/readelf.txt"
if rg -q '\(NEEDED\)|^\s*INTERP\s' "$out/readelf.txt"; then
    echo 'go64 has an unexpected dynamic loader dependency' >&2
    exit 1
fi
