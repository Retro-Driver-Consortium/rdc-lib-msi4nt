# 07 - The library's published state, and the monitor that reads it

Status: designed (2026-11-12; reviewed and revised) and built in
`src/include/msi4nt.h` (2026-11-12; the departures agreed then are in
sections 6, 8 and 10: the probe's paths named, the legacy build
without publication, the cost with three keys); the monitor's
reading side is in `src/samples/demo/`
([MSI4NT Monitor](../../using/msi4nt-monitor.md)). Owner, 2026-11-12: on
2000 / XP the library itself publishes what each client driver's copy
did, to the registry, with no code in the client, so that a driver
writer can see it with MSI4NT Monitor and no demo driver. The legacy
build's exemption of section 8 was removed on 2026-11-27 (owner): the
legacy build and class 4 publish, and `MSI4NT_NO_PUBLISH` is the one
opt-out.

**Adoption changes a rule.** Today the library writes nothing to the
registry but the upper pool's `HighInputs` ledger
([implementation invariants](../implementation-invariants.md); AGENTS.md;
record 05 sections 2.6 and 2.9). Adopting this record amends those
texts to allow one more thing: a **diagnostic, best-effort** record per
copy and function, under its own root, which nothing in the library
ever reads back and which plays no part in choosing, claiming or
connecting an interrupt (section 12 lists every document to change).

## 1. What a driver writer must see

