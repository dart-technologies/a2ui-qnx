# QNX SDP 8.0 verification fixture for PR #41

This directory started as a source-only snapshot of the lab fixture retained after verification of
`559c820e688db5c81ce802f40fb89e30fe448691` on QNX SDP 8.0 x86-64 in QEMU. The
commit containing this snapshot is not the commit used to build the tested binaries.
These files do not participate in the product build or the BOTOPIA demo.

- `images.tsv` links each of the 24 original IFS SHA-256 digests to its verbatim
  buildfile, buildfile digest, runner and original run log.
- `image-inputs.tsv` links every non-SDP file entry to its staged and in-image
  hashes and its committed inputs or build recipe. For generated binaries,
  `staged_sha256` identifies the original staged artifact, not the recipe.
  For inline startup bytecode there was no independent host file.
- `MANIFEST.sha256` records repository-relative hashes for the lab snapshot
  and the referenced already-tracked source paths; those already-tracked
  sources are from the tested commit. To verify the original fixture bytes,
  run `sha256sum -c qnx/lab/MANIFEST.sha256` from a checkout of the immutable
  lab snapshot at `f3a03ebf6c24a2423b84544eefa22d208f170fd8`.

The `hv-*` files and `hv.bld` retain their relative layout. `hv.bld` and
`hv-entry.sh` contain the pipe manager and RAM-backed
`/tmp` changes; `hv-itest.bld` and `hv-itest.sh` contain the corresponding
QNX-ITEST variant. The historical runners expected these files staged at the
root of a disposable checkout, not run in place under `qnx/lab/`. The ordinary
images use `hv-run.sh` / `hv-verify.sh` and `hv-qemu.py` (or `hv-principal.py`);
QNX-ITEST uses `hv-itest-run.sh`, the `hv-bin` QEMU wrapper, and the tracked
`scripts/qnx-itest.py`. `hv-build-fixtures.sh` records the fixture executable
builds. The original stock product and test build was:

```sh
source /root/qnx800/qnxsdp-env.sh
make -C qnx -f Makefile.qnx -j8 all tests secpol_probe botopia_equiv_probe
```

`hv-verify.sh` generates the 23 ordinary buildfiles from `hv.bld` and the
mode-specific additions, and generates the modified secpol source files
before compiling a policy. `hv-itest.bld` is a directly used static input.
The raw IFS files, SDK files, compiled binaries and compiled policies are
not committed. The original PR #41 provenance entry inventory lists the
stock SDP members and their hashes. Some packaged ELF hashes differ from
their pre-packaging hashes; the native check compared their loadable bytes
and recorded both hashes.

The current `resource` mode exercises the small and under-cap resource
matrix, then checks that the oversized projection returns `integrity` and
no token on each transport. A fresh under-cap drive and admission must
succeed on the same transport after each refusal.
