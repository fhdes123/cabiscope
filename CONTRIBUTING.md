# Contributing to CABI Lens

Bug reports, portability findings, new probes and generated-profile results are
welcome. The project is small enough that a focused patch plus a test is the
best way to get a change reviewed.

## Development workflow

```sh
make check
make sanitize
CC=clang make check
scripts/cross-check.sh results/cross
```

`make check` runs unit tests and the end-to-end CLI script. `make sanitize`
rebuilds with AddressSanitizer and UndefinedBehaviorSanitizer and runs the same
suite. Cross-checking requires the compilers and `qemu-user` listed in
`docs/matrix-qemu.md`; missing toolchains are skipped.

## Ground rules

- Language level is C11; the probe uses POSIX.1-2008 (`sysconf`). Do not add a
  third-party runtime dependency.
- Build without warnings under GCC and Clang with the flags in `Makefile`.
  There is no `-Werror` by default; CI treats warnings as failures.
- Use the wrappers in `src/util.c` for checked allocation, buffers and file I/O.
  Allocation failure is fatal (exit 2); recoverable input errors must return an
  error and exit 2 from the CLI.
- Keep error messages free of host-specific absolute paths unless the path came
  from the user's command line.
- Follow the existing C style: four spaces, declarations at block start, braces
  on the same line for functions and control flow, `CABI_*`/`cabi_*` prefixes.
- Do not modify generated example headers by hand; regenerate them with
  `cabiscope emit`.

## Adding or changing a probe

A probe must be deterministic, safe under ASan/UBSan, and meaningful across
compilers and OSes. Before adding one, answer:

1. Which C standard clause or implementation-defined choice does it observe?
2. Is the observed object initialized without reading indeterminate padding?
3. Can it be expressed as a constant expression for `emit`, or is it a
   `compare`-only runtime fact?
4. What is its impact class: breaking, portability or info?

Every new fact needs:

- an entry in `src/probe.c`;
- a matching property in `schema/profile-v1.schema.json`;
- impact/explanation handling in `src/compare.c`;
- a unit test or fixture that exercises the classification;
- a note in `docs/design.md` if it affects the schema or generated header.

Adding an optional field is backward compatible within schema v1. Changing the
meaning of an existing field, removing one, or changing an emitted assertion's
semantics requires a new `cabiscope.profile.vN` schema identifier. Do not
silently reinterpret existing profiles.

For a new x87-like format, ensure padding bytes are excluded or normalized;
otherwise profiles will differ between otherwise identical runs.

## Generated header changes

`emit` output is consumed by other projects. New assertions should be additive
where possible. All generated identifiers must stay under the
`cabiscope_contract_` / `CABISCOPE_CONTRACT_` prefix, and the header must remain
valid C11 when compiled with `-Wall -Wextra -Wpedantic -Werror`.

Include a positive compile test and, when a negative test is feasible, a test
that deliberately changes a compiler flag and expects compilation to fail.

## Native results from other machines

Profiles from real hardware are valuable. Send them through a pull request that
adds the JSON under `examples/profiles/<platform>/` and a row to the native
matrix, including:

- machine class or public host name (no personal data);
- OS and compiler version (already in the profile);
- exact build/run command;
- any caveat (emulator, unusual compiler flags, unstable host).

Please do not upload proprietary software, secrets, home directory paths or
large build trees. The profile format deliberately records only ABI facts.

## Commit and sign-off

Use a short imperative subject, for example `probe: record IBM double-double».
Explain the why in the body and name the target/compiler when a portability bug
motivated the change. Contributions are accepted under GPL-3.0-or-later. Add a
`Signed-off-by: Your Name <email>` line to certify the Developer Certificate of
Origin 1.1 (<https://developercertificate.org/>).

## Reporting bugs

Include the failing command, the two profiles (or a minimized JSON), compiler
and OS versions, and which of `cabiscope compare`, `emit` or `probe` was
involved. For build failures on a new platform, include the compiler banner and
the first error, not the whole build log.
