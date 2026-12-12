#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Builds go64 and a KoraOS volume with it, on the userfs of a kora checkout
# (kora-os/kora, with its submodules): kora's ./build.sh --userfs-only makes
# KORA/build/userfs. --smoke adds the test programs and runs the QEMU smoke
# test, on kora's harness (tests/run-qemu-smoke.py); --run boots it in QEMU.
set -euo pipefail

if [[ $# -lt 2 || $# -gt 3 || ( $# -eq 3 && $3 != --smoke && $3 != --run ) ]]; then
    echo 'Usage: tools/build-port.sh KORA OUTPUT_DIR [--smoke|--run]' >&2
    exit 2
fi
repo=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
kora=$(cd "$1" && pwd)
kernel="$kora/kernel"
userfs="$kora/build/userfs"
[[ -x $kernel/build.sh ]] || { echo "build-port.sh: $kora is not a kora checkout with its submodules" >&2; exit 2; }
[[ -f $userfs/koraos.img ]] || { echo "build-port.sh: no $userfs/koraos.img: run ./build.sh --userfs-only in $kora" >&2; exit 2; }
mkdir -p "$2"
out=$(cd "$2" && pwd)

"$kernel/build.sh" --target qemu_virt --build-dir "$out/kernel" --userfs-dir "$userfs"
"$repo/tools/build-program.sh" "$kernel" "$out/elf"

fixture_args=()
if [[ ${3:-} == --smoke ]]; then
    python3 "$repo/tests/fixtures.py" "$out/fixtures"
    fixture_args=(--fixtures "$out/fixtures")
fi
image="$out/image/koraos.img"
python3 "$repo/tools/install_image.py" "$userfs/koraos.img" "$out/elf/go64.elf" \
    "$image" "${fixture_args[@]}"
case ${3:-} in
    --smoke)
        python3 "$repo/tests/qemu_smoke.py" --source "$kora" \
            --kernel "$out/kernel/debug/qemu_virt/kernel.img" --image "$image" --out "$out/qemu"
        ;;
    --run)
        KORA_QEMU_FB=1 KORA_QEMU_DISK="$image" KORA_QEMU_DISK_READONLY=on \
            exec "$kernel/run-qemu.sh" --target qemu_virt --build-dir "$out/kernel"
        ;;
esac
