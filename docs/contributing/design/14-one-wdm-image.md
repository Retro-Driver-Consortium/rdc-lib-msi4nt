# 14 - One WDM image: class 4 and the PIC-mode path in every x86 WDM build

**Route update (owner, 2026-11-28).** ISA support is present in
the default and compatibility hosted images. Connect tries an
acceptable own line first, then an existing or automatic ISA claim.
The flags in [record 05](05-extra-interrupt.md) can force or skip
the claim route. Class-4 admission and the PIC-mode checks still
apply. The [2026-11-28 route results](../../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides)
record the NT 3.1, NT 3.51 and NT 4.0 WDMHOST runs.

**Update, owner, 2026-11-27:** [Record 16](16-default-image-and-helper.md)
supersedes the build choices below. The default x86 WDM image imports
only names 98 FE, 98 SE and ME export and uses MSI4HLPR.SYS or the
driver's Resolve on NT. The kit selects the classic image when
IRP_MJ_PNP is absent; no build-choice macro is needed. The old
MSI4NT_HOSTED and MSI4NT_LOADS_ON_9X names remain accepted with the
earlier hosted import set and the driver's resolver. The earlier
build decisions below are historical.

Design record for rdc-winwdm's one-image goal in msi4nt: the class-4
rule of [design record 12](12-hosted-older-nt.md) and the PIC-mode path
of [design record 11](11-pic-mode.md) and [design record
13](13-hosted-pic-mode.md) compiled into every x86 WDM build, default or
hosted, and chosen at run time, so that one image serves 2000 and XP
natively and NT 3.1 to 4.0 under rdc-winwdm's `WDMHOST.SYS`, and no
driver writer builds a separate "hosted" image to be served there
(maintainers, 2026-11-27):

> "rdc-winwdm's goal is ONE WDM 1.0 driver binary everywhere
> (98/ME/2000/XP natively, 95 and NT 3.1-4.0 through WDMHOST). msi4nt must
> therefore not force driver writers to build a separate 'hosted' image:
> make the normal WDM image work on 2000/XP AND on NT 3.1-4.0 under
> WDMHOST, selected at run time." and "The image imports only names present
> on 2000/XP that WDMHOST also answers; everything else via
> MmGetSystemRoutineAddress at run time. The legacy build
> (MSI4NT_CLASSIC_NT, native NT drivers) stays as it is. Decide whether a
> separate hosted build remains at all (recommend: retire it, the WDM build
> is the one image) and record it."

Status: **built** (2026-11-27): the header carries the change, and the
decisions of Q26 to Q29 are taken by their recommended options under the
standing instruction, delegated (owner, 2026-11-27). Q27's recommended
option deviates from the maintainers' own recommendation in the goal
above; their confirmation came the same day, so Q27 is decided (b): the
hosted build is kept as the import-restricted variant. Later the same day the
owner revised the design (owner, 2026-11-27): remove `WkHostVouch`; on
NT 3.1-4.0 rely only on standard 2000/XP/WDM names plus the library's
own checks. [Record 12](12-hosted-older-nt.md) and [record
13](13-hosted-pic-mode.md) record that revision; this record is rebuilt
on it. Roadmap Phase 15 and Q26 to Q29.

## 1. What changes and why

After [design record 12](12-hosted-older-nt.md) and [design record
13](13-hosted-pic-mode.md), class 4 and the PIC-mode path live in the
hosted x86 build alone: `MSGIRQP_CLASS4` also required `MSI4NT_LOADS_ON_9X`,
and the path was `MSGIRQP_HOSTED_PIC`. A default WDM image refuses NT 3.1
to 4.0 under the host with `MSGIRQ_STATUS_UNSUPPORTED` (record 03,
section 4, item 2), so a driver whose one binary must be served there
has to build a separate hosted image. That is what the goal above
removes: this record moves class 4 and the path into every x86 WDM
build, so a default and a hosted image now differ only in their import
set and in what the client supplies (record 03), and nothing of the two
records changes except which build carries it.

