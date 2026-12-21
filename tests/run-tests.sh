#!/bin/sh
# End-to-end CLI checks. Runs from the repository root via `make check`.
set -eu

ROOT=$(CDPATH='' cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"

TMP=$(mktemp -d "${TMPDIR:-/tmp}/cabiscope-test.XXXXXX")
trap 'rm -rf "$TMP"' EXIT HUP INT TERM
CC=${CC:-cc}

fail()
{
    printf 'test_cli: FAIL: %s\n' "$*" >&2
    exit 1
}

expect_failure()
{
    if "$@" >"$TMP/expected-failure.out" 2>"$TMP/expected-failure.err"; then
        fail "expected failure: $*"
    fi
}

[ -x ./cabiscope ] || fail "cabiscope binary is missing"

./cabiscope version | grep -q '^cabiscope 0\.1\.0 '
./cabiscope help | grep -q 'cabiscope compare'

# Deterministic local collection.
./cabiscope probe -o "$TMP/p1.json"
./cabiscope probe -o "$TMP/p2.json"
./cabiscope probe --compact -o "$TMP/compact.json"
[ "$(wc -l <"$TMP/compact.json" | tr -d ' ')" = "1" ] ||
    fail "compact output must be one line"
cmp "$TMP/p1.json" "$TMP/p2.json" || fail "probe output is not deterministic"
grep -q '"schema": "cabiscope.profile.v1"' "$TMP/p1.json"
grep -q '"byte_order":' "$TMP/p1.json"
grep -q '"bitfield_probe_hex":' "$TMP/p1.json"
grep -q '"encoding":' "$TMP/p1.json"
grep -q '"atomic_lock_free":' "$TMP/p1.json"

# Identical profiles.
./cabiscope compare "$TMP/p1.json" "$TMP/p2.json" >"$TMP/same.txt"
grep -q 'No differences found' "$TMP/same.txt"
grep -q 'Verdict: COMPATIBLE' "$TMP/same.txt"
./cabiscope compare --format=json "$TMP/p1.json" "$TMP/p2.json" >"$TMP/same.json"
grep -q '"compatible": true' "$TMP/same.json"

# A page-size-only difference is a portability finding, not an ABI break.
PAGE=$(sed -n 's/.*"page_size": \([0-9][0-9]*\).*/\1/p' "$TMP/p1.json" | head -n 1)
[ -n "$PAGE" ] || fail "page_size missing from profile"
if [ "$PAGE" = "65536" ]; then NEWPAGE=4096; else NEWPAGE=65536; fi
sed "s/\"page_size\": $PAGE/\"page_size\": $NEWPAGE/" "$TMP/p1.json" >"$TMP/page.json"
./cabiscope compare "$TMP/p1.json" "$TMP/page.json" >"$TMP/page.txt" ||
    fail "portability difference must not fail the default policy"
grep -q '\[portability\] environment.page_size' "$TMP/page.txt"

set +e
./cabiscope compare --fail-on portability "$TMP/p1.json" "$TMP/page.json" \
    >"$TMP/page-fail.txt"
STATUS=$?
set -e
[ "$STATUS" -eq 1 ] || fail "--fail-on portability should exit 1, got $STATUS"
grep -q 'Verdict: INCOMPATIBLE' "$TMP/page-fail.txt"

set +e
./cabiscope compare --fail-on=portability --format json "$TMP/p1.json" \
    "$TMP/page.json" >"$TMP/page.json.out"
STATUS=$?
set -e
[ "$STATUS" -eq 1 ] || fail "JSON comparison should exit 1, got $STATUS"
grep -q '"compatible": false' "$TMP/page.json.out"
grep -q '"portability": 1' "$TMP/page.json.out"

./cabiscope compare --ignore-environment "$TMP/p1.json" "$TMP/page.json" \
    >"$TMP/page-ignored.txt"
grep -q 'No differences found' "$TMP/page-ignored.txt"

# Invalid inputs fail cleanly with diagnostics.
sed 's/cabiscope\.profile\.v1/unknown.v9/' "$TMP/p1.json" >"$TMP/bad-schema.json"
expect_failure ./cabiscope compare "$TMP/p1.json" "$TMP/bad-schema.json"
grep -q 'schema' "$TMP/expected-failure.err"
printf '{"schema":' >"$TMP/truncated.json"
expect_failure ./cabiscope emit "$TMP/truncated.json"
grep -q 'line ' "$TMP/expected-failure.err"

# Emitted header compiles under a strict C11 setup.
./cabiscope emit "$TMP/p1.json" >"$TMP/contract.h"
cat >"$TMP/use_contract.c" <<'EOF'
#include "contract.h"
int main(void)
{
    return 0;
}
EOF
"$CC" -std=c11 -Wall -Wextra -Wpedantic -Werror -I"$TMP" \
    "$TMP/use_contract.c" -o "$TMP/contract-check"
"$TMP/contract-check"

# If plain char is signed in this profile, forcing unsigned char must trip
# the generated assertion. This also validates the negative path.
CHAR_SIGNED=$(awk '/^    "char": \{$/ { found=1; next }
    found && /"signed":/ { gsub(",", "", $2); print $2; exit }' "$TMP/p1.json")
if [ "$CHAR_SIGNED" = "true" ]; then
    if "$CC" -std=c11 -funsigned-char -I"$TMP" "$TMP/use_contract.c" \
        -o "$TMP/contract-negative" 2>"$TMP/negative.err"; then
        fail "contract header accepted -funsigned-char"
    fi
    grep -q 'signedness of char' "$TMP/negative.err"
fi

# Flipping the recorded enum_pos signedness must make the generated enum
# assertion fail. This also exercises the _Generic enum check on the host.
if sed -n '/^    "enum_pos": {/,/^    }/ s/.*"signed": \(true\).*/\1/p' \
    "$TMP/p1.json" | grep -q true; then
    ENUM_CURRENT=true
    ENUM_WRONG=false
else
    ENUM_CURRENT=false
    ENUM_WRONG=true
fi
sed "/^    \"enum_pos\": {/,/^    }/ s/\"signed\": $ENUM_CURRENT/\"signed\": $ENUM_WRONG/" \
    "$TMP/p1.json" >"$TMP/bad-enum.json"
./cabiscope emit "$TMP/bad-enum.json" >"$TMP/bad-enum-contract.h"
cat >"$TMP/use_bad_enum.c" <<'EOF'
#include "bad-enum-contract.h"
int main(void)
{
    return 0;
}
EOF
if "$CC" -std=c11 -I"$TMP" "$TMP/use_bad_enum.c" \
    -o "$TMP/bad-enum-check" 2>"$TMP/bad-enum.err"; then
    fail "contract header accepted the wrong enum_pos signedness"
fi
grep -q 'signedness of enum_pos' "$TMP/bad-enum.err"

# Reading from stdin and the '-' alias.
./cabiscope emit - <"$TMP/p1.json" >"$TMP/contract-stdin.h"
cmp "$TMP/contract.h" "$TMP/contract-stdin.h" || fail "stdin emit differs"
cp "$TMP/p1.json" "$TMP/stdin-copy.json"
./cabiscope compare "$TMP/p1.json" - <"$TMP/stdin-copy.json" \
    >"$TMP/stdin-compare.txt"
grep -q 'No differences found' "$TMP/stdin-compare.txt"

# Matrix output, both formats.
./cabiscope matrix "$TMP/p1.json" "$TMP/p2.json" >"$TMP/matrix.md"
grep -q '^| Profile | Architecture |' "$TMP/matrix.md"
ARCH=$(sed -n 's/.*"architecture": "\([^"]*\)".*/\1/p' "$TMP/p1.json" | head -n 1)
[ -n "$ARCH" ] || fail "architecture missing from profile"
grep -Fq "| $ARCH |" "$TMP/matrix.md" || fail "matrix lacks architecture $ARCH"
./cabiscope matrix --format csv "$TMP/p1.json" >"$TMP/matrix.csv"
head -n 1 "$TMP/matrix.csv" | grep -q '^"profile","architecture","os"'
[ "$(wc -l <"$TMP/matrix.csv" | tr -d ' ')" = "2" ] || fail "CSV row count"

# Usage errors.
expect_failure ./cabiscope
expect_failure ./cabiscope no-such-command
expect_failure ./cabiscope emit
expect_failure ./cabiscope emit "$TMP/p1.json" extra
expect_failure ./cabiscope probe --no-such-option
expect_failure ./cabiscope compare only-one.json
expect_failure ./cabiscope compare --fail-on nonsense "$TMP/p1.json" "$TMP/p1.json"
expect_failure ./cabiscope matrix --format xml "$TMP/p1.json"

printf 'test_cli: ok\n'
