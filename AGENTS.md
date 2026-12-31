# msi4nt - Agent Guide

The maintainer's guide to **msi4nt** ("MSI for NT"), a single-header
library that gives Windows NT drivers message-signaled interrupts (MSI /
MSI-X) before Vista. It is written for AI agents and people alike. It carries
the identity, the rules and the map; the detail lives in
[`docs/`](docs/README.md), and each section names the document that owns its
subject.

> A driver compiles `msi4nt.h` into itself. Before Vista, connect tries an
> acceptable private INTx line first, then uses the function's existing
> ISA claim or claims a free IRQ. `ISA_LINE` forces the claim route and
> `NO_ISA` skips it. The upper IOAPIC pool requires an explicit claim.
> On Vista and later it forwards to the native
> `IoConnectInterruptEx(CONNECT_MESSAGE_BASED)`.
> The default x86 WDM image uses MSI4HLPR.SYS for NT routine lookup
> unless the client supplies its own Resolve. The classic image needs
> no helper. Interrupt state is private to each driver.
> ([design record 05](docs/contributing/design/05-extra-interrupt.md)).

**Route decision (owner, 2026-11-28).** ISA claim support is built into
every image, including classic NT and the PIC-mode path. On the fake-IRQ
path, an own line is acceptable when device-exclusive or asserted private
with `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE`; a safe refusal also leads to ISA
unless disabled. The library releases its automatic claims after safe
teardown or a failed connect without a live connection. The client
releases its explicit claims and uses its INTx path on a fallback status.
In QEMU on 2026-11-28, `msgtest` passed all nine `IsaAuto` checks on
IRQ 3 on XP SP3 x86 (`halmacpi.dll`, one CPU, MSI4HLPR running) and
XP x64 SP2 (one CPU). The stock 98 SE and ME samples started and
`msgping` reported mode `none`, delivered 1,000 of 1,000 over INTx and
printed `RESULT FALLBACK PASS`. On NT 3.1 Standard PC under WDMHOST,
plain `msgping` used ISA IRQ 3 and `msgping /own` used the device's line.
Both delivered 1,000 of 1,000 messages for `RESULT PASS`.
[QEMU readings](docs/RESULTS.md#automatic-isa-claim-and-msgping-route-overrides)

Status (2026-11-17): the header (connect mode, the hosted build, x86 and
amd64, explicit ISA claims), its host tests (`test/host`), the
configuration builds with their import check (`test/build`), the Phase 2
test driver with its bench build (`src/samples/msgtest`), the MSI4NT
Monitor demo (`src/samples/demo`) and the developer guide's example driver
(`src/samples/guide`) exist; so do, built for x86 and amd64, the
Phase 3 samples `msginfo` (with its own driver
`msginfod.sys`) and `msgping` with the samples' WDM driver `msgsmpl.sys`
(`src/samples`, [design record 02](docs/contributing/design/02-sample-drivers.md),
section 5), and their host tests; the samples were run in QEMU on 2000
SP4, XP SP3 and XP x64 SP2 (2026-11-17; section 5.2 of that record:
the `edu` runs and the lifecycle legs, and the `e1000e` back-end's
runs qualified and not passed: every delivery check passes on the
three systems, and the program cannot tell a message that device's
model repeats from a routine entered twice for one, so it says so;
section 5.3: with a test-only filter (a test tool used for those runs
and not kept in the tree; owner, 2026-11-17) a surprise removal and a stop followed by a start on the
three systems, each idle and with a run in progress, and a start on a
started device, which failed and ended in the device's removal on the three (one traced leg on XP places the failure in the stack below the sample); a run in progress ended at a hibernation and runs passing after the wake, once on XP x64 and once on XP SP3 with no display adapter (the power requests not observed one by one; a resume from standby not shown); not shown, and assigned to later phases in the roadmap's Phase 3 row: a device that has
really gone and the quarantine, a start that succeeds on a started device, a cancelled stop or removal; the last two were driven in Phase 4 on 2026-11-18, and the first two shown in QEMU with the test driver on 2026-11-21, below). What has been shown on which system and HAL
is in the [roadmap](docs/contributing/roadmap.md)'s status column, in
design record 05, section 3, and in
[build and test](docs/contributing/build-and-test.md): in QEMU, the test
driver on 2000 SP4, XP SP3 and XP x64 SP2 and the guide's example on XP
SP3; on a real machine, one XP laptop that took ten of ten messages
through the demo on a claimed ISA interrupt (2026-11-12). The
library's processor-bound work (the LAPIC-ID read, the IDT
confirmation, the drain), and the kernel's connect and disconnect of
its interrupt object, are done on a thread of its own, not on its
caller's (owner, 2026-11-17; the two kernel calls by a second
decision of that day, after a run showed the need;
[design record 01](docs/contributing/design/01-fake-irq.md), section
11, with its runs): `MsgIrqUninitialize` is therefore required before
a client's image goes, and `MSI4NT_CALLER_AFFINITY` keeps the earlier
method as an option of the build. Attach mode is
not built: it is reserved and unsupported in the first release (owner,
2026-11-16; roadmap Phase 13), its flag and its two calls returning
`MSGIRQ_STATUS_UNSUPPORTED`. The legacy build compiles and links; of
its 24 imports the NT 4.0 DDK has 22 and lacks
`KeSetSystemAffinityThread` and `KeQueryActiveProcessors`, which are
documented from Windows 2000 (2026-11-17, from the kits and the
documentation; [HAL matrix](docs/msi-info/nt-hal-matrix.md)), and NT
4.0 with Service Pack 1 does not load it for exactly those two names,
each shown by itself, the other 22 resolving (2026-11-21, Phase 5's
first step, load probes in QEMU on `halapic.dll` and on a switched
`halmps.dll` system; [design record 01](docs/contributing/design/01-fake-irq.md),
section 7.3). The replacement that record proposes for the two names,
called by a probe of its own, worked on both NT 4.0 systems and on 2000
and XP with two processors (2026-11-21, QEMU readings; section 7.4). It
is now the legacy build's own method (the method decided by the owner,
its detail proposed; section 7.5), which imports neither name: the
legacy build's thread legs pass on 2000 and XP, and on NT 4.0 SP1 the
samples' legacy driver (`src/samples/platform/nt-legacy`) passes `msgping
/own` on `halapic.dll` and on a switched `halmps.dll` system with two
processors (2026-11-22, QEMU readings; sections 7.5 to 7.7, which also
hold an installation whose Setup chose `halmps.dll`). The unattended QEMU
runs of Phase 4 (`test/qemu`) exist and were run on every HAL of 2000
and XP on 2026-11-17: the four APIC-mode HALs of each take the fake-IRQ
path and pass, the two PIC-mode HALs of each are refused cleanly and
run over INTx; the eight switched rows were run again on
2026-11-18 on systems installed on their HAL (nine installed images,
the Standard PC HAL on both machines), with the same results but
for one cell (2000 installed on `halaacpi.dll`, on a machine with an
unconnected network adapter: the connect on the device's own line
refused, a fallback pass),
and two processors on the MPS HAL are shown there on XP and on 2000,
the test driver's leg delivering the message to the second processor
and handling it there; what the runs do not show is in the
[HAL matrix](docs/msi-info/nt-hal-matrix.md), "What was run". **Phase 4
is closed** (owner, 2026-11-21: "Yes, close Phase 4"; [roadmap](docs/contributing/roadmap.md),
Phase 4): its six points (owner, 2026-11-17) are met, point (a) by
the reading of 2000 installed on `halaacpi.dll` started without its
adapter, which is the installed system and not a fresh installation
without the adapter, a qualification kept with it ([build and
test](docs/contributing/build-and-test.md), "2000 on `halaacpi.dll`
without the adapter"), and point (e) as it stands. Phase 5, the NT 4.0
attempt, was open from the same day (owner, 2026-11-21) and is closed
(owner, 2026-11-22: "Yes, /own passing counts"; the attempt worked and is
kept). Where the six stood
(2026-11-18; the roadmap's Phase 4 row, points (a) to (f)): nine
installed images exist and their rows are run, which cover the
eight switched OS/HAL rows, Standard PC on both machines among
them; the two uniprocessor installations of 2000 (`halaacpi.dll`,
`halapic.dll`) completed only with an unconnected emulated network
adapter in the machine and were run with it, and on `halaacpi.dll`
`msgping /own` was refused the connect and ran over INTx, so the
library on the device's own line is not shown on that installation
(started without the adapter as a diagnostic, which is not the
installed machine, the same system passes there, and is refused
again with the adapter back);
two processors on the MPS HAL are obtained on systems installed on
it, XP and 2000; the three smaller items are each investigated to a
cause or to a rule with its limit; the lifecycle cells are driven: as
far as a guest drives them by itself, and the rest (a stop and a
removal that Windows cancels, a restart with other resources,
failing power queries, a removal with a set-power pending) with a
test filter of the test tree (`test/qemu/filter`: test scaffolding,
in no release; owner, 2026-11-18) and `msgping /hold`, on nineteen
images (the twelve switched x86 ones whose fallback works, XP x64,
and six of the seven images that were installed when those rows
were first run; the two uniprocessor installations of 2000, made
later that day, have no lifecycle row and no filter row), with what could
not be produced stated and why
([build and test](docs/contributing/build-and-test.md), "The test
filter"). The sample `msgsoak` (roadmap Phase 8) and the
skeleton of `docs/RESULTS.md` were written ahead of that phase with the
owner's permission (owner, 2026-11-21), which neither opens nor closes it:
the design proposed and first QEMU readings that show the program
working are in [design record 02](docs/contributing/design/02-sample-drivers.md),
section 6. Phase 8 was opened (owner, 2026-11-22: "Phase 8 soak + chosen
readings + close-out audit") and is closed (owner, 2026-11-22: "Green with
note; close (Recommended)"). Its runs (2026-11-22, QEMU readings) are in
that record's section 6.4 and fill `RESULTS.md` from its final run
(2026-11-22): every row green on QEMU but three cells, each named in
the roadmap's Phase 8 row; two of them were fixed and read again the
same day (owner, 2026-11-22: "Fix (1) and (2)"; that record's section
6.5): XP x64's keep row with two processors on longer runs, and the
two drivers on 2000 installed on `halapic.dll` with its adapter moved
behind a PCI bridge, not the machine of the installation. The third,
`msgping /own` on 2000 installed on `halaacpi.dll`, stays the exception
Phase 4 accepted. The second cell was closed as green with its
qualification written down in `RESULTS.md`, as for the 2000 `halaacpi.dll`
row.
Roadmap Q14 and Q15 were answered in QEMU on 2026-11-21, and Q3 and Q16
in part, by rows of `test/qemu` that run the test driver's legs for
them on 2000, XP and XP x64 (a device taken away by the emulator among
them); Q3 was answered in full on 2026-11-22, its failure roll-back and
its single EOI read on each APIC-mode HAL of 2000 and XP and on XP x64;
what is still missing of Q16 is in its row of the
[roadmap](docs/contributing/roadmap.md), and the answers are in
[design record 01](docs/contributing/design/01-fake-irq.md), section 2.
The [1.1.2 release package](releases/1.1.2/) is a draft and not published.

**The range is Windows 2000 and XP (x86) and XP x64** (owner, 2026-11-16,
replacing the decision of 2026-11-08 that every NT from 3.1 to XP is in
the first release): NT 4.0 (roadmap Phase 5) was an attempt, the only
one among the older systems, kept only if `msgping` passes on it; it
passed and NT 4.0 is in the range (Phase 5 closed, owner, 2026-11-22:
"Yes, /own passing counts"; read in QEMU only);
NT 3.5 and NT 3.51 were dropped, and NT 3.1 (Phase 7) with them (owner,
2026-11-17, narrowing the attempt of 2026-11-16, which named NT 3.51
and 3.5 too; NT 3.1 had been closed as out of reach the day before,
since it ships no APIC-mode HAL): no attempt was to be made on them, and
they were in scope of neither the first release nor what follows it
unless the owner reopened them. **NT 3.5 and NT 3.51 were reopened as an
attempt** (owner, 2026-11-22; roadmap Phase 14, after the first
release, which it neither changes nor holds; NT 3.1 joined it the same
day), and are now supported on the PIC-mode path on their Standard PC
HAL, read in QEMU only (owner, 2026-11-22: "Supported, QEMU-read
(Recommended)"; Phase 14 closed). History of the first readings: on
2026-11-22 the CDs showed an MPS HAL on both, and none of them started
a system in QEMU ([HAL matrix](docs/msi-info/nt-hal-matrix.md), "NT 3.5
and 3.51: Phase 14's first steps"); on a PIC-mode HAL the refusal is the
stated behaviour (Phase 6, dropped); Server 2003 x64 is in the range, as XP x64
(owner, 2026-11-22: "Yes, add to the range"; run in QEMU with XP x64's
rows, [build and test](docs/contributing/build-and-test.md), "Windows
Server 2003 x64"); Server 2003 x86 has no recorded run and stays out of
the stated range and the user documents. **Phase 14 takes the PIC-mode path** (owner, 2026-11-22: the attempt on NT 3.5 and 3.51 uses it on the Standard PC HAL, the MPS route kept in theory and untested there; [design record 11](docs/contributing/design/11-pic-mode.md)), **NT 3.1 joins Phase 14** (owner, 2026-11-22, after the path works on NT 3.51 or 3.5), and **Phase 14 comes before Phase 8's final run** (owner, 2026-11-22: "Phase 14 first, then soak"), so the first release waits for it to land or to be closed; the lines above stand as written. **Initial testing is on QEMU `q35`** (owner, 2026-11-01); real
hardware enters at the last phase before the release. Vista/7 validation
and the KMDF sample follow the release.

## Project identity

| Item | Value |
|---|---|
| Name | `msi4nt` ("MSI for NT", 8.3-clean), written in lower case in prose too |
| Header | `msi4nt.h`; the code is compiled in with `#define MSI4NT_IMPLEMENTATION` in exactly one `.c` file |
| API prefix | `MsgIrq` for functions, `MSGIRQ_` for types, constants and status codes. **Never `Nt`** (reads as an NT native system service) and never bare `Mq` (MSMQ's prefix) |
| Configuration macros | `MSI4NT_*` |
| Binaries | the library compiles into the client; MSI4HLPR.SYS supplies routine lookup for the default x86 WDM image on NT unless the client supplies Resolve; source in `src/helper` |
| License | All code, scripts, tests, INFs and every other non-Markdown file (the header `src/include/msi4nt.h`, everything under `src/samples`, the host tests, the build scripts): MPL-2.0 (`LICENSE`). Documentation (every tracked `.md` file): CC BY 4.0 (`LICENSE-docs.md`). Owner, 2026-11-11; the header and the samples moved from MIT to MPL-2.0 (owner, 2026-11-23: "Change it's license for the header and samples from MIT to MPL2. Rest remain."), and the rest of the code from GPL-2.0-or-later to MPL-2.0 (owner, 2026-11-23: "can msi4nt everything be in MPL2 except the documentation which is CC BY 4?") |
| Publisher | `Retro Driver Consortium`: the `Provider` string of every INF, the samples' and the test tree's (owner, 2026-11-23: "Also published change to Retro Driver Consortium."); the copyright line is `Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.` in every file that carries one (owner, 2026-11-23: "Copyright should be Retro Driver Consortium and include name of original author"; the form: "Consortium, author named (Recommended)") |
| Signature | `MSI4NT_SIGNATURE` keeps `msi4nt <version> (c) 2026 Yeo Kheng Meng` (owner, 2026-11-23, asked whether to change it with the copyright holder: "Keep it") |
| Tagline | *Message-signaled interrupts (MSI / MSI-X) for Windows 2000 and XP drivers, with an API shaped like Vista's `IoConnectInterruptEx`.* |

## Settled facts (do not re-litigate)

- MSI: PCI 2.2 (1999). MSI-X: PCI 3.0 (2004). PCIe: 2003.
- Native Windows MSI starts with **Vista / Server 2008**. XP, 2003, 2000,
  NT 4 and NT 3.x have none; MSI devices are driven through INTx there,
  where they implement it ([MSI background](docs/msi-info/background.md)).
- No "NT 3.0" (NT starts at 3.1).
- MSI needs nothing from the OS - a write to `0xFEEx_xxxx` makes the LAPIC
  raise a vector - so a driver can supply it for its own device.
- APIC mode, not ACPI, is what matters for delivery.
- The target is x86 with the xAPIC (8-bit LAPIC IDs, no x2APIC); amd64 is
  added for XP x64 (and is meant to serve Server 2003 x64, which is
  outside the stated range; run there in QEMU on 2026-11-22) after
  2000/XP x86 (owner,
  2026-11-10; [design record 03](docs/contributing/design/03-hosted-builds.md)).
  The MSI4NT Monitor demo has an amd64 build too, `src/samples/demo/build.cmd
  amd64` (WDK 7.1) with an `NTamd64` models section in its INF (owner,
  2026-11-23: "Add amd64 build (Recommended)", to the question whether to add an
  amd64 demo build to the repo, since the demo built only for x86).
  The monitor's window title carries the version ("RDC MSI4NT Monitor 1.1.2",
  from `MSI4NT_VERSION_STRING`, which `build.cmd` reads from `msi4nt.h`), and
  the three Monitor screenshots were taken again, XP x64 from this tree's
  amd64 build (owner, 2026-11-23: "Yes: title + retake (Recommended)", to the
  question whether to add the version to the window title and retake the
  three screenshots). The monitor's source stands alone, with no build for
  another project (owner, 2026-11-23: "There is no msi4vxd yet, so we don't
  have to mention anything about it in msi4nt"), and nothing in the tree
  names it, `src/include/msi4nt.h` included; until the first release the
  header stays at 1.0.0 (owner, 2026-11-23: "Everything version in msi4nt
  should reflect 1.0.0").

Detail: [MSI background](docs/msi-info/background.md),
[NT HAL matrix](docs/msi-info/nt-hal-matrix.md).

## Scope

| OS | HAL | Path | Release |
|---|---|---|---|
| 2000, XP | APIC mode (`halaacpi`, `halmacpi`, `halapic`, `halmps`) | default WDM image with MSI4HLPR.SYS or the client's Resolve; fake IRQ: a private INTx vector or a claimed ISA IRQ, through the HAL | in the range (built first) |
| NT 4.0 | MPS HAL (`halapic`, `halmps`) | fake IRQ, classic image chosen by the kit without a macro (record 15): its thread bound with `ZwSetInformationThread` since 2026-11-21 (record 01, section 7.5); `msgping /own` passes on NT 4.0 SP1 in QEMU (section 7.7) | in the range: the attempt of roadmap Phase 5 worked and is kept (owner, 2026-11-22: "Yes, /own passing counts"; QEMU readings only; the attempt was decided 2026-11-16 and 2026-11-17) |
| 2000, XP | PIC mode (`hal.dll`, `halacpi.dll`) | `MSGIRQ_STATUS_HAL_UNSUPPORTED`, the stated behaviour (owner, 2026-11-16: roadmap Phase 6 is dropped); the client uses INTx | in the range: the refusal |
| NT 3.1, 3.5, 3.51 | NT 3.1: PIC mode only, it ships no APIC-mode HAL ([HAL matrix](docs/msi-info/nt-hal-matrix.md)); NT 3.5 and 3.51: never established | none | history: dropped (owner, 2026-11-17), no attempt then; NT 3.1 was roadmap Phase 7, closed as out of reach on 2026-11-16; NT 3.5 and 3.51 stood in Phase 5 until the drop. All three were taken up again by Phase 14 on 2026-11-22 (the PIC-mode row below) |
| NT 3.5, 3.51 | NT 3.5: `halmps.dll`; NT 3.51: `halapic.dll`, `halmps.dll` (from the CDs, 2026-11-22); none has started a system in QEMU | fake IRQ, legacy build, under the NT 3.51 DDK where needed: none built | history: reopened as an attempt (owner, 2026-11-22), roadmap Phase 14; the MPS route stays untested, since no MPS HAL of theirs started a system in QEMU (the PIC-mode row below is what was read) |
| NT 3.5, 3.51; NT 3.1 | Standard PC (`hal.dll`, PIC mode) | the PIC-mode path (classic image chosen by the kit; design records 11 and 15): its own use of the local APIC beside the HAL | Phase 14 (owner, 2026-11-22): NT 3.5 and 3.51 first, NT 3.1 after the path works there; before Phase 8's final run (owner, 2026-11-22). Closed 2026-11-22 on QEMU readings: `msgping /own` passes on NT 3.5 and NT 3.1; on NT 3.51 a message is lost now and then, allowed and documented (owner, 2026-11-22; design record 11, section 10). Soaked (owner, 2026-11-22: "Soak them also"; QEMU readings): NT 3.5 and NT 3.1 pass `msgsoak`, NT 3.51 loses a message in every soak (design record 02, section 6.6). NT 3.51 kept, the limit stated plainly in the user documents, and its soak verdict `RESULT FAIL` (owner, 2026-11-22: "Keep, state it plainly"; the same section). Listed as supported on the PIC-mode path, read in QEMU only, in the README and the developer guide (owner, 2026-11-22: "Supported, QEMU-read (Recommended)", to the question of what they should say about NT 3.1/3.5/3.51; the roadmap has the words). **NT 3.51's loss fixed** (design record 11, section 14: the connection made `Latched`; NT 3.51's soaks pass), and the user documents now say that in QEMU every message is delivered on the three, with the one remaining condition stated and a recovery for it built (owner, 2026-11-22: "Update docs; build recovery (Recommended)"; section 15): a line the client itself connected level-sensitive earlier in the boot can still have a message dropped by NT 3.51's HAL (and NT 4.0's `hal.dll`), which the library's thread finds and ends late (QEMU readings: 1 to 4 per run of 22,000 messages, every message delivered) |
| NT 3.1 to 4.0 under winwdm | APIC-mode HAL, or Standard PC with one processor and the library's HAL/local-APIC checks | the default x86 WDM image under WDMHOST.SYS with a host-provided or hosted MSI4HLPR endpoint | The 9x-compatible x86 sample passed plain `msgping` over ISA on NT 3.1, 3.51 and 4.0 and `msgping /own` on NT 3.1 and 4.0 in QEMU. The host package used on NT 3.1 supplied the lookup endpoint. [sample regression on NT](docs/RESULTS.md#9x-compatible-sample-regression-on-nt). Without winwdm, use the classic image selected when the kit has no IRP_MJ_PNP |
| XP x64 | the x64 HAL (APIC mode) | fake IRQ, amd64 build (WDK 7.1) | in the range (after 2000/XP x86) |
| Server 2003 x64 | the x64 HAL (APIC mode) | fake IRQ, amd64 build (WDK 7.1), the binary of XP x64; run in QEMU with XP x64's rows on 2026-11-22 | in the range, as XP x64 (owner, 2026-11-22: "Yes, add to the range", to the question "MSI4NT: Server 2003 x64 SP1 now passes in QEMU. Should it enter msi4nt's stated range and user documents (as XP x64 is)?") |
| Server 2003 x86 | as XP | the x86 build is meant to serve it; no run is recorded | not in the stated range, and out of the user documents until it is tested (owner, 2026-11-16) |
| Vista ... 10 | any | the header forwards to `IoConnectInterruptEx` (not in a `MSI4NT_NO_NATIVE` build) | after (validation) |
| 98, 98 SE, ME, with or without winwdm | - | the default x86 WDM image loads and refuses MSI (class 0); the client uses the line interrupt, also with the WDM 1.20 opt-in | stock 98 SE and ME passed INTx in QEMU (2026-11-28). The WDM 1.20 opt-in checks remain open. [Record 16](docs/contributing/design/16-default-image-and-helper.md#10-guest-readings) |

**Non-goals:**

- Patching, replacing or hooking `hal.dll`, `pci.sys` or the kernel.
- INTx delivery in the API; INTx fallback is the client's job.
- A resident driver, service or shared state between client drivers on the
  APIC-HAL path.
- Hibernation/resume on NT 4.0.
- NT 3.1, NT 3.5 and NT 3.51 were a non-goal (owner, 2026-11-17: no
  build, no attempt; history). NT 3.5 and 3.51 were reopened as an attempt
  originally planned for after the first release (owner, 2026-11-22;
  roadmap Phase 14). NT 3.1 joined Phase 14 on the PIC-mode path, and
  Phase 14 moved ahead of Phase 8's final run (owner, 2026-11-22).
  All three are now listed as supported on the PIC-mode path, read in
  QEMU only, NT 3.51 with its loss stated plainly (owner, 2026-11-22:
  "Supported, QEMU-read (Recommended)"; roadmap, scope decisions), the
  loss since fixed and the documents changed to say so (owner,
  2026-11-22: "Update docs; build recovery (Recommended)"), so
  they are no longer non-goals there.
- MSI delivery on a PIC-mode HAL (owner, 2026-11-16): the library
  refuses there, and NT 3.1, which has no other kind of HAL, is out of
  reach with it. Revived for Phase 14's systems (NT 3.5, 3.51 and
  3.1 on the Standard PC HAL; owner, 2026-11-22), not for 2000 and XP.
- DOS, Windows 3.x and 9x.
- Driver signing / WHQL.

## Architecture in brief

The library is compiled into each client driver. On an APIC-mode HAL it
connects a private INTx line or a claimed IRQ through `IoConnectInterrupt`.
It then programs the device's MSI capability with that vector and the
LAPIC ID of one CPU in its affinity. MSI bypasses the IOAPIC, lands on the same IDT vector, and the
HAL dispatches the driver's ISR and issues the EOI. A miniport whose port
driver owns the interrupt uses *attach mode*: the library programs the
device against the vector the port driver already services and connects
nothing. Two drivers, even with different versions of the header, cannot
conflict, because neither writes anything outside its own device. Before
Vista a device gets one message, so multi-queue clients demultiplex on it.

Detail: [architecture](docs/contributing/architecture.md) and
[design record 01](docs/contributing/design/01-fake-irq.md).

## Rules that bind every change

The full list, with the reason for each, is
[implementation invariants](docs/contributing/implementation-invariants.md).
The ones most easily broken:

- The library writes nothing outside the client's own device: no IDT, no
  LAPIC, no IOAPIC, no global named object. The one exception is the
  ISA claim, which reserves an ISA interrupt (or, from its second
  pool, an IOAPIC input above 23) through the system's resource reporter.
  The older NT reporter requires a name for the claim's owner device
  object (record 05, section 2.2). The second pool keeps the driver's own
  record of upper translations for the boot in one volatile registry
  key named by the driver's service, and nothing else. The second is the
  published state: a diagnostic snapshot per function in the volatile
  key `HARDWARE\msi4nt-state`, written at the five calls and never read
  back, with the copy's event history as one more value of its key,
  written at the same calls and at its other calm points. Publication
  is on for NT 3.1 to 4.0 too, both class 4 under any eligible WDM layer
  and the legacy build; `MSI4NT_NO_PUBLISH` opts out (owner, 2026-11-27).
  Before 2000, registry and thread handles omit `OBJ_KERNEL_HANDLE`,
  and each is opened and closed within the same library call, in the
  calling process's table only for that call. Every classic image closes
  its thread creation handle at once and holds an object reference
  (record 15)
  ([design record 07](docs/contributing/design/07-published-state.md),
  [record 08](docs/contributing/design/08-event-history.md);
  [implementation invariants](docs/contributing/implementation-invariants.md)).
- Only a private pin is borrowed (`CmResourceShareDeviceExclusive`, or the
  client's `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE`). Connect tries it first,
  then the claim route after a safe refusal, unless `NO_ISA` is set.
  `ISA_LINE` skips the own line and is invalid with either of those flags.
  No vector or claim is released while its device may still send.
  A device that cannot be silenced is quarantined.
- Every x86 WDM build without `MSI4NT_CALLER_AFFINITY` may take class 4
  with WDM 1.10, `PsGetVersion` major 3 or 4 and the resolved names
  `KeSetSystemAffinityThread`, `KeQueryActiveProcessors` and
  `KeGetCurrentProcessorNumber`; the arrival look guards each binding.
  Any WDM layer passing the checks is eligible. The default and compatibility hosted
  variants first require the NT verdict of record 16. The PIC path is
  compiled in unless `MSI4NT_NO_PIC_MODE`, taken only on class 4 with
  `KeQueryActiveProcessors() == 1h` and the library's HAL/local-APIC
  reads. `MSI4NT_PIC_ENABLE` is legacy-only; the WDM image never enables
  the local APIC ([design record 14](docs/contributing/design/14-one-wdm-image.md),
  owner, 2026-11-27). WDMHOST needs record 0045, sections 3.1, 3.2 and
  3.7 (no release with it yet): binding affinity and the processor-number
  name. An older host missing that name is refused; on one processor
  a no-op affinity routine is correct. The legacy build keeps working
  without any WDM layer. MSI only when the driver asks through msi4nt's
  connect; no registry switch.
- No build-choice macro is needed: the kit's IRP_MJ_PNP selects WDM;
  without it the header selects the classic image. MSI4NT_CLASSIC_NT
  is only an advanced override for a classic driver built with a later kit.
- The default x86 image imports only names 98 FE, 98 SE and ME export
  (test/build/imports-default.txt, check-98.py). It obtains NT's lookup
  from MSI4HLPR.SYS or MSGIRQ_HOST.Resolve. The WDM image checks the
  platform before asking the WDM level. A client can supply the answer
  in MSGIRQ_HOST.Platform. Zero-initialize the table. Only the exact NT
  and VMM magic values supply an answer. On x86 with no host answer,
  the NT selector and WDM 1.10 checks precede ProductOptions. No lookup
  on qualifying NT means InitReason 8, MSGIRQP_HAL_NO_LOOKUP, and the
  image still loads (record 16).
- Deprecated HOSTED and LOADS_ON_9X names retain record 03's hosted
  imports and the driver's Resolve, including ZwOpenKey/ZwClose for
  the NT confirmation when the host has no platform answer. They are
  compatibility names, not normal build choices.
- The ISR takes `(Interrupt, Context, MessageID)`: exactly Vista's
  `PKMESSAGE_SERVICE_ROUTINE` shape. Attach mode has none: the port
  driver's callback is the ISR.
- One connection per PCI function; re-arm only through the client's
  `MsgIrqReArm`.
- The processor-bound work, `IoConnectInterrupt` and
  `IoDisconnectInterrupt` run on the library's own thread and the
  caller's thread affinity is never touched; without
  `MSI4NT_CALLER_AFFINITY` no reference to
  `KeRevertToUserAffinityThread` is emitted. The thread is joined by
  `MsgIrqUninitialize`, never abandoned.
- Exactly one EOI per physical interrupt, and on the fake-IRQ path it is the
  HAL's: the library issues none.
- The library never has MSI and INTx enabled at once, and the client's
  device interrupt causes are masked whenever a connection is made or
  broken.
- No static import of anything newer than the oldest OS a build targets:
  Vista+ routines are resolved at run time. The classic image imports
  only the 26 names all NT 3.1/3.5/3.51/4.0 kernels and HALs export
  (imports-classic.txt; imports-classic-nopub.txt omits the three
  publication names). NtSetInformationThread binds only its own system
  thread on more than one processor; PsGetVersion and the two HAL
  ByOffset routines are resolved by the classic reader (record 15).
- ISRs never block.
- An `SPDX-License-Identifier` as the first comment line of every source
  file: `MPL-2.0`, followed by the copyright line. Markdown files carry
  no such line: they are under CC BY 4.0 as a whole (`LICENSE-docs.md`).

## Provenance (non-negotiable)

Never in the tree, and never used as a reference while writing code:

- leaked Microsoft source of any Windows version;
- Microsoft DDK/WDK/SDK files (`ntddk.h`, `wdm.h`, samples, `build.exe`,
  ...) - build docs say "install DDK X and set `DDK_ROOT`";
- code, comments or struct layouts from ReactOS, Wine, Linux, FreeBSD or QEMU
  (reading them for behaviour is fine; write from the spec).

AI-assisted code meets the same rules: an assistant works from the
specifications, is never asked to recall leaked or DDK source, and what it
writes is reviewed for copying before it is committed.

Detail and housekeeping: [legal and provenance](docs/contributing/legal-provenance.md),
including section 4 on AI-assisted code.

## Where to start

| Task | Read |
|---|---|
| What to do next | [roadmap](docs/contributing/roadmap.md) (phases and open questions) |
| Writing or using the header | [API](docs/using/api.md) |
| Adding it to a driver | [integration](docs/using/integration.md) |
| How delivery works | [design record 01](docs/contributing/design/01-fake-irq.md) |
| Automatic and explicit claims, route order and overrides | [design record 05](docs/contributing/design/05-extra-interrupt.md) |
| A driver that must supply pool, configuration access or imports; amd64 | [design record 03](docs/contributing/design/03-hosted-builds.md) |
| One WDM image for 2000/XP and NT under WDMHOST | [design record 14](docs/contributing/design/14-one-wdm-image.md) |
| Programming MSI and MSI-X | [design record 04](docs/contributing/design/04-msi-programming.md) |
| Samples and proving it works | [design record 02](docs/contributing/design/02-sample-drivers.md) |
| Toolchains, VMs, test devices | [build and test](docs/contributing/build-and-test.md) |
| Where code goes | all source under `src/`; layout in [source files](docs/contributing/source-files.md) |
| Per-phase reading list | [`docs/README.md`](docs/README.md) |

## Commits and credit

- Commit messages carry no attribution trailer (`Co-Authored-By` or any
  other). The README Credits lists only Yeo Kheng Meng as author and
  initial concept (owner, 2026-11-28). The record of who wrote and
  reviewed the work is kept outside the repository.
- No tracked file names the review tool, a review round or a finding
  number. Cite the date, the roadmap question or the record and section
  that holds the result instead, and say "reviewed and revised" at most.
  No tracked file cites one of this repository's own commits by hash or
  names a development branch: the history is published as a single
  commit. A release package's `readme.txt` names the release tag a
  reader can check out to get its source.

- Every commit that changes `src/include/msi4nt.h` sets `MSI4NT_DATE` and
  the header comment's "Last edited" line to that day, and bumps
  `MSI4NT_VERSION_MAJOR`, `_MINOR` or `_PATCH` (with the comment's "Version"
  line) for the change: major for an incompatible change to the API or the
  signature, minor for an addition, patch for a fix or a comment. No version
  had been released when the rule was set, and the numbering scheme was to be
  chosen when the first release was cut (`releases/README.md`); until then the
  header stayed at 1.0.0, its date still updated with each change, and this
  rule applies from that release on (owner, 2026-11-23: "msi4nt header file should contain version code,
  date last edited as well."). Version 1.0.0 is the first release
  (`README.md`, "Status"). Version 1.1.0, the second release, adds
  the optional `MSGIRQ_HOST.Platform` field, which uses magic
  values ([API](docs/using/api.md#routine-lookup-and-the-helper)).
  Version 1.1.1, the third release, lets the header build with Open
  Watcom and MinGW-w64; its interface is that of 1.1.0.
  Version 1.1.2, the fourth, corrects faults after sleep and when a card
  is exchanged; its interface is that of 1.1.1.
  `test/host/check-header.ps1`, run first by
  `test/host/run.cmd`, fails when the comment lines differ from the macros
  or the date is older than the last commit that touched the header.

## Keeping the docs true

Each fact has one owner document; others link to it. When a decision changes,
update the owning document and, if it is listed here, this file. A new design
gets the next number in [`docs/contributing/design/`](docs/contributing/design/README.md).
An open question that gets answered moves out of the roadmap's table into the
document that owns the subject.
