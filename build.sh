#!/bin/sh
# Portable build without make(1), for BSD, AIX, Solaris and other farm hosts.
# Usage: sh build.sh [compiler] [output]
set -eu

CC=${1:-${CC:-cc}}
OUT=${2:-cabiscope}

"$CC" -std=c11 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Isrc \
    src/util.c src/json.c src/probe.c src/compare.c src/emit.c \
    src/matrix.c src/main.c -o "$OUT"
printf 'built %s with %s\n' "$OUT" "$CC" >&2
