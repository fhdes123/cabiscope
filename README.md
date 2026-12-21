# CABI Lens

CABI Lens is a small, dependency-free C11 toolkit for measuring, comparing and
enforcing **source-level C ABI contracts** across compilers, operating systems
and CPU architectures. It answers questions that a cross compiler alone cannot:
what does this target's compiler and C library actually do with `long double`,
`va_list`, enums, bit-fields, struct padding, atomics and page granularity?

The project is licensed under **GPL-3.0-or-later** and is at version
**0.1.0**. It builds with GCC or Clang on POSIX systems; it has no third-party
runtime or build dependencies.

```sh
make check
./cabiscope probe -o host.json
./cabiscope compare baseline.json host.json
./cabiscope emit baseline.json > cabiscope_contract.h
./cabiscope matrix a.json b.json c.json
```

## Why this needs real, diverse machines

CABI Lens was written for portability work where emulation is not enough. A
cross compiler plus QEMU is excellent for development, but it does not exercise
the native compiler, libc, kernel or OS on a POWER9, s390x, SPARC64, AIX,
Solaris, Hurd or FreeBSD host. Those environments differ in exactly the places
this tool measures.

A development snapshot collected with cross compilers and QEMU user-mode shows
eight Linux targets already disagreeing:

| Architecture | Endian | `long double` | `char` | `va_list` | Page size |
|---|---|---|---|---|---:|
| x86_64 | little | 16 B, x87 extended | signed | 24 B | 4096 |
| aarch64 | little | 16 B, IEEE binary128 | unsigned | 32 B | 4096 |
| ppc64le | little | 16 B, IBM double-double | unsigned | 8 B | 4096 |
| ppc64 | big | 16 B, IBM double-double | unsigned | 8 B | 4096 |
| s390x | big | 16 B, IEEE binary128 | unsigned | 32 B | 4096 |
| riscv64 | little | 16 B, IEEE binary128 | unsigned | 8 B | 4096 |
| sparc64 | big | 16 B, IEEE binary128 | signed | 8 B | 8192 |
| mips64 | big | 16 B, IEEE binary128 | signed | 8 B | 4096 |

These numbers are **emulated development data, not farm results**. The full
matrix and caveats are in [docs/matrix-qemu.md](docs/matrix-qemu.md), with raw
profiles in [examples/profiles/qemu](examples/profiles/qemu).

The native plan is concrete: the farm has POWER9 VMs that vary endianness and
page size independently across closely related systems (`cfarm433`–`cfarm440`),
plus s390x (`cfarm191`/`192`), SPARC64 (`cfarm202`), MIPS64 (`cfarm230`/`231`),
AIX (`cfarm119`), Solaris (`cfarm210`/`211`/`216`), GNU/Hurd
(`cfarm431`/`432`) and several BSDs. See [docs/farm-plan.md](docs/farm-plan.md)
for the specific machines, hypotheses, commands and resource limits.

## What it does

### 1. `probe` — collect a deterministic ABI profile

```sh
./cabiscope probe                 # pretty JSON on stdout
./cabiscope probe --compact -o host.json
```

Every fact is measured by code compiled for the target and run on the target:

- **Types**: size, alignment and signedness for 25 integer, floating, pointer,
  `size_t`, `wchar_t`, enum and `max_align_t` types.
- **Floating point**: radix, mantissa digits, exponent range, decimal digits,
  and the exact byte patterns of `1.0` and `-2.0` for `float`, `double` and
  `long double` (10 significant bytes for x87, whose remaining slot bytes are
  padding).
- **Language representation**: byte order, plain-`int` bit-field signedness,
  and a packed bit-field probe that reveals allocation direction.
- **Struct layout**: sizes, alignments, field offsets and field sizes for two
  deliberately padding-heavy sample structs.
- **Environment**: pointer/size_t/long widths, `va_list`, `time_t`, `off_t`,
  page size, POSIX level, atomic lock-freedom per type, and `_Atomic` sizes.

Output is deterministic for a given compiler invocation: two runs are
byte-identical. The schema is documented in
[schema/profile-v1.schema.json](schema/profile-v1.schema.json).

### 2. `compare` — classify ABI differences

```sh
./cabiscope compare old.json new.json
./cabiscope compare --format json --fail-on portability old.json new.json
./cabiscope compare --ignore-environment baseline.json candidate.json
```

Each difference is classified as:

- **breaking** — can change object layout, calling conventions, varargs/FFI,
  binary data or scalar semantics (default failure threshold);
- **portability** — valid ABI, but code must adapt (page size, POSIX level,
  atomic lock-freedom, unknown future facts);
- **info** — target metadata only.

The report explains *why* a change matters and exits `1` when the chosen policy
is violated, making it usable in CI. `--ignore-environment` compares only the
compile-time ABI model.

### 3. `emit` — turn a profile into compile-time assertions

```sh
./cabiscope emit verified-profile.json > cabiscope_contract.h
cc -std=c11 app.c -o app
```

The generated header checks, with `_Static_assert`:

