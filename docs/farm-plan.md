# Native verification plan for the GCC Compile Farm

This plan describes how CABI Lens would use a GCC Compile Farm account. It is
also the technical basis for the account request: the farm is needed to run
native measurements that cannot be obtained from one x86_64 workstation or from
QEMU user-mode alone.

Machine facts below were taken from the public portal on **2026-12-21**:
<https://portal.cfarm.net/machines/list/>. The project does not require root,
installed packages, cron jobs, open ports or persistent services.

## Why native targets are required

CABI Lens measures the behaviour of a real compiler, C library, kernel and ABI
on each target. QEMU is useful during development, but it runs a guest binary
through an emulator on the host kernel; it does not replace:

- native compilers and headers for AIX, Solaris, FreeBSD, NetBSD, OpenBSD,
  DragonFly BSD, macOS, GNU/Hurd and Alpine/musl;
- the real page-size configuration of a POWER9 or Apple silicon machine;
- the native toolchain's choice for `long double`, `va_list`, `wchar_t`, enum
  underlying types, bit-field allocation and atomic lock-freedom;
- the actual ABI seen by libraries and programs built on that host.

The farm is unusual in offering controlled comparisons: `cfarm433`–`cfarm440`
are POWER9 VMs that vary endianness (ppc64le/ppc64), page size (4 KiB/64 KiB),
Linux distribution (Debian, Alpine, Rocky) and OS (FreeBSD). That lets the
project separate changes caused by byte order, page size and libc/OS instead of
confounding all three in one cross-architecture comparison.

## Scope of work

For every host in the matrix, the work is deliberately small and repeatable:

1. Copy the source tarball to a fresh `mktemp -d` directory under `/tmp`.
2. Build with `sh build.sh cc ./cabiscope` (no make, no package installation).
3. Run `./cabiscope probe`, `./cabiscope matrix`, and where available
   `make check` / the cross-target unit tests.
4. Generate `./cabiscope emit profile.json > contract.h` and compile a tiny C11
   consumer with the target compiler to confirm the contract is self-consistent.
5. Copy the JSON profile and logs back; remove the remote temporary directory.

`scripts/collect-farm.sh` automates steps 1–5 over SSH and leaves no remote
state. A single `gcc` invocation compiles the project; no parallel build farms
or long-running jobs are needed.

## Requested machines and experiments

### Tier 1: controlled POWER9 matrix

| Host | Architecture | OS / libc | Page size | Purpose |
|---|---|---|---:|---|
| cfarm433 | ppc64le | Debian forky, glibc | 64 KiB | Baseline LE + 64 KiB |
| cfarm434 | ppc64le | Debian forky, glibc | 4 KiB | Isolate page size at fixed endianness |
| cfarm435 | ppc64 | Debian forky, glibc | 64 KiB | BE + 64 KiB |
| cfarm436 | ppc64 | Debian forky, glibc | 4 KiB | Isolate endianness/page size in a 2×2 |
| cfarm437 | ppc64le | Alpine, musl | 64 KiB | Replace glibc with musl at fixed CPU/endianness/page size |
| cfarm438 | ppc64le | Rocky Linux, glibc | 64 KiB | Check RPM-based glibc toolchain |
| cfarm439 | ppc64le | FreeBSD | 4 KiB | Same class of hardware, different OS/libc |
| cfarm440 | ppc64 | FreeBSD | 4 KiB | FreeBSD big-endian comparison |

Questions: which profile facts change only with byte order; which change with
page size; which are libc/OS effects; does a contract generated on one member
of the 2×2 fail for the *right* reason on another; are there ppc64le/ppc64
differences beyond byte order (for example `long double` encoding or `char`
signedness)?

### Tier 2: architecture and OS breadth

