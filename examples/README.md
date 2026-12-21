# Examples

- `profiles/qemu/` contains eight `cabiscope.profile.v1` files collected with
  cross compilers and QEMU user-mode on 2026-12-21. They are **emulated
  development data**, not native GCC Compile Farm measurements. See
  [../docs/matrix-qemu.md](../docs/matrix-qemu.md).
- `cabiscope_contract-x86_64.h` is the contract header emitted from
  `profiles/qemu/x86_64.json`. It is generated code; do not edit it by hand.

Inspect the profiles:

```sh
./cabiscope matrix examples/profiles/qemu/*.json
./cabiscope compare examples/profiles/qemu/x86_64.json \
    examples/profiles/qemu/s390x.json
```

Recreate the contract header:

```sh
./cabiscope emit examples/profiles/qemu/x86_64.json \
    > examples/cabiscope_contract-x86_64.h
```

Regenerate all emulated profiles (requires the cross compilers and
`qemu-user` listed in the matrix document):

```sh
scripts/cross-check.sh results/cross
cp results/cross/*.json examples/profiles/qemu/
```