The owner revised the design later the same day (owner, 2026-11-27):
"remove WkHostVouch from msi4nt. On NT 3.1-4.0 rely only on standard
2000/XP/WDM names plus msi4nt's own checks." Class 4 is then taken when
WDM 1.10 or later is available, the standard names resolve and the
library's own arrival look passes, and the PIC-mode path when class 4
has one processor, instead of on the host's word; the floor stays at
WDM 1.10 (not lowered to 1.00), and MSI is taken only through msi4nt's
connect, with no registry switch. The four confirmed points are recorded
in record 12, section 3.1, and the PIC gate in record 13, sections 3.2
and 3.3. The header change:

- **`MSGIRQP_CLASS4`** is `x86 && !MSI4NT_CLASSIC_NT &&
  !MSI4NT_CALLER_AFFINITY` (it also required `MSI4NT_LOADS_ON_9X`). The
  default x86 WDM build now takes class 4 at run time. The legacy build
  is unchanged (its own build for NT 4.0 and NT 3.x, no host to ask);
  amd64 has no NT 3.1 to 4.0; `MSI4NT_CALLER_AFFINITY` reverts its
  caller's thread and the host answers no revert (record 12, section 3.1).
- **`MSGIRQP_WDM_PIC`** is `MSGIRQP_CLASS4 && !MSI4NT_NO_PIC_MODE`
  (replacing `MSGIRQP_HOSTED_PIC`): the PIC-mode path of records 11 and
  13 is compiled into every x86 WDM build (default or hosted) by
  default, taken only on class 4 with one processor
  (`KeQueryActiveProcessors() == 1h`; record 13, section 3.2). New
  opt-out macro `MSI4NT_NO_PIC_MODE` (WDM builds only: an error with
  `MSI4NT_CLASSIC_NT`, an error with `MSI4NT_PIC_MODE`).
  `MSI4NT_PIC_MODE` in a WDM build is accepted (redundant) where the
  path is compiled (x86, no `MSI4NT_CALLER_AFFINITY`) and refused
  otherwise. `MSGIRQP_PIC` is `(MSI4NT_CLASSIC_NT && MSI4NT_PIC_MODE) ||
  MSGIRQP_WDM_PIC`, and replaces every code use of
  `defined(MSI4NT_PIC_MODE)`.
- **`MSI4NT_PIC_ENABLE`** (record 11, section 13) is legacy-build only.
  **`MSI4NT_TEST_PIC_NOTE_PORT`** (record 11, section 15) is now for any
  test build with the PIC path (any build that has `MSGIRQP_PIC`).
- **The pure rules**: `MsgIrqpSystemClass(Wdm110, Wdm60, HaveVersion,
  Major, NtNames, Class4Build)` - class 4 iff `Class4Build && Wdm110 &&
  HaveVersion && Major` in {3,4} `&& NtNames`, where `NtNames` is
  `KeSetSystemAffinityThread`, `KeQueryActiveProcessors` and
  `KeGetCurrentProcessorNumber` all resolving (`MsgIrqpNtNames`), asked
  only where the version floor of 2000 is not met - and
  `MsgIrqpPicAllowed(WdmBuild, System, OneProcessor)` (record 13,
  section 3.3). The `Vouched` and `PicWord` inputs of the first draft
  are gone with `WkHostVouch`.
- **Imports: unchanged by this record.** `imports-default.txt` had 33
  names here; record 16 now owns that list (31 names).
  `imports-hosted.txt` (12) stays as it is; the legacy
  lists change only with the publication's names of record 07, section
  8, not with this record. The default build asks its resolver (the
  client's `Resolve`, else `MmGetSystemRoutineAddress`, which it
  imports) for `PsGetVersion` once WDM 1.10 is answered, and for
  `KeSetSystemAffinityThread`, `KeQueryActiveProcessors` and
  `KeGetCurrentProcessorNumber` only where the version floor of 2000 is
  not met, as the hosted build does; none of them is imported except
  `KeQueryActiveProcessors`, which the default build already imports for
  its 2000/XP path.

## 2. What it rests on

