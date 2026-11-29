# 12 - The hosted build on NT 3.1 to 4.0 under a WDM layer

Design record for serving MSI and MSI-X from a hosted (`MSI4NT_LOADS_ON_9X`)
image on NT 3.1, 3.5, 3.51 and 4.0 when it runs under a WDM layer that
answers the standard names the fake-IRQ path needs, in place of the
refusal of [design record 03](03-hosted-builds.md), section 4, item 2
(owner, 2026-11-27: "Do option 1", to the question whether msi4nt's WDM
build should serve those systems under rdc-winwdm's `WDMHOST.SYS`
instead of refusing). The layer's side is rdc-winwdm's design record
0045. Status: **decided** (2026-11-27): the
owner first chose (a) for Q18, then replaced it by (b) with Q19 (a)
as its guard; Q19 remains (a), Q20 (b) (record 13) and, for Q21,
the version reset to 1.0.0. It is built, in version 1.0.0: the host tests and the
configuration builds pass; nothing in it is read on a system yet.
Roadmap Phase 15 and Q18 to Q21.

**Status, 2026-11-27:** [Record 14](14-one-wdm-image.md) supersedes this record's build split: every x86 WDM build without `MSI4NT_CALLER_AFFINITY` can take class 4, with the PIC-mode path compiled in unless `MSI4NT_NO_PIC_MODE`. The earlier build decisions below remain history. The [route results](../../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides) record the later WDMHOST sample runs. [Record 15](15-one-classic-image.md) turns the legacy build this record refers to into one classic image for NT 3.1 to 4.0.

**Update, owner, 2026-11-27:** [Record 16](16-default-image-and-helper.md)
makes the default WDM image load on 98/ME and use MSI4HLPR.SYS or
MSGIRQ_HOST.Resolve on NT. The kit chooses the classic image without a
macro when IRP_MJ_PNP is absent ([record 15](15-one-classic-image.md)).
MSI4NT_CLASSIC_NT is an advanced override; MSI4NT_HOSTED and
MSI4NT_LOADS_ON_9X are deprecated compatibility names with the earlier
hosted import set. MSI4NT_LEGACY_NT aliases the classic override;
MSI4NT_NT35, MSI4NT_NT31 and MSI4NT_PIC_MODE are accepted and ignored
where formerly used. MSI4NT_NO_PIC_MODE opts out of the path and
MSI4NT_PIC_ENABLE remains classic-only. The dated readings below
record the earlier build policy.

## 1. What changes and why

Before this record a WDM build (default or hosted) asked the kernel's version through
its resolver and, on NT 3.1 to 4.0 under a WDM layer (WDM 1.10 answered,
a major version below 5), takes `MSGIRQ_MODE_NONE` and refuses every
connect with `MSGIRQ_STATUS_UNSUPPORTED` (record 03, section 4, item 2;
`MsgIrqpSystemClass`). It refuses for two reasons that record names: NT
4.0's kernel exports neither `KeSetSystemAffinityThread` nor
`KeQueryActiveProcessors`, which the WDM build's fake-IRQ path asks for
([01](01-fake-irq.md), section 7.3), and nothing in it was built or read
for those kernels outside the legacy build.

The one hosted client, rdc-usb-windows's `rdcuxhci.sys` in its interrupt
mode 4, runs on those systems under `WDMHOST.SYS`. rdc-winwdm's record
0045 makes that host supply the affinity routines correctly with one
processor and with several. The owner's later decision removes the
host-specific contract: accept any WDM layer that answers the standard
2000/XP/WDM names, with the library's own checks guarding the work.

## 2. What it rests on

