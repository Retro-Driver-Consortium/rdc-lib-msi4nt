# 11 - MSI on a PIC-mode HAL: NT 3.5, 3.51 and 3.1 on Standard PC

**ISA route (owner, 2026-11-28).** Eligible Standard PC systems
use the same own-line-first policy and overrides as the APIC-mode
path. An ISA claim must pass the PIC vector and IRQL checks below.
The library resolves the older resource reporter where needed.
The earlier readings below used the own line or INTx fallback.
Plain `msgping` now passes over ISA on the Standard PC HAL on NT 3.1
and 3.51. See [record 05](05-extra-interrupt.md) and the
[route results](../../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides).

Design record for roadmap Phase 14: the PIC-mode path, revived for NT
3.5 and NT 3.51 on the Standard PC HAL (`hal.dll`) and, after it works
there, for NT 3.1 (owner, 2026-11-22: "Can we revive PIC-mode path? But
still allow MPS option in theory?", read by main and confirmed with the
owner as: Phase 14's attempt uses the PIC-mode path on the Standard PC
HAL, and the MPS route stays supported in theory through the same legacy
build, untested on NT 3.5x; NT 3.1 added the same day, owner: "yes do
it"). It takes up the material of [design record
01](01-fake-irq.md), section 8, which stays as written: Phase 6's drop of
2026-11-16 (owner) stands for 2000 and XP, and nothing here changes what
the 2000, XP and XP x64 builds do.