- **Record 12's class 4**, as the owner revised it later that day
  (section 3.1): class 4 when WDM 1.10 or later is available,
  `PsGetVersion` answers a major of 3 or 4, and the three 2000-style
  affinity names resolve, with the arrival look through the resolved
  `KeGetCurrentProcessorNumber` (section 3.2) as its guard, and the
  library's own handles opened without `OBJ_KERNEL_HANDLE` on the kernel
  before Windows 2000 (record 07, section 8). Only the build that
  carries it changes.
- **Record 13's PIC-mode path in a WDM build**, as the owner revised it
  later that day: taken on class 4 with one processor
  (`KeQueryActiveProcessors() == 1h`, section 3.2), record 11's
  admission and EOI rule the only gate, `MSI4NT_PIC_ENABLE` not offered
  there (section 3.1); the host's word for the path is gone (section
  3.3). Only the build that carries it changes.
- **Record 03's import sets and path selection**: the hosted set (12
  names, section 2) and the default build's (then 33 names, section 7;
  record 16 now owns the list of 31), neither changed by this record;
  the default build's route to configuration space, pool
  and the routine lookup (section 7).
- **The import evidence, read for this record** (not a tool kept in
  msi4nt's tree): the four systems' own kernel and HAL export tables were
  read against rdc-winwdm's record 0045, and the default build's then 33
  names all resolve under `WDMHOST.SYS` on NT 3.1 (20 answered by the
  host), NT 3.5 (15), NT 3.51 (15) and NT 4.0 (14); the hosted build's
  12 do too (5/3/3/3). Windows 2000 RTM's and SP4's export catalogs have
  all 33, and the default build with this exact list was run on XP SP3
  and 2000 SP4 (records 02 and 05). The run-time names on class 4 -
  `PsGetVersion` (the host's, its record 0003, section 3.7),
  `KeSetSystemAffinityThread`, `KeQueryActiveProcessors` and
  `KeGetCurrentProcessorNumber` (record 0045, sections 3.1, 3.2 and
  3.7) - are answered by `WDMHOST.SYS`. That is what lets the default
  image load under the host at all: record 12, section 3.1, refused the
  default build there because its imports would not resolve on NT 4.0
  without the host.

## 3. The design

### 3.1 The one image (Q26)

| | One image | For | Against |
|---|---|---|---|
| (a) every x86 WDM build serves class 4 at run time, no build flag | one image for 2000/XP natively and NT 3.1 to 4.0 under the host, chosen at run time; nothing to build | none |
| (b) keep class 4 hosted-only | the build of record 12 | against the goal: a driver writer still builds a separate image |

**Recommended: (a).** **Decided: (a)**, by the recommended option under
the standing instruction, delegated. The change is `MSGIRQP_CLASS4` of
section 1: the input that named the hosted build is now the
`Class4Build` input, TRUE in every x86 WDM build without
`MSI4NT_CALLER_AFFINITY`. What else gates class 4 is record 12's rule
(section 3.1), as the owner revised it later that day.

### 3.2 The hosted build: kept as the import-restricted variant (Q27)

| | The hosted build | For | Against |
|---|---|---|---|
| (a) retire it | the maintainers' own recommendation; one fewer build | breaks the one binary that must also load on 98/ME (below) |
| (b) keep it ONLY as the import-restricted variant of the same WDM image for a driver whose one binary must also load on Windows 95/98/ME, with no run-time difference from the default build on any NT system | the one 98/ME binary keeps loading; on NT the hosted build is the same image as the default build | a second build remains |
| (c) keep as is (a separate route to NT 3.x/4.0) | nothing to change | the separate route is now redundant |

**Recommended: (b).** **Decided: (b)**, by the recommended option under
the standing instruction, delegated. The maintainers' goal above
recommends retiring it, so (b) deviates from that recommendation and was
marked for the maintainers' confirmation; the confirmation came the same
day, so (b) stands.

Why (b): 98's NTKERN does not export `MmGetSystemRoutineAddress`,
`HalGetBusDataByOffset`, `HalSetBusDataByOffset`, `ExFreePoolWithTag` or
`KeQueryActiveProcessors` (rdc-usb-windows's gap analysis and
rdc-winwdm's catalogs; `MmGetSystemRoutineAddress` only "partial" there,
under the WDM 1.20 opt-in), so a default image does not load on 98/ME.
rdc-usb-windows's `rdcuxhci.sys` is one binary for 98/ME/2000/XP and NT
under the host and needs the hosted variant ("98/ME unchanged"); retiring
it would break that image. Either variant is one image, and neither is
needed for NT 3.x/4.0 under `WDMHOST.SYS` any more, since class 4 and
the PIC-mode path are now in the default build too. The consequence: the
hosted build stays, but only as the import-restricted variant; its role
as the separate route to NT 3.x/4.0 is gone, and on every NT system it
behaves exactly as the default build does, the difference being the 12
imports and the client-supplied pool, configuration access and resolver
(record 03).

### 3.3 The PIC-mode path in the WDM build (Q28)

| | The PIC-mode path | For | Against |
|---|---|---|---|
| (a) compiled in by default on x86, `MSI4NT_NO_PIC_MODE` leaves it out | no driver writer builds a different image to be served on the Standard PC HAL | the path's code is in every default image, off unless class 4 has one processor |
| (b) opt-in with `MSI4NT_PIC_MODE` | the smaller image is the default | a driver writer must build a second image for the Standard PC HAL |

**Recommended: (a).** **Decided: (a)**, by the recommended option under
the standing instruction, delegated. The change is `MSGIRQP_WDM_PIC` of
section 1: the path is compiled into every x86 WDM build unless
`MSI4NT_NO_PIC_MODE`, and at the connect the WDM build's admission is
the same call the hosted build made (record 13, section 3.2) - class 4
with one processor, every other system refused with
`MSGIRQ_STATUS_HAL_UNSUPPORTED` as a WDM build without the path
refuses. The legacy build is unchanged: `MsgIrqpPicAllowed` is constant
TRUE there, and record 11's path is its own admission's gate.

The maintainers' words on what the WDM image's path does (kept for the
README and the integration guide): on a PIC-mode HAL msi4nt uses the
local APIC only if the firmware left it enabled (virtual wire through
the local APIC); with it disabled in the BIOS, virtual wire through the
I/O APIC, or x2APIC, the connect is refused
(`MSGIRQ_STATUS_HAL_UNSUPPORTED`) and the driver uses its line interrupt;
the WDM image never enables it, the legacy build can with
`MSI4NT_PIC_ENABLE`. The line-interrupt fallback is the driver's job
(non-goal of the library: INTx delivery).

### 3.4 The facts on class 4 (Q29)

None: facts. The default build under the host, on class 4, meets the
same things the hosted build met, by its own static imports rather than
the client's:

- **Pool** `ExAllocatePoolWithTag` / `ExFreePool` (the host answers
  `ExAllocatePoolWithTag` on NT 3.1).
- **Configuration space** by `IRP_MN_READ_CONFIG` / `IRP_MN_WRITE_CONFIG`
  to the PDO's stack (`WDMHOST.SYS`'s PDO answers them) or the client's
  `ConfigAccess`; `HalGetBusDataByOffset` / `HalSetBusDataByOffset` (the
  host answers).
- **The resolver** `MmGetSystemRoutineAddress` (the host answers it with
  its own table, record 0045, section 2).
- **`PsCreateSystemThread` without `OBJ_KERNEL_HANDLE`** (record 07,
  section 8): on class 4 the library opens the thread's handle without
  the bit - a kernel before Windows 2000 has none - and closes it within
  the same call; the host's override of the bit (record 0045, section
  3.6) is no longer relied on.