- **The legacy build on NT 4.0** ([01](01-fake-irq.md), sections 7.4
  to 7.7; QEMU readings, 2026-11-21 and 2026-11-22): its thread bound by
  `ZwSetInformationThread(NtCurrentThread(), ThreadAffinityMask, ...)`,
  its arrival checked by `KeGetCurrentProcessorNumber()` at
  `DISPATCH_LEVEL` with at most 16 wait attempts, each a relative
  timeout of -1 (100 ns), with no clock-tick guarantee
  (`MsgIrqpArrive`, `MsgIrqpLookHere`), the mask from
  `*KeNumberProcessors`; `msgping /own` passes on NT 4.0 SP1 on
  `halapic.dll` and on a switched `halmps.dll` system with two
  processors. In every binding probe run the thread was on its
  processor at once.
- **The HAL probe on NT 4.0** (roadmap Q6; [01](01-fake-irq.md), section
  7.8): the probe the WDM and legacy builds share (local APIC present
  and enabled, the line's translated vector at or above `50h`)
  classified NT 4.0's two MPS HALs as APIC-mode and its Standard PC HAL,
  which leaves the local APIC enabled, as PIC-mode by the line's vector.
- **NT 3.x** ([HAL matrix](../../msi-info/nt-hal-matrix.md); roadmap Q8
  and Q9 (NT 3.5x)): NT 3.1 has a PIC-mode HAL only; NT 3.5's
  `halmps.dll` and NT 3.51's `halapic.dll` and `halmps.dll` started no
  system in QEMU; NT 3.5 and 3.51 export no `PsGetVersion` and no
  `ObfReferenceObject`. rdc-winwdm's host answers both (its record 0003,
  section 3.7, and its `src/host`).
- **The WDM layer's routines** (rdc-winwdm's record 0045, sections
  3.1, 3.2 and 3.7): `KeSetSystemAffinityThread` binds the thread,
  `KeQueryActiveProcessors` answers the processors that run, and
  `KeGetCurrentProcessorNumber` answers the current processor. The host
  answers `MmGetSystemRoutineAddress` with its own table and clears
  `OBJ_KERNEL_HANDLE` on a copy before thread creation (section 3.6).
  The library checks arrival itself; resolution alone proves no binding.

## 3. The design

### 3.1 The system-class rule (Q18)

The original options and their later assessment:

| | Rule on NT 3.1 to 4.0 under a WDM layer | For | Against |
|---|---|---|---|
| (a) accept with the host's word | serve the fake-IRQ path when the resolver answers `WkHostVouch` and it returns 1 or more for `WK_VOUCH_AFFINITY`; otherwise refuse as today | an older host, another layer, or a host that cannot bind gives no word and is refused as now; the word is computed on the running system | the library knows one host's name and contract |
| (b) accept when the names resolve | WDM 1.10, `PsGetVersion` major 3 or 4 and resolved `KeSetSystemAffinityThread`, `KeQueryActiveProcessors` and `KeGetCurrentProcessorNumber`, with Q19 (a) guarding arrival | no new name | an old host may answer a no-op affinity routine; Q19 (a) now catches failure to arrive and the connect fails cleanly; on one processor a no-op is correct |
| (c) keep refusing | as today | nothing to build | against the owner's decision |

**Decided (owner, 2026-11-27): (a).** This was the original choice.
**Replaced (owner, 2026-11-27): (b)**, accept when the names resolve,
with Q19 (a)'s arrival look as its guard. The owner's words:
"remove WkHostVouch from msi4nt. On NT 3.1-4.0 rely only on standard 2000/XP/WDM names plus msi4nt's own checks."

The four confirmed points are decided (owner, 2026-11-27):

1. Any WDM layer may serve NT 3.1 to 4.0 if WDM 1.10 or later is
   available, `PsGetVersion` answers major 3 or 4, the NT-family names
   resolve and the arrival look passes at connect.
2. Keep the floor at WDM 1.10; do not lower it to 1.00.
3. The WDM PIC-mode path requires one processor
   (`KeQueryActiveProcessors() == 1h`) plus the library's HAL and
   local-APIC reads (record 13).
4. MSI only when the driver asks through msi4nt's connect; no registry switch.

The pure `MsgIrqpSystemClass(..., NtNames, Class4Build)` rule is:

