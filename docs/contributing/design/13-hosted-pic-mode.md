# 13 - The PIC-mode path in the hosted build under a WDM layer

**ISA route (owner, 2026-11-28).** The class-4 PIC path uses the
same own-line and ISA selection as other fake-IRQ builds. An ISA
translation must also pass the PIC checks described here. See
[record 05](05-extra-interrupt.md) for overrides, fallback and claim
ownership. The 9x-compatible x86 sample passed plain `msgping` on ISA IRQ 3
on NT 3.1 and 3.51 Standard PC under WDMHOST. On NT 3.1,
`msgping /own` also passed on the device's line.
[Sample regression on NT](../../RESULTS.md#9x-compatible-sample-regression-on-nt)

Design record for serving MSI and MSI-X from a hosted (`MSI4NT_LOADS_ON_9X`)
x86 image on a PIC-mode HAL of NT 3.1, 3.5, 3.51 and 4.0 (the Standard
PC HAL, `hal.dll`) when it runs under rdc-winwdm's `WDMHOST.SYS`, by the
PIC-mode path of [design record 11](11-pic-mode.md) (owner, 2026-11-27:
Q20 (b), over the recommended (a) of [design record
12](12-hosted-older-nt.md), section 3.3: put record 11's path into the
hosted x86 build). The owner's later decision replaces the host-specific
gate by class 4 and one processor plus the library's own reads. The
host's routines are in rdc-winwdm's record 0045, sections 3.1, 3.2 and 3.7. Status: **agreed** (2026-11-27); the owner decided
Q22 to Q25 by their
recommended options (a), then replaced Q23 by no word and Q24 by
class 4 and one processor (owner, 2026-11-27). It is built: the
host tests and the configuration builds pass. Roadmap Phase 15 and Q22 to Q25.

**Status, 2026-11-27:** [Record 14](14-one-wdm-image.md) supersedes this record's build split: every x86 WDM build without `MSI4NT_CALLER_AFFINITY` can take class 4, with the PIC-mode path compiled in unless `MSI4NT_NO_PIC_MODE`. The earlier decisions below remain history. The regression results above record the later guest run. [Record 15](15-one-classic-image.md) turns the legacy build this record refers to into one classic image for NT 3.1 to 4.0.

**Update, owner, 2026-11-27:** [Record 16](16-default-image-and-helper.md)
makes the default WDM image load on 98/ME and use MSI4HLPR.SYS or
MSGIRQ_HOST.Resolve on NT. The kit chooses the classic image without a
macro when IRP_MJ_PNP is absent ([record 15](15-one-classic-image.md)).
MSI4NT_CLASSIC_NT is an advanced override; MSI4NT_HOSTED and
MSI4NT_LOADS_ON_9X are deprecated compatibility names with the earlier
hosted import set. MSI4NT_LEGACY_NT aliases the classic override;
MSI4NT_NT35, MSI4NT_NT31 and MSI4NT_PIC_MODE are accepted and ignored
where formerly used. MSI4NT_NO_PIC_MODE opts out of the path and
MSI4NT_PIC_ENABLE remains classic-only. Earlier update notes and
readings below stay as history; new guest readings are owed.

## 1. What changes and why

Record 12 gives a hosted image class 4 on NT 3.1 to 4.0 under a WDM layer
that answers the standard names, and keeps the HAL rule: only an
APIC-mode HAL takes the
fake-IRQ path, a PIC-mode HAL is refused with
`MSGIRQ_STATUS_HAL_UNSUPPORTED` (the line's vector below `50h`,
`MsgIrqpLineCheck`). So NT 3.1, which has no other HAL, and NT 3.5,
3.51 and 4.0 on Standard PC stay on the line under the host. The owner
chose to serve them. The legacy build already does, through record 11's
path (QEMU readings on NT 3.1, 3.5 and 3.51, record 11, sections 10, 11
and 15); this record compiles the same path into the hosted build and
states the checks before it is taken.

## 2. What it rests on

- **Record 11's path, as built and read in the legacy build**: the line's
  own PIC vector (`30h` + *n*, IRQL 27 - *n*) delivered by the local APIC
  the firmware left enabled in virtual-wire mode; the connect-time reads
  of the local APIC (section 3); the trampoline's EOI after the client's
  routine, only when the vector is the highest in service, with
  interrupts disabled between the read and the write (section 4); the
  connection made `Latched` (section 14); the recovery of a message the
  HAL dropped, by the library's thread through `KeSynchronizeExecution`
  every 10 ms while a PIC connection lives (section 15); one processor
  only.
- **The hosted build's own replacements** for every legacy name that
  path uses (read from the header): the processor mask from the
  resolved `KeQueryActiveProcessors` (not `*KeNumberProcessors`); the
  thread's binding by the resolved `KeSetSystemAffinityThread` with
  class 4's arrival look through the resolved
  `KeGetCurrentProcessorNumber` (not `ZwSetInformationThread`); the
  thread's object by the resolved `ObfReferenceObject` (not
  `PsThreadType`); allocation and configuration access through the
  client's `MSGIRQ_HOST` (not `ExAllocatePoolWithTag` or the HAL's bus
  routines); the local APIC page mapped by `MmMapIoSpace`, which the
  hosted fake-IRQ path already does; `KeSynchronizeExecution`,
  `IoConnectInterrupt` and `IoDisconnectInterrupt`, already in the
  hosted import list. **The path adds no import and no resolved name to
  the hosted build**: `test/build/imports-hosted.txt` stays as it is.
