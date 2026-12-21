#!/bin/sh
# Cross-compile CABI Lens for a set of architectures and run it under QEMU
# user-mode emulation. This is a development aid, not a substitute for native
# testing on real hardware; native collection on the GCC Compile Farm is done
# with scripts/collect-farm.sh.
#
# Usage: scripts/cross-check.sh [OUTPUT_DIR]
set -eu

ROOT=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"

OUT=${1:-results/cross}
TMP=$(mktemp -d "${TMPDIR:-/tmp}/cabiscope-cross.XXXXXX")
trap 'rm -rf "$TMP"' EXIT HUP INT TERM

make -s cabiscope
mkdir -p "$OUT"
rm -f "$OUT"/*.json "$OUT"/matrix.md "$OUT"/matrix.csv

CROSS_CFLAGS="-std=c11 -D_POSIX_C_SOURCE=200809L -O2 -Isrc"

collect_one()
{
    name=$1
    cc=$2
    sysroot=$3
    if [ -n "$sysroot" ]; then
        if ! command -v "$cc" >/dev/null 2>&1 ||
            ! command -v "qemu-$name" >/dev/null 2>&1; then
            printf 'skip %-8s (compiler or qemu-user not installed)\n' "$name" >&2
            return 0
        fi
        runner="qemu-$name -L $sysroot"
    else
        cc=${CC:-cc}
        if ! command -v "$cc" >/dev/null 2>&1; then
            printf 'skip %-8s (native compiler not installed)\n' "$name" >&2
            return 0
        fi
        runner=
    fi

    printf 'build %-8s with %s\n' "$name" "$cc" >&2
    # shellcheck disable=SC2086
    $cc $CROSS_CFLAGS src/util.c src/json.c src/probe.c src/compare.c \
        src/emit.c src/matrix.c src/main.c -o "$TMP/cabiscope-$name"
    # shellcheck disable=SC2086
    $runner "$TMP/cabiscope-$name" probe -o "$OUT/$name.json"
    # shellcheck disable=SC2086
    $runner "$TMP/cabiscope-$name" emit "$OUT/$name.json" \
        >"$TMP/contract-$name.h"
    printf '#include "contract-%s.h"\nint main(void) { return 0; }\n' "$name" \
        >"$TMP/use-$name.c"
    # The emitted header must compile with the same target compiler.
    # shellcheck disable=SC2086
    $cc -std=c11 -Wall -Wextra -Wpedantic -Werror -I"$TMP" \
        "$TMP/use-$name.c" -o "$TMP/use-$name"

    # The comparison engine is endian-neutral; exercise it on this target too.
    # shellcheck disable=SC2086
    $cc $CROSS_CFLAGS tests/test_compare.c src/compare.c src/json.c src/util.c \
        -o "$TMP/test_compare-$name"
    # shellcheck disable=SC2086
    $runner "$TMP/test_compare-$name" >/dev/null
}

collect_one x86_64 "${CC:-cc}" ""
collect_one aarch64 aarch64-linux-gnu-gcc /usr/aarch64-linux-gnu
collect_one ppc64le powerpc64le-linux-gnu-gcc /usr/powerpc64le-linux-gnu
collect_one ppc64 powerpc64-linux-gnu-gcc /usr/powerpc64-linux-gnu
collect_one s390x s390x-linux-gnu-gcc /usr/s390x-linux-gnu
collect_one riscv64 riscv64-linux-gnu-gcc /usr/riscv64-linux-gnu
collect_one sparc64 sparc64-linux-gnu-gcc /usr/sparc64-linux-gnu
collect_one mips64 mips64-linux-gnuabi64-gcc /usr/mips64-linux-gnuabi64

set -- "$OUT"/*.json
if [ ! -e "$1" ]; then
    echo "cross-check: no profiles collected" >&2
    exit 1
fi
./cabiscope matrix "$@" >"$OUT/matrix.md"
./cabiscope matrix --format csv "$@" >"$OUT/matrix.csv"
cat "$OUT/matrix.md"