- **Published on class 4** (record 07, section 8, 2026-11-27): class 4
  publishes as 2000 and XP do (`MsgIrqpPublishes(4)` TRUE); until then
  nothing was published there, as in the hosted build.

### 3.5 One image's behaviour by system

- **2000, XP and 2003 (major 5) and Vista and later (6)**: exactly as the
  WDM build before. `PsGetVersion` answers 5 or more, so the three
  class-4 names are never asked, class 4 is FALSE,
  `MsgIrqpPicAllowed(TRUE, 5 or 6, x)` is FALSE, so a line below `50h`
  is refused `MSGIRQ_STATUS_HAL_UNSUPPORTED` exactly as before, the PIC
  trampoline is never installed, and the thread's PIC watch list is
  always empty (it waits with no timeout, as before).
- **NT 3.1 to 4.0 under a WDM layer that answers the names**: WDM 1.10
  or later, `PsGetVersion` a major of 3 or 4, and the three 2000-style
  affinity names resolving: class 4. The older-kernel refusal of record
  03, section 4, item 2, is lifted; the processor's number is asked of
  the layer (Q19 (a)); an APIC-mode HAL takes the fake-IRQ path. There
  is no host's word: the layer's `KeSetSystemAffinityThread` must really
  bind, and the arrival look (record 12, section 3.2) is what shows it.
