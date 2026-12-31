# Released versions

The current release is [1.1.2](1.1.2/), after [1.1.1](1.1.1/),
[1.1.0](1.1.0/) and the first release, [1.0.0](1.0.0/); the changes of
each are recorded in
[history.md](history.md). The [roadmap](../docs/contributing/roadmap.md)
records the test coverage and the decision to drop Phase 9.

A package is built from the source at its release tag in the published
repository. The template uses `v@VERSION@` to name that tag, which a
reader can check out to get the source for that release.

Each subdirectory is one released version, named for its version number.
The project uses Semantic Versioning (MAJOR.MINOR.PATCH). Increase the
major version for incompatible API or signature changes, the minor version
for compatible additions, and the patch version for compatible fixes. See
the [API version macros](../docs/using/api.md).

A version directory holds:

- `msi4nt.h` exactly as released - the library itself;
- under `sample`, the MSI4NT Monitor demo built from that version
  ([MSI4NT Monitor](../docs/using/msi4nt-monitor.md)): `msgdemo.sys`,
  `msgdemo.inf`, `M4NMON.EXE` and `msgclean.cmd`, so that msi4nt can
  be seen working without a build environment (owner, 2026-11-12). The
  library itself has no binary;
- `LICENSE` (the header and the demo are MPL-2.0), `LICENSE-docs.md`
  and a `readme.txt` (what the version is, the demo's install and
  removal, which files are under which licence, the repository and the
  release tag it was built from), made from
  [`readme-template.txt`](readme-template.txt);
- `SHA256.TXT`: one line for each other file, `<sha-256> *<path>`.

`history.md` records what each version changed. The newest entry names
the current version. Git preserves the bytes in each package so its
checksums also apply to checkouts and archives.

From a checkout of `v1.1.2`, run `python test/release/verify-release.py`
to check the package inventory, checksums, tagged file bytes, header
identity and generated readme. Pass the path to `msi4nt-1.1.2.zip` as an
argument to check the ZIP entries, timestamps, file bytes and full archive
checksum recorded in [`msi4nt-1.1.2.zip.sha256`](msi4nt-1.1.2.zip.sha256).
Use `--rebuild` to verify a ZIP built in memory from the tagged package
tree. The date in the ZIP and in `readme.txt` is the one written in the
verifier (`RELEASED`), so the checksum does not depend on when the tag was
made. The verifier checks the
checksum record against the tagged blob. The host test runner uses
rebuild mode and runs the release tests when Python and the local
release tag are available.

**A version directory is written once and never edited afterwards**, not to
fix a typo or regenerate one file. If what was released under a number is
wrong, release the next version and say in `history.md` what changed. Until
a version has been published, a fault found in it may be fixed by
re-creating it under the same number; once published, a number is spent.
