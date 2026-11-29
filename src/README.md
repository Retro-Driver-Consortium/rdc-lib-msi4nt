# Source

All of msi4nt's own source code lives here: the header
`include/msi4nt.h`, which is the whole library, and the sample drivers and
programs that prove it works: the header, the Phase 2 test
driver `samples/msgtest` with its INFs and installer, the MSI4NT Monitor
demo `samples/demo`, the developer guide's example driver
`samples/guide`, and the samples `msginfo`, `msgping` and `msgsoak` with
the samples' driver in `samples/platform` (WDM, and the legacy driver for
NT 4.0 and NT 3.x).

The layout, and which roadmap phase creates each directory, are in
[source files](../docs/contributing/source-files.md). Every source file
here starts with `SPDX-License-Identifier: MPL-2.0` and the copyright line as its first comment lines
([legal and provenance](../docs/contributing/legal-provenance.md)).