1. WDM 1.10 unavailable: 0 (stock Windows 98, 98 SE and Me).
2. `PsGetVersion` found, major 5 or more: 6 or 5, unchanged.
3. `PsGetVersion` found, major 3 or 4, and `NtNames`: **4**, in every
   x86 WDM build without `MSI4NT_CALLER_AFFINITY` ([14](14-one-wdm-image.md)).
   `NtNames` means `KeSetSystemAffinityThread`, `KeQueryActiveProcessors`
   and `KeGetCurrentProcessorNumber` all resolve (`MsgIrqpNtNames`).
4. Anything else: 0 (a missing version or name, or a major below 3).

The NT-family test uses those names plus `PsGetVersion`. Windows 98,
98 SE and ME's NTKERN answer none of `PsGetVersion`,
`KeSetSystemAffinityThread` and `KeGetCurrentProcessorNumber`:
rdc-winwdm's `scripts/imports/systems` catalogs (`w98fe`, `w98se`, `me`,
`ntkern.exp`) are inferred from name strings in `NTKERN.VXD`, not an
export directory. Its VMM backend (95 and the 98/ME supplement) answers
only `KeQueryActiveProcessors` of these four names. Record 16 adds the
ProductOptions check for the default and compatibility hosted builds
when a supplement raises the reported WDM level.

The WDM 1.10 floor gates the library's MSI path. WDMHOST reports 1.10 on
NT 3.1 to 4.0 (rdc-winwdm record 0003). Stock Windows 98 and 98 SE
(WDM 1.00) and Me (WDM 1.05) return class 0 before any resolver call.
The owner kept that floor on 2026-11-27. [Microsoft's WDM version table](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-ioiswdmversionavailable)

`MsgIrqpAsksForNames` asks for the three names at `PASSIVE_LEVEL` from
`MsgIrqInitialize` only when no version is answered or its major is
below 5, after the WDM floor passes. 2000 and later never ask for them
on this branch. Imports remain unchanged; neither `PsGetVersion` nor
`KeGetCurrentProcessorNumber` is imported.

The legacy build is unchanged and works without any WDM layer, and since
[record 15](15-one-classic-image.md) it is one classic image for NT 3.1
to 4.0. amd64 has no class 4. `MSI4NT_CALLER_AFFINITY` keeps refusing:
it reverts its caller's binding and the host answers no revert. The
default and hosted x86 WDM variants have the same run-time rule
([14](14-one-wdm-image.md)).

### 3.2 The binding on class 4 (Q19)

| | How the library's thread binds on class 4 | For | Against |
|---|---|---|---|
| (a) the host's routine, then the legacy build's look | `KeSetSystemAffinityThread` as on 2000, then the bound work through `MsgIrqpArrive` and `MsgIrqpLookHere`: the work done only where `KeGetCurrentProcessorNumber()` at `DISPATCH_LEVEL` is the request's processor, at most 16 waits | the two halves are each read already; a binding that did not arrive is answered "not reached" with the handling the legacy build has (the LAPIC-ID read fails the connect with `MSGIRQ_STATUS_NO_THREAD` before any device write, the IDT not confirmed, so the connect is refused `MSGIRQ_STATUS_HAL_UNSUPPORTED` with the interrupt object disconnected, the drain not counted) | the look is redundant where the host's routine kept its promise |
| (b) the host's routine alone | as on 2000 | no new code | the host's routine is `VOID`: a binding it could not make would be a read of the wrong processor, which the library could not tell |
| (c) the legacy method in the hosted build | the hosted build resolves `ZwSetInformationThread` and `KeNumberProcessors` and binds as the legacy build does | no reliance on the host's routine | two binding methods in the hosted build; `KeNumberProcessors` is a data name, which a resolver of routines may not answer |

**Decided (owner, 2026-11-27): (a)**, as recommended.
On classes 5 and 6 nothing changes: the look is
taken on class 4 only, by a flag of the copy set in `MsgIrqInitialize`,
so that 2000, XP and 2003 keep the path that was read there. The look's
code is compiled into the eligible x86 WDM builds as well as the
legacy build, with one difference: the processor's number.
The legacy build reads it with the kit's inline
`KeGetCurrentProcessorNumber`, which `ntddk.h` declares and `wdm.h`,
all a hosted build may include, does not. On class 4 the hosted build
asks the resolver for `KeGetCurrentProcessorNumber` and calls it
through a pointer, at `DISPATCH_LEVEL` as the legacy look reads it;
rdc-winwdm's host answers the name on NT 3.1 to 4.0 (its record 0045,
section 3.7). Not answered: class 4 is not
taken (`MSGIRQ_MODE_NONE`, `MSGIRQ_STATUS_UNSUPPORTED`). The library
takes no layout of the processor's control region of its own, and the
name is asked on class 4 only, so 2000 and later never ask for it. The
drain keeps its observation at `PASSIVE_LEVEL` first, as in the legacy
build (record 01, section 7.5, point 3).