- **With one processor too** (`KeQueryActiveProcessors()` answering
  `1h`): the PIC-mode path on the Standard PC HAL (Q20 (b), Q24
  revised), never enabling the local APIC (Q22 (a)); NT 3.1 is served
  (Q25 (a)).
- **NT 3.1 to 4.0 under a layer that does not answer the names** (an old
  `WDMHOST.SYS` without `KeGetCurrentProcessorNumber`, or another
  layer): refused, `MSGIRQ_STATUS_UNSUPPORTED`, as now.
- **98, 98 SE and Me**: refused. The original default image fails to
  load because 98's NTKERN lacks `MmGetSystemRoutineAddress`,
  `HalGetBusDataByOffset`, `HalSetBusDataByOffset`, `ExFreePoolWithTag`
  and `KeQueryActiveProcessors` (section 3.2). The hosted variant loads
  and refuses. Stock Windows 98 and 98 SE (WDM 1.00) and Me (WDM 1.05)
  fail the WDM 1.10 test before routine lookup (record 12, section 3.1).
  Record 16 supersedes this record's default import contract.
- **amd64**: no class 4, no PIC path (unchanged).

### 3.6 The host's version

`WDMHOST.SYS` whose `KeSetSystemAffinityThread` really binds and which
answers `KeGetCurrentProcessorNumber`: rdc-winwdm's record 0045
(sections 3.1, 3.2 and 3.7; its `WkHostVouch` export is being dropped by
the winwdm lane). No rdc-winwdm release with it is cut yet. An older
`WDMHOST.SYS` that does not answer `KeGetCurrentProcessorNumber` is
refused: `MsgIrqInitialize` succeeds with `MSGIRQ_MODE_NONE`, and a
later `MsgIrqConnect` returns `MSGIRQ_STATUS_UNSUPPORTED`; on one
processor an older host that answered it would be served, since a no-op
binding is right there. On two processors a host whose
`KeSetSystemAffinityThread` does nothing is caught by the arrival look
of record 12, section 3.2, and the connect fails cleanly, so the driver
uses its line interrupt.

## 4. What the client must do

- **A driver that serves only NT** (2000/XP natively and NT 3.1 to 4.0
  under the host) builds the default image and needs no flag: class 4
  and the PIC-mode path are chosen at run time.
- **A driver whose one binary must also load on 98/ME** still builds with
  `MSI4NT_LOADS_ON_9X` (the import-restricted variant, record 03); on NT it
  now behaves as the default build does.
- **`MSI4NT_NO_PIC_MODE`** leaves the PIC-mode path out of a WDM image
  (a driver that will never be served on the Standard PC HAL).
- **MSI only when the driver asks through msi4nt's connect; no registry
  switch** (owner, 2026-11-27).
- Record 12, section 4, and record 13, section 4, still hold for a
  driver that runs under a WDM layer: pass the layer's names through its
  resolver unchanged (a resolver that filters names must answer
  `PsGetVersion`, `KeSetSystemAffinityThread`, `KeQueryActiveProcessors`
  and `KeGetCurrentProcessorNumber` - now true of a default build that
  is given a client `Resolve` too). Class 4 follows the private line and
  ISA claim policy in [record 05](05-extra-interrupt.md). Pass
  `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE` only when the line is physically the
  device's alone, and never connect the line itself before connecting
  through the library in the same boot. Nothing else changes, and
  `MsgIrqUninitialize` is required on every way out, as now.
