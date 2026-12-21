# Design notes

## Goal and non-goals

CABI Lens makes the C implementation model visible. Its unit of exchange is a
**profile**: a deterministic JSON document describing what one compiler, libc
and kernel combination does for a fixed set of C constructs. Profiles are
compared across targets, not across time within one process.

The tool is not an ELF/ABI compliance checker (that is libabigail's domain),
not a C++ ABI dumper, and not a replacement for a compiler's own test suite. It
answers a narrower question that matters when porting C software: which
language-visible and runtime facts change when the same source is rebuilt for
another target?

## Pipeline

```text
  target compiler + libc + kernel
                |
                v
          probe (C11)  --runtime measurements-->  profile.v1 JSON
                                                     |
                    +--------------------------------+----------------+
                    |                                |                |
                    v                                v                v
             compare (pure)                   emit (C header)    matrix (table)
                    |
                    v
          text / JSON diff report
```

- **Probe.** Compiled as part of the target binary. It uses only standard C11
  plus POSIX.1-2008 (`sysconf`); there is no host-side assumption. Type facts
  use `sizeof`, `_Alignof`, `offsetof`, `<float.h>` and `__STDC_VERSION__`.
  Runtime facts use ordinary initialized objects and inspect their object
  representation through `unsigned char`, which is permitted by C11.
- **JSON engine.** An ordered tree, a strict parser and a writer. It rejects
  floating-point numbers, duplicate keys, invalid escapes, lone surrogates,
  embedded NUL, excessive nesting and trailing data. Objects preserve insertion
  order so output diffs are stable.
- **Compare engine.** Flattens both trees to scalar leaves, sorts by path and
  performs a merge-style comparison. `generator` is ignored. Missing leaves are
  real differences, which makes partially extended or inconsistent profiles
  visible instead of silently ignored.
- **Emit engine.** Reads a validated profile and writes a self-contained C11
  header of `_Static_assert`s. No generated code runs at program startup.
- **Matrix engine.** Extracts a fixed set of columns for a compact human table.

The engine has no global state (`probe.c` is the only target-specific
translation unit), so unit tests for the JSON, compare and emit logic are
portable and can run under emulation or natively on any target.

## What is measured, and why

| Group | Facts | Why it matters |
|---|---|---|
| `target` | architecture, OS, compiler, data model, pointer width, C standard | Context for interpreting everything else; never sufficient alone |
| `language` | byte order, plain-`int` bit-field signedness, packed bit-field bytes | Binary protocols, packed structs, bit manipulation |
| `types` | size/alignment/signedness of 25 types | Struct layout, arrays, integer promotions, FFI, `char` semantics |
| `floating` | radix, digits, exponent range, decimal digits, encoding label, raw bytes of `1.0` and `-2.0` | Varargs, FFI, exact rounding, serialization |
| `layouts` | `mixed`: `char,short,int,long,double,void*,long double`; `tail`: `char,long long,char`; offsets and field sizes | Padding and alignment rules in one view |
| `environment` | widths of `size_t`/`long`, `va_list`, `time_t`, `off_t`; page size; POSIX level; atomic lock-freedom and sizes | Syscall/API-related ABI, memory mapping, atomics, variadic calls |

### Determinism and hidden state

A profile must be reproducible on the same machine and compiler. The probe
therefore avoids pointers, timestamps, hostnames, addresses, environment
variables and compiler invocation paths. Target identity fields are intentional
context; the only runtime state that can change between runs on one host is
`page_size`, which is a deliberate measurement.

`long double` needs special care. On x87 it occupies a 16-byte slot but only
the first 10 bytes are significant; the padding can contain stack garbage even
after zero-initialization by a composite assignment. The probe records the first
10 bytes for `x87-extended80` and all bytes for IEEE/IBM formats. All other
types are represented without padding except the explicitly described struct
layouts.

### Why these two layouts?

`mixed` puts every alignment class next to a smaller preceding field, exposing
the offset of `long double` and pointer alignment. `tail` places a `long long`
between two `char`s, exposing both internal padding and tail padding. They are
deliberately not packed, because packed layout is compiler-extension territory;
the bit-field probe covers allocation direction separately.

### Why `_Atomic` sizes and lock-freedom?

Lock-freedom is a runtime property of the compiler's atomic implementation. A
program that assumes 64-bit atomics are always lock-free may silently take a
libatomic lock on another target. `_Atomic` object size also feeds both struct
layout and shared-memory protocols. This is a portability fact, not always an
ABI break, hence its classification below.

## Comparison policy

Paths are classified conservatively by prefix:

- `types.*` → **breaking**. A size, alignment or signedness change alters
  layout, address calculations, promotions or FFI.
- `floating.*` → **breaking**. Radix, precision, exponent range, encoding or raw
  bytes affect varargs, FFI and serialized values.
- `layouts.*` → **breaking**.
- `language.byte_order`, bit-field probes → **breaking**.
- `environment.va_list_*`, `time_t*`, `off_t*`, `atomic_size.*` → **breaking**.
- `environment.page_size`, `posix_version`, `atomic_lock_free.*` →
  **portability**: the ABI can remain valid while assumptions in the program
  need review.
- `target.*` → **info**.
- Any unknown fact → **portability**, so schema extensions never silently pass
  as harmless.

The default failure threshold is `breaking`. `--fail-on portability` and
`--fail-on info` are stricter; `--fail-on none` reports without failing. A
comparison of two targets with different endianness will report both byte order
and individual floating byte patterns; this is intentional, because consumers
of the raw profile may select either view.

## Generated contract semantics

The emitted header is a *compile-time* contract. It deliberately does not
attempt to check facts that C11 has no portable constant expression for:

- Byte order: could be approximated with compiler macros, but that would test
  the compiler's macro rather than the object representation.
- Raw `long double` bytes and bit-field allocation bytes: runtime objects.
- Page size: syscall-dependent.
- `time_t`/`off_t`: not included to keep the header dependency-light; a future
  optional include could add them.

The header asserts:

1. `sizeof` and `_Alignof` of every modeled type.
2. Signedness of `char`, `wchar_t`, signed integer types, `ptrdiff_t` and
   `intptr_t` via an `intmax_t` cast, plus enum signedness through
   `CABISCOPE_CONTRACT_ENUM_IS_SIGNED` and generated enums with the same
   enumerators.
3. Floating-point macros from `<float.h>`; the encoding label is printed as a
   comment.
4. Layout size, alignment and every field offset/size using generated
   `struct cabiscope_contract_layout_*` definitions.
5. `sizeof`/`_Alignof(va_list)`, `sizeof(_Atomic(T))` and the five
   `ATOMIC_*_LOCK_FREE` macros.

An enumerated type is compatible with an implementation-chosen integer type.
The probe and the generated header determine that type's signedness without
constructing an out-of-range enum value: `_Generic` selects on a valid enum
object, and an association for each standard signed/unsigned integer type
reports the signedness. An enum whose compatible type is an unexpected
extended integer type selects the `-1` default, which fails a static assertion
instead of being silently misreported. For example, GCC and Clang choose an
unsigned type for `enum_pos` with values `{0,1}` and a signed type for
`enum_neg` with `{-1,1}`.

Generated identifiers all use the `cabiscope_contract_` or
`CABISCOPE_CONTRACT_` prefix. The header is C11-only and says so with `#error`.

## Error handling and limits

- Allocation failure prints a diagnostic and exits `2`; the tool is short-lived
  and has no partially useful state to preserve.
- All parse and validation errors include a file name and, for JSON syntax, a
  line and column.
- Exit codes: `0` success/compatible, `1` comparison policy failure, `2` usage,
  I/O, parse or validation error.
- JSON nesting is limited to 64 levels. Profile files are data, not arbitrary
  documents; no floating-point JSON values are needed.
- Numeric parsing rejects overflow and non-integer numbers instead of coercing.
- The generated header is for embedding in C builds; it asserts rather than
  adapting at runtime.

## Testing strategy

1. **Unit tests for the JSON tree** (`tests/test_json.c`): ordered output,
   escaping, Unicode surrogate pairs, integer limits, replacement semantics,
   flattening, rejection of duplicate keys, floats, overlong input, deep nesting
   and malformed escapes.
2. **Unit tests for compare** (`tests/test_compare.c`): identical profiles,
   portability vs breaking vs info classification, missing leaves, type
   mismatches, `--ignore-environment` semantics, validation failures, text and
   JSON renderers. Tests parse synthetic profiles so they do not depend on the
   host ABI.
3. **End-to-end CLI tests** (`tests/run-tests.sh`): deterministic double probe,
   compare policies and exit codes, JSON output, stdin handling, matrix formats,
   invalid input diagnostics, strict generated-header compilation and a
   negative test that forces `-funsigned-char` and expects the header to fail.
4. **Sanitizers**: the full suite under ASan + UBSan with GCC and Clang.
5. **Cross-target checks**: `scripts/cross-check.sh` cross-compiles the tool and
   tests for multiple architectures, runs them under QEMU, and compiles each
   emitted header with the target compiler. This catches endianness assumptions
   in the tool itself.

The native test suite is intentionally independent of the host's ABI values; it
never hardcodes "long is 8 bytes" or "page size is 4096".