- sizes and alignments of all modeled types;
- signedness of `char`, `wchar_t`, signed integer types and enum compatible types;
- `FLT_RADIX`, `FLT_*`, `DBL_*` and `LDBL_*` characteristics;
- offsets, sizes and alignment of the two sample layouts;
- `va_list` size/alignment, `_Atomic` sizes and lock-freedom macros.

A representative failure looks like:

```text
cabiscope_contract.h:38:1: error: static assertion failed:
  "CABI Lens contract: signedness of char"
```

Build with `-funsigned-char` on a target whose profile says `char` is signed
and the header rejects it. Facts that cannot be expressed as C11 constant
expressions — byte order, raw floating-point bytes, bit-field probes, page size,
`time_t`/`off_t` widths — are left to `compare`; this boundary is stated in
the header and in [docs/design.md](docs/design.md).

### 4. `matrix` — summarize many targets

```sh
./cabiscope matrix profiles/*.json
./cabiscope matrix --format csv profiles/*.json
```

Markdown and CSV tables summarize architecture, OS, data model, byte order,
pointer width, `long double`, `char` signedness, `va_list`, page size and
64-bit atomic lock-freedom. The markdown table is ready to paste into a porting
report or release note.

## Collecting on the GCC Compile Farm and other hosts

After obtaining access, one command per host collects a native profile:

```sh
scripts/collect-farm.sh cfarm435 cfarm191 cfarm202
```

The script sends only project sources, builds in a temporary directory under
the remote `/tmp`, runs `probe`, generates a C11 contract header, compiles and
runs a tiny consumer of that header with `-Werror`, retrieves JSON, and deletes
the remote directory. It does not install packages, write to your home
directory, leave cron jobs or keep a daemon running. Host aliases from
`~/.ssh/config` handle non-standard ports and usernames.

For a quick native check without logs, build and run the two JSON commands
manually:

```sh
ssh cfarm435
# on the remote host:
git clone <repository-url> cabiscope && cd cabiscope
sh build.sh cc ./cabiscope
./cabiscope probe > ~/cabiscope-cfarm435.json
```

`build.sh` avoids a dependency on GNU make, which matters on BSD and AIX
machines. The farm is a shared resource: use one process for this short build,
clean up `/tmp`, and copy results back instead of leaving files behind.

## Validation

```sh
make check        # unit tests + end-to-end CLI checks + negative compile test
make sanitize     # AddressSanitizer + UndefinedBehaviorSanitizer, full suite
scripts/cross-check.sh results/cross
```

Current validation state at 0.1.0:

- GCC 13 and Clang 18 builds are warning-free under `-Wall -Wextra -Wpedantic
  -Wconversion -Wshadow` and stricter flags; the full suite passes under both.
- ASan + UBSan runs clean with GCC and Clang.
- The comparison engine passes its tests when cross-compiled and run under QEMU
  for aarch64, s390x, ppc64 and sparc64.
- Generated contract headers compile with `-Werror` for x86_64, aarch64,
  ppc64le, ppc64, s390x, riscv64, sparc64 and mips64 under their target
  compilers.
- gcov line coverage of the six engine modules is about 83% (excluding the CLI
  file); most uncovered lines are allocation-failure and defensive error paths.

Cross-checking under QEMU is a development aid and is deliberately *not*
counted as native portability evidence.

## Limitations

- The contract covers the C ABI model, not C++ name mangling, exceptions,
  calling-convention details, DWARF or executable object layouts.
- Profiles are integer/string/boolean JSON by design; the JSON reader rejects
  floating-point numbers, duplicate keys and non-integer numbers.
- `emit` enforces compile-time facts only. `compare` covers runtime-measured
  facts and is the authority for byte order, raw byte patterns, bit-fields,
  page size and OS scalar widths.
- Page size and POSIX level are runtime properties; cross-compiling one binary
  is not equivalent to running the probe on the target.
- The probe targets C11 on POSIX systems. Windows builds are unverified; MSVC
  is not supported because it does not provide the required C11 atomics.
- `long double` padding bytes are excluded for x87 by inspecting only the 10
  significant bytes. Other encodings use all 16 bytes.

## Repository layout

```text
src/                 probe, JSON tree/parser, compare, emit, matrix, CLI
tests/               unit tests, CLI integration script, strict-compile checks
scripts/             collect-farm.sh, cross-check.sh
docs/                design notes, farm plan, QEMU matrix, man page
schema/              profile-v1 JSON Schema
examples/profiles/   development profiles collected under QEMU
build.sh             dependency-free build for non-GNU make environments
```

## Contributing, security and license

See [CONTRIBUTING.md](CONTRIBUTING.md) and [SECURITY.md](SECURITY.md). New
probes must be deterministic, use no undefined behavior as a measurement
technique, and come with a schema-compatible fixture or test. Schema changes
that alter meaning require a new `cabiscope.profile.vN` identifier.

CABI Lens is free software: you can redistribute it and/or modify it under the
terms of the GNU General Public License as published by the Free Software
Foundation, either version 3 of the License, or (at your option) any later
version. See [COPYING](COPYING).