- **The classic build is one image and keeps working without WDM**
  (owner, 2026-11-27; [record 15](15-one-classic-image.md)). A driver
  for plain NT 3.1 to 4.0 (native, no rdc-winwdm) links `MSI4NT_CLASSIC_NT`
  and needs nothing else: one image for NT 3.1, 3.5, 3.51 and 4.0, PIC
  or APIC mode at run time. `MSI4NT_NT35`, `MSI4NT_NT31` and
  `MSI4NT_PIC_MODE` are no longer build choices (accepted and ignored),
  and `MSI4NT_PIC_ENABLE` stays classic-only and optional. The README's
  section and its "Is it for me?" table keep saying which build to link.

## 5. How it will be tested

- **Host tests** (`test/host/test_core.c`): the proof that 2000, XP and
  later behave exactly as the WDM build before (section 3.5's first
  point), beside the existing class-4 and PIC tests reworded from
  "hosted" to "WDM build". The class-4 rule is tested over WDM floors,
  version availability and majors and every combination of the three
  names; a missing name, an absent `PsGetVersion` and an absent
  `KeGetCurrentProcessorNumber` are each refused; class 4 publishes
  (record 07, section 8). The PIC gate is class 4 and one processor;
  every other combination, a two-processor class 4 among them, refused.
- **Configuration builds** (`test/build/run.cmd`): the default x86
  config now compiles class 4 and the PIC path; `picwdm`
  (`MSI4NT_PIC_MODE` with a default build) now compiles and is held to
  `imports-default.txt`; new configs: default x86 with
  `MSI4NT_NO_PIC_MODE`, the then-separate ISA configuration, and a
  default IDT-reject test build with the path. Refused at compile time:
  `MSI4NT_NO_PIC_MODE` with `MSI4NT_CLASSIC_NT`, `MSI4NT_NO_PIC_MODE`
  with `MSI4NT_PIC_MODE`, `MSI4NT_PIC_MODE` with
  `MSI4NT_CALLER_AFFINITY` (default and hosted), `MSI4NT_PIC_ENABLE`
  with any WDM build, `MSI4NT_PIC_MODE` on amd64 (default and hosted).
  Every image is still held to its unchanged import list, and the floor
  checks - each image asks `PsGetVersion`, and none imports
  `PsGetVersion`, `KeSetSystemAffinityThread` or
  `KeGetCurrentProcessorNumber`, and none names, resolves or imports
  `WkHostVouch` - are extended to the default images.
- **Guest readings** (Phase 15; QEMU), with rdc-winwdm's record 0045: the
  default build run under `WDMHOST.SYS` beside the hosted build, on NT
  4.0 SP1 on `halapic.dll` and on `halmps.dll` with two processors
  (the fake-IRQ path), on the Standard PC HAL of NT 3.1, 3.5, 3.51 and
  NT 4.0 `hal.dll` (the PIC-mode path with one processor), and the
  regressions on 2000, XP and XP x64 unchanged; the refusal under an
  old `WDMHOST.SYS` without `KeGetCurrentProcessorNumber`, a no-op
  affinity routine refused cleanly on two processors and allowed on one,
  and on 98/ME.

## 6. Open points

Q26, Q28 and Q29 are decided (delegated), and Q27 is decided (b),
delegated; the maintainers' confirmation against their own
recommendation to retire the hosted build came the same day, so (b)
stands. The owner's later
revision of the same day - remove `WkHostVouch`, class 4 by the standard
names and the arrival look, the PIC path by one processor - is recorded
here and in records 12 and 13; Q18 (b) and Q23/Q24 (no word; class 4 and
one processor) replace the earlier word-based decisions.

The 2026-11-28 QEMU regression with the 9x-compatible x86 sample passed over
ISA on NT 3.51 Standard PC and over ISA and the own line on NT 4.0 SP1
`halmps.dll` with two processors, both under WDMHOST. It also passed on
2000 and XP. The NT 3.1 Standard PC guest under WDMHOST passed
over ISA IRQ 3 and the own line after the sample fixes. Stock 98 SE
and ME passed INTx fallback. The WDM 1.20 opt-in runs and the other
unread cells in section 5's matrix remain open.
[Guest readings](16-default-image-and-helper.md#10-guest-readings)
