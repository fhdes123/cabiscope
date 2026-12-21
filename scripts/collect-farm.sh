#!/bin/sh
# Collect native ABI profiles from SSH-accessible machines (for example GCC
# Compile Farm hosts after your account is approved).
#
# Each argument is an ssh destination, e.g. cfarm435, user@cfarm191, or a
# Host alias from ~/.ssh/config. The script uploads a source tarball to a
# temporary directory under /tmp, builds with the remote C compiler, runs
# `cabiscope probe`, generates and compiles a tiny C11 contract header, copies
# the JSON back, and removes the remote directory.
# It does not install anything, write to your remote home, or leave cron jobs.
#
# Usage: scripts/collect-farm.sh [--src DIR] [--out DIR] [--] HOST...
set -eu

ROOT=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
SRC=$ROOT
OUT=$ROOT/results/farm

while [ $# -gt 0 ]; do
    case $1 in
    --src)
        [ $# -ge 2 ] || { echo "collect-farm: --src needs a directory" >&2; exit 2; }
        SRC=$2
        shift 2
        ;;
    --out)
        [ $# -ge 2 ] || { echo "collect-farm: --out needs a directory" >&2; exit 2; }
        OUT=$2
        shift 2
        ;;
    --help|-h)
        sed -n '2,15p' "$0" | sed 's/^# \{0,1\}//'
        exit 0
        ;;
    --)
        shift
        break
        ;;
    -*)
        echo "collect-farm: unknown option '$1'" >&2
        exit 2
        ;;
    *)
        break
        ;;
    esac
done

if [ $# -eq 0 ]; then
    echo "collect-farm: no hosts given (try --help)" >&2
    exit 2
fi

SRC=$(CDPATH='' cd -- "$SRC" && pwd)
mkdir -p "$OUT"
OUT=$(CDPATH='' cd -- "$OUT" && pwd)
case $OUT in
"$SRC"/results/*) ;;
"$SRC"/*)
    echo "collect-farm: --out inside the source tree must be under results/" >&2
    exit 2
    ;;
esac

[ -x "$ROOT/cabiscope" ] || make -s -C "$ROOT" cabiscope

TMP=$(mktemp -d "${TMPDIR:-/tmp}/cabiscope-farm.XXXXXX")
trap 'rm -rf "$TMP"' EXIT HUP INT TERM

# Only the project files are sent. Never upload local results or build output.
tar -czf "$TMP/src.tar.gz" -C "$SRC" \
    --exclude='.git' --exclude='build' --exclude='results' \
    --exclude='cabiscope' --exclude='*.o' --exclude='*.d' .

# shellcheck disable=SC2016 # expanded on the remote host
REMOTE_CMD='set -eu
d=$(mktemp -d "${TMPDIR:-/tmp}/cabiscope.XXXXXX")
trap "rm -rf \"\$d\"" EXIT HUP INT TERM
tar -xzf - -C "$d"
cd "$d"
if command -v cc >/dev/null 2>&1; then c=cc
elif command -v gcc >/dev/null 2>&1; then c=gcc
elif command -v clang >/dev/null 2>&1; then c=clang
else echo "no C compiler found" >&2; exit 127; fi
sh build.sh "$c" ./cabiscope >&2
./cabiscope probe -o profile.json
./cabiscope emit profile.json > contract.h
printf "#include \"contract.h\"\nint main(void) { return 0; }\n" > contract_test.c
"$c" -std=c11 -Wall -Wextra -Wpedantic -Werror contract_test.c -o contract_test >&2
./contract_test
cat profile.json'

status=0
collected=
for host in "$@"; do
    label=${host##*@}
    label=${label%%:*}
    label=$(printf '%s' "$label" | tr -c 'A-Za-z0-9_.-' '_')
    json="$OUT/$label.json"
    log="$OUT/$label.log"
    rm -f "$json"
    printf 'collect %-28s ' "$host"
    # shellcheck disable=SC2029 # variables inside REMOTE_CMD belong to the remote shell
    if ssh "$host" "$REMOTE_CMD" <"$TMP/src.tar.gz" >"$json" 2>"$log"; then
        if "$ROOT/cabiscope" matrix --format csv "$json" >/dev/null 2>&1; then
            echo "ok"
            collected="$collected $json"
        else
            echo "FAILED (invalid profile; see $log)"
            rm -f "$json"
            status=1
        fi
    else
        echo "FAILED (see $log)"
        rm -f "$json"
        status=1
    fi
done

if [ -n "$collected" ]; then
    # shellcheck disable=SC2086
    "$ROOT/cabiscope" matrix $collected >"$OUT/matrix.md"
    # shellcheck disable=SC2086
    "$ROOT/cabiscope" matrix --format csv $collected >"$OUT/matrix.csv"
    echo
    cat "$OUT/matrix.md"
    echo
    echo "profiles: $OUT"
else
    echo "collect-farm: no profiles were collected" >&2
    exit 1
fi
exit "$status"