| Hosts | Architecture | OS | Planned check |
|---|---|---|---|
| cfarm191, cfarm192 | s390x | Debian 13, Ubuntu 26.04 | Big-endian IBM Z: `long double` (binary128), `va_list`, atomics, generated header, test suite |
| cfarm202 | sparc64 | Debian | Strict-alignment big-endian SPARC64; compile, probe, header check |
| cfarm230, cfarm231 | mips64 | Debian 10, OpenBSD 7.8 | Big-endian MIPS64; mips64 has limited RAM, so one low-impact build only |
| cfarm94, cfarm95 | riscv64 | Alpine, Debian | RISC-V LP64 toolchains (glibc and musl); cfarm92/93 were unreachable, so do not retry them in a loop |
| cfarm400, cfarm401 | loongarch64 | Debian | LoongArch LP64 toolchain and header check |
| cfarm427–cfarm429, cfarm240 | aarch64 | FreeBSD, NetBSD, OpenBSD, CheriBSD | libc/OS differences at a fixed architecture; Morello only after the baseline works |
| cfarm119 | ppc64 | AIX 7.3 | AIX compiler/headers, `build.sh` portability, C11 atomics availability |
| cfarm216, cfarm215 | sparc64 / i386 | Solaris 11.4 | Solaris `long double`, `va_list`, link/compile assumptions; cfarm210/211 were unreachable and are deferred |
| cfarm431, cfarm432 | x86_64/i386 | GNU/Hurd | Experimental OS; light single run, expect and document limitations |
| cfarm152, cfarm220, cfarm430 | x86_64 / amd64 | DragonFly, OpenBSD, FreeBSD | x86 OS/libc differences with a familiar CPU baseline |
| cfarm26, cfarm27 | i386 | Debian, Alpine | 32-bit `ILP32` profiles and 32-bit page-size/ABI data |

Additional hosts may be added when their architecture or OS adds a dimension
not already covered. Hosts that are unreachable or have an incompatible
toolchain are recorded as unavailable, not treated as a failure of the farm.

The macOS host `cfarm104` was marked unreachable on 2026-12-21 and `cfarm103`
was listed as Debian aarch64 on that date, so neither is in the first round.
Re-check the public machine list before scheduling: availability and OSes change.

## Expected technical outcomes

The project will publish native evidence, not just claims:

- **A native matrix** (`docs/matrix-native.md`) replacing the QEMU development
  data in the README once real host profiles exist.
- **Profiles under `examples/profiles/farm/`** named by host and architecture,
  containing no personal data (only compiler version, OS name and ABI facts).
- **Issue reports** for every portability bug found in CABI Lens itself: build
  failures on a BSD/AIX/Solaris header, C11 atomics differences, JSON output
  issues, wrong generated assertions, or test assumptions. Fixes stay in the
  public repository with the host name and compiler version in the commit
  message.
- **A stronger contract test**: for every pair of farm profiles, generate a
  header from one and compile it on the other; record whether it compiles and,
  if not, whether the failing assertion matches `cabiscope compare`.
- **A 0.2.0 release** with the native matrix and any resulting probe/schema
  fixes, keeping `cabiscope.profile.v1` compatible for consumers.

Initial hypotheses to check (not assumed results):

1. POWER9 ppc64le and ppc64 share the IBM double-double `long double` encoding
   in the tested Linux environments, while s390x/SPARC64 use IEEE binary128.
   Native measurements will confirm or refute this per compiler/OS.
2. Page size is the main difference between cfarm433/434 and 435/436 that should
   be classified as *portability*, while byte-order changes appear as several
   *breaking* facts.
3. `va_list` and `wchar_t` may differ between Linux, BSD, AIX, Solaris and Hurd
   even on the same architecture.
4. 64 KiB page systems will expose any hidden assumption in CABI Lens's own
   tests, generated headers or documentation.
5. `build.sh` may need small portability fixes for a non-GNU compiler or
   headers on AIX/Solaris; those fixes are part of the contribution back to the
   project.

## Resource use and etiquette

- No cron jobs, system services, background daemons, port forwarding, package
  installation or changes to shared configuration.
- Compile one small C program in a temporary directory. CABI Lens has no
  dependencies; peak build memory is far below the smallest farm machine.
- Do not write build output into the shared home directory. Only final JSON
  profiles are copied out; temporary directories are removed on exit.
- Respect scarce/experimental machines: one run per host per change, avoid
  parallel stress on mips64 (≈1 GiB RAM) and Hurd VMs, and do not retry a dead
  host in a loop.
- Report broken machines or missing tools through the farm ticket system rather
  than working around them silently.
- Keep the work tied to GPL-3.0-or-later free software; no proprietary code or
  personal data is uploaded or profiled.

## Access and continuity

The account would be used by the project maintainer, primarily through
non-interactive `ssh` invocations after uploading the required public key. Once
the native matrix is published, it will be rerun for releases that touch
`src/probe.c`, `src/emit.c`, the schema, or the impact classification. The
profiles and scripts stay in the public repository so the work can be reproduced
or continued by another contributor.
