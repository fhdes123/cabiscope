# Changelog

All notable changes are documented here. The profile schema identifier is part
of the public interface.

## Unreleased

- `scripts/collect-farm.sh` now also generates, compiles and runs a C11
  contract header on each remote host before returning the JSON profile.
- Corrected the farm plan's secondary host list against the live machine table;
  unreachable or reassigned hosts are no longer listed as current targets.
- Tests now capture the comparison text through standard `tmpfile()` instead of
  POSIX `open_memstream()`, fixing the macOS CI build.
- Pinned the QEMU cross-check job to Ubuntu 24.04 so the documented package set
  remains installable.
- The CLI self-test now reads the target architecture from the profile instead
  of assuming x86_64, so the macOS arm64 runner is checked correctly.
- CI installs the cross libc development headers explicitly; the compiler
  metapackages only recommend them, which broke cross-compilation under
  `--no-install-recommends`.
- Enum signedness probing and the generated enum contract now use C11
  `_Generic` on valid enumerators instead of converting an out-of-range value
  to an enum type. The sanitizer target also enables `-fsanitize=enum`.

## 0.1.0 - 2026-12-21

Initial public release.

- `cabiscope probe`: deterministic C11/POSIX native ABI collector covering 25
  types, three floating-point formats, bit-field behaviour, two sample struct
  layouts, `va_list`, OS scalar widths, page size, POSIX level and atomic
  properties.
- `cabiscope compare`: text and JSON reports with breaking / portability / info
  classification, configurable failure policy and environment filtering.
- `cabiscope emit`: generate a C11 contract header with `_Static_assert` checks
  for sizes, alignments, selected signedness, `<float.h>` characteristics,
  checked layouts, `va_list` and atomic properties.
- `cabiscope matrix`: Markdown and CSV summaries across multiple profiles.
- Strict, dependency-free JSON parser/writer with line/column diagnostics and
  explicit rejection of floats, duplicate keys and malformed Unicode escapes.
- JSON Schema for `cabiscope.profile.v1`.
- `build.sh` for systems without GNU make; `scripts/collect-farm.sh` for
  temporary-directory collection over SSH; `scripts/cross-check.sh` for
  cross-compiler/QEMU development checks.
- Unit, CLI, sanitizer, negative compile and eight-target QEMU cross-checks.
- Documentation: design notes, manual page, and a native GCC Compile Farm
  verification plan with controlled POWER9 endianness/page-size experiments.