- **What the path touches outside the client's device**: the local
  APIC's ID, version, task priority, spurious-vector, LVT, in-service
  and request registers (read), its EOI register (written, by the
  trampoline and the recovery only); the IDT (read, `sidt`, for the
  confirmation); the processor's interrupt flag around the EOI rule.
  Nothing else: no LVT, task priority, spurious-vector or MSR write
  (that is `MSI4NT_PIC_ENABLE`, section 3.1), no 8259 or IMCR port.
- **The host** (rdc-winwdm's record 0045): `IoConnectInterrupt` and
  `IoDisconnectInterrupt` answered by its interrupt table, which passes
  the vector, IRQL, mode and affinity to the kernel unchanged;
  `KeSynchronizeExecution` the kernel's own; the interrupt resource the
  client is given translated by the HAL's `HalGetInterruptVector`, so
  on Standard PC the line's own `30h` + *n* and 27 - *n*; the host
  writes nothing to the local APIC.

## 3. The design

### 3.1 The builds (Q22)

The PIC-mode path is now compiled into every x86 WDM build that takes
class 4, unless `MSI4NT_NO_PIC_MODE` ([14](14-one-wdm-image.md)).
`MSI4NT_PIC_MODE` is accepted but redundant there; it is refused on
amd64 or with `MSI4NT_CALLER_AFFINITY`, and with `MSI4NT_CLASSIC_NT` it
is accepted and ignored (the classic build carries the path by default;
[record 15](15-one-classic-image.md)). `MSI4NT_NT35` and `MSI4NT_NT31`
are no longer build choices (record 15): accepted and ignored.
`MSI4NT_PIC_ENABLE` (record 11,
section 13: writing the LVT, the task priority and the spurious-vector
register of a local APIC the firmware left disabled) is:

- (a) not offered with the hosted build (refused at compile time), so
  the hosted path only reads the local APIC and writes its EOI;
- (b) offered, with a host-specific contract covering those writes (history).

**Recommended: (a).** It is an option of the legacy build that no
hosted client asks for, its writes are machine-global and not undone,
and a board that needs it has not been read.

### 3.2 When the path is taken (Q24)

In a WDM build with the path, at connect, where `MsgIrqpLineCheck`
answers `MSGIRQP_LINE_NOT_APIC`, admission runs only on **class 4 and
one processor**, `KeQueryActiveProcessors() == 1h`, asked at connect on
class 4 only. Record 11's own HAL and local-APIC reads must also pass.
Otherwise the connect is refused `MSGIRQ_STATUS_HAL_UNSUPPORTED`.
Classes 5 and 6 never take the path: Phase 6's drop for 2000/XP stands.

Historical options:

- (a) class 4 with a separate host promise for the PIC path;
- (b) class 4 with the affinity promise alone and the path's own checks.

**Decided (owner, 2026-11-27): (a).**
**Replaced (owner, 2026-11-27): class 4 and one processor**, with the
library's own checks and no host-specific promise (section 3.3).

Everything else is record 11's, unchanged: the pin rule (record 01: the
line must be physically the device's alone, no other device wired to
it, which the client asserts by `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE`, off
by default, or a descriptor that says so; the library trusts that
assertion and cannot read it; the host reports every interrupt resource
shared, which is no evidence either way and does not authorize
the flag), the refused lines, the
`Latched` connect, the trampoline's EOI rule, the recovery on the
library's thread, the teardown's extra condition, the counters. The
recovery's thread is the hosted build's own, bound by the host's
`KeSetSystemAffinityThread` to processor 0, the only one.

### 3.3 No word: the library's own gate (Q23)

The original options, kept as history:

| Option | Historical rule |
|---|---|
| (a) separate PIC service | `WK_VOUCH_PIC` (2), version 1, from `WkHostVouch` |
| (b) extend the affinity service | version 2 of `WK_VOUCH_AFFINITY` |
| (c) no separate service | the affinity promise alone (Q24 (b)) |

