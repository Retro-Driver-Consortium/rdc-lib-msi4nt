# Design records

Detailed design documents, one per topic.

Naming convention: `NN-<what-it-is-for>.md`, a two-digit running number in
creation order followed by a short kebab-case description. Do not put a phase
number in the filename, since a record may span or outlive a phase; name the
phase in the record's opening paragraph instead. Each record states its
status (designed / built / superseded, or a proposal for the owner)
near the top. Add every new record to the index below. Numbers are never
reused. Number 06 is taken by a parked record that is not in this tree (a
root-enumerated donor device); the next record is 17.

## Index

- [01-fake-irq.md](01-fake-irq.md) - MSI delivery on NT: path selection,
  the fake-IRQ path using a private INTx line or claimed IRQ, connect and teardown, attach mode for miniports under a port
  driver, one connection per function, LAPIC ID and
  affinity, PCI configuration access, resume, legacy NT, the PIC-mode HALs
  (open), the builds, the copy's end, and the library's own thread for
  the processor-bound work (built; its runs are in section 11.10).
- [02-sample-drivers.md](02-sample-drivers.md) - `msginfo`, `msgping` and
  `msgsoak`: the device back-end interface, what each sample does and its
  pass criterion, the platform glue per target, and the definition of
  "works".
- [03-hosted-builds.md](03-hosted-builds.md) - the hosted build for a
  client that supplies pool, configuration access and kernel routines
  itself (an image that also loads on Windows 98/ME), path selection in
  each build, and the amd64 build for XP x64 and Server 2003 x64.
- [04-msi-programming.md](04-msi-programming.md) - the MSI and MSI-X
  capability programming: finding the capability, the arm and disarm
  sequences, the MSI-X table, the command register, a stale enable, and
  re-arm.
- [05-extra-interrupt.md](05-extra-interrupt.md) - own-line-first
  route selection, automatic and explicit ISA claims, overrides,
  claim ownership and the explicitly requested pool of IOAPIC inputs
  above 23. The record keeps the earlier design and readings.
- [07-published-state.md](07-published-state.md) - the library's
  published state on NT 3.1 to 4.0 and 2000 / XP: a diagnostic snapshot per copy and
  function in the volatile `HARDWARE\msi4nt-state` key, written at the
  five calls with no code in the client, for MSI4NT Monitor.
- [08-event-history.md](08-event-history.md) - the event history: a
  ring of recent events in each copy, noted at any IRQL, read by the
  client with `MsgIrqReadHistory` and copied into the published state's
  key at the copy's calm points.
- [09-q35-boot-disk.md](09-q35-boot-disk.md) - a proposal for the owner
  on roadmap Q4 (nothing in it is decided): how the `q35` guests get a
  boot disk, the added IDE controller the rig uses, the facts, the
  options and a recommendation.
- [10-private-pin.md](10-private-pin.md) - a proposal for the owner on
  roadmap Q11 (nothing in it is decided): whether a driver can prove its
  pin private, each candidate proof against what was measured, the
  options, the QEMU recipe, and recommendations.
- [11-pic-mode.md](11-pic-mode.md) - roadmap Phase 14: MSI on the
  Standard PC HAL of NT 3.5, 3.51 and 3.1 (`MSI4NT_PIC_MODE`, now the
  classic build's by default, record 15): the message on the line's own PIC vector, the local APIC used
  as the firmware left it, the EOI in the trampoline, what the design
  needs of the HAL, the NT 3.5x imports, the risks, and NT 3.51's lost
  message read to its cause and fixed (the connection made `Latched`),
  and the recovery for the case the fix leaves (a message the HAL
  dropped, ended late by the library's thread).
- [12-hosted-older-nt.md](12-hosted-older-nt.md) - roadmap Phase 15,
  decided by the owner and built, not yet read on a system: the hosted build on NT 3.1 to 4.0 under a WDM layer that
  answers the 2000-style names (rdc-winwdm's `WDMHOST.SYS`): the
  system-class rule with the standard names, the class-4 arrival look,
  the HAL rules kept, what the client must do, and the version.
- [13-hosted-pic-mode.md](13-hosted-pic-mode.md) - roadmap Phase 15,
  built (host tests and configuration builds pass): record 11's PIC-mode path in the hosted x86 build under
  a WDM layer answering the standard names (owner's Q20 (b)): the builds, when
  the path is taken on class 4 with one processor and the library's
  HAL/local-APIC reads, NT 3.1 under the host.
- [14-one-wdm-image.md](14-one-wdm-image.md) - roadmap Phase 15:
  one x86 WDM image for 2000/XP and NT 3.1 to 4.0 under WDMHOST,
  class 4 selected at run time and the PIC path compiled in by default;
  supersedes the build split of records 03, 12 and 13. Q26 to Q29,
  including the retained import-restricted hosted variant (Q27 (b),
  decided 2026-11-27). The 2026-11-28 route results cover NT 3.51 and
  4.0 under WDMHOST. [Route results](../../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides)
- [15-one-classic-image.md](15-one-classic-image.md) - the one classic
  image (`MSI4NT_CLASSIC_NT`) for NT 3.1, 3.5, 3.51 and 4.0, PIC or
  APIC mode at run time; the renames and deprecated aliases, the
  import set of names all four kernels export, the run-time reader of
  the three names none of them all has, the run-time choices, the
  link (version 3.10, align `200h`), and the earlier 98/ME default stop (superseded by record 16).
  Replaces the three legacy builds.

- [16-default-image-and-helper.md](16-default-image-and-helper.md) -
  the default x86 image for 98/ME and NT, automatic selection from the
  kit, MSI4HLPR.SYS and its protocol, the NT test, no-lookup diagnosis,
  winwdm, amd64 and [guest coverage](16-default-image-and-helper.md#10-guest-readings).