For each function a copy of the library connected or claimed for: which
copy (and, when known, which driver); the HAL's mode as the library
judged it, and why it refused; where the vector came from (the
function's own line, a claimed ISA IRQ, or an IOAPIC input above 23)
with the IRQ or input, exclusive or joined and the member count; MSI or
MSI-X; the vector, IRQL, affinity, message address and data; the upper
pool's budget and how much is used; the last call, its status and its
detail; and how many times the client's routine was called and how
many of those it answered "not mine".

## 2. Where

```
\Registry\Machine\HARDWARE\msi4nt-state\<copy>\<function>
```

- A root of its own, `msi4nt-state`, beside (not under) the ledger root
  `msi4nt`, whose subkeys are service names and may be any name.
- `<copy>`: the copy's identity, the address of the library's global
  block (`&MsgIrqpG`) in full, as 8 hex digits on x86 and 16 on amd64,
  fixed at `MsgIrqInitialize`. No two images loaded at the same time share
  it. A driver unloaded and loaded again may get the same address: its
  new snapshots then replace the earlier load's, which is gone; the
  snapshot's 64-bit `LoadTime` tells a reader which load wrote it.
- `<function>`: `bus_dev_func` in decimal (`1_0_0`).
- Both are ASCII digits, letters A-F and `_`: valid, bounded,
  case-insensitive-safe key names.
- Every key is created with `REG_OPTION_VOLATILE`: the tree is gone at
  the next start. Keys are created, never deleted, by the library.

## 3. The record: one binary snapshot

Each function's key holds **one value, `Snapshot` (`REG_BINARY`)**, written
whole by one `ZwSetValueKey`, so a reader always sees one complete
snapshot, old or new, never a mixture. The structure (all `ULONG`, the
library's own packing, little-endian; strings are not used):

| Offset | Field | Meaning |
|---|---|---|
| 0 | `Size` | bytes of this snapshot (version 1: 200) |
| 4 | `Version` | 1. Fields are only appended; a reader reads the fields it knows when `Size` covers them, and treats a higher `Version` with a meaning change (none planned) as unreadable |
| 8 | `Header` | the copy's `MSI4NT_VERSION` |
| 12 | `Build` | bit 0 `MSI4NT_LOADS_ON_9X`, 1 `MSI4NT_CLASSIC_NT`, 2 ISA claim support (formerly `MSI4NT_ISA_LINE`, set in all current builds since the owner's 2026-11-28 decision), 3 `MSI4NT_NO_NATIVE`, 4 `MSI4NT_CALLER_AFFINITY` (2026-11-17) |
| 16 | `LoadTimeLow`, 20 `LoadTimeHigh` | `KeQuerySystemTime` at `MsgIrqInitialize` (100 ns units): the copy's incarnation |
| 24 | `Generation` | raised by one for every snapshot this copy commits (any function), under the publication lock (section 4) |
| 28 | `ConnState` | 0 none; 1 connected; 2 live, not proven safe (a connect, re-arm or disconnect that ended with `CONFIG_ACCESS` and a live `Info`); 3 disconnected; 4 quarantined; 5 armed (attach mode, not published in version 1); 6 prepared (attach mode) |
| 32 | `ClaimState` | 0 none; 1 claimed; 2 claim kept for the boot; 3 released |
| 36 | `LastCall` | 1 `MsgIrqConnect`, 2 `MsgIrqDisconnect`, 3 `MsgIrqReArm`, 4 `MsgIrqIsaClaim`, 5 `MsgIrqIsaRelease` |
| 40 | `LastStatus` | that call's `MSGIRQ_STATUS_*` |
| 44 | `DetailKind` | 0 none; 1 an `NTSTATUS`; 2 a configuration access failed (detail: the offset); 3 a mapping failed (detail: the physical address's low 32 bits); 4 a HAL reason of this call (detail: a reason of section 6) |
| 48 | `Detail` | as `DetailKind` says |
| 52 | `Mode` | `MsgIrqGetMode()` |
| 56 | `InitReason` | the copy's HAL judgement at `MsgIrqInitialize` (section 6); the same in every snapshot of the copy |
| 60 | `Type` | `MSGIRQ_MESSAGE_MSI` / `MSGIRQ_MESSAGE_MSIX`; 0 none, or not known (native forwarding, where Windows chooses the mechanism and the library does not see which) |
| 64 | `Messages` | `MessageCount` |
| 68 | `Vector`, 72 `Irql`, 76 `Affinity` | message 0's, as `Info` gave them (affinity: low 32 bits) |
| 80 | `MessageAddress`, 84 `MessageData` | as programmed |
| 88 | `Source` | the route actually connected: 0 none; 1 the function's own line; 2 a claimed ISA IRQ, automatic or explicit; 3 an explicitly claimed IOAPIC input above 23; 4 native (Vista and later) |
| 92 | `LineVector`, 96 `LineIrql` | source 1: the translated vector and IRQL of the line the client gave (`LineInterrupt`); 0 otherwise |
| 100 | `Irq` | the claim's: the ISA IRQ, or the IOAPIC input above 23; set by a claim and read afresh from the held claim at every publication while the function holds one (section 4); 0 when the function has had no claim |
| 104 | `Joinable` | 1 when the claim was made with `MSGIRQ_ISA_FLAG_SHARE` |
| 108 | `Members` | functions on the function's claim when this snapshot was taken, read from the claim at every publication while `ClaimState` is 1 or 2; at a release `OK`, the members left; otherwise kept (other members' snapshots may be older) |
| 112 | `Budget`, 116 `BudgetUsed` | the last explicit claim attempt's upper budget as used (`MSGIRQ_ISA_RESULT.HighBudget`: the caller's `HighBudget` after the library's defaults; 0 when that attempt did not choose the upper pool), and that attempt's `HighSpent` (the upper inputs charged to the driver for the boot after it, failed attempts' charges included, record 05 section 2.9). Both are the last attempt's, labelled so by a reader ("at the last claim"); 0 without the upper pool |
| 120 | `Counted` | 1 when `Calls` and `NotMine` are kept for this connection (line and ISA paths); 0 for native and attach mode |
| 124 | `Calls`, 128 `NotMine` | the connection's counts when this snapshot was taken (section 7) |
| 132 | `DriverName[16]` | the first 15 characters of the driver object's name after `\Driver\` (ASCII, zero-filled) when an explicit claim's `Options.DriverObject` gave one; else zero |
| 148 | `IsaResult[48]` | a fixed digest of the last explicit claim attempt that reached the pools (section 5): `Irq`, `Sci`, `Sources`, `Members`, `PoolsScanned`, `HighEnd`, `HighLastInput`, `HighDetail`, then the 16 `Reason` bytes |
| 196 | `Flags` | bit 0 **incomplete**: earlier calls of this function may not be in this snapshot (section 4, "Where snapshots live"), so `ConnState`, `ClaimState` and the route fields may be missing what those calls did; the reader shows the snapshot as incomplete, never as the function's whole state. Other bits 0 |

Size 200 in version 1. (`Flags` was appended on
2026-11-12, before anything was released; a reader that meets `Size`
196 treats `Flags` as 0.)

## 4. When, and what each call changes

Only at `PASSIVE_LEVEL`, only in these five calls, never in the ISR, a
trampoline, `MsgIrqArm` or `MsgIrqDisarm` (any IRQL), and never with a
spin lock held. A call that is refused before it identifies a function
(a null `Params`, an invalid location, a call above `PASSIVE_LEVEL`)
publishes nothing.

**Where snapshots live.** The copy keeps a table of its own snapshots
in its global block, `MSGIRQP_PUB_SLOTS` (32) entries of one function
each (the `Bus/Dev/Func`, then the snapshot), independent of any
connection or claim, so it survives every free and costs no allocation:
publication can never fail a call for want of memory. A function not in
the table takes a free entry, else the entry longest unchanged whose
`ConnState` is 0 or 3 and `ClaimState` 0 or 3, cleared. When none is
left the call is still published, but not kept: its snapshot is built
from an empty one by the same transition and the same refresh of the
held claim, marked incomplete (`Flags` bit 0), and written, so the
function's key never keeps an older state than its last call. Both a
call kept nowhere and a replaced entry lose a function's history, and
the copy counts both (`PubLost`, kept in memory only). It does not
remember whose history was lost (that would need memory that can run
out in turn), so **every entry taken while `PubLost` is not 0 (the
replacement that takes it included) is marked incomplete for as long as
it lasts**: it may belong to a function whose earlier calls were not
kept (a connect whose connection is still live would otherwise read as
no connection) or whose entry was replaced (its disconnected state and
final counts would otherwise read as "never connected"). Entries taken
from free ones before any loss, and every function's own entry, stay
complete. What can be rebuilt cheaply is rebuilt at every
publication: the held claim's `ClaimState`, `Members`, `Irq` and
`Joinable` (below). The connection fields are not rebuilt: the library
does not keep all of them (the line the client gave, for one) after
the connect.

**The facts are captured while the call still holds what it
describes**, into a stack copy of the function's entry, under
`MsgIrqpG.Lock`: before `MsgIrqpRelease`, the native disconnect, the
quarantine or a claim's release frees a connection, trampoline or
membership. The counts are captured where dispatch has stopped: a
disconnect takes them from the trampoline after the interrupt object is
disconnected (`MsgIrqpRelease` hands them back before it frees the
trampoline); a quarantine takes them inside `MsgIrqpCountSync`, in
the same synchronized step that stops the client's calls; a re-arm and
a disconnect that fails take them with `KeSynchronizeExecution` on the
connection's interrupt object (the connection stays live, so they are
"as of now").

**The publication lock spans the whole call.** A second lock of the
copy, `MsgIrqpG.PubLock` (a synchronization event like `MsgIrqpG.Lock`,
waited on at `PASSIVE_LEVEL`), is taken by each of the five calls as
soon as it has identified the function and checked its IRQL, **before
it takes `MsgIrqpG.Lock` or changes any state**, and is held until the
call's registry write has returned (a call that publishes nothing
releases it before it returns). The lock order is `PubLock`, then
`MsgIrqpG.Lock`; `PubLock` is never taken with `MsgIrqpG.Lock` or a spin
lock held, and none of the five calls is made from inside another, so a
call never waits for `PubLock` while holding it. The five calls of one
copy are therefore serialized from state change to write: a call's
capture, its transition of the table entry (the table below), its
`Generation` and its write all happen before the next call changes
anything, so an older snapshot never replaces a newer one and a stale
capture cannot exist. The registry write is done after `MsgIrqpG.Lock`
is released, still under `PubLock`. The write's result never changes
the call's. The interrupt path takes neither lock.

Each call starts from the function's entry and changes:

| Call and outcome | `ConnState` | `ClaimState` | Route fields |
|---|---|---|---|
| connect `OK` | 1 (or 6 in attach mode) | unchanged | the connection fields (below), fresh, `Source` among them; counts 0 |
| connect `CONFIG_ACCESS` with `Info` | 2 | unchanged | the connection fields, fresh |
| connect, any other failure (`IN_USE`, `CLAIM_KEPT`, a refusal) | unchanged (a refused connect creates and ends nothing: a live, quarantined or finished connection's state stays) | unchanged | only `LastCall`/`LastStatus`/`Detail*`, `Mode` |
| disconnect `OK` | 3 | unchanged | kept as the final view; counts final |
| disconnect `CONFIG_ACCESS` | 2 | unchanged | kept; counts now |
| disconnect quarantine | 4 | 2 when the connection was on a claim (the claim is kept), else unchanged | kept; counts final |
| re-arm `OK` | 1 | unchanged | vector/address/data/LAPIC target refreshed; counts now |
| re-arm `CONFIG_ACCESS` or `BRAKED` | 2 | unchanged | counts now |
| ISA claim `OK` | 0 when it was 3, the connection fields then cleared (an ended connection's view does not survive a new claim); else unchanged | 1 | the claim fields (below), fresh |
| ISA claim `CLAIM_KEPT` (a claim made, its withdrawal failed, so the function holds it for the boot) | as for `OK` | 2 | as for `OK` (the facts of the claim held) |
| ISA claim `CLAIM_KEPT` on a function whose claim is already kept | unchanged | 2 (unchanged) | `Last*` only |
| ISA claim `IN_USE` (a claim held already) | unchanged | unchanged | `Last*` only |
| ISA claim, any other failure | unchanged | 0 when the function held no claim, else unchanged | `Last*`, `IsaResult`, `Budget`, `BudgetUsed` |
| ISA release `OK` | unchanged | 3 | `Members` at release |
| ISA release `CLAIM_KEPT` | unchanged | 2 | `Last*` |
| ISA release `IN_USE` (a connection still on the claim) | unchanged | unchanged | `Last*` only |

The **connection fields** are `Type`, `Messages`, `Vector`, `Irql`,
`Affinity`, `MessageAddress`, `MessageData`, `Source`, `LineVector`,
`LineIrql`, `Counted`, `Calls` and `NotMine`; only a connect sets them,
a disconnect, quarantine or re-arm updates them as the table says, and a
claim clears them only as its row says. The **claim fields** are `Irq`,
`Joinable`, `Members`, `Budget`, `BudgetUsed`, `IsaResult` and
`DriverName`. An explicit claim that leaves the function holding it
(`OK`, a fresh `CLAIM_KEPT`) sets `Irq`, `Joinable` and `DriverName`.
An explicit claim attempt that reaches the pools sets `IsaResult`,
`Budget` and `BudgetUsed`. These fields describe that attempt until
another explicit attempt updates them. An automatic claim can set the
route and live claim fields without updating the explicit claim details.
`Members` is a fact of the moment, read afresh from the
claim under `MsgIrqpG.Lock` by every publication of the function while
it holds a claim (any call, any outcome), as section 3 says, and `Irq`
and `Joinable` with it (the same values a claim set, so that an entry
taken after a lost claim call still shows the claim held). Under the
same lock and on the same publications, `ClaimState` is refreshed from
the held claim: 2 when the claim is kept for the boot (by this
function's call or by another member's, such as a member's quarantine
on a shared claim), else 1; the table's rows give `ClaimState` only for
the calls that take or give up a claim (claim and release outcomes),
and a function that holds no claim keeps the row's value.
So a
snapshot never mixes two routes: while a connection is live (states 1,
2, 4, 6) its `Source` and route stay as its connect set them whatever
claim is made beside it, and the claim's own IRQ is in `Irq`; a reader
that shows a connection's route uses `Source`, and for sources 2 and 3
the claim held at the connect, which is `Irq` while `ClaimState` is 1
or 2.

A rejected attempt that changes no ownership therefore leaves the live
state as it was and only records the attempt.

## 5. Sources of the fields

- **Identity.** `<copy>` and `LoadTime` come from the library copy.
  `DriverName` comes only from `Options.DriverObject` on an explicit
  `MsgIrqIsaClaim` that leaves a new claim held. A reader shows `<copy>`
  and, when present, `DriverName`. The automatic route uses the driver
  object supplied to `MsgIrqInitializeForDriver` (record 05 section 2.1).
- **The line.** `LineVector` and `LineIrql` from `LineInterrupt` as
  given; the bus-relative level is not in the parameter block and is not
  published.
- **Detail.** Each failure site sets `DetailKind` and `Detail` as the
  table of section 3 says; a site that has no such value leaves kind 0.
- **`IsaResult`.** The explicit `MsgIrqIsaClaim` call publishes a fixed
  digest of the library's own result, independent of whether the caller
  supplied `Result` and of its `Size`. `DriverName`, `IsaResult`, `Budget`
  and `BudgetUsed` stay zero for a function with no explicit claim calls.
- **After a disconnect or release** the route fields stay as they were
  (the final view), marked by `ConnState` 3 or 4 and `ClaimState` 3.

## 6. HAL reasons (`InitReason`, `DetailKind` 4)

Reasons: 1 PIC mode; 2 the mode not determined; 3 the LAPIC in x2APIC
mode; 4 the line's vector is not one an APIC-mode HAL hands out; 5 the
IDT gate of the line's vector does not lead to the interrupt object just
connected (x86); 6 the claim's line is no longer what the HAL gives
(record 05 section 2.4). Reasons 5 and 6 were appended with the event
history (record 08, 2026-11-12): until then those two refusals carried no
detail; a reader that does not know them shows the number. Reason 7
(2026-11-17) is `InitReason`'s alone and is **not a judgement of the
HAL**: the probe passed and the library's thread could not be created
(record 01, section 11.6); the field has been wider than its name since.
Reason 9 (1.1.2): at a re-arm in PIC mode the local APIC is off, or no
longer as the connect found it fit (record 04, section 6).
A connect with a `Version` the header does not know is not published under
a function since 1.1.2, because no other field is read: the history has it
as a refusal of the copy.

- **`InitReason`** (the copy's, set once in `MsgIrqInitialize`): every
  path of the probe that leaves the mode `MSGIRQ_MODE_NONE` on 2000 / XP
  assigns one: 3 on the x2APIC test; 1 only where the probe positively
  identifies a PIC-mode HAL; 2 on every other failing path (insufficient
  evidence is "not determined", never "PIC mode"). A probe that passes
  sets 0. As built, the probe's paths map so: the local APIC switched
  off, which is what a PIC-mode HAL leaves (CPUID reports none, the
  APIC base MSR's enable bit clear, or the spurious-vector register's
  software enable clear), is 1; the MSR's x2APIC bit is 3; no CPUID, a
  processor family below 5, no MSR instruction, the affinity routines
  not resolved, the LAPIC page not mapped, or a version register that
  reads 0 or all ones is 2. A PIC HAL whose LAPIC is enabled may pass the probe (record 01)
  and is then refused per connection, below.
- **Per call** (`DetailKind` 4, in that function's snapshot only): the
  connect's check that the line's vector is one an APIC-mode HAL hands
  out assigns 4; a connect refused with `HAL_UNSUPPORTED` because of
  `InitReason` carries `InitReason` as its detail. Nothing per call is
  stored globally, so one function's rejected line never appears in
  another's snapshot.

## 7. The counts

Per connection, in the connection's trampoline block: `MsgIrqpTrampoline`
gains `t->Entries++` and, when the client returns FALSE, `t->Stray++`,
as `MsgIrqpIsaTrampoline` already counts (each joined member has its
own trampoline and counts only its own calls). Both run with the
interrupt object's lock held, so one connection's two counts are
consistent; they wrap at 2^32; a connect sets them to 0, a re-arm does
not. The quarantine and brake early returns are unchanged and count
nothing. Where they are captured is in section 4: the disconnect's and
the quarantine's are final, the others "as of now".

**They are not live:** a snapshot is taken only at the calls of section
4, so a driver that connects and makes no further call shows 0 until it
re-arms or disconnects. The reader says "as of the last update".

## 8. Platforms and builds

- **Routines.** `ZwCreateKey`, `ZwSetValueKey`, `ZwClose` and
  `KeQuerySystemTime`, plus `KeSynchronizeExecution`, which the library
  already uses (record 03's hosted set has it); no property or
  attachment lookup. The default and legacy builds import them (2000 and
  later, and NT 3.1 to 4.0, export all four). `MSI4NT_NO_PUBLISH`
  compiles the publication out of every build (2026-11-27; until then
  the legacy build compiled it out provisionally, 2026-11-12). A hosted
  build resolves the four through `MSGIRQ_HOST.Resolve` as optional
  routines, not added to record 03's required set: without any of the
  four the copy publishes nothing (the load time's routine counts with
  the three registry routines, 2026-11-27).
- **98 / ME** (a hosted image that the library finds on 9x): nothing is
  published.
- **Native forwarding** (Vista and later): connect and disconnect publish
  with `Source` 4 and `Counted` 0.
- **Attach mode** (reserved; unsupported in this release, so none of
  this is written yet): `ConnState` 6 at the prepare and 3 at the
  release only; `MsgIrqArm`/`MsgIrqDisarm` publish nothing, so the
  snapshot never says "armed" from attach mode until a later version adds
  a passive point for it; `Counted` 0.
- **Class 4** (NT 3.1 to 4.0 under a WDM layer that passes the checks;
  [record 14](14-one-wdm-image.md)): publishes like any served system
  (2026-11-27; until then nothing was published there, record 12 section
  3.4). Under a layer that fails the class-4 checks the image publishes
  nothing, as on 98 and ME.
- **Legacy NT** (the native NT 3.1 to 4.0 build, no PDO): publishes
  (2026-11-27; until then it compiled the publication out provisionally).
  Nothing in the identity depends on the PDO.
- **The handle attribute** (2026-11-27). Every handle the library opens
  (the thread's creation, a snapshot, the history, the ISA claim's
  registry reads and record) is opened with `OBJ_KERNEL_HANDLE` from
  Windows 2000 on. A kernel before Windows 2000 has no such bit, so on
  class 4 and in the legacy build each handle is opened without it, and
  each is opened and closed within the same call, so it lives in the
  calling process's table only for that call. The earlier NT 3.1 build
  kept its thread creation handle until `MsgIrqUninitialize`, which had
  to run in the process that initialized the library (record 11,
  section 11). The classic image closes the handle during initialization
  ([record 15](15-one-classic-image.md)).

**The event history beside the snapshots** (record 08, 2026-11-12). The
copy's key `\Registry\Machine\HARDWARE\msi4nt-state\<copy>` also holds
one `REG_BINARY` value `History`: the copy's recent events (record 08,
section 5), written at `MsgIrqInitialize`, at the five calls above
(after the call's own snapshot, still under `PubLock`), and, without
waiting for `PubLock`, at the two queries and the client's read. The
call's facts, its detail and `PubLock` therefore exist whenever the
history is built, also without the publication (record 08, section 2);
`PubLock` is taken by every call of this section whether or not the copy
publishes. Nothing in this record's snapshots changes. A reader that
enumerates the copy key's subkeys sees no difference; a copy key may now
exist with no function key (a copy that has only started).

## 9. Old and new, stale and unknown

- **An old reader and a later snapshot:** reads the fields it knows by
  offset while `Size` covers them.
- **A new reader and an old library, or a build that does not
  publish:** no `msi4nt-state` key, or none for that copy. This is a
  normal case, not an error: an older msi4nt, a client built with
  `MSI4NT_NO_PUBLISH`, a hosted copy without the registry routines, or a
  driver that has not connected all look the same. The reader says so in
  those words ("no published state: the driver's msi4nt is older, is
  built not to publish, or has not connected") and lists the ledger
  root's `<service>` keys that hold `HighInputs` as they are.
- **An incomplete snapshot** (`Flags` bit 0) is shown as such, in the
  list and in the detail, with what it says and never as the function's
  whole state (section 4, "Where snapshots live").
- **Liveness is not known.** A snapshot is what the copy last reported.
  A write can fail (the previous snapshot then stays), a driver can go
  away without the library's teardown, a copy can be reloaded.
  `MsgIrqUninitialize` (record 01, section 10) writes no snapshot and
  removes no key: it succeeds only when every function's last snapshot
  already says disconnected and released, and what it adds is the UNINIT
  event at the end of the copy's `History` (record 08). The reader
  therefore labels every snapshot "last reported", with `<copy>`,
  `LoadTime` and `Generation`, and shows connected states as "connected
  (as last reported)". It may add evidence, never a verdict. A copy
  reloaded at the same address writes under the same `<copy>` key, so its
  first write replaces the earlier load's snapshot of that function (seen
  on XP and 2000, section 14); `LoadTime` is what tells the loads apart.
  Two functions' snapshots under one `<copy>` with different `LoadTime`
  are from different loads, the smaller `LoadTime` the earlier one
  (unless the clock was set back between the loads).

## 10. Cost

No polling and no background work. Fixed costs whether or not anyone
reads: in the line trampoline one increment per interrupt and a second
when the client's routine returns FALSE (the ISA trampoline already
counts both), a table of 32 entries of 216 bytes (about 6.9 KB) in the
copy's global block, and at each of the five calls, under its own lock
at `PASSIVE_LEVEL`, three volatile keys created or opened (the root,
the copy's, the function's) and one 200-byte value written, then the
three handles closed (2026-11-12: the number corrected
rather than handles cached across calls, which an unload would have to
close). Each record is one 200-byte value plus its keys.

**The counting on the interrupt path cannot raise IRQL problems.** The
two increments are plain stores to two `ULONG`s of the connection's
trampoline block, which is non-paged pool allocated at the connect and
freed only after the interrupt object is disconnected (or never, after a
quarantine). They take no lock, call nothing, change no IRQL, touch no
pageable memory and no device, and run where the trampoline already
runs: at the line's DIRQL with the interrupt object's spin lock held,
which is also what makes the passive-level reader's
`KeSynchronizeExecution` see the two counts together. A count that
wraps at 2^32 harms nothing.

## 11. Tests

- **Host (Part A).** The snapshot's composition and the transition of
  section 4 become a pure function of Part A, `MsgIrqpPubApply(snapshot,
  call, outcome, facts)`, tested in `test/host` for every row of the table:
  a same-copy duplicate connect (`IN_USE`: the live state kept), a refused
  connect with nothing live, `CONFIG_ACCESS` with `Info`, disconnect,
  quarantine, re-arm and `BRAKED`, claim exclusive and joinable, claim
  `IN_USE`, claim `CLAIM_KEPT` fresh and repeated, a quarantine of a
  connection on a claim, release `OK`, `IN_USE` and `CLAIM_KEPT`, a
  disconnect followed by a release; the table's replacement rule and
  `PubLost`; a 33rd function's connect with 32 live entries (written,
  not kept, incomplete), then an entry freed and that function's
  duplicate connect and re-arm (a new entry, incomplete); a replaced
  function's refused connect (a new entry, incomplete);
  `InitReason` against a per-call reason 4;
  the digest of a result with and without a caller's `Result`; the
  `Generation` order; the layout's offsets and `Size`.
- **Part B (in a guest).** The registry writes, the counts through the
  trampoline, a write that fails (the call's result unchanged, the old
  snapshot kept), a hosted build whose `Resolve` lacks `ZwSetValueKey`
  (nothing published), 98 SE (nothing published), two drivers on two
  functions and two copies of one driver (two `<copy>` keys).
- **The builds of section 8** are held by `test/host` (the
  `MsgIrqpPublishes` rule over the system classes: 0 does not publish,
  class 4, 5 and 6 do) and by `test/build/run.cmd` (the legacy build
  adds `KeQuerySystemTime`, `ZwCreateKey` and `ZwSetValueKey`, `ZwClose`
  being imported already; `legacynopub`, with `MSI4NT_NO_PUBLISH`, is
  held to the old legacy set without those three).

## 12. Documents to change on adoption

`docs/contributing/implementation-invariants.md` and AGENTS.md (the
registry rule), `docs/contributing/architecture.md` (what the library
owns), record 05 sections 2.6 and 2.9 (the "only key" statements),
record 03 (the optional routines of a hosted build),
`docs/using/api.md` and `integration.md` (what each call publishes, its
cost, `MSI4NT_NO_PUBLISH`).

## 13. The monitor's side (MSI4NT Monitor)

`M4NMON.EXE` (ANSI; `ADVAPI32` for the registry, present on every
target) enumerates `HKLM\HARDWARE\msi4nt-state`, one row per copy and
function: function, copy (and driver name when known), connection and
claim state "as last reported", source, IRQ or input, joinable and
members, MSI / MSI-X, vector, IRQL, address and data, budget used,
calls and not mine (or "not counted"), and the last call with its status
and detail in words; a snapshot with `Flags` bit 0 says "incomplete" in
its state and in its detail. When nothing is published it says that this
is normal (section 9). Below it the upper-pool ledgers. The demo driver's
live row, when `msgdemo.sys` runs, stays above them as now. "Copy all"
puts the whole view on the clipboard as text.

## 14. Measured (2026-11-12)

In QEMU, on XP SP3 (q35, multiprocessor ACPI HAL) and 2000 SP4 (pc,
one processor, uniprocessor ACPI APIC HAL), each with the test driver
`msgtest` on the rocker function 0:6.0 and the snapshot read in the
guest with `reg query` (XP) or a `regedit /e` export (2000) after each
step. Both systems gave the same sequence:

| Step | Snapshot of `0_6_0` |
|---|---|
| boot, before any start | no `msi4nt-state` key |
| claim of IRQ 3, connect, query-stop, cancel and connect again (the connection left) | `Generation` 63, connected, claimed, last call connect `OK`; MSI, one message, source 2 (the claim), IRQ 3, members 1, `Calls` 0 (the new connection), driver name `msgtest`; vector and IRQL as `Info` gave them (XP 1B2h / 10, data B2h; 2000 51h / 4, data 51h) |
| the function removed (disconnect, release) | `Generation` 65, disconnected, released, last call release `OK`, members 0, `Calls` 100 (the hundred re-arm pings of the last connection), `NotMine` 0 |
| the function started again (a start whose test expects `NO_VECTORS` with no line) | the same key, `Generation` 3 and a new `LoadTime`: last call connect `NO_VECTORS`, nothing connected or claimed |
| the parallel port removed; a claim of IRQ 7 marked for quarantine, connected | `Generation` 61, connected, claimed, IRQ 7, vector 191h / IRQL 8 (XP), 91h / 8 (2000) |
| the next start: the stop quarantines; the start's release and claim are refused | `Generation` 64, quarantined, claim kept for the boot, last call claim `CLAIM_KEPT`; the route fields are those of the quarantined connection |

The copy's key (its global block's address) was the same after the
driver was unloaded and loaded again, so the new load's first write
replaced the old load's snapshot under that key, and only `LoadTime`
told them apart (section 9). The values a reader would see after a
driver that went away without the library's teardown (a snapshot left
"connected") were not provoked: no safe way to stop a copy without its
teardown was available in the test driver, and the volatile keys do not
outlive the boot.