**Decided (owner, 2026-11-27): (a).**
**Replaced (owner, 2026-11-27): no word.** One processor,
`KeQueryActiveProcessors() == 1h`, plus the library's own HAL and
local-APIC reads. No host-specific service is asked, resolved or stored.
`MsgIrqpPicAllowed(WdmBuild, System, OneProcessor)` permits a WDM
build only on class 4 with that mask. Record 11's `MsgIrqpPicLineOk`
and `MsgIrqpPicApicOk` check the Standard PC numbering and the enabled,
quiet local APIC; its admission also refuses more than one processor.

The owner's four confirmed decisions (2026-11-27; [12](12-hosted-older-nt.md),
section 3.1) are: any WDM layer passing the standard-name and arrival
checks; keep WDM 1.10; the PIC gate above; MSI only when the driver asks
through msi4nt's connect, no registry switch. A layer must preserve the
interrupt routines' normal vector, IRQL, mode and affinity semantics;
there is no extra host declaration of them.

### 3.4 NT 3.1 under the host (Q25)

Under the host NT 3.1 is class 4 when the host answers `PsGetVersion`
(major 3) and the three standard names resolve; its one HAL is
Standard PC, so the path is
the only one it can take. The hosted image is the same image as on NT
3.5 to 4.0; what the legacy NT 3.1 build had to replace (record 11,
section 11) is the host's matter there: the host's loader answers the
names NT 3.1 lacks (`KfRaiseIrql`, `KfLowerIrql`, `ExAllocatePoolWithTag`
among them) and the hosted build reaches configuration space through
the client's `MSGIRQ_HOST`, not the HAL. The options:

- (a) served by the same hosted image, read on an NT 3.1 Standard PC
  guest under the host;
- (b) left refused under the host (the legacy NT 3.1 build stays the way
  there).

**Recommended: (a)**, the owner having named NT 3.1 among the readings.

## 4. What the client must do

Record 12's list, and: use the default x86 WDM image, or the hosted
variant if it must also load on 95/98/ME; leave `MSI4NT_NO_PIC_MODE`
undefined ([14](14-one-wdm-image.md)); pass `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE` only when the
line is physically the device's alone (record 01's rule; under the host
the resource says shared whatever the wiring, which proves
nothing about whether the line is private), the flag off by default as a setting of the client's;
never connect the line itself before connecting through the
library in the same boot (record 11, section 15's remaining case), or
accept the recovery's late end. Use a WDM layer answering the 2000-style
names; WDMHOST needs record 0045, sections 3.1, 3.2 and 3.7 (no
release with it yet). Missing `KeGetCurrentProcessorNumber` means
`MSGIRQ_STATUS_UNSUPPORTED`; a no-op binding is correct on one processor.
MSI only when the driver asks through msi4nt's connect; no registry switch.

## 5. How it will be tested

- **Host tests** (`test/host`): class 4 and one processor in a WDM
  build with the path; every other combination refused, including a
  two-processor PIC host. Record 11's admission, EOI and recovery tests
  remain, including the library's own HAL and local-APIC checks.
- **Configuration builds** (`test/build/run.cmd`): the hosted build with
  `MSI4NT_PIC_MODE` through `ntddk.h` and `wdm.h`, as C and C++, held to
  `imports-hosted.txt` (no new import); refused at compile time: with
  `MSI4NT_CALLER_AFFINITY`, with `MSI4NT_PIC_ENABLE`, with
  `MSI4NT_NT35`, on amd64; the IDT-fault test build with the path; the
  legacy and other hosted images unchanged.
- **Guest readings** (Phase 15; QEMU), with rdc-winwdm's record 0045:
  rdc-usb-windows's `rdcuxhci.sys` in interrupt mode 4, built hosted
  with the path, under `WDMHOST.SYS` on NT 3.1, NT 3.5 and NT 3.51 on
  Standard PC and on NT 4.0 SP1 `hal.dll`, the guest configured so that
  the controller's line is private: class 4 and mask `1h`, the path taken on
  the line's vector `30h` + *n*, connect, sustained counted deliveries
  under disk and clock load, nothing left in service, disconnect and
  removal; the connect refused without `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE`;
  on NT 3.51 and NT 4.0 `hal.dll` the line first connected and
  disconnected `LevelSensitive` by the client in the same boot, then the
  path: the recovery's count, a late end within its period and a clean
  teardown (record 11, section 15); a test build whose IDT confirmation
  fails, run, the connect rolled back; the test driver's count of entries
  made inside its synchronized section, where it can be built hosted;
  on NT 4.0 `halmps.dll` with
  two processors, the fake-IRQ path of record 12 taken; a two-processor
  PIC host refused, and an older host missing a required name refused.

## 6. Open points

None. Q22 to Q25 are decided by the owner (2026-11-27); Q23 and Q24
were replaced later that day as recorded above. See the
[roadmap](../roadmap.md).