`KeQueryActiveProcessors`, as the host answers it, makes the pre-check's
mask, as on 2000 (record 01, section 11.4).

### 3.3 The HAL rules (Q20)

The APIC-mode rules stay: on class 4 the probe of [01](01-fake-irq.md), section 1,
runs as on 2000, and only an APIC-mode HAL takes the fake-IRQ path. A
PIC-mode HAL (NT 4.0's `hal.dll`, NT 3.5x's and NT 3.1's Standard PC)
had these original options:

- (a) refused with `MSGIRQ_STATUS_HAL_UNSUPPORTED`, as a PIC-mode HAL of
  2000 or XP is; the client uses its line;
- (b) served by the PIC-mode path of [11](11-pic-mode.md), compiled into
  the hosted build: at the time `MSI4NT_PIC_MODE` was legacy-only, and it uses the local APIC beside
  the HAL with an EOI in its trampoline; this needed its own design.

**Recommended: (a)**, for this record. (b) would be a record of its
own, after (a) is read on NT 4.0's two MPS HALs: it adds the PIC-mode
path's risks (record 11, sections 9 and 15) to a build and a host it has
not run in. Under that original recommendation NT 3.1 and NT 4.0 on `hal.dll`
would have stayed refused.

**Decided (owner, 2026-11-27): (b)**, over the recommendation, at once
rather than after (a) is read: the PIC-mode path in the hosted x86
build, designed in [design record 13](13-hosted-pic-mode.md). The later
owner decision of 2026-11-27 replaces its host-specific gate by class 4
and one processor plus the library's HAL and local-APIC reads. The HAL
refusal stands when that path is absent or its checks fail.

### 3.4 What else the hosted build meets on these systems

- **The thread's creation.** Earlier the hosted build supplied
  `OBJ_KERNEL_HANDLE` and WDMHOST cleared it (its record 0045, section
  3.6). Since the owner's publication decision of 2026-11-27, the
  library itself omits that attribute before 2000, for both class 4
  and the legacy build. Creation, wait and close happen in one call
  (`MsgIrqpThreadStart`) and process. Initialize from the driver's start
  in the System process under WDMHOST. Use
  `MsgIrqInitializeForDriver(Host, DriverObject)` for automatic ISA claims.
  `MsgIrqInitialize(Host)` suffices for a client that only borrows its own
  line or makes its own claims. See
  [record 05, section 2.1](05-extra-interrupt.md#21-interface).
  The system-class rule has no host-specific process gate. Guest readings
  still record the process.
- **The published state** ([07](07-published-state.md)): the earlier
  class-4 exclusion is superseded (owner, 2026-11-27): "publication
  (record 07) is ON on NT 3.1-4.0, opt-out with MSI4NT_NO_PUBLISH. That
  covers both class 4 under any WDM layer and the legacy build."
  `ZwCreateKey`, `ZwSetValueKey`, `ZwClose` and `KeQuerySystemTime` are
  optional in the hosted build, resolved as before; the default and
  legacy builds import them. NT 3.1, 3.5, 3.51 and 4.0 export all four.
  On x86, without any of the four nothing is published (on amd64 the
  time is read without a routine). Before 2000 there is no
  `OBJ_KERNEL_HANDLE`: registry opens and the library thread's creation
  omit it, and each handle is opened and closed within the same library
  call, in the calling process's table only for that call. The earlier
  NT 3.1 build kept its thread's creation handle until
  `MsgIrqUninitialize`. The classic image closes it in the initialization
  call ([record 15](15-one-classic-image.md)). On 2000 and later
  `OBJ_KERNEL_HANDLE` is retained. The event history
  ([08](08-event-history.md)) is kept, read with `MsgIrqReadHistory` and
  copied into the volatile key as on class 5, unless publication is
  compiled out. System 0 still publishes nothing. Guest readings on
  NT 3.1, 3.5, 3.51 and 4.0 remain owed for both routes.
- **The absence proof.** A hosted build reaches configuration space
  through the client's routines only (record 03, section 3), so the
  legacy route's two-byte answer on NT 4.0's HAL (roadmap Q16) does not
  apply; what the client's route answers for a removed function under
  the host is the client's and is read with it.
- **The ISA claim** ([05](05-extra-interrupt.md)). The original hosted
  design used an optional ISA build and could serve only the own line
  when the host did not answer the claim routines, including
  `IoReportResourceForDetection`. The owner removed the build switch
  on 2026-11-28. An eligible class-4 host can use the default ISA
  fallback when lookup answers the standard names, including the
  older `IoReportResourceUsage` reporter when detection is unavailable.
  If lookup cannot support the claim, an acceptable own line is
  still available. The WDMHOST `msgping` passes use the sample's claim
  worker. See the [route results](../../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides)
  for the remaining library-owned claim checks.
- **Resume.** Hibernation on NT 4.0 is a non-goal (`AGENTS.md`); NT 3.1
  to 4.0 have no power IRPs of their own, and what the host sends is the
  client's lifetime.

### 3.5 The header's version (Q21)

The change adds systems the header serves and standard names it asks for,
with no change to the API or to `MSGIRQ_HOST`. `AGENTS.md`, "Commits and
credit", asks a minor bump for an addition: (a) a minor bump, the date
and the comment's lines with it; (b) a patch bump. **Recommended: (a).**
A client that vendors the header and runs under such a host must take
the new copy to be served; one that does not keeps the refusal.

**Decided (owner, 2026-11-27): neither.** Version 1.0.0 was never
published, so the version is reset to 1.0.0 and the first published
version carries this code; there is no older 1.0.0 for a client to
hold.

## 4. What the client must do

- Take the new copy of `msi4nt.h`.
- Let the library decide on NT 3.1 to 4.0, or apply the same rule: a
  client gate that refuses a kernel below 5 before initialization
  (rdc-usb-windows's `RdcuM4KernelFits` does today)
  keeps the refusal whatever the library does.
- Pass the host's names through its resolver unchanged; a resolver that
  filters names must answer `PsGetVersion`, `KeSetSystemAffinityThread`,
  `KeQueryActiveProcessors` and `KeGetCurrentProcessorNumber`.
- Follow the own-line-first route in section 3.4 and [record 05](05-extra-interrupt.md).
  Connect can use a claim on class 4, including on an eligible Standard PC HAL.
- Use a WDM layer that answers the 2000-style names. For WDMHOST this
  means rdc-winwdm record 0045, sections 3.1, 3.2 and 3.7: binding
  affinity and an answer for `KeGetCurrentProcessorNumber`; no release
  with it is cut yet. An older host missing that name is refused
  (`MSGIRQ_STATUS_UNSUPPORTED`); on one processor an older host that
  answers it can be served even with a no-op binding routine.
- MSI only when the driver asks through msi4nt's connect; no registry switch.
- `MsgIrqUninitialize` on every way out, as now.

## 5. How it will be tested

- **Host tests** (`test/host`): `TestSystemClass` over WDM floors,
  version availability and majors, all combinations of the three names
  and class-4 build eligibility; each missing name refused; ME-like
  inputs refused; publication enabled on class 4 and disabled on system 0
  (owner, 2026-11-27, replacing the earlier class-4 exclusion). The arrival
  look guards
  every binding: after at most 16 waits, an unreached LAPIC-ID read
  fails the connect with `MSGIRQ_STATUS_NO_THREAD` before any device
  write, an unreached IDT confirmation disconnects the object and
  returns `MSGIRQ_STATUS_HAL_UNSUPPORTED`, and an unreached drain is
  not counted. A no-op on one processor is correct.
- **Configuration builds** (`test/build/run.cmd`): default and hosted
  images held to unchanged imports, no `PsGetVersion` or
  `KeGetCurrentProcessorNumber` import; legacy images unchanged.
- **Guest readings** (Phase 15; QEMU), with rdc-winwdm's record 0045:
  - the test driver (`src/samples/msgtest`) built hosted with its thread
    legs and a resolver over `MmGetSystemRoutineAddress`, under
    `WDMHOST.SYS` on NT 4.0 SP1 on the `halmps.dll` system with two
    processors, if the host takes it as it takes other WDM function
    drivers of a PCI device: the target on processor 1 with the caller
    bound to processor 0, connect, deliveries handled on processor 1,
    re-arm, disconnect; a request not reached, by a test build that
    makes the look fail; a drain that does not count
    (`MSI4NT_TEST_DRAIN_REJECT`), its connection kept live; later work
    after the connect and the disconnect still on the right processor;
  - rdc-usb-windows's `rdcuxhci.sys` in interrupt mode 4 under the host
    on NT 4.0 SP1 on `halapic.dll` (one processor) and on `halmps.dll`
    with two: connect first on a private own line, then exercise the ISA
    claim route with a shared line or with an ISA-only request. Check
    delivery, the message's processor, disconnect and removal;
    on `hal.dll` record 13's path or its refusal. Record the process that
    initializes the library and check thread-handle lifetime with a test
    build that initializes from a thread in another process;
  - regressions: the 2000, XP and XP x64 rows of `test/qemu` unchanged;
    under an older host missing `KeGetCurrentProcessorNumber`, refusal;
    a no-op affinity routine on two processors, an unreached request
    refused cleanly, and on one processor a connect allowed;
  - NT 3.51 and 3.5 on an APIC-mode HAL only if such a system starts in
    QEMU (Q8). The earlier exclusion of the samples (`msgping`) because their
    WDM driver was not hosted is superseded by [record 14](14-one-wdm-image.md);
    their default WDM build can take class 4; guest readings are still owed.

### 5.1 NT 3.1 sample runs (2026-11-28)

QEMU ran the 9x-compatible x86 sample under WDMHOST on NT 3.1 Standard
PC with one processor. WDMHOST owned the routine-lookup endpoint and
started the edu stack. The separate MSI4HLPR image reported
`STATUS_OBJECT_NAME_COLLISION` at driver entry. Plain `msgping`
claimed ISA IRQ 3 and released it at disconnect. With `/own` it used
the device's line. Both delivered 1,000 of 1,000 MSI messages and
printed `RESULT PASS`.
[Sample regression on NT](../../RESULTS.md#9x-compatible-sample-regression-on-nt)

Two sample issues surfaced after the host loaded the driver. The NT
3.1 Administrator token lacked `SeLoadDriverPrivilege`, so the WDM
sample and the console now accept and enable `SeSecurityPrivilege`
on NT 3.1. Timer calibration then hit STOP `0x0000000D`
(`MUTEX_LEVEL_NUMBER_VIOLATION`) with a level-zero `KMUTEX`. The
sample now serializes PIT channel 2 with a synchronization event.
[Sample fixes](02-sample-drivers.md#8-nt-31-under-wdmhost)

## 6. Open points

Q18 to Q21 in the [roadmap](../roadmap.md), decided by the owner
(2026-11-27). Record 03, section 4, item 2 now holds for a WDM or
hosted image under any layer that fails the standard-name checks.