Status (2026-11-22): **built**, with the build macros of section 7 and
the import fixes of section 8; **`msgping /own` passes on NT 3.51 and
on NT 3.5 on the Standard PC HAL in QEMU** (section 10); since the same day on NT 3.1 too (section 11), and runs of 20000 triggers pass on NT 3.5 and 3.1 and lose a message now and then on NT 3.51 (section 10). The option of section 13 is built. NT 3.51's loss is read to its cause and fixed (section 14, owner, 2026-11-22): its HAL drops a deferred interrupt of a line connected level-sensitive, and a PIC-mode connection is now connected `Latched`; NT 3.51's soaks then pass in QEMU. The one case the fix leaves (the client's own level-sensitive connect of the line earlier in the boot) is covered since the same day by a recovery on the library's thread (section 15, owner, 2026-11-22). Everything marked *unverified* below is a property of the
Standard PC HAL or of a board that this design rests on and that no run
has shown yet.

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

## 1. What the HAL gives, and what MSI needs

On the Standard PC HAL the device's INTx line *n* is an input of the two
8259s. `HalGetInterruptVector` gives it the IDT vector `30h + n` and an
IRQL of its own (on NT 4.0's `hal.dll`, IRQ 10: vector `3Ah`, IRQL 17;
design record 01, section 7.8). The HAL raises and lowers IRQL by the
8259s' masks and dismisses an interrupt with an EOI to the 8259s, never
to the local APIC, which it treats as absent.

An MSI is a memory write to `FEExxxxxh`. On a processor whose local APIC
is enabled it raises a fixed interrupt with the message's vector, which
enters through the IDT like any other, and the local APIC holds that
vector in service until an EOI is written to its EOI register. Nothing
of the 8259s takes part. So on this HAL three things are missing that
the fake-IRQ path of record 01 gets from an APIC-mode HAL: a vector
that the kernel dispatches to the client's routine, the EOI to the
local APIC, and a local APIC that accepts the message at all.

## 2. The choice: the line's own PIC vector, delivered by the local APIC

**The message carries the vector of the device's own INTx line**, `30h +
n`, exactly as on an APIC-mode HAL (record 01, section 2): the line is
connected exclusively through `IoConnectInterrupt`, the kernel's
interrupt object owns the IDT gate, and a message with that vector is
dispatched by the kernel and the HAL as if the 8259 had raised line
*n*: the HAL raises IRQL to the line's, the kernel takes the interrupt
object's lock and calls the library's trampoline and through it the
client's routine, and the HAL lowers IRQL again. The library adds one
thing, the local APIC's EOI, in its trampoline (section 4).

What this gives: no IDT gate of the library's own (nothing written to the
IDT), the kernel's own interrupt entry and exit (a `KINTERRUPT`, so
`KeSynchronizeExecution` works, the routine runs at the line's DIRQL
under its lock, and the kernel's exit processing happens as for any
interrupt), and no state shared between copies of the library in
different drivers: each copy uses its own device's line, and the EOI
rule of section 4 needs no agreement between them.

**The alternative brought to this design and not chosen: a vector of the
library's own outside `30h`-`3Fh`.** It needs a gate written into the IDT
(machine-global, shared by every copy, to be claimed and given back),
an interrupt entry and exit of the library's own that raises IRQL behind
the HAL's back and reproduces what the kernel's dispatch does (the
`KINTERRUPT` and its lock for `KeSynchronizeExecution`, the
software-interrupt and APC processing on the way out), all of it resting
on conventions no DDK documents, which is what weighed in Phase 6's drop
(record 01, section 8). With the line's own vector the kernel and the HAL
do all of that themselves. Its cost is in section 5: the HAL believes the
8259 raised the line, and what it does with that belief has to be
harmless.

## 3. The local APIC: found enabled, used, not configured

**The library does not enable the local APIC; it uses one the firmware
left enabled, and refuses otherwise.** At `MsgIrqInitialize` the existing
probe (record 01, section 1, step 1) already requires CPUID with a local
APIC, `IA32_APIC_BASE` bit 11 (global enable) set and bit 10 (x2APIC)
clear on family 6 and later (the base `FEE00000h` on family 5), a version
register that answers, and the spurious-interrupt vector register's
software enable (bit 8) set. The base comes from the MSR, as there. A
board that boots in virtual-wire mode through the local APIC (the
MultiProcessor Specification's mode for a system started in PIC mode)
leaves it so: `LINT0` in ExtINT mode carrying the 8259's INTR, `LINT1`
in NMI mode; QEMU's firmware does (record 01, section 7.8, NT 4.0 on
`hal.dll`).

**What the library writes to the local APIC: the EOI register, and only
from its trampoline when its own vector is the one in service (section
4)**, the trampoline entered by the kernel's dispatch or, for a message
the HAL dropped, by the recovery of section 15. It writes no LVT entry, no task priority, no spurious-vector
register, no MSR. What it reads, at each connect on this path, before
anything is written to the device (any failure refuses the connect with
`MSGIRQ_STATUS_HAL_UNSUPPORTED`):

| Register | Required | Why |
|---|---|---|
| Task priority (`080h`) | its priority class (bits 7:4) below the vector's (3) | a message must not be held off by the task priority; nothing on this HAL raises it |
| LVT timer (`320h`), error (`370h`); performance counter (`340h`) when the version's last LVT entry is 4 or more; thermal (`330h`) when it is 5 or more | masked (bit 16) | an unmasked local source would raise a fixed vector the HAL does not know, and its in-service bit would stand above the library's (section 4) |
| `LINT0`, `LINT1` (`350h`, `360h`) | masked, or in ExtINT, NMI, SMI or INIT mode; never Fixed | a Fixed `LINT` would raise a vector in service like the timer's; ExtINT and NMI pass through without the in-service register |
| In-service and request registers (`100h`-`170h`, `200h`-`270h`) | the vector's bit clear in both | nothing of that vector is pending before the line is connected |

**Enabling a local APIC the firmware left disabled is not done by
default** (proposed as a refusal; since 2026-11-22 a build option of the
legacy build, `MSI4NT_PIC_ENABLE`, section 13). If the 8259s work and the local APIC is
software-disabled, the 8259's INTR reaches the processor by a path that
bypasses the local APIC (the IMCR in PIC mode, or a processor that takes
INTR directly), or the `LINT0` setting the firmware made would take
effect only once it is enabled. Enabling it would mean writing `LINT0`
(ExtINT), `LINT1` (NMI), the other LVT entries (masked), the task
priority (0) and then the spurious-vector register (a vector and bit 8),
all machine-global, with no way to tell from software which of those
routes the board uses and no emulator that shows the case (QEMU's
firmware leaves it enabled). A copy could not undo it either while
another copy uses it. If the owner wants it, it is a build option of its
own with that sequence, and a real board to read.

**Uniprocessor only.** The Standard PC HAL is a uniprocessor HAL; the
path is refused when the kernel reports more than one processor, so that
the processor the message targets is the one that runs the HAL's
dispatch. The target is processor 0's LAPIC ID, read from its ID
register on the library's thread, as on the fake-IRQ path (record 01,
section 4).

## 4. The trampoline and the EOI

The connection gets the trampoline of record 01 with one step added
after the client's routine returns, in this order:

1. call the client's routine (or, after a quarantine, not: the existing
   rule);
2. read the local APIC's in-service register; **if the vector's bit is
   set and no higher vector's bit is set, write 0 to the EOI register**
   (`0B0h`), and count it; if the bit is clear, write nothing (the entry
   came from the 8259, not from the local APIC); if a higher vector is in
   service, write nothing and count that as an anomaly (an EOI ends the
   highest vector in service, which would not be this one). Since
   2026-11-22 the read and the EOI are made with interrupts disabled on
   the processor, so that nothing enters service between them (section
   15).

The EOI comes **after** the client's routine, so that the local APIC
holds a second message of the same vector in its request register until
the routine has run (one message is kept; more coalesce, as MSI allows
for a single message), and never enters the routine twice at once. The
in-service check makes the rule hold for every way the trampoline can be
entered:

- a message delivered by the local APIC: the bit is set, one EOI;
- the same message replayed by the HAL later (section 5, point 2): the
  bit is still set, since nothing has ended it, one EOI then;
- the line raised by the 8259 (INTx; the device should not, with MSI
  enabled): the bit is clear, nothing written;
- a quarantined connection: the client is not called, the EOI rule still
  runs, so that a quarantined vector never stays in service.

The priority class of vectors `30h`-`3Fh` is 3. With the task priority 0
and no other local source unmasked, the only fixed vectors the local APIC
ever has in service on this HAL are messages of the library's copies,
and two of those cannot nest (same class), so "no higher vector in
service" is expected always; the check is there for a board that breaks
the rules of section 3 after the connect.

## 5. What the HAL does with a message it takes for its line

Each item is a property of the Standard PC HAL that the design depends
on, the consequence if it does not hold, and how it is checked.

1. **The HAL sends an EOI to the 8259 for line *n* at each message.**
   With no request of line *n* in service at the 8259 this is harmless
   if the EOI is specific to the line, or if the HAL ends the 8259's
   service at the start of each interrupt so that nothing is in service
   while a handler runs; a non-specific EOI at a moment when another
   line is in service would end that line's service early.
   *Unverified.* Checked indirectly: the clock, the disk and the
   keyboard keep working during and after a thousand messages.
2. **A message that arrives while the IRQL is at or above the line's**
   (during the clock's interrupt, a higher device's, or the client's
   `KeSynchronizeExecution`): the local APIC delivers it whatever the
   IRQL, since the HAL does not use the task priority. A HAL that
   raises IRQL lazily dismisses such an interrupt, masks the line at the
   8259 and dispatches it again when the IRQL falls, which is right for
   the message too, provided that the replay re-enters the vector and
   does not merely unmask the line and wait for it (the line is not
   asserted). A HAL that masks the 8259 eagerly may not check at all
   and call the routine at once, inside the synchronized section. Both
   are *unverified* for NT 3.5 and 3.51 (read since, on the three
   HALs: section 14). Consequences: a message
   dismissed and never replayed is lost and its vector stays in service
   (every later message of that vector is held: the run shows losses,
   and the teardown's check of section 6 quarantines the connection); a
   routine entered inside the synchronized section breaks the client's
   synchronization. Checked by `msgping` (every message counted, the
   clock's interrupt arriving throughout a run) and by the sample's
   count of entries made while its own synchronized routine held the
   lock (section 9).
3. **Lines 7 and 15 are refused.** The HAL tells a spurious 8259
   interrupt on those lines by the 8259's in-service register, which a
   message never sets, so it could dismiss every message as spurious.
   Lines 0 (the clock), 2 (the cascade), 8 (the real-time clock) and 13
   (the coprocessor) are refused as never a device's.
4. **The vector and IRQL are the Standard PC HAL's.** The connect
   requires the vector in `31h`-`3Fh` and the IRQL that HAL gives line
   *n*, 27 - *n* (NT 4.0's reading for IRQ 10, 17; *unverified* on NT
   3.5x and NT 3.1 until read), so that the path is taken only on that
   HAL's numbering and never on an OEM PIC HAL with other conventions.
5. **Interaction with the HAL's masking of the line.** The HAL unmasks
   line *n* at the connect and masks it at the disconnect, and masks and
   unmasks it as IRQL moves; none of that touches the message, which
   does not pass through the 8259. The device's INTx stays off whenever
   MSI is on (record 01's rule, unchanged).
6. **Spurious interrupts of the local APIC.** The local APIC raises its
   spurious vector only when a fixed interrupt is withdrawn by a raise of
   the task priority between its request and its acceptance; nothing on
   this HAL raises the task priority, so none is expected. If one came it
   would enter at the firmware's spurious vector, whose IDT gate is the
   kernel's unexpected-interrupt entry, and the HAL's handling of a
   vector it does not know is *unverified*. The library installs no
   handler for it (that would be a gate written into the IDT).

## 6. Connect, teardown and quarantine

The connect is record 01's, section 2, with the checks of sections 3 and
5 placed where the vector check is today (before anything is written):
a vector in `30h`-`3Fh` takes this path in a build that has it, a vector
of `50h` or above takes the fake-IRQ path as before (the MPS route), and
anything else is refused. The pin rule is unchanged: the line must be
the device's own (`MSGIRQ_CONNECT_FLAG_PIN_PRIVATE`, or a descriptor that
says so), since the kernel calls every routine chained on the vector for
each message. The IDT confirmation (record 01, section 2, step 4) runs
as before and proves the gate leads to the connection's own interrupt
object.

The teardown is record 01's (mask the device's causes, disarm, drain,
disconnect), with one more condition for the drain, made on the
library's thread at `PASSIVE_LEVEL` on processor 0 after the existing
drain: **the vector's bits in the local APIC's request and in-service
registers are clear**. A message dismissed by the HAL and not yet
replayed is dispatched when the thread runs at `PASSIVE_LEVEL` (the HAL
replays pending lines as IRQL falls); if either bit is still set after
the drain's wait, the drain has failed and the connection is
quarantined as for any failed drain: the interrupt object stays
connected, so that a late message still finds the trampoline, which
ends it (section 4). Nothing is restored in the local APIC at the end,
because nothing but EOIs was written by the trampoline (`MSI4NT_PIC_ENABLE`'s writes of the spurious-vector register, the LVT entries and the task priority are left on, section 13).

## 7. Builds

- **`MSI4NT_PIC_MODE`** is no longer a build choice (record 15, owner,
  2026-11-27): it is accepted and ignored where it compiled before, and
  the classic build (`MSI4NT_CLASSIC_NT`) carries the path by default,
  taken when the kernel's major is 4 or less (`PsGetVersion` not found
  counts as 3), refused on 2000 and later as before (Phase 6's drop
  stands); `MSI4NT_NO_PIC_MODE` leaves the path out. Record 13 added the
  path to the hosted x86 build; [record 14](14-one-wdm-image.md) now
  compiles it into every x86 WDM build without `MSI4NT_CALLER_AFFINITY`,
  unless `MSI4NT_NO_PIC_MODE`; `MSI4NT_PIC_MODE` is redundant there. The
  WDM build takes it only on class 4 with one processor
  (`KeQueryActiveProcessors() == 1h`) and its own HAL/local-APIC reads
  (owner, 2026-11-27), never on 2000 or later; `MSI4NT_PIC_ENABLE`
  remains classic-only.
- **`MSI4NT_NT35`** and **`MSI4NT_NT31`** are no longer build choices
  (record 15): accepted and ignored, so an old build line still builds
  the classic image. The NT 3.5x import fixes of section 8 and NT 3.1's
  of section 11 are now the classic image's run-time choices (record 15,
  sections 4 and 5).

The MPS route on NT 3.5x is the same image: a line whose vector is `50h`
or above takes the fake-IRQ path. It is untested there (no MPS HAL of NT
3.5 or 3.51 starts a system in QEMU; HAL matrix, "NT 3.5 and 3.51:
Phase 14's first steps").

**Publication update (owner, 2026-11-27).** Publication is enabled on NT 3.1
to 4.0, both class 4 under any WDM layer passing the checks and the legacy
build; `MSI4NT_NO_PUBLISH` opts out ([record 07](07-published-state.md),
section 8). The earlier import counts and guest readings below remain
history. The legacy publication imports add `KeQuerySystemTime`,
`ZwCreateKey` and `ZwSetValueKey`; `ZwClose` was already imported.
`MSI4NT_NO_PUBLISH` keeps the three additions out. Publication guest
readings are still owed on NT 3.1, 3.5, 3.51 and 4.0, under rdc-winwdm and
with the legacy build alone.

## 8. The NT 3.5x imports (roadmap Q9 for NT 3.5x)

From the kernels' export tables (HAL matrix, same section), the legacy
build's two gaps and the sample's, each closed at build time:

| Gap | Closed by |
|---|---|
| `ObfReferenceObject` (the library's thread object) | `ObReferenceObjectByPointer(thread, 0, *PsThreadType, KernelMode)` under `MSI4NT_NT35`; `PsThreadType` is a data export of both kernels and of the NT 4.0 kernel, declared by the header as an import |
| `PsGetVersion` | no call under `MSI4NT_NT35`: the system is taken as NT before Vista (the build-time route; the registry's version is not read) |
| `_allmul`, `_aulldiv`, `_aullrem` (the sample) | the sample's own routines under `MSGSMPL_NT35`, written from the arithmetic (shift and subtract on 32-bit halves), so nothing is imported |
| `InterlockedExchange` (the sample, NT 3.5 only) | an `xchg` of the sample's own under `MSGSMPL_NT35` |

Whether NT 3.5x's loader takes an image whose header says version 4.00
(the NT 4.0 DDK's link) is read on the guest by loading one (section 10);
if it does not, the image is linked for 3.50.

## 9. Proof

This was the original test plan, before classic images included ISA claims.

On NT 3.51 and NT 3.5 installed by their own Setup on Standard PC, in
QEMU with a local APIC in the processor (the firmware leaving it enabled
in virtual-wire mode): the sample's legacy driver built with
`MSI4NT_PIC_MODE` and `MSI4NT_NT35`, and `msgping` as on NT 4.0
(record 01, section 7.7): plain (the line as reported, expected shared,
so refused and run over INTx), `/own` (the path: 1000 sent, 1000
delivered, none lost, none twice), `/nofallback`, and `/isa` (no claim
in a legacy build). The library counts, per connection, the EOIs
written, the entries with the vector not in service and those with a
higher vector in service, and traces them at the release
(`MSI4NT_TRACE`); the sample does not report them, so a run shows them
only as its verdict: a message the HAL lost leaves its vector in service
and every later message held, which `msgping` counts as losses. Whether
the routine is ever entered inside the client's synchronized section
(section 5, point 2) is not measured by these runs. Host tests
(`test/host`) cover the checks of sections 3 and 5 and the EOI rule;
`test/build` builds the two macros and holds the NT 3.5x build to its
import list (`imports-legacy35.txt`).

## 10. Results

**QEMU readings** (2026-11-22; QEMU 11.1.0, TCG, machine `pc` with its
own firmware, `-cpu pentium` with its local APIC, one processor, 64 MB,
QEMU's `edu` at 0:5.0; an emulation only). The guests are NT 3.51
Workstation (build 1057) and NT 3.5 Workstation (build 807) as another
project's guest tests installed them, each by its own Setup on "Standard
PC" (`hal.dll`, the uniprocessor kernel; HAL matrix, "NT 3.5 and 3.51:
Phase 14's first steps"), no file changed: each run is one start of a
fresh qcow2 overlay over the installed disk, used read-only as its
backing file (its SHA-256 the same after each run as before). The
firmware leaves the local APIC enabled in virtual-wire mode (spurious
vector `FFh` with bit 8, `LINT0` ExtINT, `LINT1` NMI, every other LVT
entry masked, task priority 0; read through the emulator's monitor), so
section 3's checks pass. The images: `out\samples\nt35\msgsmpl.sys`
(`src\samples\platform\nt-legacy\build.cmd`: `MSGSMPL_NT35` and
`MSGSMPL_PIC`, the NT 4.0 DDK, linked as that kit links a driver,
version 4.00, alignment `20h`) and the x86 build's `msgping.exe`,
`m4nload.exe` and `m4nevt.exe`, unchanged. A logon, a command prompt,
then one batch: `m4nload` starts the load probe's control image
(`m4nctl.sys`, marked 4.00) and then the driver, kept running, then
`msgping` five ways, then `m4nevt`. Each system was run twice; the two
runs read the same (but for the latency).

| | NT 3.51 (1057) | NT 3.5 (807) |
|---|---|---|
| An image marked 4.00 (the control, then the driver) | loads, starts, stops | loads, starts, stops |
| `MsgIrqInitialize` | OK, mode fake IRQ | OK, mode fake IRQ |
| The line (`HalGetInterruptVector`) | vector `3Ah`, IRQL 17, level, shared | the same |
| `msgping` (the line as reported) | connect `NO_VECTORS` (shared), INTx fallback: 1000 of 1000, `FALLBACK PASS` | connect `NO_VECTORS`, INTx fallback: 1000 of 1000 delivered, but the routine entered 2000 times, 1000 without the device's cause, so **`RESULT FAIL`** (the sample's own INTx connection, not the library's path; below) |
| **`msgping /own`** | **connect OK, path msi4nt**, address `FEE00000h` (LAPIC ID 0), data `003Ah`; sent 1000, delivered 1000, lost 0, duplicate 0, late 0; 1000 entries, each with the device's cause; disconnect OK; **`RESULT PASS`** | the same, **`RESULT PASS`** |
| `msgping /own /nofallback` | the same as `/own`, **`RESULT PASS`** | the same, **`RESULT PASS`** |
| `msgping /nofallback` | connect `NO_VECTORS`, no fallback, `RESULT FAIL` (as meant) | the same |
| `msgping /isa` | claim `UNSUPPORTED` (the classic image then omitted the claim), `RESULT FAIL` (as meant) | the same |
| The local APIC after the batch | nothing requested or in service, task priority 0 | the same |

So **the PIC-mode path delivers MSI on NT 3.51 and on NT 3.5** on the
Standard PC HAL in QEMU: every message counted once, none lost, through
the HAL's own dispatch of the line's vector, and the vector left neither
requested nor in service at the end, which says that every message the
local APIC delivered was ended by exactly one EOI (a message not ended
would have held every later one, section 4). NT 3.5x's loader takes an
image marked 4.00 with alignment `20h`, so the NT 4.0 DDK's link serves
(no 3.50 link was needed). The latency is no part of the verdict; one
`/own` run on NT 3.51 had a maximum of 12.9 ms (its average 17 us, the
other runs' maxima under 0.4 ms), not explained.

**After main's change of the line check** (2026-11-22, merged that day:
every connect checks the vector and IRQL agree; the PIC-mode path takes
the place of that check's "not an APIC-mode line" answer only, after its
own check of the Standard PC HAL's pair): each system run once more, the
same results (`msgping /own` and `/own /nofallback` passing on both).

Not shown by these runs: the counts of section 9 (traced, not read); a
message arriving while the IRQL was at or above the line's (section 5,
point 2) is likely in a thousand messages with the clock running, and
nothing was lost, but no run shows that it happened or what the HAL did
with it; the client's synchronized routine and the ISR on one processor
(not measured); a real board.

**The long runs, and a loss on NT 3.51** (2026-11-22; QEMU readings, with
`test/qemu/m4nnt3.py`, whose batch adds `msgping /own /nofallback
/n:20000` after the five steps):

| System | Runs | `/own`, `/own /nofallback` | 20000 triggers | The local APIC after |
|---|---|---|---|---|
| NT 3.5 | 1 | 1000 of 1000 each, PASS | **20000 of 20000, PASS** | nothing in service |
| NT 3.1 | 1 (section 11) | 1000 of 1000 each, PASS | **20000 of 20000, PASS** | nothing in service |
| NT 3.51 | 1, and 2 of `msgsmple` (section 13) | 1000 of 1000 each, PASS, in all three | **a loss**: sent 4102, delivered 4101 (the build of section 10); sent 13048, delivered 13047 (`msgsmple`); the earlier `msgsmple` run lost one at 275 of its second thousand | **vector `3Ah` in service, nothing requested**, in each of the three |

On NT 3.51, in three of the four runs with a loss counted, one message
was delivered by the local APIC (its in-service bit set) and never
reached the trampoline, which would have ended it: the HAL dismissed it
and did not dispatch it again. Every later message of that vector was
then held by the local APIC, the run stopped at the loss, and the
disconnect's check (section 6) found the vector in service and
quarantined the connection, which then held until the restart, as
designed. The other 18000-odd messages of those runs, and every message
on NT 3.5 and NT 3.1, were delivered. That is section 5, point 2's risk
read on a system: **NT 3.51's Standard PC HAL loses a message that
arrives while the IRQL is at or above the line's** (inferred from the
in-service bit and the counts; the HAL was not read), which a thousand
messages rarely show and twenty thousand do. NT 3.5's and NT 3.1's HALs
dispatch such a message again (none lost in 22000 each). The INTx
readings agree with that: on NT 3.5 and NT 3.1 every interrupt of the
device's own, level-triggered line enters the sample's routine twice,
the second time without the device's cause (an interrupt dispatched again
after its cause was cleared), and on NT 3.51 once (one that waits for the
line, which a message does not hold). So **the path passes on NT 3.5 and
NT 3.1, and on NT 3.51 it loses messages**: about one in several
thousand in these runs, each loss ending the connection in quarantine.

**A recovery, proposed, not built.** On one processor, at
`PASSIVE_LEVEL` no interrupt routine is running, so a vector of a PIC-mode
connection found in service there is a message the HAL dismissed: the
library could then run the trampoline itself through
`KeSynchronizeExecution` (the client's routine at its DIRQL under its
lock, then the EOI). That needs something of the library's to look at
an interval while such a connection exists (its own thread, waking every
few milliseconds), which the rule that the library defers nothing does
not allow today, and it gives a lost message the interval's latency. For
the owner: build it, or record NT 3.51 as losing messages on this path
(the client's own INTx, which passes there, being its route). **Built
since** (owner, 2026-11-22: "Update docs; build recovery (Recommended)"),
for the one case section 14's fix leaves: section 15.
**Stated plainly after the soak** (owner, 2026-11-22: "Keep, state it plainly"; [design record 02](02-sample-drivers.md), section 6.6, with the question): every NT 3.51 soak lost a message, within 48 to 3,840 messages with the disk busy, and after it the device's interrupts stay stopped until the restart; NT 3.51 stays supported with the limit in those terms in the user documents. The earlier decision, as it was taken: **Decided: allowed, the loss documented** (owner, 2026-11-22: "Allow it, document the loss", to the question "MSI4NT on NT 3.51 (PIC-mode path): about one message in several thousand is lost (the NT 3.51 HAL seems to drop a message arriving while it is busy; NT 3.5 and 3.1 don't). The teardown catches it and quarantines. What should the first release do on NT 3.51?"; the option read: "Connect works on 3.51; the loss and quarantine are documented limits."). The recovery is
not built. The limit is stated in the user documents: On NT 3.51 a message is lost now and then: in QEMU, three of four runs of many triggers lost one message each, at the 4,102nd, the 13,048th and the 275th (of 20,000, 20,000 and 1,000), the other messages delivered; NT 3.5 and NT 3.1 lost none in 22,000 each. The cause is inferred, not read in the HAL: NT 3.51's Standard PC HAL appears to dismiss a message that arrives while the IRQL is at or above the line's and not to dispatch it again, so the message's vector stays in service in the local APIC and every later message of the connection is held. The client sees its interrupts stop; at its disconnect the library finds the vector still in service and quarantines the connection (`MsgIrqDisconnect` does not return `OK`), which then holds until the restart. A client that must not lose an interrupt on NT 3.51 keeps its own line interrupt (INTx) there and does not connect through msi4nt.

**NT 4.0 on the Standard PC HAL** (2026-11-22; the owner's follow-up of
that day; QEMU readings). The load probe's variant `halpc` (NT 4.0 SP1
with the medium's `HAL.DLL` over its `hal.dll`, the uniprocessor kernel
kept; design record 01, section 7.8) and the cell `msgsmplp` of
`test/qemu/nt4.ini`: the legacy sample built for NT 4.0 with the
PIC-mode path (`MSGSMPL_PIC`), `msgping` and `msgping /own` as the cell
`msgsmpl` runs them. The line is vector `3Ah`, IRQL 17, shared, as there.
`msgping`: `NO_VECTORS` and the INTx fallback, `FALLBACK PASS`; **`msgping
/own`: connect OK through msi4nt on the PIC-mode path, address
`FEE00000h`, data `003Ah`, 1000 of 1000, disconnect OK, `RESULT PASS`**,
where the build without the path is refused (`HAL_UNSUPPORTED`, record 01,
section 7.8). The expected file (`expected/nt4-halpc-msgsmplp.txt`) was
made from one run and matched by a second (it left the tree with 1.1.2:
today the one classic image `msgsmpl` takes this path itself, and its cell
covers it). NT 4.0 is not one of Phase
14's systems: the reading says that the path is not peculiar to NT 3.x.

**NT 3.5's INTx fallback** (the sample, not the library): on NT 3.5
every interrupt of the device's own line entered the sample's routine
twice, once with the device's cause and once without (both runs), and
the run read bus mastering off afterwards; on NT 3.51 neither. Why is
not known; the library's path does not use the line's interrupt and is
not affected, and the sample's verdict is right to fail the run.
**Looked at again** (owner, 2026-11-22: the follow-up chosen that day):
NT 3.1 does the same (the long runs, above). The sample acknowledges the
device's cause in its routine, the earliest point there is, and
returns; the second entry comes after that, without a cause, so it is
not the sample's to fix: it is the HAL dispatching the line's interrupt
again (inferred, not read in the HAL), the behaviour that saves a
message on those two systems. The run is right to fail: its rule is one
entry per interrupt. Bus mastering read off after the fallback is the
sample's own reading of the command register on those two systems and
plays no part in INTx; not looked at further.
`msgping`'s exit code is not read on NT 3.5: its command processor left
every step's error level at 0.

## 11. NT 3.1

After the path works on NT 3.51 or 3.5 (owner, 2026-11-22), which it
does (section 10): the legacy build's and the sample's imports against
NT 3.1's kernel and HAL ([HAL matrix](../../msi-info/nt-hal-matrix.md),
"NT 3.1: the imports, read"), a replacement for each gap, the build, and
the same `msgping` rows on an NT 3.1 Standard PC guest.

**The build** (2026-11-22; built, **not run**). `MSI4NT_NT31`, with
`MSI4NT_NT35` and `MSI4NT_PIC_MODE`:

| NT 3.1 lacks | The NT 3.1 build |
|---|---|
| `ExAllocatePoolWithTag` | `ExAllocatePool` |
| `KfRaiseIrql`, `KfLowerIrql` | `KeRaiseIrql`, `KeLowerIrql`, which its HAL exports |
| `ObfDereferenceObject` (the newer kits' name) | `ObDereferenceObject` |
| `HalGetBusDataByOffset`, `HalSetBusDataByOffset` | configuration mechanism 1 through ports `CF8h` and `CFCh`, each address and its data at `HIGH_LEVEL` on the one processor, in the access's natural width when aligned |
| `ZwSetInformationThread` | no binding: one processor, which the PIC-mode path requires; the processor number taken as 0 |
| `PsThreadType` (in the kernel's exports, not in the NT 3.1 DDK's import library) | the thread's object kept by its creation's handle, closed at the join, so no reference by pointer is made |

The sample (`MSGSMPL_NT31`): `IoCompleteRequest` for
`IofCompleteRequest`; its scan, and its BAR and interrupt line, through
the same ports (no `HalAssignSlotResources`; nothing reported to the
system); the line translated as an ISA level; no thread binding. Its
image (`out\samples\nt31\msgsmpl.sys`) is compiled with the NT 4.0
DDK's headers, not the NT 3.1 DDK's, whose own headers declare a 64-bit
integer as a `double` and lack `PCI_SLOT_NUMBER` and the processor
number among others, and is **linked with the NT 3.1 DDK's import
libraries alone**, so that it can import nothing they lack; marked
3.10, with alignment `200h` (another project's readings: NT 3.1 refuses
a driver aligned to `20h`, and any program marked 4.00). Its 35 imports
are each exported by NT 3.1's kernel or HAL (read from the CD's files).
`msgping.exe` for NT 3.1 is the same source marked 3.10 and linked with
the NT 3.1 Win32 SDK's run-time library (Visual C++ 6.0's calls six
routines NT 3.1's `kernel32.dll` lacks); `m4nload31.exe` and
`m4nevt31.exe` are the load probe's programs marked 3.10.

**Run** (owner, 2026-11-22: "Yes, run it"; QEMU readings). The NT 3.1
guest is another project's NT 3.1 Workstation (build 511) installed on
Standard PC, used as the NT 3.5x ones are (a fresh overlay, the base's
hash the same after each run). First run: the driver loads (version
3.10, alignment `200h`); the control image, aligned to `20h`, is refused
(error 193, as the other project read); `msgping` could not open the
device: the administrator's token does not hold the load-driver
privilege on that system (`AdjustTokenPrivileges` answered
`ERROR_NOT_ALL_ASSIGNED`; the open refused, error 5), so the NT 3.1
build of the sample admits every open (`msgcap.h`). Then, with the tree's
runner: **`msgping /own` and `/own /nofallback` 1000 of 1000, and `/own
/nofallback /n:20000` 20000 of 20000, each `RESULT PASS`**, through the
PIC-mode path on the line's vector `3Ah` (IRQL 17), nothing left in
service; in that run plain `msgping` refused on the shared line and the INTx
fallback failing as on NT 3.5 (the routine entered twice per interrupt;
above). One run; **the path passes on NT 3.1 in QEMU**.

## 12. Risks and refusals, in one place

Refused (connect returns `MSGIRQ_STATUS_HAL_UNSUPPORTED`, the client uses
INTx): more than one processor; a local APIC absent, globally or
software disabled, or in x2APIC mode; a task priority class of 3 or
more; an unmasked timer, error, performance or thermal entry; a `LINT`
in Fixed mode; the vector pending or in service before the connect;
lines 0, 2, 7, 8, 13 and 15; a vector or IRQL not of the Standard PC
HAL's numbering; a line not private (existing rule). Not built: enabling
a local APIC the firmware left disabled (section 3).

Risks, each *unverified* until a run shows it: the HAL's 8259 EOI for a
line not in service (section 5, point 1); the HAL's handling of a
message at or above the line's IRQL, a lost message (read and fixed,
section 14; for a line connected level-sensitive earlier in the boot,
ended late by the recovery of section 15) or a routine entered inside the synchronized section (point 2); a spurious interrupt of the
local APIC (point 6); a board whose chipset does not turn a write to
`FEExxxxxh` into a local APIC message while the 8259s run the system
(real hardware is read in the last phase before the release); a client
that loads an `MSI4NT_NT35` image on Vista or later (section 7).

What the library writes outside the client's device on this path: the
local APIC's EOI register, as in section 4. That is an exception to
the rule that the library writes nothing outside the client's own
device ([implementation invariants](../implementation-invariants.md)),
made for this build only.

## 13. The option: enabling a local APIC the firmware left disabled

**Decided as an option** (owner, 2026-11-22: "Build it as an option",
to the question "MSI4NT PIC-mode path: the local APIC is used only if
the firmware left it enabled. Build an optional variant where msi4nt
enables a firmware-disabled local APIC itself? (No emulator shows that
case; riskier.)"; the option read: "A separate build switch; untested on
emulators."). Section 3's refusal stays the default; this section is the
switch `MSI4NT_PIC_ENABLE`, refused outside a legacy build with
`MSI4NT_PIC_MODE`. Status: designed here first, then built (below).

**Which "disabled" it can serve.** A local APIC can be off in two ways:

- *Globally* (`IA32_APIC_BASE` bit 11 clear). The processor then reports
  no local APIC in CPUID (leaf 1, `EDX` bit 9), so software cannot tell
  "disabled" from "absent", and Intel's manual says that on the P6
  family and later a local APIC disabled this way is enabled again only
  by a reset. **Not served**: the probe refuses as today (no write to
  the MSR is made).
- *In software* (the spurious-vector register's bit 8 clear, the MSR's
  enable set). Every LVT entry is then masked and cannot be unmasked
  until bit 8 is set. **Served by the option.**

**The enable**, in `MsgIrqInitialize`, only when all of these hold: the
build has the switch; one processor; CPUID reports a local APIC with
the MSR's enable set and x2APIC clear (section 1's checks); the version
register answers; bit 8 is clear. Then, with interrupts disabled on the
processor (`cli` inside `HIGH_LEVEL`), in this order:

1. the spurious-vector register: bit 8 set, the vector `FFh` (its low
   four bits must be ones on the P6 family), focus checking left as
   found;
2. `LINT0`: ExtINT, unmasked (`700h`): the 8259's INTR through the
   local APIC, the MultiProcessor Specification's virtual wire, so that
   the 8259 path the HAL runs on keeps working;
3. `LINT1`: NMI, unmasked (`400h`);
4. the timer, error and (where the version names them) performance and
   thermal entries: masked;
5. the task priority: 0;
6. each register read back; any difference undoes the five writes in reverse order with the values
   read before step 1, and the copy takes `MSGIRQ_MODE_NONE` (the
   refusal).

Then interrupts are enabled again. An interrupt of the 8259 that came in
the few instructions between steps 1 and 2 is held by the 8259 and
delivered when `LINT0` is unmasked; an NMI in that window is lost (a
risk, below). Section 3's checks at the connect then see the state the
enable left, and everything after is sections 4 to 6.

**Teardown: not undone.** The enable is machine-global, and a copy
cannot tell whether another copy, in another driver, has a connection
on the local APIC it enabled: a disable would make the local APIC drop
that copy's messages from then on (a software-disabled local APIC
accepts no fixed interrupt). A count kept somewhere every copy agrees on
(a register the HAL does not use, or a named object) would be a peer
protocol frozen for every later version, the cost that weighed in Phase
6's drop. So the local APIC stays enabled, in virtual-wire mode, until
the restart: the state a firmware that enables it leaves. Proposed; the
owner may ask for a count instead. **Decided: left on** (owner, 2026-11-22: "Leave it on (Recommended)", to the question "MSI4NT's optional 'enable a software-disabled local APIC' switch: when the last connection goes, should it switch the local APIC back off?"; the option read: "As built: another copy of the library may still use it; documented as left in virtual-wire state.").

**Risks** (each unverified; no emulator shows a firmware that leaves the
local APIC software-disabled, QEMU's firmware enabling it):

- **Where the 8259's INTR goes.** If the local APIC is software-disabled
  and the system's 8259 interrupts work, INTR does not pass through
  `LINT0` (which is masked): a board with an IMCR in PIC mode routes it
  around the local APIC. Then `LINT0` in ExtINT receives nothing and
  nothing changes for the 8259. On a board where INTR does reach `LINT0`
  but the system runs only because of some routing this design does not
  know, step 2 could deliver the 8259's interrupts twice or not at all.
  The IMCR (ports `22h`, `23h`) is not touched: on a chipset without one
  those ports can be other registers.
- **An NMI** during steps 1 to 3 is lost.
- **The spurious vector `FFh`.** Its IDT gate is the kernel's
  unexpected-interrupt entry; section 5, point 6, applies.
- **The state after the driver is gone**: the local APIC stays enabled
  (above); a later driver, or the HAL after a hibernation, finds it so.
- **A processor of family 5** (the Pentium's integrated local APIC):
  served the same way; its base is fixed, and nothing differs in the
  sequence, but no reading exists.

**The emulator reading** (built as a test hook, in no release:
`MSI4NT_TEST_PIC_SOFTOFF`, test builds only): immediately before the
probe, inside the same `cli`, the test build clears bit 8 itself, so
that the enable runs on a local APIC that is software-disabled, its LVT
entries forced masked by the hardware. That shows the sequence and the
read-back on QEMU's model, and that the 8259 path and the message path
work after it; it does not show a firmware that leaves the local APIC so,
nor the IMCR's route.

**Read** (2026-11-22; QEMU readings, NT 3.51, `out\samples\nt35\msgsmple.sys`,
two runs): after the hook and the enable, the system kept running (the
8259's interrupts back through `LINT0`), `MsgIrqInitialize` took the
path, `msgping /own` passed 1000 of 1000 in both runs, and the local
APIC read afterwards through the emulator's monitor as the enable writes
it (spurious-vector register `1FFh`, `LINT0` ExtINT, `LINT1` NMI, the
other entries masked). Both runs also lost one message on NT 3.51 (the
long runs, section 10), as the build without the option does: the loss
is NT 3.51's, not the option's. Not shown: a firmware that leaves the
local APIC software-disabled, an IMCR, a real board.

## 14. NT 3.51's lost message: the cause, read, and the fix

**Decided: fix it** (owner, 2026-11-22: "Can you try to fix that then?",
said after being told that a code review of the header found a likely
cause of NT 3.51's loss (section 10; [design record
02](02-sample-drivers.md), section 6.6): on this path the local APIC's
EOI is written only from the trampoline (section 4), so a message that
the HAL dismisses without calling the trampoline stays in service in the
local APIC, every later message of the vector (and of its priority
class) is held behind it, and the teardown's check (section 6) then
refuses to release the vector, which quarantines the connection; the
review called it likely and unconfirmed). Status (2026-11-22): the cause
read in the HALs and on the emulator, the fix designed here and then
built, its readings below.

**What the HALs do** (2026-11-22; read from the `hal.dll` of each
installed system, the files disassembled for their behaviour, nothing of
them copied; NT 4.0's from its medium). The three Standard PC HALs
defer an interrupt that comes while the IRQL is at or above its line's
in the same way: the HAL's interrupt entry marks the line pending in a
request word of its own, masks the 8259's lines for the current IRQL and
returns without the kernel calling any routine; when the IRQL falls
below the line's, the HAL takes the pending line and dispatches it again.
They differ in how:

- **NT 3.5 and NT 3.1**: every pending line is dispatched again by a
  software interrupt on its vector (`int 3Ah` for line 10), which enters
  the kernel's dispatch of the vector as the interrupt itself did, so the
  routine runs, here the trampoline, which ends the message (section 4).
  That is why no message is lost there, and why the line's own INTx
  routine is entered twice there (section 10): the line's interrupt
  dispatched again after its routine had acknowledged the cause.
- **NT 3.51** (and NT 4.0's `hal.dll`, whose enable has the same switch): a line
  can be switched to a **level-sensitive handling**. The HAL's routine
  that enables a vector switches the line when the connect asks for
  `LevelSensitive` and the HAL has marked the line as a PCI device's
  (as its code reads, it marks the interrupt line of each PCI function
  with an interrupt pin whose configuration header it reads, among the lines
  a mask of its own allows; line 10 of QEMU's `edu`, read by the sample's
  scan, is one). A switched line's entry masks the line, acknowledges it
  at the 8259 and marks it pending even when it is dispatched, and its
  deferred dispatch **does not enter the vector again**: it unmasks the
  line and passes on to any other pending line, counting on a level line
  that is still asserted to interrupt again by itself. Nothing switches a
  line back: the handling stays until the restart. The single INTx entry
  per interrupt on NT 3.51 (section 10) is this handling.

The library connected the line's interrupt object with the line's own
mode, which for a PCI line is level-sensitive, so on NT 3.51 its line
was switched at the connect. A message that came while the IRQL was at
or above 17 was deferred, and its deferred dispatch then entered nothing:
the trampoline never ran, its EOI was never written, and the review's
case followed exactly. A message raises no line, so nothing interrupts
again.

**The reading** (2026-11-22, QEMU readings: NT 3.51 as in section 10,
the cell `msgsoakl`, with the emulator's debugger stub stopping the
guest at five addresses of the HAL (its entry's level-line path, its
dismissal on the edge path, the common dismissal, the software
interrupt `int 3Ah`, the level-line deferred dispatch) and its monitor
reading the local APIC once a second, a scratch harness, not kept):
on the build before the fix, two runs: the line's vector `3Ah` took the
HAL's level-line entry and its deferred dispatch was the level-line
routine, from the first message; each run lost one message (at the
708th and the 150th trigger), and in each the HAL's common dismissal had
been reached once more than its edge dismissal (725 against 724 times;
in the second run once for `3Ah`, which never took the edge path): one
message of `3Ah` dismissed on the level path, and no software interrupt
on `3Ah` after it. From then on the local APIC read `3Ah` in service,
nothing requested, task priority 0, processor priority `30h` (class 3
held off), and the 8259s nothing in service with line 10 unmasked; the
trampoline never ran for that message (the delivered count stopped one
short) and the run ended in the quarantine. So the review's case is what
happens, and the HAL's level handling is why. With the fix, the same
harness over a run of the same cell: the level-line entry and routine
never reached for `3Ah`; 4,312 messages of `3Ah` deferred on the edge
path (most behind the clock, at IRQL 28) and 4,312 software interrupts
`int 3Ah` dispatching them again, one for each (the run, slowed by
some 1.4 million stops for the disk's own deferred interrupts, was ended
at the harness's time limit inside its rounds, so it gives no verdict;
the readings below do).

**The fix: a PIC-mode connection is connected `Latched`.** The connect
passes `Latched` to `IoConnectInterrupt` for a connection on this path,
whatever mode the line resource gives (`MsgIrqpConnectMode`); every other
connection passes the line's mode as before. What enters on the vector
is a message, an edge with no line held behind it, so `Latched` is what
the HAL should be told; the HAL's enable then leaves the line on its
edge handling, whose deferred dispatch is the software interrupt that
enters the trampoline, and the trampoline's in-service rule (section 4)
ends the message once, as on NT 3.5 and NT 3.1. Why it is safe:

- *NT 3.5 and NT 3.1* ignore the mode in their enable: nothing changes
  there.
- *The kernel* uses an interrupt object's mode only to dispatch a chain
  of objects on one vector; this path's connection is exclusive (the
  pin rule of section 6), so the mode reaches only the HAL's enable.
- *The 8259*: the line's INTx is off whenever MSI is on (record 01's
  rule), so the line is never asserted while the connection exists; the
  edge register (ELCR) is the HAL's and the firmware's and is not
  touched; the HAL's 8259 acknowledgement at each dispatch is as before
  (section 5, point 1).
- *No EOI is added or moved*: the EOI rule of section 4 is unchanged, so
  a message is ended at most once whatever the HAL does.
- *Only this path*: the change is under `MSI4NT_PIC_MODE` and applies to
  a connection that took this path (a vector in `31h`-`3Fh` on the
  Standard PC HAL's numbering); the fake-IRQ path of 2000, XP, XP x64
  and NT 4.0's MPS HALs, and a line of `50h` or above in the legacy
  build, pass the line's mode exactly as before.

**What it does not cover**: a line already switched to the level
handling earlier in the same boot keeps it, and a `Latched` connect does
not switch it back. That happens only if the line was connected
level-sensitive before (on this path the line is the device's own, so
by the client itself: its own INTx connection, such as `msgping`'s INTx
fallback before an `/own` run in the same boot). On such a boot NT 3.51
can still lose a message as before. A client on NT 3.51 that connects
through msi4nt does so before it ever connects its line itself, or
restarts in between. Not built for that case: the recovery of section 10
(the library's thread looking for a stranded vector every few
milliseconds), which stays a proposal. **Built since** (owner,
2026-11-22): section 15, which ends such a message late instead of
losing it.

**Alternatives looked at and not taken**: an EOI written when the next
message finds its vector still in service (there is no next entry: the
stranded in-service bit holds every later message of the vector in the
local APIC); a timer or thread that finds the vector stranded and runs
the trampoline under `KeSynchronizeExecution` (section 10's recovery:
deferred work the library does not otherwise do, a lost message's
latency, and not needed where the cause is removed); another vector (the
HAL defers by IRQL, not by vector, and the vector is the line's own,
section 2).

**Tests**: the host tests (`test/host/test_core.c`, `TestPic`) hold the
rule (a PIC-mode connection `Latched` from either line mode, any other
the line's mode); each of four mutations of it (always the line's mode;
always `Latched`; the two answers swapped; `LevelSensitive` for a
PIC-mode connection) fails them (1, 1, 2 and 2 of 19,676 checks). The
call site is held by the readings below, not by a host test.

**Readings with the fix** (2026-11-22, QEMU readings, the hosts and
guests of section 10 and record 02, section 6.6):
| System | Cell | Runs | What was read |
|---|---|---|---|
| NT 3.51 (1057) | `msgsoak` | 3 | each `RESULT PASS` (0) in both legs: 50,000 of 50,000 with the second connect `IN_USE`, and 30,000 of 30,000 with the disk load (173 to 176 writes and reads compared, no error); nothing lost, duplicated or late, every disconnect `OK` |
| NT 3.51 (1057) | `msgsoakl` (ten minutes, disk load) | 1 | **`RESULT PASS`** (0): 1,143 rounds, 11,430,000 of 11,430,000, the load 58,367 with no error; the largest latency 10.0 ms (a message deferred behind the clock and dispatched again; the average 3.4 us) |
| NT 3.51 (1057) | `msgsmpl` (`msgping` five ways, then `/own /nofallback /n:20000`) | 1 | `msgping` plain `FALLBACK PASS` (its INTx connection, level-sensitive, on the line), `/own` and `/own /nofallback` 1000 of 1000 `RESULT PASS`; then **the run of 20,000 lost one at the 1,419th trigger**, `QUARANTINED`: the line had been switched by the INTx connection before it, the case the fix does not cover (above) |
| NT 3.5 (807) | `msgsoak` | 1 | `RESULT PASS` in both legs, 50,000 and 30,000 of each, as before the fix |
| NT 3.1 (511) | `msgsoak` | 1 | `RESULT PASS` in both legs, as before the fix |
| NT 4.0 SP1, `hal.dll` (switched) | `msgsmplp` (`test/qemu/nt4.ini`) | 1 | matches its expected file: `msgping` `FALLBACK PASS`, `msgping /own` 1000 of 1000 `RESULT PASS` |

Each run one start of a fresh overlay; every base's SHA-256 (and the
NT 4.0 variant image's) the same after the runs as before. The NT 3.51
soak cells lost a message in every one of seventeen runs before the fix
(record 02, section 6.6) and lose none in four after it. 2000, XP and
XP x64 were not run: the change is under `MSI4NT_PIC_MODE`, which their
builds do not define, and the fake-IRQ connect passes the line's mode as
before.

## 15. The recovery: a message the HAL dropped, ended by the library's thread

**Decided: the documents say the loss is fixed, and the recovery is
built** (owner, 2026-11-22: "Update docs; build recovery (Recommended)",
to the question "msi4nt NT 3.51: the fix (connect 'edge-triggered' on the
PIC-mode path) removed the loss: 4 of 4 soaks clean in QEMU, 11.4 million
messages. One case remains: if the client driver itself connected the
same line as level-triggered earlier in the same boot (e.g. its own INTx
fallback), NT 3.51's hardware layer keeps its level handling until
restart and a message can still be lost (seen once). What next?"; the
option read: docs say the loss is fixed, with the one remaining condition
stated plainly (connect through msi4nt before ever connecting the line
yourself, or restart); also build the timer recovery already proposed in
design record 11 to cover that case, then squash; the other options were
"Update docs only, then squash" and "Keep the strong limit"). The earlier
decisions of section 10 ("Allow it, document the loss" and "Keep, state
it plainly") stay as they were taken. Status (2026-11-22): designed here,
then built; the readings are at the end of this section.

**The case.** Section 14's fix keeps a PIC-mode connection on the HAL's
edge handling. On NT 3.51, and on NT 4.0's `hal.dll`, whose enable has
the same switch, a line that was connected `LevelSensitive` earlier in
the boot keeps the HAL's level handling until the restart; on this path
the line is the device's own, so only the client can have done that
(its own INTx connection, such as `msgping`'s fallback before an `/own`
run). A message that arrives while the IRQL is at or above the line's is
then deferred by the HAL and never dispatched again: its vector stays in
service in the local APIC, every later message of the vector (and of its
priority class) is held behind it, and the disconnect quarantines.

**Two ways looked at.**

- *Find the case at the connect, and refuse or warn.* The switch is the
  HAL's own state, a word in `hal.dll`'s data found only by reading its
  code (section 14); a check of it would rest on a layout no kit
  documents, different in each HAL, which is the reliance on the HAL's
  inside that Phase 6's drop and the non-goals keep out (record 01,
  section 8). The library cannot see the client's earlier connect
  either: it is the client's own call to `IoConnectInterrupt`, not one
  of the library's. So the connect cannot tell. **Not chosen** as the
  remedy; the documents state the condition instead (connect through
  msi4nt before ever connecting the line yourself, or restart).
- *Find a stranded message after the fact, and end it.* Section 10's
  proposal, made precise below. It needs nothing of the HAL's but what
  section 14 read (an edge-handled deferred interrupt is dispatched
  again when the IRQL falls below the line's), and it ends only a
  message that is this connection's and that the HAL will not dispatch.
  **Chosen.**

**Who looks.** The library's thread (record 01, section 11), which
already makes the kernel's connect and disconnect of every interrupt
object. It keeps a list of the PIC-mode connections, which it alone
reads and changes: an object joins it when the kernel's connect made on
the thread succeeds for the PIC trampoline, and leaves it on the thread
just before the thread makes the kernel's disconnect of that object. So
the list holds exactly the connected PIC-mode objects, a trampoline's
block is never looked at after its object is gone, and no lock of the
library's is taken (the caller holds `Lock` while it waits for the
thread, as before). While the list is not empty the thread's wait for a
request has a timeout of `MSGIRQP_PIC_LOOK_MS` (10 ms; the system rounds
it up to its clock's tick), and the thread looks at every listed
connection at each timeout and after each request. The thread is joined
by `MsgIrqUninitialize` as before; a quarantined connection stays listed
until then.

**What a look is.** For each connection, `KeSynchronizeExecution` on
its interrupt object, so that the look runs at the connection's
synchronize IRQL (the line's DIRQL or the client's higher one) with the
object's lock held: on the one processor no entry of the trampoline is
running and none can start, and a message that arrives meanwhile is
either held by the local APIC (its vector already in service) or
deferred by the HAL until the IRQL falls. Inside, with interrupts
disabled on the processor, the in-service words at and above the
vector's are read, and section 4's rule gives one of three answers: the
vector not in service, the vector the highest in service, or a higher
vector in service. Then the look's rule (`MsgIrqpPicLook`):

| The answer | The connection's state | What the look does |
|---|---|---|
| not in service, or a higher vector in service | any | disarms |
| the highest in service | disarmed | arms, keeping the count of trampoline entries |
| the highest in service | armed, the count changed | arms again with the new count (a later message) |
| the highest in service | armed, the count the same | **recovers**, and disarms |

To recover is to run the PIC trampoline once, from the look, still at
the synchronize IRQL under the lock: the entry counted, the client's
routine called (or, after a quarantine, not: the existing rule), then
the EOI by section 4's rule. The client's routine is entered as the
kernel would have entered it for the message, with the object as its
`Interrupt` and `MessageID` 0. The count of trampoline entries
(`PicSeen`) is raised by the trampoline before its EOI, however it is
entered, and the recoveries are counted (`PicRecovered`, traced at the
release with the other counts of section 9).

**Why a recovery ends only a stranded message.** A vector in service is
not delivered again until it is ended (the local APIC holds a second
message of the vector, or of its priority class, in its request
register), so the bit read set at two looks is one message's, unless an
EOI ended it between them and a later message set it again. Every EOI
the library writes is written by the trampoline after it has raised the
count, under the object's lock, so an EOI between the looks would have
changed the count. With the count the same, no entry of the trampoline
was made for that message between the looks. And between two looks the
thread has run at `PASSIVE_LEVEL` (the first look's
`KeSynchronizeExecution` returned, and the thread waited), below every
line's IRQL, where the HAL dispatches every interrupt it deferred on its
edge handling, by its software interrupt on the vector (section 14). A
message still in service and not entered after that is one the HAL will
not dispatch: the level handling's dropped message. If a HAL did
dispatch it later after all, the trampoline would find the vector no
longer in service and write nothing (section 4): the cost would be the
client's routine entered once more without a cause, never an EOI of
anything else.

**Why the EOI cannot end another interrupt.** The local APIC's EOI ends
the highest-priority vector in service. The look's read and the
recovery's EOI are each made with interrupts disabled, and the EOI is
written only when the read in the same stretch finds this vector in
service and no higher one. The local APIC moves a vector into service
only when the processor accepts the interrupt, which it cannot while
interrupts are disabled, so the in-service register at the EOI is the
one that was read, and the EOI ends this vector. The 8259's interrupts
reach the processor through `LINT0` in ExtINT mode, and NMI through
`LINT1`, neither of which uses the in-service register or the local
APIC's EOI, so nothing of the HAL's own interrupts is touched. The same
stretch with interrupts disabled is now made in the trampoline's own read
and EOI (section 4), which before relied on section 3's checks (no local
source able to raise a vector of a class above that of `30h`-`3Fh`) for
the few instructions between the two.

**Cost and limits.** While a PIC-mode connection exists, the thread
wakes at about each clock tick and makes one `KeSynchronizeExecution`
per connection: a few register reads at the line's DIRQL. On NT 3.5 and
NT 3.1, and on NT 3.51 or NT 4.0's `hal.dll` with the line on its edge
handling, nothing is stranded and every look disarms or arms again. A
stranded message is ended after two looks: delivered late, some 10 to
30 ms after it arrived, not lost; the device's further messages in that
time wait in the local APIC's request register, where more than one of
the vector coalesce into one (as MSI allows for a single message, and
as section 4 already says of a message that arrives while the routine
runs). During a teardown the connection is still listed, so a message
stranded then is ended within section 6's settle check (eight pauses of
10 ms, several looks) and the disconnect returns `OK` where it
quarantined before. Only the PIC-mode path has the list: the code is
under `MSI4NT_PIC_MODE`, and a connection whose routine is not the PIC
trampoline is never listed, so the fake-IRQ path of 2000, XP, XP x64 and
NT 4.0's MPS HALs, and a line of `50h` or above in the legacy build, are
as before.

**Rules changed** ([implementation invariants](../implementation-invariants.md)):
the library defers nothing, but for this: on the PIC-mode path its own
thread, which every legacy build has, looks at the connections on a
timer and may call the client's routine through
`KeSynchronizeExecution`. What the library writes outside the device is
unchanged: the local APIC's EOI register, by section 4's rule.

**Tests.** The host tests (`test/host/test_core.c`, `TestPicLook`) hold
the look's rule case by case, and a model of one connection over 200,000
looks (messages ended at once, deferred and dispatched again before the
next look, or dropped by the HAL, with now and then a higher vector in
service): every dropped message is recovered, none other, and all but a
few (delayed by a higher vector) within two looks. Each of eight
mutations of the rule fails them (recover at the first look: 5 failures
of 19,688 checks; the count ignored: 3; the arming ignored: 3; a higher
vector taken as the connection's: 1; not disarmed after a recovery: 2;
never recovers: 3; the count not kept when arming: 5; not disarmed when
idle: 2). The list, the thread's timeout and the call site are held by
the readings below, not by a host test. `test/build` builds a test
configuration with the hook below and holds it to the NT 3.5x import
list (the look adds no import: `KeSynchronizeExecution` and a timed
`KeWaitForSingleObject` were imported already), and refuses the hook
outside a test build of the PIC-mode path.

**The test hook** (test builds only, in no release):
`MSI4NT_TEST_PIC_NOTE_PORT`, an I/O port to which the recovery writes one
byte for each stranded message it ends. The sample's test image
`msgsmplr.sys` (`src/samples/platform/nt-legacy/build.cmd`) has it on
port `E9h`, which `test/qemu/m4nnt3.py` gives QEMU's debug console for
that cell, so that a run counts its recoveries.

**Readings** (2026-11-22, QEMU readings, the hosts and guests of
section 10 and of record 02, section 6.6; the images built from this
section's code: `out\samples\nt35\msgsmpl.sys` and `msgsmplr.sys`,
`out\samples\nt4\msgsmplp.sys`; other guests running on the host at
the same time):

| System | Cell | Runs | What was read |
|---|---|---|---|
| NT 3.51 (1057) | `msgsmpl` (`msgping` five ways, its INTx fallback first, then `/own /nofallback /n:20000`, one boot) | 3 | each: `msgping` `FALLBACK PASS` (its level-sensitive INTx connection switching the line), `/own` and `/own /nofallback` 1000 of 1000 `RESULT PASS`, and **20,000 of 20,000, `RESULT PASS`**: nothing lost, duplicated or late, every disconnect `OK`; the largest latency of the long run 10.7, 11.2 and 16.2 ms (the average 3 to 7 us); the local APIC afterwards: nothing in service or requested |
| NT 3.51 (1057) | `msgsmplr` (the same, with the test image of section 15's hook) | 4 | the same verdicts in every run, every disconnect `OK`; **recoveries counted 3, 4, 1 and 3** (over each run's 22,000 messages through msi4nt), every message delivered; the largest latency 16.5, 16.0, 10.4 and 29.1 ms |
| NT 3.51 (1057) | `msgsoak` | 1 | `RESULT PASS` in both legs: 50,000 of 50,000 with the second connect `IN_USE`, 30,000 of 30,000 with the disk load (160 writes and reads compared, no error) |
| NT 3.51 (1057) | `msgsoakl` (ten minutes, disk load) | 1 | **`RESULT PASS`** (0): 1,010 rounds, 10,100,000 of 10,100,000, nothing lost, duplicated or late, the load 46,858 writes and reads with no error; the largest latency 12.2 ms (the average 4.1 us) |
| NT 3.5 (807) | `msgsoak` | 1 | `RESULT PASS` in both legs, 50,000 and 30,000 of each |
| NT 3.1 (511) | `msgsoak` | 1 | `RESULT PASS` in both legs, 50,000 and 30,000 of each |
| NT 4.0 SP1, `hal.dll` (switched) | `msgsmplp` (`test/qemu/nt4.ini`) | 1 | matches its expected file: `msgping` `FALLBACK PASS`, then `msgping /own` in the same boot 1000 of 1000 `RESULT PASS` |

Each run one start of a fresh overlay; every base's SHA-256, and the NT
4.0 variant image's, the same after the runs as before. Before the
recovery the `msgsmpl` cell lost a message at the 1,419th trigger of its
long run and quarantined (section 14); with it, seven runs of the same
case delivered every message, eleven messages recovered in the four
counted runs. A latency of some 10 ms is also what a message deferred
behind the clock on the edge handling shows (section 14's soak, 10.0 ms
at most), so the uncounted runs' figures do not by themselves say how
many messages were recovered there. 2000, XP and XP x64 were not run:
the change is under `MSI4NT_PIC_MODE`, which their builds do not define
(their configurations built and their imports checked as before).
