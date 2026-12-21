# Emulated development matrix (QEMU user-mode)

**These are not GCC Compile Farm results.** They were collected on a single
x86_64 Linux host on 2026-12-21 using Ubuntu cross compilers and QEMU 8.2.2
user-mode emulation. They demonstrate that the probe and comparison model work
across real target compilers and runtimes, and they provide a baseline for the
native work described in [farm-plan.md](farm-plan.md).

Reproduce with:

```sh
sudo apt-get install qemu-user gcc-aarch64-linux-gnu \
  gcc-powerpc64le-linux-gnu gcc-powerpc64-linux-gnu gcc-s390x-linux-gnu \
  gcc-riscv64-linux-gnu gcc-sparc64-linux-gnu gcc-mips64-linux-gnuabi64
scripts/cross-check.sh results/cross
```

The script compiles CABI Lens separately for each target, runs `probe` under
`qemu-<arch> -L <sysroot>`, generates a contract header, compiles it with the
target compiler under `-Wall -Wextra -Wpedantic -Werror`, and runs the
comparison unit tests on the target.

Target compiler banners: GCC 13.3.0 for seven targets and GCC 12.4.0 for
mips64. The tool itself uses C11 and POSIX.1-2008; the guest libc is whichever
cross sysroot is installed in the Ubuntu packages.

| Profile | Architecture | OS | Model | Byte order | Ptr bits | `long double` | `char` | `va_list` | Page size | Atomic `long long` |
|---|---|---|---|---|---:|---|---|---|---:|---|
| aarch64.json | aarch64 | Linux | LP64 | little | 64 | 16 B, ieee754-binary128 | unsigned | 32 B / 8 | 4096 | always |
| mips64.json | mips64 | Linux | LP64 | big | 64 | 16 B, ieee754-binary128 | signed | 8 B / 8 | 4096 | always |
| ppc64.json | ppc64 | Linux | LP64 | big | 64 | 16 B, ibm-double-double | unsigned | 8 B / 8 | 4096 | always |
| ppc64le.json | ppc64le | Linux | LP64 | little | 64 | 16 B, ibm-double-double | unsigned | 8 B / 8 | 4096 | always |
| riscv64.json | riscv64 | Linux | LP64 | little | 64 | 16 B, ieee754-binary128 | unsigned | 8 B / 8 | 4096 | always |
| s390x.json | s390x | Linux | LP64 | big | 64 | 16 B, ieee754-binary128 | unsigned | 32 B / 8 | 4096 | always |
| sparc64.json | sparc64 | Linux | LP64 | big | 64 | 16 B, ieee754-binary128 | signed | 8 B / 8 | 8192 | always |
| x86_64.json | x86_64 | Linux | LP64 | little | 64 | 16 B, x87-extended80 | signed | 24 B / 8 | 4096 | always |

Interpretation:

- `ppc64`/`ppc64le` use IBM double-double `long double`; x86_64 uses x87
  extended; the other five use IEEE binary128 in these toolchains.
- `char` is unsigned on aarch64, ppc64, ppc64le, s390x and riscv64, signed on
  x86_64, mips64 and sparc64. Code that relies on plain `char` signedness is not
  portable even across little-endian Linux.
- `va_list` is 32 bytes on aarch64 and s390x, 24 on x86_64, and 8 on the other
  emulated targets.
- The page size reported by the sparc64 guest is 8192; this is a runtime value
  that native SPARC64 hardware must confirm.

What emulation **cannot** establish: native kernel, native C library builds,
real hardware page-size configuration, or compiler behaviour on AIX, Solaris,
the BSDs, macOS and GNU/Hurd. Those require the native hosts listed in the farm
plan.

Raw profiles: [examples/profiles/qemu](../examples/profiles/qemu).
