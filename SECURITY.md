# Security policy

CABI Lens is an offline command-line tool. It does not open network
connections, execute data from a profile, or load plugins. The attack surface is
therefore limited to parsing untrusted JSON profiles and generating C text.

## Supported versions

Security fixes are applied to the latest release on the default branch. At the
time of writing that is `0.1.x`.

## Reporting a vulnerability

Use the hosting platform's private vulnerability reporting / security advisory
feature for the repository. If that is unavailable, contact the maintainer
listed in the repository profile. Do not open a public issue with exploit
details before a fix is available.

Useful reports include a minimal input file, the command line, and the observed
behaviour (crash, sanitizer finding, excessive memory use or unexpected output).
Please do not include secrets or third-party data.

## What to expect

This is a small volunteer project; reports are acknowledged as soon as
practical. The maintainer will confirm the issue, prepare a fix with a
regression test, and coordinate disclosure through the same advisory thread.

## Known properties

- Profiles are data. `emit` produces `_Static_assert` statements and enum/struct
  declarations, not executable statements; it does not evaluate expressions
  from JSON as code.
- The parser validates structure, integer ranges, string escapes and nesting
  depth. It is not a general JSON implementation and intentionally rejects
  floats, duplicate keys and embedded NUL characters.
- Very large input files are bounded only by available memory; there is no
  streaming mode. Treat an untrusted multi-gigabyte profile as a
  denial-of-service input and impose an external size limit.
- The JSON Schema in `schema/` is documentation and tooling metadata; the C
  implementation performs its own validation and does not invoke a schema
  validator.
