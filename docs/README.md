# Documentation

The documentation (every Markdown file of the repository) is licensed
under CC BY 4.0 ([`LICENSE-docs.md`](../LICENSE-docs.md)); the header and
all code is MPL-2.0
([legal and provenance](contributing/legal-provenance.md)).

The documentation is grouped by reader intent. Each fact has one owner: when
two documents need the same fact, one states it and the other links to it.
`AGENTS.md` at the repository root carries the rules and the map; the detail
lives here.

## Using

For authors of drivers that want MSI on Windows 2000 and XP (x86) and on
XP x64 (and, through the legacy build, on NT 4.0, 3.5, 3.51 and 3.1, read
in QEMU only).

- [Getting started](using/getting-started.md) - the demo on a USB 3 card:
  build it, install it, watch its interrupts arrive, remove it.
- [Developer guide](using/developer-guide.md) - msi4nt in your own driver,
  step by step, around a complete example driver that the build compiles.
- [API](using/api.md) - the `msi4nt.h` contract: configuration macros,
  structures, functions, status codes, the rules for clients, and the Vista+
  native forwarding.
- [Integration](using/integration.md) - adding the header to an existing
  WDM, legacy NT or KMDF driver: build changes, where each call goes, INTx
  fallback, and the Vista+ INF entry.
- [MSI4NT Monitor](using/msi4nt-monitor.md) - the demo: a window that shows a
  USB 3 controller's interrupts arriving through msi4nt; how to build it,
  run it and read it.

## Contributing

- [Roadmap](contributing/roadmap.md) - the project-status index: the phases,
  their status, what closes each one, and the open questions.
- [Architecture](contributing/architecture.md) - why a single header and no
  shared state, and what the library owns and what the client owns.
- [Implementation invariants](contributing/implementation-invariants.md) -
  rules every code change must preserve.
- [Source files](contributing/source-files.md) - the repository layout.
- [Build and test](contributing/build-and-test.md) - toolchains per target,
  the test devices, the QEMU and real-hardware rigs.
- [Design records](contributing/design/README.md) - numbered design
  documents: the fake-IRQ delivery path, the sample drivers, hosted and
  amd64 builds, the MSI/MSI-X programming sequence, and the automatic
  ISA claim for a missing, shared or refused own line.
- [Legal and provenance](contributing/legal-provenance.md) - the licence,
  what may never enter the tree or be used as a reference, and housekeeping.
- [Results](RESULTS.md) - the platform x sample matrix: the readings of
  the samples on each system and HAL, QEMU readings, and what is not read
  (roadmap Phase 8, closed, owner, 2026-11-22).

## MSI information

Domain background that does not change with the code.

- [MSI background](msi-info/background.md) - when MSI and MSI-X arrived, why
  no Windows before Vista delivers them, why a driver can supply it for its
  own device, the local APIC, and the message address/data encoding.
- [NT HAL matrix](msi-info/nt-hal-matrix.md) - the NT HALs, which run in PIC
  mode and which in APIC mode, what that means for delivery, and where the
  vector can come from: the device's own line, a claimed ISA interrupt, and
  why inputs 16-23 are excluded and inputs 24 and up require an explicit
  claim (the measurements are in
  [design record 05](contributing/design/05-extra-interrupt.md), section 5).

## References

- [References](references/README.md) - every specification and datasheet the
  project relies on. The documents themselves are not tracked.

## What to read for each phase

Phase numbers are the roadmap's. Phases 0-9 lead to the first release,
with Phase 5 (NT 4.0 only) closed and NT 4.0 kept (owner, 2026-11-22),
Phase 6 dropped (owner, 2026-11-16),
Phase 9 (real hardware) dropped (owner, 2026-11-22), and Phase 7 (NT 3.1)
closed as out of reach (2026-11-16). Phase 14 took up NT 3.1, 3.5 and 3.51 before
Phase 8's final run and the first release. All three are supported on
the PIC-mode path, read in QEMU only. Phases 10-12 follow the first release.

| Working on | Primary reading | Also relevant |
|---|---|---|
| Phase 0 (namespace, housekeeping) | `contributing/roadmap.md` Phase 0; `contributing/legal-provenance.md` | - |
| Phase 1 (the header's contract) | `using/api.md`; `contributing/design/03-hosted-builds.md` | `contributing/architecture.md`; `contributing/implementation-invariants.md` |
| Phase 2 (fake-IRQ implementation, 2000/XP) | `contributing/design/01-fake-irq.md`; `contributing/design/04-msi-programming.md`; `msi-info/nt-hal-matrix.md` | `msi-info/background.md` "Message address and data"; `contributing/design/05-extra-interrupt.md` (the ISA claim) |
| Phase 3 (sample drivers) | `contributing/design/02-sample-drivers.md` | `using/integration.md`; `contributing/build-and-test.md` "Test devices" |
| Phase 4 (QEMU scripts) | `contributing/build-and-test.md` "Virtual machines" | `contributing/design/02-sample-drivers.md` "Definition of works" |
| Phase 5 (NT 4.0; closed, kept) | `contributing/design/01-fake-irq.md` "Legacy NT"; `using/integration.md` "Legacy NT drivers" | `contributing/build-and-test.md` "The legacy DDKs" |
| Phase 6 (PIC-mode HALs; dropped, the refusal stays) | `contributing/design/01-fake-irq.md` "PIC-mode HALs" | `msi-info/background.md` "The local APIC" |
| Phase 7 (NT 3.1; closed, out of reach; taken up by Phase 14) | `contributing/build-and-test.md` "The legacy DDKs" | `msi-info/nt-hal-matrix.md` |
| Phases 8-9 (soak, results, real hardware) | `contributing/build-and-test.md`; `RESULTS.md` | `contributing/design/02-sample-drivers.md` "Definition of works" and section 6 (`msgsoak`) |
| Phase 10 (Vista/7 forwarding) | `using/api.md` "Vista and later" | `using/integration.md` "Vista and later" |
| Phase 11 (KMDF sample) | `using/integration.md` "KMDF drivers" | `contributing/design/02-sample-drivers.md` |
| Phase 12 (full matrix) | `contributing/build-and-test.md` "Test matrix" | `msi-info/nt-hal-matrix.md` |
| Phase 14 (NT 3.5, NT 3.51 and NT 3.1; closed before the first release) | `msi-info/nt-hal-matrix.md` "NT 3.5 and 3.51: Phase 14's first steps" | `contributing/design/11-pic-mode.md` (the PIC-mode path, owner, 2026-11-22; NT 3.1 added the same day); `contributing/design/01-fake-irq.md` "Legacy NT"; `contributing/build-and-test.md` "The legacy DDKs" |
| Phase 15 (one WDM image, NT under WDMHOST) | [design record 14](contributing/design/14-one-wdm-image.md) | Record 16, [guest readings](contributing/design/16-default-image-and-helper.md#10-guest-readings); `using/integration.md`; records 12 and 13 (earlier build split) |
