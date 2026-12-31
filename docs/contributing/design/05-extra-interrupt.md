# 05 - A vector of the client's own: a claimed ISA interrupt

Roadmap Phase 2's alternative to the device's own INTx line began as
an experimental WDM build for xHCI98 (owner, 2026-11-10). The original
switch was `MSI4NT_ISA_LINE`. The readings in section 3 used explicit
claims, including the ten messages on one real XP machine.

**Current decision (owner, 2026-11-28).** The build switch is removed.
Claim support is present in every image, including classic NT, and
eligible PIC-mode systems can use the ISA pool. On the fake-IRQ path,
connect tries an acceptable private line first. A missing, shared or
safely refused line leads to the driver's existing claim or an
automatic ISA claim. This is the usual route for a shared PCI line.
The upper IOAPIC pool still requires an explicit request. See section 2.1
for the flags, section 2.4 for the classic release readings, and
[Results](../../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides)
for the QEMU route matrix.

Section 1 records the discarded extra resource descriptor. Section 2
covers the claim, picker, brake and optional sharing. Sections 3 to
5 hold the results, risks and other candidates. Sections 6 to 8 keep
the decisions, test sequence and xHCI98 integration.

## 1. Candidate A, dropped: an extra interrupt in the device's requirements

The client, as function driver, appended one exclusive interrupt
descriptor to its requirements in `IRP_MN_FILTER_RESOURCE_REQUIREMENTS`,
took the assigned one out of `IRP_MN_START_DEVICE`'s lists before the bus
driver saw them, and connected it. It depended on the arbiter treating the
appended descriptor as a request for an input of its own; an ACPI arbiter
routes a PCI device's interrupts by `_PRT` (a fixed GSI or a link device),
an MPS HAL by the MP table, and an appended descriptor carries no routing.
Measured on 2026-11-10 with a prototype (helpers in the header and a
filter mode in `msgtest`):

| HAL, machine | Device | Request | Result |
|---|---|---|---|
| XP SP3 `halmacpi`, q35, 2 CPUs | `edu`, GSI 21 (shared) | 0-FFh | the same GSI again, as an exclusive descriptor beside the shared one: the same vector |
| same | same | 0-14h, 16h-17h, 0-Fh, 10h-14h, each with a fallback alternative | the fallback alternative every time |
| same | same | 0-14h, no fallback | the device is not started; Windows asks for a restart |
| 2000 SP4 `halmacpi`, pc (link devices), 2 CPUs | `edu`, IRQ 11 (link) | 0-FFh / 0-Ah | IRQ 11 again / the arbiter **moved the link** to IRQ 10 and gave both descriptors IRQ 10 |
| XP SP3 `halmacpi`, XP SP3 `halmps`, XP x64 SP2 | `rocker` (no pin) | 0-FFh | the device is left unstarted |
| 2000 SP4 `halmacpi` | `rocker` (no pin) | 0-FFh | **the system fails**: it restarts after the filter step and hangs during the next boot, before any start; reproduced on a fresh image |

The arbiter binds every interrupt descriptor of a PCI device to that
device's routing; an extra descriptor never gets an input of its own, a
pinless device gets nothing, and on 2000 the request brings the system
down. **Candidate A is dropped** (owner, 2026-11-10); its helpers in the
header and the sample's filter mode, the prototype of 2026-11-10 that
the table above was measured with, have been removed from the tree.

## 2. The strategy: a claimed ISA interrupt

In APIC mode the PCI interrupts use the IOAPIC's inputs from 16 up (or
link devices the arbiter tracks), and the ISA inputs that no legacy
device uses are often free. The library chooses one for the function
(section 2.3), reserves it through the system's resource reporter, translates it
with the HAL, listens on it, and connects its vector exactly as record 01
connects a borrowed line: the `IoConnectInterrupt`, the IDT-gate check on
x86, the arm sequence of [record 04](04-msi-programming.md), the
trampoline, the HAL's dispatch and EOI, the drain, the disconnect and the
quarantine. What differs is where the line comes from, the stray-entry
brake (section 2.7), and the optional shared vector (section 2.8).

### 2.1 Interface

The claim API and both pools are compiled into every build.
`MsgIrqInitializeForDriver` supplies the client driver object for
automatic claims. The claim route first looks for a claim already
held for the function. With none, it tries IRQs 10, 11, 5, 7, 6, 3
and 4 in order and listens for quiet. With no usable IRQ or a refused
HAL, connect returns an existing fallback status so the driver can
connect INTx itself.

| `MessageBased.Flags` | Route |
|---|---|
| 0 | Try a device-exclusive own line first, then ISA on a missing or unacceptable line or a safe route refusal |
| `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE` (0x2) | Assert the own line is private and try it first, with ISA fallback |
| `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE \| MSGIRQ_CONNECT_FLAG_NO_ISA` | Try only the asserted private line |
| `MSGIRQ_CONNECT_FLAG_ISA_LINE` (0x4) | Use the existing or automatic ISA claim only. Ignore `LineInterrupt` |
| `MSGIRQ_CONNECT_FLAG_NO_ISA` (0x8) | Try only a device-exclusive own line. Skip even an existing claim |

`ISA_LINE` with `PIN_PRIVATE`, `NO_ISA` or the reserved `ATTACH`
flag returns `INVALID_PARAMETER`. For a preferred IRQ or ordered list,
call `MsgIrqIsaClaim` before connect with `MSGIRQ_ISA_FLAG_OVERRIDE`,
`CandidateCount` and `Candidates`. Connect can use that claim with
the default flags or force it with `ISA_LINE`.

`msgping` prints the route. Its switches are `/own` for own line first,
`/own /noisa` for own line only with a privacy assertion, `/noisa`
to skip claims without asserting privacy, `/isa` for ISA only and
`/irq:N[,N...]` for an ordered candidate list.

| Item | Meaning |
|---|---|
| `MsgIrqIsaClaim(&Params, &Options, &Result)` | claim an ISA IRQ for the function `Params.MessageBased.Bus`, `Dev`, `Func` (the identity a connect uses; nothing else of `Params` is read). `PASSIVE_LEVEL` (section 2.6). `Result` (optional, may be NULL) receives the IRQ and the outcome for every IRQ 0-15 (section 2.3) |
| `MsgIrqIsaRelease(&Params)` | release the function's claim (or its membership of a shared claim). `PASSIVE_LEVEL`. Only with no connection on it |
| `MsgIrqIsaQuery(Info, &State)` | the brake's counters and state for a connection using a claim (section 2.7). `PASSIVE_LEVEL` |
| `MSGIRQ_ISA_PARAMS` | `Size`; `DriverObject` (the client's: each claim's owner object is created for it); `Flags` (`MSGIRQ_ISA_FLAG_OVERRIDE` `0x1`: the candidates are the user's choice; `MSGIRQ_ISA_FLAG_SHARE` `0x2`: the claim may be joined, and joins another when no IRQ of its own is left, section 2.8; `MSGIRQ_ISA_FLAG_JOIN_FIRST` `0x4`, only with the share flag: it joins first and takes an IRQ of its own only when no claim has room, section 2.12); `CandidateCount` and `Candidates[16]`, the IRQs to try in order (count 0: the library's order, section 2.3); `QuietMilliseconds`, the listen on each candidate (0: 500; else 25 to 5000); `BrakeEntries`, the brake's threshold (0: 1000; `MSGIRQ_ISA_BRAKE_OFF` `FFFFFFFFh` turns it off; else 16 to 1000000); `Exclude`, a bit per IRQ the client rules out (0: none; bits above 15 are refused); `MaxMembers`, the most functions on one joinable claim (0: 2; else 2 to 16; section 2.11) |
| `MSGIRQ_ISA_RESULT` | `Size`; `Irq` (0: none); `Sci` (the FADT's SCI, or `FFFFFFFFh` when no FADT was read); `Sources`, which sources the picker read (`MSGIRQ_ISA_SOURCE_FADT` `0x1`, `_MADT` `0x2`, `_ELCR` `0x4`, `_PIRQ` `0x8`, `_REGISTRY` `0x10`); `Members`, the functions on the claim after this call (1 for an exclusive claim); `Reason[16]` and `Detail[16]` per IRQ (section 2.3). A call that ends by joining another claim (section 2.8) keeps the picker's findings and marks the joined IRQ `JOINED` |
| `MSGIRQ_ISA_STATE` | `Size`; `Braked` (0 or 1: section 2.7); `Entries`, `Stray` (ISR entries no client claimed), `Run` (the current run of unclaimed entries), all three the claim's: every trampoline entry of every member since the claim was made (an entry one member did not claim counts as unclaimed even when another member then claims the same dispatch); `MemberEntries` and `MemberStray`, the same two counts for the calling connection alone since its own connect |
| `MSGIRQ_STATUS_CLAIM_KEPT` (12) | the function's claim is kept for the rest of the boot (section 2.4) |
| `MSGIRQ_STATUS_BRAKED` (13) | the connection was stopped by the brake (section 2.7) |
| `MSGIRQ_STATUS_NO_INPUTS` (14) | the claim asked for IOAPIC inputs above 23 only and the machine has none in the call's scope (section 2.9) |
| The second pool (section 2.9) | further fields at the end of both structures, zero for a client that does not use them: in `MSGIRQ_ISA_PARAMS` `Pools` (`MSGIRQ_POOL_ISA` `0x1`, `MSGIRQ_POOL_HIGH` `0x2`), `HighFirst`, `HighLast`, `HighIoApics`, `HighExcludeCount`, `HighExclude[4]` (`MSGIRQ_INPUT_RANGE`: `First`, `Last`), `HighBudget` (the translations the call allows the driver for the boot: 0 is 16; else 1 to 32) and `RegistryPath` (the driver's registry path as its `DriverEntry` received it, whose last component names the driver's record of translations for the boot; required with `MSGIRQ_POOL_HIGH`), and numbers 24-255 in `Candidates`; in `MSGIRQ_ISA_RESULT` `PoolsScanned`, `HighFirst`, `HighLast`, `HighIoApics`, `HighIoApicCount`, `HighEnd`, `HighLastInput`, `HighDetail`, `HighReason[256]`, `HighBudget` (as used), `HighNew` (the upper inputs this call newly charged to the driver) and `HighSpent` (the inputs charged to the driver for the boot after the call, across its loads and installs: section 2.9). `MSGIRQ_ISA_PARAMS_V1_SIZE` and `MSGIRQ_ISA_RESULT_V1_SIZE` are the sizes before them. `Irq` holds the input when the claim is on one |

Statuses:

| Call | Status | When |
|---|---|---|
| claim | `OK` | claimed, translated, quiet; or, with the flag and no IRQ of its own left, joined another claim of the driver (section 2.8) |
| | `INVALID_PARAMETER` | a NULL `Params` or `Options`, a `Size` (also `Result`'s) that is neither the earlier size exactly nor the present size or more (section 2.9, "Structure versions"), no `DriverObject`, an unknown flag, more than 16 candidates, a candidate above 15 (unless the call chose the upper pool and it is an input of 24 to 255 within the call's own range, IOAPIC choice and exclusions: section 2.9), in the never set (section 2.3) or listed twice, an unknown pool, a range, an IOAPIC choice, an exclusion, a budget or a `RegistryPath` without the upper pool or out of bounds, the upper pool without a `RegistryPath` (section 2.9), `QuietMilliseconds`, `BrakeEntries`, `Exclude` or `MaxMembers` out of range, a location out of range, not `PASSIVE_LEVEL` |
| | `HAL_UNSUPPORTED` | an unsupported HAL or a translation that fails the route's checks before any report (section 2.2, step 2) |
| | `NO_INPUTS` | `MSGIRQ_POOL_HIGH` alone, and no input above 23 in the call's scope exists (section 2.9) |
| | `UNSUPPORTED` | Vista and later (use the native path), Windows 98/ME, a routine of section 2.6 not resolved, the arbiter refused the claim's list as malformed (`Detail` holds its status), or, for the upper pool, the driver's record of translations could not be read or written (section 2.9; `HighDetail` holds the status): when the record could not be opened, read or brought up to date nothing of the upper pool was translated, and when a write ahead failed that input was not translated |
| | `IN_USE` | the function already holds a claim of this driver (section 2.5: never a fallback case) |
| | `CLAIM_KEPT` | the function's earlier claim is kept for the boot; or this claim's release failed after a candidate was rejected, which keeps it |
| | `NO_MEMORY` | pool for the claim record, its owner object, the picker's buffers (a mapping or a copy of an ACPI table included), the report or the listen's interrupt object could not be had: nothing is held |
| | `NO_VECTORS` | no candidate passed: each was excluded, given away, could not be translated to a usable vector, was held by an interrupt object, or was heard; and, with the flag, no claim could be joined (none on a candidate IRQ, or it is full: `FULL`) |
| release | `OK` | released (the last member of a claim: the report withdrawn, the owner deleted) |
| | `IN_USE` | a connection uses the claim: disconnect first |
| | `CLAIM_KEPT` | the claim is kept for the boot (now or earlier) |
| | `INVALID_PARAMETER` | no claim for the function, a NULL pointer, not `PASSIVE_LEVEL` |
| query | `OK`, `INVALID_PARAMETER` | the connection uses no claim, or a NULL pointer |
| connect with `ISA_LINE` | `INVALID_PARAMETER` | with `ATTACH`, `PIN_PRIVATE` or `NO_ISA` |
| | `UNSUPPORTED` | not the fake-IRQ path (after `MSGIRQ_MODE_NONE`'s own status) |
| | `NO_VECTORS` | no usable claim or vector |
| | `HAL_UNSUPPORTED` | the HAL no longer gives the claim's interrupt the vector and IRQL the claim was made with, or no longer includes the processor the connection targets, or gives a vector and an IRQL that do not agree (section 2.4): nothing is connected and nothing written to the device |
| | `CLAIM_KEPT` | its claim is kept |
| | `BRAKED` | the claim's brake has tripped (section 2.7): release it first |
| | otherwise | record 01's statuses |
| re-arm | `BRAKED` | the brake stopped the connection |

### 2.2 The claim

1. Refuse as in the table and take the same library lock as connect and
   disconnect. The lock stays held through the automatic claim's
   configuration pre-check, the resource reporter's arbitration and
   the listen on each candidate tried. Withdrawal also holds it through
   arbitration. Record 02, section 5.1 records waits inside the reporter
   of up to 1.4 s at boot.
2. **Confirm the HAL mode before anything is reported.** Every
   candidate that survives the exclusions of section 2.3 is translated
   first, with `HalGetInterruptVector(Isa, 0, irq, irq, &Irql,
   &Affinity)`, a query that reports nothing to the arbiter (it is not
   free of effect in the HAL, which gives an input that has no vector
   one for the rest of the boot: section 2.9, "A translation
   allocates"). On the APIC-mode path, a nonzero vector below `50h`
   or an IRQL at or below `DISPATCH_LEVEL` refuses the claim.
   The vector priority and IRQL must agree, accounting for the
   architecture (section 2.9). On the eligible NT 3.x/4.0 Standard PC
   path, the ISA pool can use the PIC translation instead, subject
   to record 11's vector, IRQ and IRQL checks and its local-APIC
   and processor checks. The upper pool still requires an APIC-mode
   translation. A zero vector or affinity rejects the candidate
   (`TRANSLATE`), which can happen for an IRQ absent from an MPS table.
3. (With `MSGIRQ_ISA_FLAG_SHARE` the claim made by the steps below is
   marked joinable, and a claim that ends with `NO_VECTORS` may instead
   join another: section 2.8.)
4. Create the claim's **owner**: a device object of the client's driver,
   kept in its initializing state and attached to no stack. Each claim
   gets its own device scope because a driver-wide report for a second
   function replaces the first (measured, section 3).
   `IoReportResourceForDetection` accepts an unnamed owner.
   `IoReportResourceUsage` on NT 3.x and 4.0 appends a resource-map value
   suffix to the owner's name, so that path creates a named owner under
   `\Device` for the lifetime of the claim. The name contains the PCI
   location and a rotating suffix. The suffix gives consecutive claims
   different report scopes and advances on a name collision.
5. **Look at the resource map** (since 1.1.2; NT 3.1 to 4.0 only, x86):
   `IoReportResourceUsage` writes a resource-conflict error (event 24)
   with the driver's name to the System log for every taken line it is
   asked for, and has no way to ask quietly. So before the first report
   the library reads the `.Translated` lists under
   `HKLM\HARDWARE\RESOURCEMAP\<class>\<driver>`. A candidate is **passed
   over**, with the reason `CONFLICT`, when a list names an interrupt with
   its translated vector and IRQL on a processor of its affinity: the
   claim's own report is exclusive, so the reporter would refuse it. The
   look only passes lines over. It never allows one: a line that is not
   listed is reported and listened to as below.
   - The claims this copy of the library holds for other devices count as
     taken, without the map. The driver's own key is left out otherwise; the
     reporter judges that. So are entries under `Internal`.
   - A list that is cut short, or a value that is of another type, longer
     than 16 KB or unreadable, names nothing. Without `ZwEnumerateValueKey`,
     or pool for the reading, nothing is looked at.
   - **A second round.** When no other candidate passes, the ones passed
     over are reported after all, so a list that is out of date costs a
     log entry and not the interrupt.
   - An entry in the log is therefore still possible in that second round,
     and when another driver takes the line between the look and the
     report.
   - The upper pool (section 2.9) does not look.

   The kernel's version decides, not the reporter found: a WDM layer on
   NT 3.1 to 4.0 may answer `IoReportResourceForDetection` and pass the
   report on to the old routine. Windows 2000 and later have that routine
   themselves, and it writes no such entry; nothing is looked at there.

   Then for each remaining candidate, in order:
   1. Take its translation from step 2 (candidates rejected there are
      skipped).
   2. **Report** it with `IoReportResourceForDetection(DriverObject,
      NULL, 0, Owner, List, Size, &Conflict)`, `List` holding one
      `CmResourceTypeInterrupt` descriptor: `Isa`, bus 0,
      `CmResourceShareDeviceExclusive`, `CM_RESOURCE_INTERRUPT_LATCHED`,
      level and vector the IRQ. On NT 3.x/4.0 when that reporter is
      unavailable, the claim uses the device-owned list with
      `IoReportResourceUsage`, with conflict override disabled. That
      reporter can return success with the conflict flag set without
      recording a reservation. The library treats this as
      `STATUS_CONFLICTING_ADDRESSES` and proceeds to the next candidate.

      - success with no conflict: go on;
      - a conflict (the flag set, or `STATUS_CONFLICTING_ADDRESSES`): the
        arbiter has given the IRQ to a device or another claim; this
        candidate is rejected (`CONFLICT`) and the next tried;
      - `STATUS_INSUFFICIENT_RESOURCES` or `STATUS_NO_MEMORY`: the claim
        stops with `NO_MEMORY`;
      - any other failure: the routine refused the list itself, which no
        other candidate would change; the claim stops with
        `UNSUPPORTED`, `Detail` holding the status.
   3. **Listen**: connect the vector exclusively (`ShareVector` FALSE,
      `Latched`, the translated IRQL and affinity) to a service routine of
      the library's that only counts, wait `QuietMilliseconds`,
      disconnect. The function's MSI is not enabled during the listen
      (the claim precedes the connect, and the client masks its device's
      interrupt causes). `STATUS_INSUFFICIENT_RESOURCES` stops the claim
      with `NO_MEMORY`; any other connect failure means an interrupt
      object already holds the vector, reported or not (`HELD`); anything
      counted means the input is driven (`HEARD`). Either rejects the
      candidate.
   4. A rejected candidate's report is withdrawn (a report whose list has
      `Count` 0, at the same scope) before the next is tried. If that
      withdrawal fails, the claim stops there and is kept (section 2.4).
      The library sends a replacement list for the same owner. The
      driver development reference describes withdrawing that owner's
      report with an empty device list. See section 2.4 for the classic
      guest check.
      [Microsoft's driver development reference, volume 2, page 269](https://bitsavers.trailing-edge.com/pdf/microsoft/windows_2000/097-0002734_Windows_2000_Driver_Development_Reference_Vol_2_2000.pdf)
6. The first candidate that passes is kept: the claim records the IRQ and
   the line (vector, IRQL, affinity, `Latched`, exclusive or shared),
   state HELD. If none passes, the owner is deleted and the result is
   `NO_VECTORS`. When the claim stops early (`NO_MEMORY`, `UNSUPPORTED`)
   any report it made is withdrawn and the owner deleted first; a
   withdrawal that fails keeps the claim and the call returns
   `CLAIM_KEPT`.

The claim is what makes the IRQ the client's: no device started later is
given it while it is reported, and it fails when a device has it already.
The listen is what the arbiter cannot see: a board input that something
drives without reporting it.

### 2.3 Choosing the IRQ

The picker reads, without writing anything, what the firmware and the
system say about IRQs 0-15, and records for each IRQ one `Reason` (the
first that applies, in the order below) and a `Detail`:

| `Reason` | Value | Applies to | `Detail` |
|---|---|---|---|
| `MSGIRQ_ISA_NOT_TRIED` | 0 | not a candidate, or not reached | 0 |
| `MSGIRQ_ISA_CHOSEN` | 1 | the IRQ claimed | the system vector |
| `MSGIRQ_ISA_NEVER` | 2 | the never set | 0 |
| `MSGIRQ_ISA_SCI` | 3 | the FADT's `SCI_INT` | 0 |
| `MSGIRQ_ISA_OVERRIDE` | 4 | an IRQ that is the source of a MADT interrupt source override, or whose own input another source is overridden to | the override's GSI |
| `MSGIRQ_ISA_LEVEL` | 5 | marked level-triggered in the ELCR | the ELCR pair |
| `MSGIRQ_ISA_CONFIGURED` | 6 | in a devnode's boot or allocated configuration | 0 |
| `MSGIRQ_ISA_POSSIBLE` | 7 | in a devnode's possible configuration (not applied with `MSGIRQ_ISA_FLAG_OVERRIDE`) | 0 |
| `MSGIRQ_ISA_PIRQ` | 8 | routed by an enabled Intel `PIRQx_ROUT` register | the register's offset |
| `MSGIRQ_ISA_CONFLICT` | 9 | the arbiter's conflict | the report's status |
| `MSGIRQ_ISA_TRANSLATE` | 10 | no APIC-mode vector | the vector given |
| `MSGIRQ_ISA_HELD` | 11 | the exclusive listen connect failed | its status |
| `MSGIRQ_ISA_HEARD` | 12 | the input was driven during the listen | the count |
| `MSGIRQ_ISA_JOINED` | 13 | the IRQ of the claim this call joined (section 2.8) | the system vector |
| `MSGIRQ_ISA_FULL` | 14 | the IRQ of a claim that could have been joined but has all the members its cap or the caller's allows | the member count |
| `MSGIRQ_ISA_EXCLUDED` | 15 | ruled out by the client's `Exclude`, when no source above already excludes it (it follows `PIRQ` in the order of reasons) | 0 |
| `MSGIRQ_ISA_BUDGET` | 16 | an input above 23 only (section 2.9): not translated, the driver's budget of translations for the boot being spent | - |

Every IRQ is evaluated against every source whether or not it is a
candidate, so `Result` is a complete picture of the board for the
client's log. The sources:

- **The never set**, refused as candidates and never claimed: 0 (timer),
  1 (keyboard), 2 (cascade, and the timer's IOAPIC input under the usual
  override), 8 (RTC), 9 (the SCI on most boards), 12 (PS/2 mouse; HPET
  timer 3 on some chipsets), 13 (FPU error), 14 and 15 (IDE in
  compatibility mode, which the arbiter does not always show). Each has a
  fixed system use on PC-compatible boards whether or not a driver has
  reported it.
- **The FADT's SCI** (`SCI_INT`, a 16-bit field at byte offset 46 of the
  FADT, ACPI specification section 5.2.9). A board may put the SCI on 10
  or 11 (the Intel ICH9 datasheet, 316972-004, section 5.9, Table 5-16,
  lists SCI and TCO as options for IRQ 9-11).
- **The MADT's interrupt source overrides** (entry type 2: bus, source
  IRQ, GSI, flags; ACPI section 5.2.12.5). An overridden source is wired
  to some other input, or with another trigger or polarity, so it is not
  the plain ISA input the claim expects; and an IRQ whose identity input
  is the target of another source's override (IRQ 2 under the usual
  0-to-2 override) has its input taken.
- **The ELCR** (I/O ports `4D0h` and `4D1h`, read only; ICH9 datasheet
  sections 13.4.10 and 13.4.11): a level bit means the firmware has put a
  PCI interrupt (or another level source) on that IRQ. Bits that must be
  zero (IRQ 0-2 in `4D0h`, IRQ 8 and 13 in `4D1h`) are checked: if any is
  set, or both ports read `FFh`, the ELCR is taken as absent and ignored,
  and `Sources` lacks `_ELCR`.
- **The devnodes' configurations**, from the registry: every instance
  key under `HKLM\SYSTEM\CurrentControlSet\Enum`
  (`LogConf\BootConfig`, `Control\AllocConfig`: `CONFIGURED`;
  `LogConf\BasicConfigVector`: `POSSIBLE`): each interrupt descriptor's
  level and vector below 16, and for a requirement every IRQ in its
  range when the whole range lies below 16, alternatives included.
  Descriptors under InterfaceType `Internal` are skipped (the HAL lists
  the IDT vectors it reserves that way, 00h-2Fh and FFh on XP's
  `halmacpi`, measured 2026-11-10, which are not ISA inputs), and so is
  a requirement for any interrupt (0-FFh, as several devices' possible
  configurations have), which names no input. The resource map
  (`HKLM\HARDWARE\RESOURCEMAP`) is no such source (section 2.2, step 5,
  looks at it on NT 3.1 to 4.0 for another purpose): what it lists was reported
  to the arbiter, whose conflict covers it, and it keeps a withdrawn
  detection claim's IRQ listed (measured 2026-11-10: after a release,
  the claim's IRQ 3 stayed there under InterfaceType `Isa`, which would
  exclude the IRQ the library had just released). A possible
  configuration can still exclude IRQs a board would leave free; that
  is why `MSGIRQ_ISA_FLAG_OVERRIDE` (the user's choice, below) skips this
  one source. **A devnode that is no longer there still counts**: the
  walk reads every instance key, and Windows keeps the key and its boot
  configuration of a device that was once enumerated. Measured
  2026-11-11 (`msgtest`'s `EnumDump`, which names the key behind each
  IRQ): on the XP guest IRQ 6 was excluded by `ACPI\PNP0700`, a diskette
  controller of the machine the image was installed on, absent from the
  machine it ran on (its key had no `Control` subkey, as every other
  stale instance in that registry and no present one); IRQ 4 and 7 by
  the serial and parallel ports that were present. On the 2000 guest all
  three devices were present. An IRQ excluded this way stays excluded
  until the stale device is uninstalled (Device Manager's hidden
  devices). Whether the walk should skip an instance with no `Control`
  subkey is an open question for the owner: it would give such IRQs
  back, on the strength of one registry's evidence that the subkey marks
  presence.
- **Intel `PIRQx_ROUT`** (read through `HalGetBusDataByOffset`): on bus
  0, the Intel (8086h) function of class ISA bridge (0601h); bytes
  `60h-63h` (PIRQA-D) and, at device 31 (an ICH or later), `68h-6Bh`
  (PIRQE-H). Bit 7 clear means the PIRQ is routed to the ISA IRQ in bits
  3:0 (ICH9 datasheet sections 13.1.17 and 13.1.19). In APIC mode the
  PIRQs feed IOAPIC inputs 16-23 directly (Table 5-16) and a routed PIRQ
  goes to the 8259, so this is a precaution against a board that still
  routes one there, not a proven path into the ISA input.
- **The arbiter, the translation and the listen** (section 2.2), for the
  candidates the sources above leave.

An IRQ excluded by a source is never reported. Where a source cannot be
read (no ACPI tables on an MPS board, no Intel bridge, a registry key
that cannot be opened) it is skipped and `Sources` says so; the other
sources and the listen still apply. A table that could not be read for
want of a mapping or of pool is not taken as absent: the claim stops with
`NO_MEMORY`. The ACPI tables are found as the
specification says (the RSDP on a 16-byte boundary in the first KB of
the EBDA or in `E0000h-FFFFFh`, its checksum, then the RSDT's or the
XSDT's entries, each table's checksum) and mapped with `MmMapIoSpace`
cached, read and unmapped; a table that fails its checksum or a length
check is ignored.

**The order**: 10, 11, 5, 7, then 6, 3, 4. Ten and 11 first because on
APIC-mode boards they are most often left to PCI routing that APIC mode
no longer uses, and the sources above (ELCR, overrides, PIRQ, the
configurations) are what show when a board still uses them; then 5 and 7
(a second parallel port or a sound card, and LPT1, which the firmware
describes when present); 6, 3 and 4 (floppy, COM2, COM1) last, as the
legacy functions most often present.

**The client's order** replaces the library's (`CandidateCount` > 0),
subject to every source. **`MSGIRQ_ISA_FLAG_OVERRIDE`** says the
candidates are the user's choice (a registry value of the client's, such
as xHCI98's `XhciMsiIsaIrq`): they are tried in that order and
`POSSIBLE` is not applied to them; every other source, the arbiter and
the listen still are, so an override cannot claim the never set, the
SCI, an overridden or level input, a configured IRQ or a routed PIRQ.

What none of this catches is an input that is quiet during the listen
and driven later; sections 2.7 and 4 say what that does.

### 2.4 Lifetime

- **Connect** via the route in section 2.1. Before an automatic claim,
  connect checks the function's configuration access and requested MSI
  or MSI-X capability. It reads the capabilities again after the claim's
  quiet listen. The connection refers to
  its claim and keeps it reserved while it may receive messages. **The line is validated again at every such connect**: the
  claim's interrupt is translated once more (the same call as at the
  claim; an interrupt that has a vector is given no other), and the
  connect is made only when the HAL returns the vector and the IRQL
  the claim recorded, the pair still agrees, and the processor the
  connection targets (the lowest of the claim's affinity) is still
  among those it returns (bits for processors that are not there do
  not count).
  Otherwise the connect returns `HAL_UNSUPPORTED` with nothing
  connected and nothing written to the device: another driver has run
  the HAL's vectors over since the claim (section 2.9), and the line
  the claim holds can no longer be connected safely. The library
  releases an automatic claim when a failed connect returns no live
  `Info`. A claim holding a live connection stays reserved for teardown.
- **Stop and removal**: the library releases its automatic claim
  when disconnect safely ends the connection. The driver calls
  `MsgIrqIsaRelease` for a claim it made, after the connection ends.
  A failed withdrawal leaves the IRQ reported and the claim KEPT.
  Disconnect still returns `OK` when it consumed `Info`.
  A subsequent `MsgIrqIsaRelease` for that function returns
  `CLAIM_KEPT` and the image stays loaded.
- **Classic withdrawal**: the code sends `IoReportResourceUsage` an
  empty device list at the claim's original scope. It unlinks the
  claim and deletes its owner after the report succeeds. The export
  checks cover the reporter name, and host tests with a fake reporter
  cover unlinking on success and retention on failure. The reclaim
  batch captures each run's output separately and compares
  the route lines byte for byte. Both runs must report `release OK` and
  `RESULT PASS`. Reclaiming the same IRQ in the same boot checks that
  the old reporter removed the first owner's reservation.
- **Classic readings (2026-11-28, QEMU).** In the first diagnostic runs,
  NT 3.1 and 3.51 Standard PC returned `CLAIM_KEPT` after a floppy
  resource conflict. The installed NT 3.1, 3.51 and 4.0 reporters skip
  the update when override is disabled and a conflict is found. They
  take the value-deletion path for an empty list. The library now skips
  withdrawal when the old reporter sets the conflict flag on acquisition.
  With that handling, plain `msgping` delivered 1,000 of 1,000 on NT 3.1
  and 3.51 Standard PC (IRQ 3) and NT 4.0 SP1 `halapic.dll` (IRQ 7),
  with `release OK` on all three. `M4NRCLM` on those three systems used
  different named owners and reclaimed the respective IRQ in the same
  boot. Both runs on each system delivered 1,000 of 1,000 and reported
  `release OK`.
- **WDM readings (2026-11-28, QEMU).** `msgtest` passed all nine
  `IsaAuto` checks on XP SP3 x86 (`halmacpi.dll`, one CPU, MSI4HLPR
  running) and XP x64 SP2 (ACPI x64, one CPU). Both used IRQ 3 and
  printed `MT: RESULT PASS fails 0`. The checks cover automatic
  withdrawal after disconnect and failed connect, same-boot reclaim,
  and reuse, retention and release of an explicit claim.
  [Route results](../../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides)
- **Stock 98 SE and ME (2026-11-28, QEMU).** The WDM sample started on
  both guests. `msgping` reported mode `none` and connect `UNSUPPORTED`,
  then delivered all 1,000 interrupts over the sample's INTx fallback
  for `RESULT FALLBACK PASS`. The sample skipped the ISA claim.
  [Guest readings](../../RESULTS.md#windows-98-se-and-me-intx-fallback)
- **NT 3.1 under WDMHOST (2026-11-28, QEMU).** On Standard PC with
  one CPU, the WDM sample worker claimed ISA IRQ 3 for plain
  `msgping`. It reported `release OK`. With `/own` the sample used
  the device's line. Each run delivered 1,000 of 1,000 messages and
  printed `RESULT PASS`. The classic NT 3.5 ISA
  route was read for 1.1.2 and passed ([results](../../RESULTS.md#version-112)).
  [Sample regression on NT](../../RESULTS.md#9x-compatible-sample-regression-on-nt)
- **Quarantine**: `MsgIrqDisconnect(MSGIRQ_DISCONNECT_QUARANTINE)` on a
  connection that uses a claim makes the claim KEPT, with its vector
  (record 01, section 2): the vector stays connected to the quarantine's
  trampoline, so the IRQ must stay reserved.
- **KEPT** is for the rest of the boot. The owner object is never deleted;
  a release returns `CLAIM_KEPT`, and so does every later claim for the
  same function, through whatever device object the PnP manager builds
  for it next, so no new claim joins or replaces the kept one. The library
  keeps the record in its own list, outside any device extension. The
  client keeps its image loaded (record 01's rule after a quarantine; the
  owner object belongs to its driver) and fails the start.
- **A start on a started device**: the PnP manager may send
  `IRP_MN_START_DEVICE` to a device that is already started, without a
  stop, for example after the device reported
  `PNP_RESOURCE_REQUIREMENTS_CHANGED` and kept its resources. The claim is
  not a PnP resource of the device, so such a start changes nothing about
  it: the client keeps its claim and its connection, does not claim
  again, and calls `MsgIrqReArm` (section 2.5, step 1). A claim made
  regardless returns `IN_USE`, which is never a fallback case.
- **Rebalance**: the arbiter does not move the claim, and a rebalance of
  other devices leaves it and the connection alone. A rebalance of the
  device itself is a stop and a start. The client disconnects at the
  stop and connects from the new start. An automatic claim can choose
  a different IRQ then.
- **Resume** (S3, S4, any return to D0): the IRQ, its vector and the
  IOAPIC entry are the HAL's to restore, as for any connected interrupt;
  the device's MSI state is the client's, through `MsgIrqReArm` from its
  D0 path, as in record 01, section 6.
- **Brake**: section 2.7.
- Unload: a client unloads only with no claim HELD or KEPT and no
  connection left (a braked connection is disconnected like any other).

### 2.5 What a client does

For the automatic route, initialize with the driver object, mask the
causes and call `MsgIrqConnect` directly. Use the same re-arm and
teardown calls below. The sequence below uses an explicit claim, for
example when the driver wants its own candidates or lifetime.

1. At `IRP_MN_START_DEVICE`, once the bus driver has started the device:
   if the client already holds a connection for the function (a start on
   a started device, section 2.4), it keeps it, calls `MsgIrqReArm` and
   is done.
2. Otherwise, on the fake-IRQ path (`MsgIrqGetMode` is
   `MSGIRQ_MODE_FAKE_IRQ`) and when its policy chooses this strategy,
   with its device's interrupt causes masked: `MsgIrqIsaClaim`, and log
   `Result`.
   - `OK`: `MsgIrqConnect` with `MSGIRQ_CONNECT_FLAG_ISA_LINE` (step 3).
   - `NO_VECTORS`, `HAL_UNSUPPORTED`, `UNSUPPORTED`, `NO_MEMORY`,
     `INVALID_PARAMETER`: nothing is held; the client uses what it uses
     without this strategy (another strategy, INTx, polling).
   - `IN_USE`: the client holds a claim it lost track of. It is never a
     fallback case: the client fails the start.
   - `CLAIM_KEPT`: fail the start, keep the image loaded.
3. The connect:
   - `OK`: unmask the device's causes; the start is done on MSI.
   - A failure with `*Info` NULL and a status of the
     [API](../../using/api.md)'s fallback list (`NO_VECTORS`,
     `HAL_UNSUPPORTED`, `NO_MSI_CAP`, `NO_MEMORY`, `UNSUPPORTED`,
     `INVALID_PARAMETER`): nothing of the connection is live and this copy
     has not written the device; `MsgIrqIsaRelease` (on `CLAIM_KEPT`, keep
     the image loaded), then fall back as in step 2.
   - `IN_USE` (`*Info` NULL): the function's MSI or MSI-X Enable is
     already set, or another connection of this library holds the
     function. Something else owns its messages, so it is not a fallback
     case: release the claim and fail the start.
   - `CONFIG_ACCESS` with `*Info` NULL: the function's configuration space
     could not be read (a vendor ID of `FFFFh` included) or a roll-back was
     confirmed only after writes; what state its capability is in is not
     known, so it is not a fallback case either: release the claim and
     fail the start.
   - `BRAKED` or `CLAIM_KEPT` (`*Info` NULL): the claim cannot be
     connected; release it (step 6) or keep the image loaded, and fail the
     start.
   - Any failure with `*Info` not NULL (record 01: `CONFIG_ACCESS` with
     the connection left live because the disable could not be
     confirmed): **never fall back**, since the device may still send
     messages to the vector. `MsgIrqDisconnect(Info, 0)`, retried; on
     `OK` release the claim, after which falling back is allowed; on a
     disconnect that keeps failing,
     `MsgIrqDisconnect(Info, MSGIRQ_DISCONNECT_QUARANTINE)` (the claim
     becomes KEPT), keep the image loaded and fail the start.
4. From the D0 path, `MsgIrqReArm`. `BRAKED` from it: step 6.
5. At stop, surprise removal and removal: `MsgIrqDisconnect`, and on `OK`
   `MsgIrqIsaRelease`; on a disconnect that keeps failing, quarantine and
   keep the image loaded; on `CLAIM_KEPT` from the release, keep the image
   loaded. At a removal Windows reported (surprise removal, removal), and
   only there, the disconnect is made with `MSGIRQ_DISCONNECT_ABSENT_OK`
   (record 01, section 2): a function proven absent is released with `OK`
   like one whose MSI read back disabled, so its claim is released too
   and an unplugged function costs no interrupt for the rest of the boot.
6. When the brake has stopped the connection (`MsgIrqReArm` returns
   `BRAKED`, or the client's own watchdog finds its ISR silent and
   `MsgIrqIsaQuery` reports `Braked`): log the state, mask the device's
   interrupt causes, `MsgIrqDisconnect` and `MsgIrqIsaRelease`, and
   continue without MSI (polling) until the next start.

### 2.6 Builds, imports and calling context

The claim resolves its routines by name on the fake-IRQ path.
The default x86 WDM build uses the helper or the client's resolver,
the amd64 build uses `MmGetSystemRoutineAddress`, and the hosted
build uses `Host->Resolve`. Classic NT uses its own kernel and HAL
export reader (record 15). The report uses
`IoReportResourceForDetection` where available, with
`IoReportResourceUsage` as the older NT alternative. No claim routine
raises an image's static import floor. The upper pool also needs
`ZwCreateKey` and `ZwSetValueKey` for the translation ledger.

Claim and release run at `PASSIVE_LEVEL`. In the system process,
the caller reports directly. From another process the library
reports on its worker, or through a system work item in a
caller-affinity build, and the caller waits for the result.
`MsgIrqConnect` performs an automatic claim synchronously, including
up to seven 500 ms quiet listens. A driver opening an upper-pool claim
passes its own `RegistryPath`. The classic path uses the handle rules
of record 15. The picker reads the ELCR with the processor's input
instruction.

The claim writes nothing to any device and nothing to the IDT, a LAPIC or
an IOAPIC: the HAL programs and unmasks the IOAPIC input when the vector
is connected, as for a borrowed line. The picker only reads: memory
holding the ACPI tables, the two ELCR ports, the configuration space of
the Intel ISA bridge, and the registry. The one thing the claim writes
is the upper pool's record of translations, a value in the volatile
`HARDWARE` hive under a key of the client driver's own (section 2.9);
beside it every call of the library publishes its diagnostic snapshot
(design record 07), which nothing reads back.

### 2.7 The stray-entry brake

An input that is quiet during the listen and driven later makes edge
interrupts on the claimed vector; each enters the trampoline with no
message behind it. The client's service routine says whether its device
had something (`TRUE`) or not (`FALSE`), which it can tell only from a
status of its device (xHCI: the interrupter's pending bit and the
controller's event-interrupt status). The trampoline counts, per
connection using a claim (per claim when the vector is shared):

- `Entries`, every entry; `Stray`, every entry the client returned
  `FALSE` for; `Run`, entries since the last `TRUE`.
- When `Run` reaches the threshold, the brake trips. The threshold is
  `BrakeEntries` times the number of members (1 on an exclusive claim),
  saturated at `7FFFFFFFh` (`Run` is a signed 32-bit count); turning the
  brake off is a separate state, never a numeric threshold, and
  `BrakeEntries` is at most 1000000, so a product reaches the saturation
  only with more than 2147 members. Once tripped (`Braked` 1), the
  trampoline no longer calls the client and returns at once, `TRUE` on an
  exclusive vector and `FALSE` on a shared one (so that it never ends a
  chain). It writes nothing and schedules nothing: no DPC, no work item,
  no device access. The trip is final for the connection.
- The stop is the client's, through its normal teardown: its routine is
  no longer called, so its own watchdog sees the interrupt go silent
  (xHCI98's lost-interrupt backstop), reads `MsgIrqIsaQuery` (or gets `BRAKED`
  from `MsgIrqReArm`, which then writes nothing), logs the counters,
  **masks its device's interrupt causes**, and calls `MsgIrqDisconnect`
  (record 04's disarm, the drain, the disconnect; the HAL masks the
  IOAPIC input when the last object on the vector goes) and
  `MsgIrqIsaRelease`, then continues without MSI. Because the library
  never disarms on its own, the device's MSI stays enabled until the
  client has masked its causes, so INTx cannot assert on the device's
  (possibly shared) line in between (record 01: causes masked whenever a
  connection is broken). Since nothing is scheduled, a stop or a removal
  that races a trip tears down exactly as without one.
- Until the client's teardown runs, a genuine message from the device is
  absorbed like a stray one; the client's watchdog is what recovers its
  events.

A shared vector can in principle be entered on two CPUs at once, so
`Run` and the trip are ordered by atomic operations (a locked
compare-exchange: inline on x86, the compiler intrinsic on amd64, so
nothing is imported): an unclaimed entry reads `Run`, and replaces it
with that value plus one only if it is still the value read, retrying
otherwise; a claimed entry exchanges it for zero; and the entry whose
replacement takes `Run` to or past the current threshold sets `Braked`
(also by compare-exchange, so it is set once). The threshold changes
only when a member joins or leaves a shared claim, under the library's
lock, as one aligned store that the trampoline reads once per entry;
because the test is "at least", a threshold lowered below a run already
counted trips the brake at the next unclaimed entry. An unclaimed entry that read a value just below the
threshold therefore cannot overwrite a reset made meanwhile by a claimed
entry on another CPU: its replacement fails and it counts again from
zero. `Entries` and `Stray` are statistics, plain counters. A run of unclaimed entries this long does not happen
with a working device on an input nothing else drives: an MSI whose
event a previous DPC already took makes one `FALSE`, not a thousand in a
row.

**What the brake does not do.** It does not silence the source: only
the client's disconnect makes the HAL mask the input. It bounds the work
done per stray entry (a few instructions) and turns a stray source into a
silent interrupt that the client's watchdog acts on. A source that
toggles fast enough to keep the target CPU at the device's IRQL starves
the client's DPCs and passive-level watchdog, and then nothing in the
library or the client stops it; on a uniprocessor the system makes no
progress. The brake is best effort, not a guarantee. Section 4 gives the
reasons such a source is not expected on the boards this serves, which
is reasoning, not proof; the owner's bench (section 8) is what tests it,
and QEMU measures the brake with `pc-testdev` (section 7).

### 2.8 The shared vector: exclusive first, then share

A board with few free ISA inputs and several functions with no line
(a Thunderbolt dock's controllers) can put two functions on one claimed
vector. **The policy is exclusive first, then share** (owner,
2026-11-11): a function that claims with `MSGIRQ_ISA_FLAG_SHARE` takes a
free ISA interrupt of its own while one is left, and only when none is
left does it become a second member of a claim another function of the
same driver already holds. A claim without the flag is never joined and
never joins. Section 3 says
what has been measured. For xHCI98 it is a user choice whose default is on once the virtual
machine legs and the owner's bench have passed (section 8), and nothing
turns it on before that.

**Why every flagged claim is connected shareable from the start.** A
claim that may be joined later has its member's interrupt object
connected with `ShareVector` TRUE and `Latched` from the first connect,
although it is alone on the vector. The alternative, converting an
exclusive connection when a second function arrives, would have to
disconnect and reconnect the first member's object under it: the client
holds that object for `KeSynchronizeExecution`, and the vector would be
without an object while the first function's MSI is armed, which record
01 forbids. So nothing is ever converted; the price is the last point of
this section.

**The claim** (section 2.2 with these changes):

1. The picker runs for the function exactly as for an exclusive claim:
   the sources, the translation of every candidate, the report and the
   listen. If a candidate passes, the function holds a claim of its own,
   one member, marked joinable. Nothing is joined while an interrupt of
   its own can be had.
2. Only when that ends with `NO_VECTORS` (every candidate excluded, in
   conflict, untranslatable, held or heard) does the library look for a
   claim to join. Any other ending (`NO_MEMORY`, `HAL_UNSUPPORTED`,
   `UNSUPPORTED`, `CLAIM_KEPT`, `INVALID_PARAMETER`) is returned as it
   is: a shortage or a refusal is never turned into a join.
3. A claim can be joined when all of these hold: it was made with the
   flag by the same driver (the same `DriverObject`, in this copy of the
   library: another driver's claims are in another copy and are never
   seen, and its report conflicts in the arbiter like any device's); it
   is HELD, not KEPT; its brake has not tripped; it has fewer members
   than its cap and the caller's (`MaxMembers`, two unless the client
   set more, section 2.11); and **its IRQ is
   one of the caller's candidates against which the caller's own picker
   found nothing but the arbiter's conflict** (reason `CONFLICT`: the
   claim's own report is what holds the IRQ). An IRQ the picker excluded
   for a reason of its own (the never set, the SCI, an override, a level
   bit, a configuration, a routed PIRQ) or could not translate is not
   joined, whatever claim sits on it: every source of section 2.3
   applies to a joiner as to a claimer. The candidate rule is what keeps
   a forced IRQ honest: a caller whose candidates are the user's single
   choice (`MSGIRQ_ISA_FLAG_OVERRIDE`) joins only a claim on that very
   IRQ, and otherwise gets `NO_VECTORS`; it is never moved silently onto
   another IRQ. With the library's order every IRQ the library would
   ever claim is a candidate. Among several, the claim with the fewest
   members is taken, then the earliest in the caller's order.
4. Joining reports nothing and listens to nothing: the claim's report
   stays what it was, one exclusive ISA interrupt at the claim's own
   owner object, so the arbiter still keeps every device and every other
   driver's claim off the IRQ. The function becomes a member and the
   brake's threshold grows (below).
5. `Result` after a join: `Irq` the claim's, `Members` the count after
   the join (2 with the default cap), and the
   picker's findings for every IRQ as it left them (they say why no IRQ
   of its own was to be had), except the joined IRQ, whose reason
   becomes `MSGIRQ_ISA_JOINED` (13) with the vector as its detail. When
   a claim would have been joined but is full (its cap or the caller's
   is reached), its IRQ's reason becomes `MSGIRQ_ISA_FULL` (14) with its
   member count as the detail, and the status stays `NO_VECTORS`: with
   the default cap a third function is refused in so many words.

**Delivery.** Every member connects with `ShareVector` TRUE and
`Latched`. On x86 the gate check of record 01 (section 2, step 1) is
met, for a member of a joinable claim, when the IDT gate of the claim's
vector on the target CPU leads into the object just connected **or into
the object of another connected member of the same claim** (the kernel
chains a second object behind the first, so the gate keeps leading into
the first); it is checked under the library's lock, and a gate that
leads to neither undoes the connect before anything is written to the
device. The vector is an edge vector, and on a latched vector the
kernel's chained dispatch does not stop at the first routine that
returns `TRUE`, as it does on a level one (record 01, section 2a): it
calls every routine, and repeats the pass until a pass in which none
claims. Measured on XP SP3 `halmacpi` with two members (2026-11-10,
section 3.2): each message made four entries, three of them unclaimed,
whichever member sent it. A message therefore costs every member about
two calls, and a run of up to `2 x members - 1` unclaimed entries
follows each claimed one (fewer when the claiming member is later in
the chain), which the next claim resets. At the largest cap, 16 members,
that is 32 calls and 31 unclaimed entries a message, every member's
routine run twice; messages of several members merged into one dispatch
add a pass of 16 calls for each pass in which one claims; an edge no
member claims costs one pass, 16 unclaimed entries, so the brake
(`BrakeEntries` x members) still trips after about `BrakeEntries` such
edges whatever the member count. The repeat pass is also what
picks up a second member's message that arrives while the first is being
served, when the two edges merge into one dispatch; it is the kernel's
behaviour, measured, not something the library can enforce, which is why
the earlier decision left sharing provisional on each system until its chain legs passed
there (section 7).

**What a member's service routine must do.** It decides from its own
device's status and returns `FALSE` when its device had nothing; a
device that cannot tell its own messages (no pending status) must not
use the flag. It is entered for the other member's messages, at any
time between its own connect and disconnect, **including while its own
device is not ready** (before its start has finished, in D3, between a
resume and its own `MsgIrqReArm`): the client keeps a readiness flag of
its own, and the routine returns `FALSE` without touching the device
while it is clear. The order is the client's to keep:

- the flag is clear before `MsgIrqConnect` is called (the routine can be
  entered for the other member's message before the connect has
  returned and before the client has the interrupt object);
- after a successful connect or `MsgIrqReArm`, with the device
  reachable, the client sets it under the interrupt object's lock
  (`KeSynchronizeExecution` on `Info`'s object) and only then unmasks
  its causes;
- before the device's registers stop being reachable (a stop, a
  removal, the way to D3) it masks its causes, then clears the flag
  under the same lock, and only then lets the device go;
- a start or a re-arm that fails leaves it clear;
- that order is for transitions the client controls. A function can
  vanish before any notice (a surprise removal): for a while its flag is
  still set and its routine is entered for the other member's messages
  with its registers gone. The routine must therefore be safe against a
  missing device (a status that reads all ones is "nothing of mine":
  return `FALSE`), and at the surprise-removal notice the client clears
  the flag under the lock first, without touching the device.

The library has no gate of its own for this: it cannot know when a
client's registers are reachable. Members resume in whatever order the
system powers them; each re-arms its own function and opens its own
gate, and no member waits for another.

**The brake** counts per claim, as for an exclusive one: `Run` restarts
whenever any member returns `TRUE` and trips at `BrakeEntries` times
the number of members (the functions that hold a membership, connected
or not), taken from the first member's claim. It stops calling every
member, and each member's client tears down as in section 2.7. So an
idle member builds no history of its own, a busy member's traffic can
mask a slow stray source, and one trip stops both; `MsgIrqIsaQuery`
therefore also gives the calling connection's own `MemberEntries` and
`MemberStray`, which is what a client logs to tell whose input it was.
A member leaving lowers the threshold as one store that trips nothing by
itself; the next unclaimed entry trips it if the run is already past
the new threshold.

**Lifetime.**

- A member leaves with `MsgIrqDisconnect` and `MsgIrqIsaRelease`, in
  any order of members: the claim, its report and its owner stay until
  the last member's release, whichever member made the claim.
- A start that fails after joining releases like any other; the
  membership is all it held.
- A member that is surprise-removed disconnects with
  `MSGIRQ_DISCONNECT_ABSENT_OK` (section 2.5, step 5). When the absence
  proof holds, it leaves like any other member: its membership is
  released and the claim stays as it was, HELD for the members that
  remain (a claim that another member's quarantine had already made
  KEPT stays KEPT: one member's proven absence undoes nothing). When
  the proof does not hold and the disconnect keeps failing, the member
  is quarantined like any other connection: the claim becomes KEPT for
  every member. The other member's connection keeps working; its
  release later returns `CLAIM_KEPT`; nobody joins a KEPT claim; the
  quarantined trampoline returns `FALSE` so that it never ends the
  chain.
- A braked claim is not joined; its members tear down and release, and
  a later claim starts afresh.

**What sharing gives up.** The exclusive connect of record 01 proves
that no other interrupt object is on the vector, and keeps any later
one off it. A joinable claim has that proof only at its listen (an
exclusive connect, made before the member's): afterwards the vector is
shareable, and a driver that connects to it without reporting the IRQ to
the arbiter could join the chain. The report keeps every PnP device and
every claim of another copy of this library off the IRQ; nothing keeps
out a driver that ignores the arbiter. A client that wants record 01's
guarantee claims without the flag.

### 2.9 A second pool: IOAPIC inputs above 23 that nothing declares

Status: the owner decided on 2026-11-11 to build it as designed here:
off unless the client asks for it, a claim there always
exclusive and latched, tried after the ISA pool, the library's default
range the whole of 24-255 on every IOAPIC. The design was revised the
same day from the measurements of section 5 ("What Windows records for
a declared input above 23") and once more before the code, where it
could not be built as first written (the possible configurations, the
order of evaluation, the structure versions; each is marked below), and
a third time from the first run of the code, which showed that a
translation is not the harmless query the design took it for ("A
translation allocates", below).

**The idea.** An IOAPIC input from 24 up that no device of this system
is declared to use, on any IOAPIC the machine has (a second one, or the
inputs above 23 of a single wide one), is claimed like an ISA
interrupt. What makes "no device is declared to use it" answerable
without reading the firmware's AML is that Windows 2000 and XP read it
themselves: for the devices measured (present in the firmware's tables
at boot, section 5) they record the device's interrupt in its boot and
possible configurations under `Enum`, with or without a driver, the
number intact above 23, and the arbiter keeps such an input from a
claim. The picker's registry walk of section 2.3 already reads those
values; it only has to keep the numbers above 15.

**Which pools a claim uses** is the client's choice, in a new field of
`MSGIRQ_ISA_PARAMS`, `Pools`:

| `Pools` | Meaning |
|---|---|
| 0, or `MSGIRQ_POOL_ISA` (`0x1`) | the ISA IRQs only: sections 2.2 and 2.3 as they are. The default, so a client written before this field behaves as before |
| `MSGIRQ_POOL_HIGH` (`0x2`) | the inputs above 23 only. The ISA IRQs are not evaluated, not reported and not claimed |
| `MSGIRQ_POOL_ISA \| MSGIRQ_POOL_HIGH` (`0x3`) | both: the ISA pool first, and the inputs above 23 only when no ISA IRQ passed |

Any other bit is `INVALID_PARAMETER`. With both, **the order is fixed:
ISA first**. The ISA pool is the one measured most and its exclusions
rest on several sources (section 2.3; section 4 has what they leave
open); the upper inputs add the two unprovable cases below. A client
that wants the
upper inputs first makes two calls (`MSGIRQ_POOL_HIGH`, and on
`NO_VECTORS` or `NO_INPUTS` a second with `MSGIRQ_POOL_ISA`), which
says what it means better than an order flag would; no such flag is
planned. The earlier draft's `MSGIRQ_ISA_FLAG_HIGH` is replaced by this
field.

**The range** of inputs the upper pool may consider is the client's
too:

| Field | Meaning | Default (0) | Checked |
|---|---|---|---|
| `HighFirst`, `HighLast` | the lowest and the highest input considered, inclusive | 24 and 255 | both 0 (the default), or 24 <= `HighFirst` <= `HighLast` <= 255; anything else, an empty or inverted range included, is `INVALID_PARAMETER`. Set without `MSGIRQ_POOL_HIGH`: `INVALID_PARAMETER` |
| `HighIoApics` | which IOAPICs are in scope: bit *n* for the *n*-th I/O APIC entry of the MADT, in the table's order (bit 0 is normally the IOAPIC of inputs 0-23, whose inputs above 23 exist only when it is a wide one) | all | a bit beyond the entries the MADT has is `INVALID_PARAMETER` at the claim (the MADT is read first). Set without `MSGIRQ_POOL_HIGH`: `INVALID_PARAMETER` |
| `HighExcludeCount`, `HighExclude[4]` | up to four ranges (`First`, `Last`; inclusive) the client rules out | none | at most four, each within 24-255 and not inverted. A count without `MSGIRQ_POOL_HIGH`: `INVALID_PARAMETER` |

Every one of these is checked before anything is reported, in every
call, whichever pool then gives the interrupt.

- **Which inputs exist.** No table says how many inputs an IOAPIC has
  (a MADT I/O APIC entry carries a base and no count), and the library
  reads no IOAPIC register. So the default upper end is the largest
  number a vector can stand for, and which inputs of the range exist
  is the HAL's answer, input by input: one that does not exist is not
  translated (`MSGIRQ_ISA_TRANSLATE`; section 5 has the translation
  measured for 48, 49 and 50 beside a second IOAPIC on 2000: no vector)
  and the next is still tried, so a gap between one
  IOAPIC's last input and the next IOAPIC's base ends nothing. **An
  input the HAL did not translate is never reported to the arbiter**
  (each input is translated immediately before its report, and
  reported only when that gave an APIC-mode vector): on 2000 with a
  second IOAPIC the
  translation of input 48, which does not exist, returns no vector and
  does no harm, and a detection report of that same input stops the
  system (section 5). An
  input belongs to the IOAPIC with the greatest Global System
  Interrupt Base at or below it; inputs of an IOAPIC outside
  `HighIoApics` are skipped (`MSGIRQ_ISA_EXCLUDED`), and so is an
  input below every IOAPIC's base, which belongs to none. A MADT with
  more than 32 I/O APIC entries (more than `HighIoApics` can name) is
  not served: the upper pool then has no input, as with no MADT.
- **The scope, and what is translated.** The scope of a call is
  `HighFirst` to `HighLast`, on the IOAPICs of `HighIoApics`, less
  `HighExclude`. **An upper input is translated only when it is about
  to be reported**: it is in scope, it is the next candidate, and no
  source below excludes it. An input a source excludes is never
  translated, and neither is one the call does not reach. A
  translation that gives a vector which is not an APIC-mode one ends
  the claim with `HAL_UNSUPPORTED` (section 2.2, step 2), that input
  not reported.
- **A translation allocates** (measured 2026-11-11, section 3.5; the
  design as first built translated every input in scope first, to
  learn which exist). On 2000 and XP `halmacpi`
  `HalGetInterruptVector` gives an input that has no vector yet one
  for the rest of the boot, taken in turn from the priority bands the
  HAL uses for devices (sixteen vectors to a band; the vectors given
  were 6xh to Bxh at IRQL 5 to 10 on XP and 5xh to Bxh at IRQL 4 to 10
  on 2000). Translating the 96 inputs of a 120-input IOAPIC ran those
  bands over: the 76th new input on XP and the 91st on 2000 were given
  a vector of the next band up under the old band's IRQL (C0h at IRQL
  10), and from then on the HAL returned, for vectors it had given out
  before, an IRQL one below the one it had returned for them. An
  interrupt connected with such an IRQL enters its routine while its
  driver holds what it takes for the device's IRQL (the test driver's
  routine ran inside its raised-IRQL section, on both systems; and the
  2000 guest then hung in the kernel, both processors spinning, at the
  function's next removal). The damage is the machine's, not the
  caller's: on the XP guest a PCI device restarted afterwards was
  given, for its own line, a vector and an IRQL that did not agree
  (193h at IRQL 7), and its interrupt connect failed
  (`STATUS_INVALID_PARAMETER`), the library's and the driver's own
  INTx connect alike. Three rules follow: a budget, kept for the
  boot; an agreement check on every translation; and a check of the
  line again at every connect.
  **A driver has the HAL translate at most `HighBudget` different
  upper inputs that the HAL gives a vector for, in one boot** (the
  client's parameter: 0 is 16, else 1 to 32; below). An input the
  driver has translated before in this boot costs nothing more and is
  not counted again (the HAL gives an input that has a vector the same
  one again); an input that does not exist is not counted (its
  translation gives no vector, and such translations were made for
  every number up to 255 on both systems with no effect). When the
  budget is spent, an input the driver has not translated yet is passed
  over untranslated with a reason of its own, `MSGIRQ_ISA_BUDGET`
  (16), and the claim goes on among the inputs it has translated. The
  library's order is ascending from `HighFirst`, so successive calls
  meet the same inputs again; what a driver spends is one vector per
  input it ever tried, `HighBudget` at the most.
  **The count lasts the boot, not the image.** As first built the
  count lived in the driver's image and was cleared at its
  initialisation, so a driver unloaded and loaded again (a removal of
  its last device, a reinstall, a test driver's own cycle) got another
  sixteen while the HAL kept every vector it had given; enough reloads
  reach the overrun above. The set of inputs a driver has been
  charged for is therefore kept where it outlasts the image, its
  service key and its installation, and only the boot: a key the
  library creates in the **volatile** `HARDWARE` hive,
  `\Registry\Machine\HARDWARE\msi4nt\<service>`, where `<service>` is
  the last component of the driver's `RegistryPath` (its service
  name), value `HighInputs`, `REG_BINARY`, 32 bytes, a bit per input
  number (bit *n* mod 8 of byte *n*/8; bits 0-23 always clear). The
  client passes its `RegistryPath` as its `DriverEntry` received it;
  with `MSGIRQ_POOL_HIGH` the field is required (`INVALID_PARAMETER`
  without it, or when its last component is empty or longer than 255
  characters). Why there:
  - the `HARDWARE` hive is rebuilt at every start and every key in it
    is volatile, held in memory by the configuration manager and gone
    at the restart, which is exactly the life of a vector the HAL has
    given;
  - nothing an installation does touches it: an uninstall that
    deletes the driver's service key and a reinstall under the same
    name in the same boot (ordinary setup activity, and what a record
    kept under the service key would lose) find the record as it was;
  - only administrators and the system may write there, so an
    unprivileged user cannot reset the count (an administrator can, and
    can load any driver as well);
  - each driver has a key of its own, named by its service, and reads
    and writes no other: no state is shared between drivers (section
    2.10). A second driver has a key, and a budget, of its own, as
    before; so has the same image installed under another service name,
    which is another driver. The parent key `msi4nt` holds nothing but
    the drivers' keys, and whichever driver comes first creates it.
  The format of the key and its value is a contract between versions of
  the library, like the form of the report: a later version reads and
  keeps it as it is ([implementation
  invariants](../implementation-invariants.md)).
  Two alternatives were considered and not taken. A key under the
  driver's own service key lasts the boot as well but is deleted with
  the service key by an uninstall, so an uninstall and a reinstall
  in the same boot would give the budget back. And to require the
  driver to stay resident after its first upper translation and to
  enforce it: the library could enforce it only by writing the
  client's driver object (clearing its unload routine) behind its
  back; that a WDM driver with no unload routine stays loaded after its
  last device is removed had not been verified on 2000 and XP (roadmap
  Q14; it was on 2026-11-21, [design record 01](01-fake-irq.md),
  section 2, which leaves the other reasons as they were); a client that
  does not comply, and an uninstall, would get the
  budget back silently; and a driver update would then need a restart.
  **The record is written ahead.** When the upper pool is reached the
  key is created or opened (`ZwCreateKey` of
  `\Registry\Machine\HARDWARE\msi4nt`, then of the service's key
  beneath it, both with `REG_OPTION_VOLATILE`) and the value read; no
  value is an empty set. The set used is the union of the value and
  what this image has recorded since its initialisation, and when the
  union has a bit the value lacks (the key was deleted meanwhile) the
  union is written before anything else. A key that cannot be opened
  or created, a value that cannot be read or is not 32 bytes of
  `REG_BINARY` with bits 0-23 clear, or a write of the union that
  fails ends the claim with `UNSUPPORTED` before any upper input is
  translated (`HighDetail` the status; a malformed value
  `STATUS_DATA_ERROR`). Before an input the set lacks is translated,
  its bit is set and the value written; a write that fails ends the
  claim with `UNSUPPORTED`, that input not translated. If the
  translation then gives no vector, the bit is cleared and written
  again; if that write fails the bit stays set, charged on the safe
  side, and the claim goes on. So the value is always a superset of
  the inputs the driver has had the HAL give a vector for in this
  boot, whatever fails, and a claim that fails after it translated
  (conflict, heard, held, a shortage) has still been charged for what
  it spent. It costs two writes of 32 bytes for each number tried
  that does not exist (on a 24-input machine `Pools` 2 asks for every
  number up to 255) and one for each new input that does.
  **The budget is the client's** (owner, 2026-11-11), bounded: 0 is
  16, the default; 1 to 32 otherwise; anything else, or a budget
  without `MSGIRQ_POOL_HIGH`, is `INVALID_PARAMETER`. A driver needs
  one input per function it claims for, so sixteen serves a driver
  with many functions on a machine where some inputs are declared or
  heard. The upper bound is what keeps the parameter from undoing the
  rule: the overrun came at the 76th new input on XP and the 91st on
  2000 with the emulator's few devices, a real machine starts with
  more of the HAL's vectors given out, and at 32 two drivers together
  still stay below the smaller of the two. Each call checks the count
  against its own `HighBudget`, so a call with a smaller budget than
  the driver has already spent translates nothing new.
  **The result says what was spent**: `HighBudget` as used,
  `HighNew`, the inputs this call newly charged to the driver and left
  charged (each one an input the HAL gave a vector for in this call
  that the driver had not been charged for before in this boot, or,
  rarely, a number that gave no vector and whose clear could not be
  written); and `HighSpent`, the inputs charged to the driver after
  the call, the number the budget is checked against. Both are
  charges, so they can exceed the vectors the HAL actually gave: by a
  failed clear, and because another driver may have had the same input
  translated before, in which case the HAL gave no new vector at all.
  A client logs both.
  **A translation whose vector and IRQL do not agree is not used**: on
  the HALs measured the IRQL the HAL returns is the vector's priority
  class (its high four bits) less one on x86 (2000 and XP `halmacpi`,
  2000 and XP `halaacpi`, XP `halmps`) and the class itself on amd64
  (XP x64);
  the pairs a HAL returns once its bands have run over break that
  rule (C0h at IRQL 10; 83h at IRQL 6), whoever ran them over. Such a
  translation ends the claim with `HAL_UNSUPPORTED`, the input not
  reported, as a vector that is not an APIC-mode one does. **The ISA
  pool applies the same check** to its candidates' translations
  (section 2.2, step 2), before any report and any listen: it is the
  same call, and once another copy or another driver has run the bands
  over, an ISA IRQ's vector is as wrong as an upper input's. That
  cannot refuse a healthy machine of the kinds measured: every ISA
  translation in the legs of sections 3.2 to 3.5 agrees with the rule,
  2000 `halmacpi` (IRQ 3 51h at 4, IRQ 6 62h at 5, IRQ 7 91h at 8), XP
  `halmacpi` (IRQ 3 1B2h at 10, IRQ 5 1A2h at 9, IRQ 6 1B3h at 10, IRQ
  7 191h at 8, IRQ 10 171h at 6), XP `halaacpi` (IRQ 3 1B2h at 10), XP
  `halmps` (IRQ 3 191h at 8) and XP x64 (IRQ 3 1B2h at 11): some 4000
  traced translations, none against it; and 2000 `halaacpi`, run for
  this rule (section 3.5): IRQ 3 51h at 4, IRQ 7 91h at 8, input 24
  A3h at 9. A HAL on which the rule does not hold (Server 2003's and
  the `halapic` HALs were not run) gets no claim at all from either pool, which is the
  safe side; the ISA pool's bound is the sixteen ISA inputs
  themselves, so it needs no budget.
  **The line is checked again at every connect** (section 2.4): the
  claim's interrupt is translated once more and the connect made only
  when the vector and the IRQL are the claim's, the pair still
  agrees and the claim's target processor is still among those
  returned, so a claim made before another driver ran the
  bands over is not connected on the damaged answer (the measured
  overrun changed the IRQL the HAL returned for inputs that already
  had a vector, and left the vector). That translation is of an
  interrupt that has its vector already and costs nothing. Since
  2026-11-22 (built, and decided by the owner the same day; record 01,
  sections 1 and 6, holds the answers): the agreement check is made at
  every connect on the fake-IRQ path, a client's own line included
  (record 01, section 1), and the claimed line is translated again at
  each `MsgIrqReArm` too (record 01, section 6).
  **What this does not bound**: the budget is each driver's own, as
  everything in this library is (section 2.10). Several drivers that
  each spend theirs, or any other driver that translates inputs
  wholesale, can still run the HAL's bands over; the agreement checks
  then keep this library from connecting on what the HAL returns, and
  nothing in it can repair the HAL.
- **When the upper pool is evaluated.** With both pools, the upper
  inputs are evaluated (their reasons, and the candidates' translations
  one by one) only when the ISA pool has given nothing; `PoolsScanned`
  then names both. The parameter checks, and the reading of the MADT
  they need, come first in every call.
- **No input at all.** The upper pool has nothing to offer when the
  HAL gave a vector for no candidate in scope and none was passed
  over because a source names it or because the budget was spent: a
  machine whose one IOAPIC has 24
  inputs, a range that lies past the last input, a list of inputs the
  machine does not have, a machine with nothing in scope. With
  `MSGIRQ_POOL_HIGH` alone the claim then ends with a status of its
  own, `MSGIRQ_STATUS_NO_INPUTS` (14), and nothing held: it is never
  turned into an ISA claim. With both pools the result is the ISA
  pool's (`NO_VECTORS`), and `Result` says that the upper pool found no
  input (`HighEnd` `FFFFFFFFh`). A call whose candidates exist, or are
  named by a source, and of which none could be had ends with
  `NO_VECTORS`: an input a device is configured for is taken to be
  there without being translated, and so is one the budget kept from
  being translated.
  A machine with no MADT (an MPS HAL) is treated as one with no input
  until it has been measured: `NO_INPUTS`, also for a listed upper
  candidate (with no MADT there is no IOAPIC for it to contradict).
- **The client's exclusions.** `Exclude` stays what it is, a bit per
  ISA IRQ (bits above 15 refused), so existing clients are unchanged.
  The upper inputs get the range list instead of a second mask: 232
  inputs do not fit a registry DWORD, and what a board's owner wants to
  rule out there is a block (the inputs of one IOAPIC, the stretch a
  chipset's pads use), not single bits. Together the picture of "what
  may be picked" is: the pools chosen; within the ISA pool the
  candidates less `Exclude`; within the upper pool `HighFirst` to
  `HighLast` on the IOAPICs of `HighIoApics`, less `HighExclude`; and
  in both, less everything the picker's own sources exclude.
- **Candidates and the forced input.** `Candidates` may hold numbers
  from 24 to 255 beside ISA IRQs (numbers 16-23 are refused as today).
  With `CandidateCount` 0 each chosen pool is tried in the library's
  order (section 2.3's for the ISA pool; ascending from `HighFirst`
  for the upper one). **A list that is not empty is the whole list for
  the call, across both pools**: its ISA entries are what the ISA pool
  tries, in their order, and its upper entries what the upper pool
  tries, in theirs; a chosen pool with no entry in the list is not
  scanned, and `PoolsScanned` says so. So with both pools and the one
  candidate 40, only input 40 is tried, and with the one candidate 10
  only IRQ 10. Every candidate must lie in a pool the call chose, and
  an upper candidate within `HighFirst`-`HighLast`, on an IOAPIC of
  `HighIoApics` and outside `HighExclude`: a candidate that
  contradicts the call's own pools, range, IOAPIC choice or exclusions
  is `INVALID_PARAMETER`, **refused, never quietly honoured and never
  quietly dropped**, before anything is reported (the reason
  `MSGIRQ_ISA_EXCLUDED` below is for the library's own order, which
  passes over such inputs). An ISA candidate that the client's own
  `Exclude` rules out keeps what it had before this pool: the reason
  `MSGIRQ_ISA_EXCLUDED` and `NO_VECTORS`, not a refusal of the call. `MSGIRQ_ISA_FLAG_OVERRIDE`
  keeps its one meaning for both pools: the candidates are the user's
  choice, tried in that order, with `POSSIBLE` not applied; a
  configured input, the arbiter's conflict, the translation and the
  listen still apply, so a forced input cannot be one that a device is
  configured for.
- **Sharing stays with the ISA pool.** A claim on an upper input is
  always exclusive: never joinable, never joined, whatever flags it was
  made with. Section 2.8's reasons hold the other way round here: the
  shared connect gives up the proof that no other object is on the
  vector, and the upper pool is the one whose inputs carry an
  unprovable risk, so it keeps every proof it can have. With
  `MSGIRQ_ISA_FLAG_SHARE` and both pools the order is: an ISA IRQ of
  the function's own, an upper input of its own, and only then a join
  of an ISA claim. With `MSGIRQ_POOL_HIGH` alone the flag is accepted
  and has no effect.

**Exclusions**, in the picker's manner, before anything is reported.
Each input of the range gets the first reason that applies, in this
order; as for an ISA IRQ the sources come before the client's own
exclusion, so that the result still says what the board says about an
input the client ruled out:

| Reason | Applies to an upper input |
|---|---|
| `MSGIRQ_ISA_OVERRIDE` | the target of a MADT interrupt source override, or named by a MADT NMI source entry (type 3) |
| `MSGIRQ_ISA_CONFIGURED` | named as level or vector by an interrupt descriptor of any device instance key's `BootConfig` or `AllocConfig`, whatever the interface type but `Internal` (a firmware-declared device's is recorded under interface type 15, `PNPBus`, with level and vector both the input: section 5). **A key whose device is no longer there still counts**, as for the ISA pool |
| `MSGIRQ_ISA_POSSIBLE` | covered by an interrupt range of a `BasicConfigVector`, alternatives included, unless the range is a requirement for any interrupt: one that begins at 0 and reaches 255 or beyond, which names no input (the interrupt range in every PCI device's possible configuration read was 0-FFh, section 5; section 2.3 skips the same requirement). Any other range marks every input of 24-255 it covers: a firmware-declared device's is the one input, and a range of 20-31 marks 24-31. Not applied with `MSGIRQ_ISA_FLAG_OVERRIDE`. (As first written the rule took every range with a maximum of 255 or below, which would have made every upper input `POSSIBLE` on every machine) |
| `MSGIRQ_ISA_EXCLUDED` | outside `HighIoApics`, below every IOAPIC's base, or in `HighExclude` |
| `MSGIRQ_ISA_BUDGET` (16) | in scope, reached, not excluded by anything above, and not translated: the driver has had `HighBudget` inputs translated in this boot (section 2.9) and this is not one of them |
| `MSGIRQ_ISA_TRANSLATE` | in scope, reached, and the HAL gives no vector (the input does not exist), or a vector that cannot be used (no processor for it; not an APIC-mode line; a vector and an IRQL that do not agree, the last two ending the claim) |
| `MSGIRQ_ISA_CONFLICT` | the arbiter's conflict: a device has it, another claim has it, or it is in the boot configuration of a device this boot enumerated (measured: such an input is refused although the device has no driver, and stays refused after the device is uninstalled, until the restart) |
| `MSGIRQ_ISA_HELD`, `MSGIRQ_ISA_HEARD` | as section 2.2 |

The never set, the SCI, the ELCR and `PIRQx_ROUT` are sources about ISA
IRQs and do not apply. The registry walk and the arbiter overlap on
purpose: the walk also sees a device's possible configuration and a
device that was enumerated on an earlier boot; the arbiter also sees an
input another driver reported and one whose key an uninstall has just
removed.

**The claim** is section 2.2's with three differences: the report's
interface type is `PCIBus` (bus 0), the only one the arbiter grants for
these inputs on 2000 and XP; the translation is
`HalGetInterruptVector(PCIBus, 0, input, input, ...)`; and the
descriptor stays exclusive and latched. The listen and every connect
are `Latched`, which makes the HAL program the input edge-triggered,
active high (measured on both systems on an input nothing declares). A
`LevelSensitive` connect of such an input is never made. The report's
outcome is classified as in section 2.2, step 5 (on 2000 the arbiter's
refusal of a declared input comes as `STATUS_INSUFFICIENT_RESOURCES`
with the conflict flag set, section 5: the flag decides, so it is a
`CONFLICT` and the next input is tried). The claim's record, its owner
object, the release, the KEPT state, the quarantine and the brake are
the ISA claim's own: nothing in the connect path depends on which pool
the line came from.

**The order of the sources in one call** is one decision of its own
(a pure function, host-tested): the ISA pool (when chosen and the call
has candidates for it), then the upper pool (the same), then, with
`MSGIRQ_ISA_FLAG_SHARE` and only when the ISA pool was scanned, the
join of an ISA claim; each only when the one before ended with
`NO_VECTORS` (the upper pool's "no input" counts as that unless the
upper pool was the only one chosen). Any other ending (`NO_MEMORY`,
`HAL_UNSUPPORTED`, `UNSUPPORTED`, `CLAIM_KEPT`) is the call's result
and nothing later is tried, so a shortage in the upper pool is never
turned into a join.

**Structure versions.** `MSGIRQ_ISA_PARAMS` and `MSGIRQ_ISA_RESULT`
grow at their ends, and two sizes of each are accepted: exactly the
size before the second pool (`MSGIRQ_ISA_PARAMS_V1_SIZE`, the offset of
`Pools`; `MSGIRQ_ISA_RESULT_V1_SIZE`, the offset of `PoolsScanned`),
which is the released layout, and the present size or more. Options of
the earlier size are an earlier client's, which left every new field
zero: the ISA IRQs only, as before. A result of the earlier size gets the
fields it had and nothing written past them. **Any other size is
`INVALID_PARAMETER`**, the result untouched, and is never read as the
smaller layout: a caller that asked for the upper pool is never given an
ISA claim because of its structure's size. (A layout of the second pool
without `HighBudget` and `RegistryPath` existed only before that change
and was never released; it is refused like any other size between.)
The library is compiled into its client, and a client rebuilt from one
copy of the header has one layout in every file; nothing enforces that,
since the implementation is one of the client's own translation units
and an object of another file built against another header can be
linked with it, and the rule is what keeps such a mixed build from
turning one request into another. A client compiled against the
earlier header runs unchanged.

**The result block** grows behind `Size`: `PoolsScanned` (the pools the
call evaluated: a pool that was chosen but never reached, because the
ISA pool gave an IRQ, is not in it); `HighFirst` and `HighLast` as
used (the defaults filled in; zero when the upper pool was not
chosen), `HighIoApics` as used and `HighIoApicCount`, the I/O APIC
entries the MADT has (both zero when the upper pool was not chosen),
and `HighEnd`, the highest input the HAL gave a vector for in this
call (`FFFFFFFFh`: none, as in the `NO_INPUTS` case and when the upper
pool was not evaluated; it is not the machine's last input, which the
library never learns);
`HighReason[256]`, one reason per input number (entries 0-23 unused),
from the reasons above, `NOT_TRIED` for an input not reached (the
sources' reasons are given for every input from 24 to 255, in the
range or not; the client's exclusion and `TRANSLATE` only inside it);
and `HighDetail`, the detail of the input in `Irq` when the claim is on
an upper input, else of the last upper input translated
(`HighLastInput`, 0 when none was). `Irq` holds the input claimed, so a value above 23
says which pool gave it. `Reason[16]` and `Detail[16]` stay the ISA
pool's.

**What is not proven, and what bounds the damage.** The pool rests on
"what the firmware declares to this Windows, Windows records". Three
cases fall outside it, and nothing the library can read closes them:

- **An input fed by something no device declares.** On the chipsets
  whose one IOAPIC has 120 inputs, the datasheet lists the
  general-purpose I/O block and eSPI among the configurable sources of
  inputs 24-119 (section 5). Whether a firmware routes such a source
  to an input without declaring a device with that interrupt to 2000
  and XP, and what those systems then record, has not been measured:
  it is a possible source the registry would not show, and a bench
  question (section 8).
- **A device the firmware hides from this Windows but leaves enabled.**
  A device whose `_STA` says "not present" has no devnode, no key and
  no reservation, and its input is granted (measured, section 5: a
  constant `_STA` of 0, and one that depends on `_OSI`). If the chipset
  function behind it is enabled all the same, its interrupt line is
  live with no driver.
- **A PCI interrupt routed to an input above 23.** Where the firmware's
  routing (`_PRT`) sends a PCI device's interrupt pin to such an input,
  as boards with a second IOAPIC do for some slots, a device with no
  driver, or a slot that is filled later, leaves no trace of the input:
  a PCI devnode's boot configuration holds the IRQ of its Interrupt
  Line register, its possible configuration is the requirement for any
  interrupt, and the arbiter learns the input only when the device is
  started. This is what made inputs 16-23 unusable (section 5: the
  arbiter granted inputs that `_PRT` gives to driverless devices), and
  it holds above 23 wherever `_PRT` reaches. It was measured with an
  emulator option that routes one slot to input 50 ("A device that
  appears later", below). The client's `HighIoApics`,
  range and `HighExclude` are how a board's owner keeps the pool off
  such inputs once a bench reading has named them (section 8).

What stands between each of these and harm:

- **The edge programming.** The claim's connect is latched, so the
  input is edge-triggered, active high. The datasheet gives inputs
  24-119 active-high sources, so an idle source reads as "not
  asserted", and a source that asserts and stays asserted, as a level
  source with no driver to clear it does, makes **one** entry and no
  more (measured: a line held high for five seconds made one entry;
  the same line under a level-sensitive connect made thousands a
  second, which is why that connect is never made). One stray entry is
  what the client's routine already answers with `FALSE`.
- **The listen**, which hears a source that fires during it, and
  rejects the input.
- **The brake**, for a source that keeps making edges later: section
  2.7 unchanged, with its limit unchanged (a source fast enough to
  occupy the processor is not answered).
- **Nothing is taken from anyone.** The library writes no IOAPIC
  register; the HAL unmasks the input only while the claim's object is
  connected and masks it again at the disconnect. A hidden device has
  no driver on this system whose interrupt could be lost.

What the edge programming does not cover is a source that pulses on
its own at a high rate, and a board whose firmware wires such an input
active low; both are what the bench reading looks for before the pool
is used on a kind of machine.

**On XP x64 the listen and the brake were not seen to act on an upper
input** (section 3.5): there an edge on an input claimed this way is
taken by the processor at the claim's vector and dismissed by the
system before the library's or the client's routine is entered, while
an ISA input's edges are handed over as on x86. A source on such an
input then never reaches the client, a firing input is not rejected at
the claim, and what each stray edge costs is the system's own
dismissal, which the library can neither count nor stop. On 2000 and
XP x86 (the multiprocessor and the uniprocessor ACPI APIC HAL) both
act as on an ISA input. **The emulator's traces show no difference in
how the two are delivered** (traced 2026-11-11 evening, section 3.5):
the library's own message and a pulse of the claimed input reach the
processor with the same vector, on the same processor, edge, in the
same interrupted context; the guest acknowledges both, and only the
message is followed by the client routine's work. That the system
dismisses the pulse is an inference from this; an emulator difference
the traces do not show is not excluded, and the cause is not known, and a real XP x64 machine (with a kernel debugger)
is what settles whether hardware behaves the same. **The library does
not refuse the upper pool on XP x64** (owner, 2026-11-11): the claim,
the connect and the messages work there, and the limitation is stated
instead: on XP x64 an edge on a claimed upper input reaches no
routine, so the listen and the brake do not act; the cause is not
known. A client decides for itself whether to offer the pool there
(xHCI98 does not, section 8).

**A device that appears later** (measured 2026-11-11 evening, section
3.5: the emulator routes one PCI slot's interrupt to input 50, with its
`_PRT` naming that input). The claim does not see such a slot: a PCI
device there with no driver records only the IRQ of its Interrupt Line
register in its boot configuration and the requirement for any
interrupt in its possible one, and the arbiter grants a claim of the
routed input. When the device is then started (its driver installed
after the claim, or the device hot-plugged into the slot, which these
systems found only at the rescan of that install), **the device is the
one refused**: it is not started, with Device Manager's
problem code 12 (not enough free resources), and Windows asks for a
restart; the claim keeps working, and nothing reaches its routine. At
the next boot the device is started first and given the input, and the
claim, made later, sees the input in the device's allocated
configuration (`CONFIGURED`) and goes on to another. Measured alike on
2000 SP4 and XP SP3; neither shared the line, and there was no storm,
since the refused device was never started. In these runs, then, the
harm of claiming an input a slot is routed to was a device that did
not start until the restart; other devices, machines and HALs were
not measured, and nothing here shows it is the only possible outcome.
The rules of this section need no
change for it (a configured input is never taken, a `POSSIBLE` range is
honoured), and what keeps the pool off such inputs is still the
client's range and exclusions, set from the bench reading of the
firmware's `_PRT` (section 8).

**Before it is used on a kind of machine**: a bench reading on one real
machine of that kind (section 8). The pool is off unless the client
asks for it, and xHCI98's own defaults for its range are decided from
that reading.

### 2.10 Several drivers, each with its own copy

msi4nt has no broker ([architecture](../architecture.md), "Why nothing is
shared"). Several drivers that each compiled the header in, of one
version or of several, may load, claim and connect at the same time. This
section says what each copy keeps to itself, what is the machine's and so
contended, and what serialises each contended thing. Section 3.4 has the
measurements.

**Each copy's own** (statics of the client's image and pool it
allocated; no other copy can see or change them):

- the list of live connections and the one-connection-per-function check;
- the list of claims, each claim's owner object, members and state (HELD
  or KEPT), changed only under the copy's lock, and so the join: a function joins only a claim of the same
  `DriverObject` in the same copy (section 2.8). A join across drivers is
  not possible, because the other driver's claims are not in this copy's
  list;
- each claim's brake: the threshold (stored under the lock), the run and
  the trip (atomic operations in the interrupt routine, section 2.7) and
  the two statistics counters (plain);
- quarantined connections and kept claims;
- the mode decided at initialisation and the routines resolved then;
- the set of upper inputs the driver has had translated in this boot
  (section 2.9), which is not in the image but in a volatile key under
  the driver's own, named by its service, so that it outlasts the image and an uninstall: still
  the driver's own, since no other driver reads or writes that key.

**The machine's, and how two copies meet there:**

| Thing | What a copy does with it | What decides between two copies |
|---|---|---|
| The arbiter's reservation of an ISA interrupt | reports one exclusive interrupt for the claim's owner object, withdraws it at release | the PnP manager, inside `IoReportResourceForDetection`: the first report is granted and any later report of the same interrupt, from any driver, conflicts until the first is withdrawn. The library relies on the arbiter deciding each report as a whole (no two overlapping reports both granted); it does nothing of its own to serialise two copies |
| The candidate interrupts | each copy's picker reads the same firmware tables, ELCR, bridge registers and registry and comes to the same exclusions (copies of different versions may differ, the stricter one simply refusing what the other would take); each then tries its candidates in its own order | the arbiter again, candidate by candidate. A copy that finds a candidate in conflict goes on to its next one and does not come back: if the copy that held it rejects it a moment later (heard, or held), the first copy may end with `NO_VECTORS` although that interrupt is free again. The claim is not retried by the library; the client's next start claims afresh |
| The translation of an interrupt | `HalGetInterruptVector`, before any report, and again at each connect of a claim | the HAL gives every caller the same vector for the same interrupt, but the first translation of an interrupt that has none spends one of the HAL's vectors for the boot, and the stock is the machine's (section 2.9, "A translation allocates"). Each driver bounds its own upper translations; nothing bounds the sum over drivers, and the agreement checks are what keep a copy from connecting once another has run the stock over |
| The listen on a candidate's vector | an exclusive connect for the listen's time, made only after this copy's report was granted | the arbiter keeps another copy from reaching its own listen on the same interrupt, and the exclusive connect fails (`HELD`) should an object be on the vector all the same. Another copy's messages go to that copy's own vector and its test traffic does not drive an ISA input, so a listen does not hear another copy; what it hears is the input |
| The time between the listen and the client's connect, and between a disconnect and the release | no interrupt object is on the vector; the report alone holds the interrupt | the arbiter. A driver that connects to the vector without asking the arbiter is not kept out in this window; an exclusive claim's connect then fails (`NO_VECTORS`), a joinable claim's connect cannot tell (section 2.8, "What sharing gives up") |
| The IDT gate of the claim's vector (x86) | read after the connect; must lead into this copy's object, or for a joinable claim into another member's | only read. After an exclusive connect no other object can be there; on a joinable claim a foreign object that was first in the chain fails the check and the connect is undone |
| A borrowed line that two drivers both assert private (record 01) | each connects its device's line with `ShareVector` FALSE | the kernel's connect: the first holds the vector, the second is refused (`NO_VECTORS`, nothing written to its device), and so is the second's own INTx connect. What is not protected is the first: if the second's device asserts the line it shares, the level interrupt re-fires on the first's vector (record 01, "The pin may be shared"). That is the price of a wrong assertion, and the reason the assertion sits behind a setting that is off by default and a client's own veto |
| A function's MSI or MSI-X Enable bit | the mark of ownership across copies (record 01, section 3) | one driver per function, which PnP enforces |
| The local APIC, the ACPI tables, the ELCR, the registry | only read | nothing to decide |

**What follows.**

- *One free interrupt, two copies at the same moment*: exactly one claim
  is granted. The other finds the candidate in conflict and ends with
  `NO_VECTORS` (or goes on to another candidate when it has one), holding
  nothing: no report, no owner object, no interrupt object. Neither waits
  for the other; each copy holds only its own lock, and the two meet only
  inside the PnP manager's routine.
- *Two free interrupts*: each copy gets one of its own, whichever order
  each tries them in.
- *A brake, a quarantine, a kept claim*: confined to the copy it happened
  in. The other copy's connections keep receiving. A kept claim's
  interrupt stays reserved for the boot, so it is one interrupt fewer for
  every copy.
- *A driver stops or is removed*: its copy disconnects and releases, the
  report is withdrawn, and the interrupt can be claimed by any copy from
  then on. A copy with a claim kept or a connection quarantined keeps its
  image loaded (section 2.4), so its owner object and trampoline stay
  valid for the other drivers' sake as much as its own.
- *Versions*: nothing passes between copies, so there is no structure,
  status or list whose layout two versions must agree on. What they must
  agree on is what each tells the system: the form of the report and the
  exclusive listen and connect
  ([implementation invariants](../implementation-invariants.md)). A copy
  built from an older header takes part on equal terms.
- *Sharing* stays inside one driver. Two drivers that both claim with
  `MSGIRQ_ISA_FLAG_SHARE` never end up on one interrupt: each one's
  report is exclusive in the arbiter, and a join is looked for only in
  the copy's own list.

**If the arbiter did not decide each report as a whole**, two copies could
both be granted one interrupt. The exclusive listen would still catch it
while either listens, but not once both have finished. The remedy would
then be to keep the listen's exclusive interrupt object connected for as
long as the claim is held and no client connection replaces it, so that
the kernel's connect, which is exclusive by construction, backs the
arbiter for all but the moment of the hand-over. It is not built: section
3.4's legs found no double grant.

### 2.11 What the client sets, and what is fixed

Every choice a client can reasonably want to make is a parameter of the
call, with a default (the value 0) and a range that is checked
(`INVALID_PARAMETER` outside it); the [API](../../using/api.md),
"What a client can set", is the list. The ISA claim's are in
`MSGIRQ_ISA_PARAMS`:

| Choice | Parameter | Default | Range |
|---|---|---|---|
| Which interrupts are tried, in what order | `CandidateCount`, `Candidates` | the library's order (section 2.3) | up to 16, each an ISA IRQ (none above 15, none of the never set) or, with the upper pool chosen, an input of 24 to 255 (the table below); none twice |
| Interrupts the client rules out, whatever the order | `Exclude`, a bit per IRQ | none | bits 0-15; an excluded IRQ is never reported and never joined, and its reason is `MSGIRQ_ISA_EXCLUDED` (15) when no source of section 2.3 already excludes it |
| A forced interrupt (the user's choice) | `MSGIRQ_ISA_FLAG_OVERRIDE` with the candidates | off | lifts `POSSIBLE` only (section 2.3) |
| Exclusive only, or joinable and joining | `MSGIRQ_ISA_FLAG_SHARE` | exclusive only | - |
| With the share flag: an IRQ of its own first, or a join first (section 2.12) | `MSGIRQ_ISA_FLAG_JOIN_FIRST` | an IRQ of its own first | only with `MSGIRQ_ISA_FLAG_SHARE` |
| The most functions on one claim | `MaxMembers` | 2 | 2 to 16 (checked on every call, used only with the flag). A claim starts with its maker's value; a function joins only while the member count is below both the claim's value and its own, and the claim then keeps the lower of the two until it is released, so no member is ever on a claim with more members than it allowed. A claim passed over for either limit is `FULL` |
| The listen on each candidate | `QuietMilliseconds` | 500 | 25 to 5000 |
| The brake's threshold | `BrakeEntries` | 1000 | 16 to 1000000, or `MSGIRQ_ISA_BRAKE_OFF` |

Section 2.1 gives the default order and the connect flags.
`MSGIRQ_ISA_FLAG_SHARE` is an explicit claim option.

The second pool of section 2.9 adds these:

| Choice | Parameter | Default | Range |
|---|---|---|---|
| Which pools a claim uses | `Pools` | the ISA IRQs only | `MSGIRQ_POOL_ISA`, `MSGIRQ_POOL_HIGH`, or both (then ISA first) |
| The upper inputs considered | `HighFirst`, `HighLast` | 24 to 255; an input the HAL does not translate does not exist and is passed over | 24 <= first <= last <= 255; only with `MSGIRQ_POOL_HIGH` |
| Which IOAPICs' upper inputs | `HighIoApics`, a bit per I/O APIC entry of the MADT | all | bits for entries the MADT has; only with `MSGIRQ_POOL_HIGH` |
| Upper inputs the client rules out | `HighExcludeCount`, `HighExclude[4]`, ranges | none | at most four, each within 24-255, not inverted; only with `MSGIRQ_POOL_HIGH` |
| A forced upper input (the user's choice) | `MSGIRQ_ISA_FLAG_OVERRIDE` with a candidate of 24 or above | off | inside the chosen pools, the range and the IOAPIC choice and outside the exclusions, else refused; lifts `POSSIBLE` only. A list that is not empty is the whole list across both pools |
| How many different upper inputs the driver may have translated in one boot | `HighBudget` | 16 | 1 to 32; only with `MSGIRQ_POOL_HIGH` (owner, 2026-11-11). Charged to the driver across its loads and installs, in the volatile `HARDWARE` hive (section 2.9) |
| Where the driver's count is kept | `RegistryPath` (a `PCUNICODE_STRING`) | none: required with `MSGIRQ_POOL_HIGH` | the path `DriverEntry` received, read during the call only; a string that is empty, of odd length or longer than its buffer is refused. Set without `MSGIRQ_POOL_HIGH`: `INVALID_PARAMETER` |

One picture of what may be picked, across both pools: the pools the
client chose; in the ISA pool its candidates (or the library's order)
less `Exclude`; in the upper pool `HighFirst` to `HighLast` on the
IOAPICs of `HighIoApics` less `HighExclude`; and from both, everything
the picker's own sources exclude, which no parameter lifts but
`POSSIBLE` under the user's forced choice. A parameter that contradicts
another (a candidate outside the pools or the range, a range with no
`MSGIRQ_POOL_HIGH`) is `INVALID_PARAMETER`; an upper pool with no input
on this machine is `NO_INPUTS` when it was the only pool asked for.

Deliberately not parameters:

- **The order of the sources inside one claim**, beyond the one choice
  of section 2.12: own line first (the default), an ISA interrupt of the
  function's own, then (if chosen) an upper input of its own, then a
  join; shared line first (`MSGIRQ_ISA_FLAG_JOIN_FIRST`), a join, then an
  ISA interrupt of its own, then an upper input of its own. It is the
  owner's policy (2026-11-11 and 2026-11-13); a client that wants the
  upper inputs before the ISA IRQs makes two calls (section 2.9).
- **That a claim on an upper input is exclusive** (section 2.9):
  sharing stays with the ISA pool.
- **That a driver's budget of upper translations has a bound, lasts
  the boot and is counted across the driver's loads, and that no
  translation whose vector and IRQL do not agree is used, in either
  pool, at the claim or at a connect** (section 2.9, "A translation
  allocates"): a translation spends one of the HAL's vectors for the
  rest of the boot, and too many of them damage the IRQLs the HAL
  returns to every driver. The client chooses the budget's size
  within its bounds, nothing else of it.
- **One flag for "may be joined" and "may join"**: a claim that could be
  joined but whose maker would never join another would leave the first
  function of a driver better served than the rest for no gain, and both
  need the same shareable connect.
- **The never set, and the exclusions by the SCI, an override, a level
  bit, a configuration and a routed PIRQ**: each says the input has
  another use on this board; no client knows better, and the user's
  forced interrupt lifts only the possible configurations.
- **That the listen is made**, and its lower bound: it is the only check
  of what the arbiter cannot see.
- **The brake's lower bound of 16 and its finality**: the threshold is
  the bound times the members, and a shared chain makes up to
  `2 x members - 1` unclaimed entries of its own after each claimed one
  (section 2.8); 16 stays well clear of that.
- **The form of the report and the exclusive listen** (section 2.10): the
  one thing every copy of every version has to do alike.
- **The system-thread requirement** (section 2.6), **the target
  processor** (the lowest of the line's affinity, record 01 section 4)
  and **one message per function** (record 01).
- **The member cap's upper bound of 16** (owner, 2026-11-13; 8 before):
  each further member adds about two calls to every message of every
  member, so at 16 a message costs 32 routine calls, 31 of them
  unclaimed (section 2.8); two is what has been measured most, and
  sections 3.4 and 3.6 say what else has (16 on XP). Nothing in the library is sized by the
  bound: memberships are a list, counts are `ULONG`s, the brake's
  threshold at 16 members and the largest `BrakeEntries` is 16000000,
  exact (it saturates only from 2148 members), and the CLAIM record's
  eight bits for the member count hold it (record 08); the header checks
  the last two at compile time. No listen, timeout or wait is scaled by
  the members (a join listens to nothing, item 4 of section 2.8).

### 2.12 The join policy: own line first, or shared line first (owner, 2026-11-13)

The owner asked (2026-11-13) for a choice that leaves the scarce free
ISA IRQs to the other drivers that use the library: a function joins a
line its own driver already holds before it takes a fresh one. This
section is the design he approved the same day.

**The request.** One more flag in `MSGIRQ_ISA_PARAMS.Flags`:
`MSGIRQ_ISA_FLAG_JOIN_FIRST` (`0x4`), "shared line first". Without it
the policy is "own line first", section 2.8 unchanged, so a client that
sets nothing behaves exactly as today. The flag is valid only with
`MSGIRQ_ISA_FLAG_SHARE` (alone: `INVALID_PARAMETER`, a parameter that
contradicts another, section 2.11). A flag and not a new field, because
a field would add a third size of the structure to section 2.9's
"Structure versions"; an unknown flag is already refused, so no copy
ever ignores it. The policy belongs to the call, not to the claim: it
decides only how this call looks for a line; what may be joined is
section 2.8's rule, item 3, for both policies.

**"The same client"** is section 2.8's membership rule, unchanged: a
claim can be joined when "it was made with the flag by the same driver
(the same `DriverObject`, in this copy of the library: another driver's
claims are in another copy and are never seen, and its report conflicts
in the arbiter like any device's)". So two images of one vendor never
share a line, whatever their flags; one image's functions do, under
either policy, and one function's shared-first call may join a line an
own-first call of the same driver made, and the other way round.

**The claim with the flag** (section 2.2, with these changes):

1. The picker reads its sources and sets every candidate's reason
   (section 2.3, the client's `Exclude` included) as for any claim, but
   translates and reports nothing yet.
2. It then looks for a line to join: a claim of section 2.8's item 3
   (same driver, joinable, HELD, brake not tripped, fewer members than
   the lower of its cap and the caller's) on an ISA IRQ of the caller's
   candidates that no source excluded (its reason still `NOT_TRIED`;
   the claim's own report, which would conflict in the arbiter, is not
   tried). **Among several with room, the fullest first, then the
   caller's order**: the purpose is to fill one line before another is
   touched, and the fullest-first choice keeps doing that after members
   have left (a line with one member left is not refilled while a fuller
   one has room), whatever order the lines were made in; "the first
   claimed" would depend on the history of releases. Own-first keeps
   its fewest-first choice (it spreads the load over lines that already
   exist). A join reports nothing, listens to nothing and translates
   nothing (it takes the claim's line), exactly as in section 2.8, item 4.
3. Only when no line has room does the call go on as an own-first call
   does from its start: the translations, the report and the listen of a
   fresh ISA IRQ, then (if chosen) the upper pool of section 2.9, whose
   claims stay exclusive. Its own join step, after `NO_VECTORS`, finds
   nothing new and is skipped; a line passed over for being full is
   `FULL` as today when the call ends in `NO_VECTORS`.
4. `Result`: after a join `Irq` and `Members` as in section 2.8 and the
   joined IRQ `JOINED`; the other candidates keep the reasons their
   sources gave (`NOT_TRIED` where none applied: they were not needed).

**`MaxMembers`.** 2 to 16 as today; 1 stays `INVALID_PARAMETER`. A
client that wants every function on a line of its own does not set
`MSGIRQ_ISA_FLAG_SHARE`: the claim is then exclusive, is never joined
and never joins, which is what "a cap of one" would mean, without a
second way of saying it (and its connection is exclusive, not
shareable). xHCI98's `XhciMsiShare` (1 to 16, default 8) therefore maps
to: 1, no flag; 2 to 16, `SHARE | JOIN_FIRST` with `MaxMembers` that
value.

**N functions of one driver starting one after another** (the xHCI98
case, cap N): the first finds no line and claims a fresh IRQ (one
member); the second to N-th join it; the (N+1)-th finds it full and
claims a fresh IRQ; and so on. A start that finds no line with room and
no free IRQ ends `NO_VECTORS`, as today. A member's stop releases its
membership (section 2.4); the line is kept while members remain, its
brake threshold shrinking with them (section 2.7). A restart of that
member is a new call like any other: the library keeps no memory of a
member's previous line, so it joins the fullest line with room (its old
line when no other line of the driver is fuller and has room), or else
takes what a new member would.

**The listen** is made only for a fresh IRQ, as today: a join adds no
listen and no wait. **The brake** is per line: one member's storm of
unclaimed entries trips the brake for every member of the line (section
2.7), each of which then sees `BRAKED`; a braked line is not joinable,
so the next shared-first call joins another line with room or claims a
fresh IRQ.

**Published state and history.** No new field. The snapshot's
`Joinable`, `Members` and `IsaResult` (record 07) and the CLAIM record's
`From` (3, joined) say what happened; the CLAIM record's `Flags` (the
caller's `MSGIRQ_ISA_FLAG_*`, record 08) carries the new bit, so a
reader can tell the policy from the history without a change of layout.

**Versions.** No structure changes size or meaning; `MSI4NT_VERSION`
moves only at a release (API, "The signature"). Two drivers built with
different headers never see each other's claims (section 2.10), so the
policy of one never affects the other except through the arbiter, as
today.

**Section 2.11** lists the flag under what the client sets, and the
order of the sources for both policies.

**Built** in the header (`MsgIrqpIsaFlagsOk`, `MsgIrqpIsaJoinChoice`'s
policy argument, the first step of `MsgIrqpPoolRun`); `msgtest` sets the
flag with `IsaJoinFirst` 1.

**Tests.** Host: the choice among lines with room for both policies
(fullest-first against fewest-first, ties in the caller's order, a full
line passed over and named, an IRQ a source excluded or not among the
candidates never joined under shared-first, sixteen functions in turn
filling one line before a fresh one); the order of the steps with the
first join; the flag refused without `SHARE`. (That a braked or KEPT
line is never offered is `MsgIrqpIsaJoin`'s filter, the same for both
policies, which the host tests do not reach.) Guest (`msgtest`, one driver, two free IRQs):
N functions with shared-first and cap N on one IRQ where own-first takes
both IRQs before any join; cap 2 with three functions: two on the first
IRQ, the third on a fresh one; no free IRQ left and every line full:
`NO_VECTORS`, reason `FULL`; mixed calls in one driver (one function
own-first, the others shared-first) on one line; a member disabled and
enabled again rejoins its line; and a second driver image with
shared-first never joins the first's line. Results: section 3.6.

## 3. Results (2026-11-10 and 2026-11-11, QEMU)

`msgtest` on the pinless `rocker` (MSI-X entry 0) unless noted.

### 3.1 The prototype (2026-11-10, claim code in the sample)

| HAL, machine | Claim | Translation | IOAPIC input | Sequence |
|---|---|---|---|---|
| XP SP3 `halmacpi`, q35, 2 CPUs | IRQ 5 granted; 1 and 14 (keyboard, IDE) conflict | IRQ 5: 1A2h, IRQL 9, CPUs 0-1; IRQ 10: 171h, IRQL 6 | pin 5 unmasked, edge, active high | all pass, default build |
| 2000 SP4 `halmacpi`, pc, 2 CPUs | IRQ 3 | 51h, IRQL 4, CPUs 0-1 | pin 3 unmasked, edge, active high | all pass, hosted build |
| XP SP3 `halmps`, q35 without ACPI, 1 CPU | IRQ 3 (5 and 10 conflict: the firmware routes PCI to them) | 191h, IRQL 8, CPU 0 | - | all pass, hosted build |
| XP x64 SP2, q35, 2 CPUs | IRQ 3 | 1B2h, IRQL 11, CPUs 0-1 | pin 3 unmasked, edge, active high | all pass, hosted amd64 build |

Two functions on 2000 (`edu` and `rocker`): with a claim reported for the
driver as a whole, the second function's claim of IRQ 3 succeeded while
the first held it, silently replacing it, and only the exclusive connect
then refused the vector; with an owner object per function the second
claim of IRQ 3 conflicted, 4 (COM1) too, 5 was granted, and both passed.


### 3.2 The header strategy

`msgtest`, default build of the header of 2026-11-10 (the first with the
claim's picker, the brake and the shared option in it), on XP SP3
`halmacpi`, q35, 2 CPUs, on the pinless `rocker` (MSI-X entry 0) unless
noted; QEMU's `pc-testdev` drives ISA inputs (its ports E8h-EBh shadow a
debug console at E9h, so `msgtest` also writes its console to 402h).

| Leg | Result |
|---|---|
| picker | sources: FADT (SCI 9), MADT (overrides of 0 to 2, and of 5, 9, 10 and 11, QEMU's level-triggered PCI IRQs), ELCR (10, 11 level), the ICH9 bridge (every `PIRQx_ROUT` disabled, 80h), registry; configured 1, 4, 6, 7, 8, 9, 10, 11, 12, 14, 15 (ACPI's devices under InterfaceType PNPBus, IDE under Isa, PCI under PCIBus). IRQ 3 is the only candidate left. The first build counted the HAL's Internal entries and any-interrupt requirements and excluded every IRQ (fixed the same day); the second counted a withdrawn claim still listed in the resource map (fixed the same day: the picker does not read the resource map, section 2.3) |
| claim | IRQ 3: system vector 1B2h, IRQL 10, CPUs 0-1; 500 ms listen, nothing heard. The exclusive sequence passes: 1000 of 1000 messages, held at DIRQL, from the other CPU, re-arm, 20 connect and disconnect cycles; `MsgIrqIsaQuery` 1000 entries, 0 unclaimed. Release and claim of IRQ 3 again across five reinstalls |
| override | `MSGIRQ_ISA_FLAG_OVERRIDE` with IRQ 7: `CONFIGURED` (the parallel port), `NO_VECTORS` |
| listen | IRQ 3 toggled every 10 ms during the claim (`IsaQuiet` 1000): heard 32, `HEARD`, `NO_VECTORS` |
| brake | `IsaBrake` 16, IRQ 3 toggled after the pings: 32 edges, the client called 16 times with no event and then no more; `Braked` 1, entries 1016, unclaimed 16; `MsgIrqReArm` returned `BRAKED`; 10 pings reached no client routine; the disconnect returned `OK` |
| shared | `rocker` claimed IRQ 3, `edu` joined (2 members); 100 pings of either function made 400 entries, 300 unclaimed (section 2.8). A shared claim while the driver held only an exclusive one on IRQ 3: IRQ 3 in conflict, `NO_VECTORS` (the two do not mix) |
| rebalance | after `PNP_DEVICE_RESOURCE_REQUIREMENTS_CHANGED` the PnP manager sent a start without a stop; `pci.sys` failed it and the device was surprise-removed; the teardown disconnected and released (`OK`). The keep-the-connection path of section 2.4 was not reached |

**The legs of 2026-11-11** (the header as it stood that day: the stop path of
the integration guide in `msgtest`, exclusive first then share; QEMU,
`rocker` at 0:6.0 and `edu` at 0:5.0, `pc-testdev`; every guest had
exactly one free candidate, IRQ 3):

| System | Legs | Result |
|---|---|---|
| XP SP3 `halmacpi`, q35, 2 CPUs | exclusive claim, default and hosted build; `SelfQuery` (query-stop disconnects, cancel-stop connects again on the kept claim) and `FailStop` (the query refused with `CONFIG_ACCESS`, the connection re-armed); borrowed line (`edu`) the same; brake (`IsaBrake` 16); listen; override onto IRQ 7; shared: `rocker` own IRQ (1 member), `edu` joined (2 members, reason `JOINED`), chain in both orders of connection and for both senders, pings at once, late event, shrink; a forced IRQ 7 not joined; one member quarantined while the other keeps receiving | all pass. Chain: 100 pings of either member made 400 entries, 300 unclaimed, and entered the other member 200 times; 1000 + 1000 pings at once all arrived, run 3, no trip; 100 of 100 late events served, each before the next ping, both ways; shrink: 8 edges took the run to 19 (thresholds 16 and 32), the member's leaving tripped nothing, the next edge tripped at 20; quarantine: `CLAIM_KEPT` from the release and for the next claim, the other member's 100 pings two minutes later all arrived |
| 2000 SP4 `halmacpi`, `pc` machine, 2 CPUs | the same sequence | all pass, with the same counts: **the latched chain on 2000 calls every member and repeats the pass, as on XP**. IRQ 3, vector 51h, IRQL 4 |
| XP SP3 `halaacpi` (the uniprocessor ACPI APIC HAL, switched with `/HAL=`), q35, 1 CPU | exclusive claim, default and hosted; `SelfQuery`, `FailStop`; borrowed line; brake; quarantine and the next start | all pass (IRQ 3, 1B2h, IRQL 10) |
| XP x64 SP2, q35, 2 CPUs, amd64 build | exclusive claim, default and hosted; `SelfQuery`, `FailStop`; borrowed line; brake; shared (join, chain, pings at once, late event, shrink); quarantine and the next start | all pass (IRQ 3, 1B2h, IRQL 11) |
| XP SP3 `halmacpi`, q35, two `rocker` and one `edu` | the member cap | the second `rocker` joined (2 members); `edu` was refused with `NO_VECTORS`, IRQ 3's reason `FULL`, detail 2 |
| XP SP3 `halmacpi`, q35, no display adapter (XP refuses to sleep with the standard VGA driver), both functions on one claim | hibernation | S4 entered; after the restart both members were re-armed from their D0 paths and received 100 of 100 (before the re-arm their MSI enables read clear and nothing was delivered) |
| the same | standby | S3 entered (both functions got their D3); after the wake the guest did not resume. A control overlay with no test driver installed also failed to resume, at the same place: **no S3 result**, and the library's behaviour across S3 remains unshown |
| 2000 SP4 `hal.dll` (Standard PC) and `halacpi.dll`, q35, 1 CPU | the PIC-HAL refusal | refused at initialisation on both (`MSGIRQ_MODE_NONE`, the claim and the connect `HAL_UNSUPPORTED`, INTx working): these guests' processor reports no local APIC to CPUID. The refusal by the translation (section 2.2, step 2), for a PIC-mode HAL whose local APIC is enabled, was **not reached in any guest** |

Later the same day, the same build:

| System | Legs | Result |
|---|---|---|
| XP SP3 `halmps` (switched with `/HAL=`), q35 without ACPI, 2 CPUs | borrowed line (`edu`); the claim in the library's order; the claim with `MSGIRQ_ISA_FLAG_OVERRIDE` onto IRQ 3 and onto IRQ 5 | borrowed line passes (vector 172h, IRQL 6). Sources: ELCR, the ISA bridge and the registry (no ACPI tables). The library's order finds no candidate (`NO_VECTORS`): on this guest the possible configurations name IRQ 3 and 5. The user's IRQ 3 is claimed (vector 191h, IRQL 8) and the whole exclusive sequence passes, the stop path's query and cancel included; the user's IRQ 5 is refused |
| XP SP3 `hal.dll` (Standard PC, switched with `/HAL=`), q35, 1 CPU | the PIC-HAL refusal | as on 2000: refused at initialisation, the processor reporting no local APIC under this HAL. On none of the three PIC-HAL guests (2000 `hal.dll`, 2000 `halacpi.dll`, XP `hal.dll`) is the local APIC left enabled, so the translation's refusal stays unreached |
| standby, three more attempts with no test driver installed | XP on q35 with the emulator fork's S3-resume firmware; 2000 on the `pc` machine without a display adapter; XP (an image installed on the `pc` machine) on the `pc` machine without a display adapter | XP on q35 sleeps and does not resume; 2000 does not enter S3; XP on `pc` sleeps, and after the wake the emulator process had ended with no sign of a resume. **No machine was found on which 2000 or XP resumes from S3, so the library across S3 remains unshown** |

Not shown: `halapic`; XP on `halacpi.dll` (the guest, installed on the
APIC HAL, did not boot on it); S3; the two orders of resume (the system
chose the order); a surprise removal of one member; a query-stop
sent by the PnP manager itself; the keep-the-connection path of a start
on a started device. (A function taking an IRQ of its own while another
holds one, missing from the legs above, is in section 3.4.)

**Standby, four more attempts** (2026-11-11, no test driver; the
vehicle on which Windows 7 resumes: an overlay run on the `pc` machine,
no display adapter, the emulator's S3-capable SeaBIOS, hibernation off,
a wake 20 s after the emulator reports `suspended`). XP SP3 enters S3
there (it offers standby only without a display adapter); after the
wake the firmware jumps to the waking vector, and then with two CPUs
the guest asks for a power-off before any user-mode code runs, and with
one CPU the kernel idles with no clock interrupt (the RTC's registers A
and B read zero from the monitor). 2000 SP4 does not start without a
display adapter and offers no standby with one. **No machine was found
on which 2000 or XP resumes from S3; the library across S3 remains
unshown and is left for the bench.**

**Surprise removal and a PnP-sent query-stop, one attempt** (2026-11-11,
XP SP3 on the `pc` machine, two `pci-bridge` with an `edu` behind each,
four functions on one claim with `MaxMembers` 4: all four started and
passed). A device with a 64 MB BAR hot-added behind one bridge made the
PnP manager send no query-stop to the function beside it. A stimulus
that should have made a function vanish by closing the bridge above it
did nothing (the HAL returned 0 bytes for the test driver's writes to
the bridge's configuration space), so no surprise removal was produced;
the stimulus was taken out of the test driver again. Both remain
unshown. Section 3.1 has the
prototype's results on `halmps`.

### 3.3 Real boards

**The first real machine** (2026-11-12, the bench kit of [build and
test](../build-and-test.md), "The bench kit"): an HP laptop of 2012, XP
SP3 on `halmacpi`, four logical processors, its built-in Intel 7 Series
USB 3 controller as the function, a function its firmware routes no
interrupt for (the start had no interrupt resource: the bench build's
requirements filter, and "no INTx line" in the own-line test). The
claim, exclusive: ISA IRQ 6 chosen; 0-2, 8, 9 and 12-15 never
candidates, 5, 10 and 11 level-triggered in the ELCR, 7 possible for a
device; every source read (FADT, MADT, ELCR, PIRQ, registry), the SCI 9.
The connection on it: vector B3h at IRQL 10, the agreement rule held;
MSI armed and disarmed in configuration space, nothing entered the
routine in the window, the release, and IRQ 6 claimed again after it;
every check passed. A restart gave the same claim, and the removal left
nothing behind. No message was raised: the bench kit raises none, and
delivery on a real machine is the MSI4NT Monitor's part (the addendum
below). One machine and one HAL; the rest of the bench
(Phase 9, section 8) is still owed.

**Addendum (2026-11-13): a message on a real machine.** On 2026-11-12
the owner ran the MSI4NT Monitor demo
([MSI4NT Monitor](../../using/msi4nt-monitor.md)) on a machine of the
same class, an HP EliteBook 8470p: Windows XP x86 (the monitor's views
report build 2600, Service Pack 2), its built-in Intel 7 Series USB 3
controller (`8086:1E31`) at 0:20.0 as the function, one its firmware
gives no interrupt line. Two views saved by the monitor (taken twelve
seconds apart, the same in every count), the run's log and the check
that followed show:

- The start had no interrupt resource (the demo added the
  configuration without the interrupt, and found no line), and msi4nt
  claimed ISA IRQ 6, exclusive (one member), with the same reason for
  each of IRQs 0-15 as the bench run above, the FADT's SCI 9.
- The connect on it: `OK`; MSI, vector 1B3h, IRQL 10, affinity 1h,
  message address FEE00000h, data 00B3h.
- Ten Fire interrupt commands, each a No Op, over some 34 seconds: sent
  10, completed 10, waiting 0; interrupts 10, the driver's routine called
  10 times and none of them not for the controller; the claimed vector
  entered 10 times, none not the controller's; messages lost 0; no port
  change or other event.
- The removal: the copy's last snapshot, read after it, says
  disconnected, ISA IRQ 6 released, the last call
  (`MsgIrqIsaRelease`) `OK`, 10 calls and 0 not mine; the demo's install
  files, its automatic entry and its service were gone.

What they do not show. The check ran in the same boot as the run, not
after a restart: the snapshot it found under `HARDWARE\msi4nt-state`
carries the demo's own load time, and that key is volatile (record 07
section 2), so it reported the key as left, and nothing here shows the
machine after a restart. And: one machine, one system (XP; the views do
not name the HAL), one device; plain MSI, one message, no MSI-X; ten
messages, one at a time; no sleep or resume and no re-arm; no sharing
(one member on the claim, no second driver); no brake, no surprise
removal, and not the second pool.

What public
documents say, for the Intel chipsets of the boards this serves (ICH9
datasheet, 316972-004, section 5.9, Table 5-16, and sections 13.1.17,
13.1.19, 13.4.10-11): IOAPIC inputs 0-15 are fed by the serial IRQ from
the Super I/O (serial and parallel ports, floppy, PS/2, infrared), the
chipset's own timer, RTC and FPU-error logic, legacy-mode SATA or IDE
(14, 15), and, where the firmware chooses, the SCI or TCO interrupt (9,
10 or 11) and HPET timers 2 and 3 (11, 12); PCI interrupts go to inputs
16-23. An ISA input is therefore free when the legacy function that
would use it is absent or disabled in the firmware and no SCI, TCO or
HPET routing is set to it. On such boards the inputs most often free
are 3 (no second serial port), 5 (no second parallel port or ISA sound
card), 7 (parallel port disabled), and 10 and 11 when the firmware
routes no PCI interrupt to them for PIC mode (a routed one shows as a
level bit in the ELCR and an enabled `PIRQx_ROUT`, which the picker
excludes).

What QEMU does not prove: whether a disabled Super I/O function leaves
its serial-IRQ slot idle on a given board; a TCO or HPET timer routed to
10 or 11 by the firmware that starts after the listen; how a board's
IOAPIC input behaves with nothing driving it; and whether a board's
firmware describes every legacy device it enables, which is what the
configurations rely on.

### 3.4 Several drivers at once, and the parameters of section 2.11 (2026-11-11, QEMU)

Two drivers, each with its own copy of the library: `msgtest.sys` (the
header of this record) on the `rocker`, and on the `edu` either
`msgtes2.sys` (the same source built a second time under another image
and service name) or a driver built from the header and
test driver of 2026-11-10, as section 3.2 measured them (the header before the brake's rework, the x2APIC refusal
and "exclusive first, then share"; the `Race` stimulus below was added
to that older test driver's copy for these legs, nothing else), each
writing to a debug console of
its own. `msgtest`'s `Race` stimulus makes both claim, connect, ping,
hold, disconnect and release at instants taken from the system clock
(every 2 s), so the two start within a millisecond of each other; a
second set of legs slides one driver's start across the other's round
in steps of 40 ms. Systems: XP SP3 `halmacpi` on q35 and 2000 SP4
`halmacpi` on the `pc` machine, two CPUs each, the parallel port taken
out of both machines and its devnode uninstalled so that IRQ 7 is free
beside IRQ 3 (and on XP the stale diskette-controller devnode of
section 2.3 uninstalled, which frees IRQ 6).

| Leg | Result on XP and on 2000 |
|---|---|
| one free IRQ (both drivers' candidates narrowed to IRQ 3), same instants, 60 rounds, both orders of driver version | in every round exactly one driver's claim was granted and connected and received its 10 messages; the other's claim ended with `NO_VECTORS`, IRQ 3's reason `CONFLICT`, in 9 to 13 ms against the winner's 25 to 60 ms. Never both on the IRQ, never a claim with two members, no reason `HELD` or `HEARD` in any round, no round left hanging |
| the same from the boot (both drivers installed, the guest restarted: each starts its rounds when PnP starts its device) | the same, 60 rounds on XP; at boot a claim or a release was seen to take up to 1.4 s inside the PnP manager's routine while the system was starting devices, and a driver whose report waited there was granted the IRQ right after the other's withdrawal. On 2000 the restarted guest's counter was too coarse (0.29 s) to time the rounds; the statuses were the same |
| one driver's start slid 0 to 280 ms after the other's (64 rounds) | the later driver was refused in every round in which the earlier one still held the IRQ, with `CONFLICT`; it never heard the earlier one's messages and never connected to its vector |
| both drivers with `MSGIRQ_ISA_FLAG_SHARE`, one free IRQ | as without the flag: one claim granted per round, one member; no join across drivers |
| two free IRQs (candidates 3 and 7), same instants and slid | both drivers were granted a claim in every round, always on different IRQs |
| one driver's brake trips (its claimed input driven by `pc-testdev`), the other driver's function on its own IRQ is pinged 100 s after its start | the trip, `BRAKED` from the re-arm and the teardown as in section 3.2; the other driver's 100 of 100 late messages arrived |
| one driver's connection quarantined at its stop (its claim KEPT, the restart refused with `CLAIM_KEPT`), the other driver (the older header) pinged later | 100 of 100; the other driver, then asking for the kept IRQ, got `NO_VECTORS` with reason `CONFLICT`: a kept claim is one interrupt fewer for every driver until the restart |
| one driver's only device removed (uninstalled) while the other's stays | the removal disconnected and released (`OK`); the other driver's 100 of 100 late messages arrived, and it was then granted the IRQ the first had released |
| **the borrowed line**: two `edu` on one PCI interrupt pin, one driver each, both asserting `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE`, connecting at the same instants (60 rounds) and slid | in every round one connection was made and received its messages; the other's connect returned `NO_VECTORS` with nothing written to its device, and its own shareable INTx connect then failed as well (`STATUS_INVALID_PARAMETER`). Never two connections at once |

**Section 2.11's parameters** (one driver, XP and 2000 as above):

| Leg | Result |
|---|---|
| an IRQ of its own while one is free, then a join: two `rocker` and one `edu` with the flag, candidates 3 and 7 | the first `rocker` claimed IRQ 3, the second IRQ 7 (one member each); the `edu`, with no IRQ left, joined a claim (two members, reason `JOINED`), and the chain, pings-at-once and late-event checks passed |
| `MaxMembers` 3: two `rocker` and the `edu` on one claim | three members; 100 messages of either tested member made 600 entries, 500 of them unclaimed (six entries a message, `2 x members`, as section 2.8 expects) |
| a function asking with `MaxMembers` 2 for a claim that has two members and a cap of 3 | refused: `NO_VECTORS`, IRQ 3's reason `FULL`, detail 2. And a claim whose maker asked for 2 refused a third function that asked for 3 |
| `Exclude` bit 3 with the candidates narrowed to IRQ 3 | `NO_VECTORS`, IRQ 3's reason `EXCLUDED` (15); nothing reported |

Not shown here: a driver image being unloaded while another driver stays
(the removal leg released everything, but whether the image left memory
was not observed); two drivers on real hardware; more than three members.

### 3.5 The second pool (2026-11-11, QEMU)

Section 2.9's pool as built, on the emulator of section 5 (the owner's
QEMU fork with a single IOAPIC of 120 inputs, `ioapic-wide`, or a second
24-input IOAPIC for inputs 24-47, `ioapic2`, and with `acpi-irq-test`:
devices in the firmware's tables that declare inputs 30, 33 and 40 and
IRQ 3, two more hidden from the system at inputs 36 and 44, and a test
line the host can move to an input and pulse or hold). `msgtest` on the
pinless `rocker` unless said, XP SP3 on q35 and 2000 SP4 on the `pc`
machine, `halmacpi`, two CPUs, fresh images. With the parallel port
taken out of the machine its stale devnode still names IRQ 7 and the
control device declares IRQ 3, so no ISA IRQ is free until that devnode
is removed.

**The first build, and why a translation is now made only on demand.**
The pool as first built translated every input in scope before it
reported any. On the 120-input machine that was 96 translations in one
claim:

| Reading | XP SP3 | 2000 SP4 |
|---|---|---|
| vectors given, in turn | 183h at IRQL 7, 173h at 6, 163h at 5, 1B4h at 10, 1A4h at 9, 194h at 8, 184h at 7 ... (bands 6xh-Bxh, IRQL 5-10) | A3h at 9, 93h at 8, 83h at 7, 73h at 6, 63h at 5, 53h at 4, B4h at 10 ... (bands 5xh-Bxh, IRQL 4-10) |
| where the bands ran over | the 76th new input: 1C0h at IRQL 10, then 1B0h at 9, 1A0h at 8, 190h at 7, 180h at 6, 170h at 5 | the 91st: C0h at IRQL 10, then B0h at 9, A0h at 8 ... |
| the first input translated again, same call | 183h at IRQL 6 (was 7); 1B4h at 9 (was 10); 163h at 5 (unchanged) | A3h at IRQL 8 (was 9); 93h at 7 (was 8) |
| the claim, connected with that IRQL | the routine ran once while the driver held the IRQL it had been given (the held-at-DIRQL check failed) on every claim of that boot whose vector lay in a band that had moved; a claim on 166h at IRQL 5 passed | the same failure; then the guest hung in the kernel at the function's next removal, both processors spinning |
| another device afterwards | the `edu`, restarted, was given 193h at IRQL 7 for its own line (183h at 7 in a healthy boot), and `IoConnectInterrupt` refused it (`STATUS_INVALID_PARAMETER`) for the library's connect and for the driver's own | not reached |

Numbers from 120 to 255 were asked for in the same calls and gave no
vector, with no effect. Section 2.9, "A translation allocates", has the
rules that follow; everything below is on the build that has them, and
in it each claim translated one input (the result's `HighEnd` equals the
input claimed) and the held-at-DIRQL check passed on every claim.

**The legs** (that build, 2026-11-11; XP and 2000 agree in every
row, and so do the wide IOAPIC and the second IOAPIC, unless said):

| Leg | Result |
|---|---|
| `Pools` 1 (the ISA IRQs only), no ISA IRQ free | `NO_VECTORS`, `PoolsScanned` 1, the upper pool not evaluated (`HighEnd` none): as before the pool |
| `Pools` 2 (the upper inputs only), default range | input 24 claimed: reported under `PCIBus`, listened to, connected latched; `PoolsScanned` 2, range 24-255, `HighEnd` 24; reasons 30, 33 and 40 `CONFIGURED`. The whole exclusive sequence passes, default and hosted build: 1000 of 1000 messages, held at DIRQL, from the other CPU, re-arm, the refusals of section 7, query-stop and cancel-stop (`SelfQuery`), 20 connect and disconnect cycles. Vectors: 183h at IRQL 7 on XP, A3h at IRQL 9 on 2000 |
| `Pools` 3 (both), no ISA IRQ free | input 24, `PoolsScanned` 3, the ISA reasons filled in |
| `Pools` 3, IRQ 7 free | IRQ 7, `PoolsScanned` 1, the upper pool not evaluated (`HighEnd` none) |
| range 30-33 with `HighExclude` 31-32 | `NO_VECTORS`: 30 and 33 `CONFIGURED`, 31 and 32 `EXCLUDED`; nothing translated, nothing reported |
| range 40-41 | 41 claimed; 40 `CONFIGURED` |
| ranges 36-36 and 44-44 (the hidden devices' inputs) | claimed: the pool cannot see a device the firmware hides |
| a forced input (`MSGIRQ_ISA_FLAG_OVERRIDE`): 26 | 26 claimed; 24 and 25 not tried |
| a forced declared input: 40 (the one the machine can fire), 30 (with both pools) | `NO_VECTORS`, the input `CONFIGURED`: **the pool does not translate, report or connect a declared input, forced or not**. What msint3's probe did with input 40 by hand (connect in spite of the refused report) cannot be done through the library |
| a forced input outside the range (50 with range 24-47); an upper candidate with `Pools` 1; an IOAPIC bit the MADT lacks | `INVALID_PARAMETER`, nothing reported |
| the IOAPIC choice | wide: bit 0 gives input 24. Second IOAPIC: bit 1 gives input 24; bit 0 alone leaves nothing in scope (every input `EXCLUDED` but the declared ones, which keep `CONFIGURED`), `NO_INPUTS` |
| a range past the last input (120-125 on the wide machine; 48-60 beside the second IOAPIC) | `NO_INPUTS`: each number `TRANSLATE`, none reported. On 2000 with the second IOAPIC this is the walk past input 48 whose report stops that system (section 5): it ran on |
| the listen: the test line moved to input 41 and pulsed by the host during the claim (range 41-41, a 5 s listen) | `NO_VECTORS`, 41 `HEARD`; nothing held |
| the brake: 41 claimed, `BrakeEntries` 16, 24 pulses after the pings | the client was called 16 times with no event and then no more: `Braked` 1, entries 1016, unclaimed 16; `MsgIrqReArm` returned `BRAKED`; 10 pings reached no client routine; the disconnect returned `OK` |
| a held line: 41 claimed, the line held high for 5 s | exactly one unclaimed entry (entries 1001, unclaimed 1, no trip); 100 pings after it arrived |
| two drivers (`msgtest` on the `rocker`, `msgtes2` on the `edu`), each its own copy, 40 rounds each at instants taken from the clock, range 26-27 | in the 27 to 29 rounds of each run in which the two started together (within 1 ms in the median, 13 ms at the most), both claimed, always different inputs, never one input held by both |
| the same with range 26-26 | in the 27 to 29 paired rounds one claimed and the other got `NO_VECTORS`; never both |
| sharing and the pools, one ISA IRQ free: the `rocker` with both pools and the share flag; then the `edu` the same | the `rocker` took IRQ 7 (one member, joinable). The `edu`, IRQ 7 in conflict, took input 24 of its own, one member, exclusive: **an upper input of its own before a join** |
| the same `edu` with only a declared input as its upper candidate | the upper pool exhausted (`CONFIGURED`), then the join of IRQ 7: two members, reason `JOINED`, the chain check passes |
| an earlier client: V1-size options and result (`IsaV1`), the result's tail filled with a pattern | the ISA claim as before; the tail untouched. A V1-size result with full options on an upper claim: `Irq` 24, the tail untouched |
| the lifecycle on an upper claim | claim, connect, 1000 + 100 messages, query-stop and cancel-stop, removal (`msginst -r`: the disconnect with `MSGIRQ_DISCONNECT_ABSENT_OK` returned `OK`, the release `OK`), rescan, the claim made anew on input 24 |
| hibernation on an upper claim (XP, no display adapter) | S4 entered; after the restart the function was re-armed from its D0 path: 0 of 3 delivered before, 100 of 100 after |

**The stock machine** (the same emulator with none of the options: one
IOAPIC of 24 inputs; XP and 2000):

| Leg | Result |
|---|---|
| `Pools` 2 | `NO_INPUTS` (14): every number from 24 to 255 asked of the HAL, each `TRANSLATE`, nothing reported; `PoolsScanned` 2, `HighEnd` none |
| `Pools` 3 with every ISA IRQ ruled out by the client's `Exclude` | `NO_VECTORS`, `PoolsScanned` 3, `HighEnd` none: the ISA pool's result, and the block says the upper pool found no input |
| `Pools` 3 with IRQ 7 free | IRQ 7, `PoolsScanned` 1 |
| `Pools` left at 0: the ISA legs of sections 3.2 and 3.4 on this build | the exclusive claim, default and hosted build, with the query-stop and cancel-stop work; `Exclude`; the brake (`IsaBrake` 16, `pc-testdev`); the listen (`HEARD`); a joinable claim and the join (two members, the chain, pings at once, the late event); two drivers on one free IRQ, 40 rounds (never both); quarantine, then `CLAIM_KEPT` at the next start: all pass, as before the pool (the race: never both in the 27 or 28 paired rounds) |
| an earlier client's structures | V1-size options and result on a claim that succeeds (IRQ 3), and on a call that fails (`INVALID_PARAMETER`, the result not touched at all): nothing written past the V1 size; V1-size options with a full result: `PoolsScanned` 1 |

**XP SP3 on the uniprocessor ACPI APIC HAL** (`halaacpi`, one CPU, the
wide IOAPIC): `Pools` 1, 2 and 3, the range with exclusions, the range
40-41, the forced declared input, the brake, the held line and the
listen all as on the multiprocessor HAL (input 24 on 183h at IRQL 7,
input 41 on 173h at IRQL 6).

**XP x64 SP2** (the amd64 build, two CPUs; the wide IOAPIC, and the
host-driven legs again with the second IOAPIC): the claims, the
exclusive sequence (1000 of 1000 messages, held at DIRQL, the other
CPU, re-arm, query-stop and cancel-stop), the range with exclusions,
the range 40-41 and the forced declared input pass as on x86. Input 24
is on vector 1B2h at IRQL 11 and input 41 on 1A2h at IRQL 10: there the
IRQL is the vector's class, the amd64 form of the agreement rule.
**But on this system an edge on a claimed upper input is not handed to
any connected routine.** The host's pulses, and a held line, on the
claimed input made no entry in the library's routine and none in the
listen: the listen did not reject the driven input, the brake did not
trip, the held line counted nothing. From the emulator's side: the
redirection entry of the input while claimed is as on x86 (unmasked,
edge, active high, the claim's vector, lowest priority to both
processors); with the guest paused, raising the line sets the vector's
bit in CPU 0's local APIC, and it is gone once the guest runs on; the
emulator's interrupt log shows the messages and the pulses alike as
interrupts taken at vector A2h (501 while the messages were being
sent, 525 after 24 pulses) while the routine's entries stayed at the
1000 messages. It is the same on the second IOAPIC, which the emulator
models with its ordinary IOAPIC, and it is not so for an ISA input: on
a stock XP x64 guest the brake on IRQ 3 trips and the listen hears a
driven IRQ 3, as in section 3.2. So XP x64 takes such an interrupt and
dismisses it before any routine; why was not established (nothing of
the system was read). Messages are not affected: 100 of 100 arrived
after the pulses.



**Later the same day: the budget kept for the boot, the agreement
checks in a guest, XP x64 traced, a device that appears later.** On
the build of section 2.9 as revised ("A translation allocates"), the
same emulator; XP SP3 on q35 and 2000 SP4 on the `pc` machine unless
said.

| Leg | Result |
|---|---|
| `HighBudget` 1, input 24 claimed; the driver unloaded and loaded again (a new `DriverEntry`) and asked for input 25 | `NO_VECTORS`, input 25 `BUDGET`, `HighNew` 0, `HighSpent` 1: **a reload does not give the budget back** (XP) |
| the default budget after that | input 25 claimed, `HighNew` 1, `HighSpent` 2; the record read with `reg query`: `HKLM\HARDWARE\msi4nt\msgtest`, `HighInputs` with the bits of inputs 24 and 25 |
| `HighBudget` 33 | `INVALID_PARAMETER` |
| an ISA claim on a healthy HAL (IRQ 7) | claimed: the agreement check passes (191h at IRQL 8) |
| the test driver itself translates inputs 24-119 (a driver that translates wholesale) between a claim of input 24 and its connect | the HAL now gives the claim's 183h at IRQL 6 instead of 7: the connect returns `HAL_UNSUPPORTED`, nothing written to the device, the release `OK` (XP) |
| then an ISA claim of IRQ 7 | the HAL gives 191h at IRQL 7 instead of 8: `HAL_UNSUPPORTED`, nothing reported (XP) |
| then an upper claim | input 24 `TRANSLATE`, `HAL_UNSUPPORTED` (XP) |

**2000 SP4 on the uniprocessor ACPI APIC HAL** (`halaacpi`, switched
with `/HAL=` and `/KERNEL=` on a copy of the 2000 image, the system's
resource map naming the HAL "ACPI 1.0 - APIC platform UP"; the `pc`
machine, one CPU, the wide IOAPIC), run for the agreement rule:

| Leg | Translation | Result |
|---|---|---|
| the ISA claim, exclusive (default and hosted build), the query-stop and cancel-stop (the connect's re-check) | IRQ 3: 51h at IRQL 4 | claimed and connected, every check passes |
| a joinable claim, then a second function joins it | IRQ 7: 91h at IRQL 8 | one member, then two; the chain in both orders passes |
| the upper pool | input 24: A3h at IRQL 9 | claimed, the cancel-stop's connect passes |

The rule holds for every translation, and the connect's 118 re-checks
returned the claim's own vector, IRQL and affinity each time.

So the budget across a reload and both agreement checks were reached in
a guest; the run-over HAL's answers are the ones section 2.9 predicts
(the vector kept, the IRQL one lower).

**XP x64, traced from the emulator's side** (the wide IOAPIC, input 41
claimed; the emulator's trace of local APIC and IOAPIC events and its
interrupt log; no code of the system read, the IDT gates read as table
entries only). The IOAPIC entry of the claimed input is unmasked, edge,
active high, lowest priority to logical destination 3 (both processors,
flat logical mode); the library's message is fixed, physical, to
processor 0. The emulator's local APIC gives a lowest-priority message
to the first processor of its destination set, so both reach processor
0 as the same edge interrupt on the same vector, and XP x64 has one IDT
for both processors. In the interrupt log the message and a pulse of
the line are taken at the same instruction of the idle loop with the
same stack, and each is followed by an EOI to the local APIC; only the
message is then followed by the client routine's work (its DPC request,
a self-IPI), and the pulse by nothing: no read of any local APIC
register, no access to the IOAPIC. The same was seen with the
emulator's ordinary second IOAPIC (section 3.5 above). So the traces
show no difference in delivery, and the system is inferred to treat
the two differently; an emulator difference the traces do not show is
not excluded, and why is not known. The accelerator could not be changed: the wide and the
second IOAPIC are modelled for the emulator's software CPU only.

**A device that appears later** (the emulator's `prt-high-gsi=50,
prt-high-slot=10` on the `pc` machine, with the wide IOAPIC: the `_PRT`
gives every pin of slot 10 the input 50, and the slot's interrupt line
drives that input; an `edu` in the slot, `msgtes2` as its driver):

| Order | 2000 SP4 | XP SP3 |
|---|---|---|
| the `edu` in the slot from the boot with no driver; the claim of input 50; then `msgtes2` installed on the `edu` | the claim is granted (the `edu`'s devnode, problem 1, names no input above 23); the install loads the driver, the `edu` is not started: problem 12, "restart needed"; the claim keeps working, its routine entered by nothing | the same |
| the restart after that | the `edu` is started first: its raw interrupt is input 50 (shared), translated A3h at IRQL 9; the claim, made at the rocker's start, finds input 50 `CONFIGURED` and gets `NO_VECTORS` | the same (183h at IRQL 7; the HAL programs input 50 level, active low) |
| the slot empty at the boot; the claim; the `edu` hot-plugged into the slot, then `msgtes2` installed | the hot-plug alone was not noticed (no devnode came present); the install found the device, which was then not started: problem 12, as above | the same |

Not shown: standby (no guest of 2000 or XP resumes from S3 in the
emulator, section 3.2); hibernation on 2000 (not enabled on the image:
the attempt entered no sleep state, and the D0 path it triggered
re-armed the upper claim, 100 of 100); a PnP-sent stop; the budget
spent to its end in a guest (a budget of one, reached and kept across
a reload, is shown; sixteen are host tests); a record in the `HARDWARE`
hive that cannot be written; why XP x64 dismisses an edge on a claimed
upper input, and whether a real machine's does (a kernel debugger's
reading on the bench); the agreement rule on `halapic` and Server
2003's HALs; an MPS HAL; any real machine.

### 3.6 Sixteen members, and the join policy (2026-11-13, QEMU)

`msgtest` (default build of this record's header with section 2.12) on
XP SP3 `halmacpi`, q35, 2 CPUs: the `rocker` at 0:6.0 and sixteen `edu`
at 0:5.0 and 0:7.0 to 0:15.0, all functions of one driver; the brake
at its lowest (`IsaBrake` 16). Two free IRQs, 3 and 7, after the
parallel port's devnode and the stale diskette controller's of section
2.3 were uninstalled and the machine started without a parallel port;
the candidates were IRQ 3 alone or 3 and 7. Before each leg every
function was put on a driver configuration that claims nothing, then
the functions were started one after another.

| Leg | Result |
|---|---|
| the cap of 16, IRQ 3 only, own line first | the sixteen `edu` on IRQ 3, members 1 to 16, each join `JOINED`; the `rocker` as the seventeenth refused, `NO_VECTORS`, IRQ 3 `FULL` detail 16. With 16 members 100 messages of a member made 3200 entries, 3100 unclaimed (32 and 31 a message, section 2.8), and entered the other tested member 200 times; 1000 + 1000 messages of two members at once all arrived, run at most 29, the brake (threshold 256) not tripped |
| own line first, IRQ 3 and 7, cap 16 | IRQ 3, then IRQ 7, one member each, then the joins alternately (fewest first) to 8 and 8 |
| shared line first, the same | all sixteen on IRQ 3, IRQ 7 left free; the `rocker`, shared-first with cap 16, found the line full and took IRQ 7 (one member) |
| shared line first, cap 8 | 8 on IRQ 3, then a fresh IRQ 7 and 8 there; the `rocker` with cap 8: `NO_VECTORS`, IRQ 3 `FULL` detail 8. The first `edu` restarted (taken off its claim, then started again): it rejoined IRQ 3, 8 members again |
| mixed calls in one driver | the `rocker` own-first claimed IRQ 3; fifteen `edu` shared-first joined it to 16; the sixteenth took a fresh IRQ 7 |
| `MSGIRQ_ISA_FLAG_JOIN_FIRST` without `MSGIRQ_ISA_FLAG_SHARE` | `INVALID_PARAMETER` |
| a second image (`msgtes2`, its own copy) shared-first, cap 16, while the first image's IRQ 3 line had 15 of 16 | `NO_VECTORS`, IRQ 3 and 7 `CONFLICT`: never joined across images |

Every leg passed (the one failure in the first leg was the test driver's
own `SharedRace` check on the first member, which has no other member
to ping at its start). Not shown: 2000 and XP x64 with more than three
members; the join policy on a real machine; more than two free IRQs.

## 4. Risks

| Risk | Answer |
|---|---|
| A real board's ISA input is wired (a Super I/O function the firmware disabled, a header) and floats or is driven, invisibly to the arbiter | the sources of section 2.3 and the listen catch what is described or toggles during the listen. One that starts later makes edge interrupts on the claimed vector: the client is called with no event, returns `FALSE`, and after the brake (section 2.7) the client stops the connection; a held level does nothing to an edge input, and MSI delivery itself is unaffected (MSI goes to the LAPIC, not through the IOAPIC input). QEMU proves the software, not a board's wiring |
| A storm on the claimed input | below: reasoning, not proof; the brake is best effort and does not survive a source that saturates the CPU (section 2.7) |
| A source override programs the input level-triggered (IRQ 9 is the SCI) | an overridden IRQ is excluded (section 2.3); 9 and the FADT's SCI are in the never set |
| No free ISA IRQ | `NO_VECTORS`; the client falls back to what it does without this strategy, or fails its start if it has no fallback (xHCI98, section 8); or, if it chose both pools, an input above 23 is tried (section 2.9) |
| An input above 23 that something drives without any device declaring it, that a hidden but enabled device drives, or that the firmware routes a PCI interrupt to (section 2.9, "What is not proven") | not provable by the library. Bounded by the edge programming of the latched connect (a held line is one entry), the listen, the brake, and the client's range, IOAPIC choice and exclusions; the pool is off unless the client asks, and a bench reading comes before its use on a kind of machine (section 8) |
| The HAL's stock of vectors (section 2.9, "A translation allocates") | an upper input is translated only when it is about to be reported; a driver has at most `HighBudget` (16 unless it sets 1 to 32) different ones translated in a boot, charged in a volatile key of its own in the `HARDWARE` hive, so that neither unloading and loading the driver again nor an uninstall and reinstall restores the budget; a vector and IRQL that do not agree are never used, in either pool, at the claim or at a connect. Not bounded: the sum over several drivers, and other drivers' translations |
| `HalGetInterruptVector` and a detection claim are legacy routines in a WDM driver | both are exported on 2000, XP and XP x64; resolved by name; neither touches another device |
| The claim outlives a failed teardown | KEPT for the boot with its owner, as record 01 keeps a quarantined vector |
| Several functions | one owner and one claim per function (measured with two functions, section 3); when no IRQ is left, two functions on one claim (section 2.8) |
| PnP rebalance | the claim does not move; a rebalance of the device itself is a stop and a start (section 2.4). Measured only as far as section 3.2's rebalance leg went: a teardown after a failed restart; the keep-the-connection path was not reached |
| Resume | the HAL restores the vector's IOAPIC entry; the client re-arms the device (section 2.4). MSI delivery after the D0 re-arm is measured after hibernation on XP; the IOAPIC entry's restoration is not shown by that (a message does not pass the IOAPIC), and standby is not measured (section 3.2) |
| An unsupported PIC-mode HAL | refused before any report (`HAL_UNSUPPORTED`). Section 3.2 records the earlier 2000/XP refusal. The eligible NT 3.x/4.0 route of section 2.2 awaits claim readings |

**Why a storm is not expected (reasoning, not proof).** On the boards
this serves the IOAPIC is inside the chipset (the ICH and its
successors), and its inputs 0-15 are fed by the chipset's own sources and
by the serial IRQ (SERIRQ) or, on later chipsets, eSPI messages from the
Super I/O; PCI interrupts go to inputs 16-23 (ICH9 datasheet, Table
5-16). An ISA input with no source behind it is therefore not a floating
board trace but a chipset input that nothing is signalling. The claimed
input is programmed edge-triggered, active high (the default for ISA
inputs without an override, which the picker requires): a source that
holds it asserted produces one interrupt, not a stream; a stream needs a
source that toggles, which is a device in use, and a device in use is
what the configurations, the arbiter and the listen look for. What
remains is a source the firmware set up and described nowhere (a TCO or
HPET timer routed to 10 or 11, which the chipset allows) and that starts
after the listen; the brake and the client's watchdog answer a slow
one, and nothing answers one that saturates the target CPU. None of this has been
measured on a real board yet (section 3.3, Phase 9).

## 5. Other candidates

- **A companion root-enumerated device** (`IoReportDetectedDevice` with an
  ISA interrupt requirement, the client as its function driver): the
  arbiter would assign a free ISA interrupt by itself in the companion's
  start IRP. It leaves a devnode under `Root\LEGACY_*` that must be found
  again on every boot and cleaned up on uninstall. Parked (owner,
  2026-11-10): its record, number 06, is a parked record that is not in
  this tree, with open defects, and nothing of it is in this header; the per-function claim is
  the strategy.
- **IOAPIC inputs above 15 that nothing uses** (owner, 2026-11-11: as
  first put, a second pool to try after the ISA one, of inputs 16-23
  where nothing is routed to them and inputs from 24 up on machines whose
  IOAPICs have them; inputs 16-23 are now rejected and only 24 and up
  remain under investigation, below). Not designed at that point; a first experiment (2026-11-11, an
  uncommitted probe in `msgtest`, never committed and retired since: the pool of
  section 2.9 does in the header what the probe did by hand, except what the
  library must never do, namely report an input the HAL did not translate,
  connect in spite of a refused report, or connect level-sensitive; XP SP3 `halmacpi` on q35 and 2000 SP4
  `halmacpi` on the `pc` machine, both with one 24-input IOAPIC). For
  each input 16-23 it translated with `HalGetInterruptVector`, reported
  one exclusive interrupt for an owner object with
  `IoReportResourceForDetection`, connected exclusively for 1.5 s and
  withdrew:
  - **The report is granted only under InterfaceType `PCIBus`** (bus 0,
    level and vector the input's number). Under `Isa` and `Internal` it
    is refused with a conflict on both systems
    (`STATUS_CONFLICTING_ADDRESSES` on XP, `STATUS_INSUFFICIENT_RESOURCES`
    on 2000), although the same three reports of IRQ 3 are all granted.
  - Under `PCIBus` every input 16-23 was translated to an APIC-mode
    vector and granted and connected on 2000; on XP all but the one
    input a started device held (the `edu`'s own line, a conflict as it
    should be). Nothing arrived on any of them while connected.
  - **The arbiter does not know what is wired to an input.** On q35
    every input 16-23 is the target of a `_PRT` entry, and devices
    without a driver sit on several of them; the claims were granted
    all the same. These grants show that the arbiter's grant alone
    does not prove an input unrouted, so "unrouted" would have to be proven by the
    library from the ACPI routing (the `_PRT` packages and link devices
    in the DSDT, which need an AML reader the library does not have) or
    not at all.
  - **The HAL programs such an input level-triggered, active low** (the
    emulator's view of the redirection entries on XP while connected).
    That is the opposite of the claimed ISA input's edge, active high:
    an input held low by anything wired to it (a device with no driver
    that asserts its line, a floating pin) re-fires without end, and
    the brake does not survive a source that saturates the processor
    (section 2.7). Whether a latched report would make the HAL program
    it edge-triggered was not tried.
  - Inputs 24 and 25 gave no translation and no grant: that machine
    has none.

  **Inputs 16-23 are rejected** (owner, 2026-11-11): they are wired to
  PCI slots and chipset devices on real boards whether or not a driver is
  loaded, the arbiter's grant does not show it, and they are programmed
  level-triggered, active low.

  **Inputs 24 and up, on a second IOAPIC** (2026-11-11; the emulator with
  an opt-in second 24-input IOAPIC at `FEC10000h`, inputs 24-47, listed in
  the MADT, nothing routed to it; the same probe):
  - Both systems start and enumerate with it: XP SP3 `halmacpi` on q35 and
    2000 SP4 `halmacpi` on the `pc` machine, two CPUs each.
  - Inputs 24-27 and 44-47 were each translated to an APIC-mode vector,
    granted under `PCIBus` (refused under `Isa` and `Internal`, as for
    16-23), connected exclusively, and quiet for the 1.5 s they were
    held, on both systems. Input 48, which does not exist, was refused on
    XP; on 2000 the report of it stops the system, as a later reading
    on the same day found (below, "An input that does not exist must
    not be reported"): the first run's log ends at that input.
  - XP programs them like 16-23: level-triggered, active low, unmasked
    only while an interrupt object is connected (the emulator's view of
    the second IOAPIC's redirection entries). 2000's programming was not
    read.
  - **The trigger follows the connect.** The same inputs reported and
    connected `Latched` (still under `PCIBus`) were granted and connected
    as well, and XP then programs them edge-triggered, active high, like
    a claimed ISA input; level-triggered, active low is what a
    `LevelSensitive` connect gets. 2000's programming was not read.
  - **2000's programming** was read later on 2026-11-11 on the wide
    IOAPIC below, not on this second one (the grants and connects were
    repeated here on 2000, inputs 24-27 and 44-47, but the sampling of
    the second IOAPIC's entries failed): there 2000 programs an input
    as XP does.
  - Not tried: a device routed to such an input afterwards (the models
    wire nothing to inputs from 24 up); an MPS HAL.

  **A single wide IOAPIC** (2026-11-11; the emulator with a second
  opt-in machine option that makes the one IOAPIC report 120 inputs,
  its inputs from 24 up having redirection entries and no source; the
  MADT is the same as without it, since an I/O APIC entry carries no
  input count; the same probe):
  - Both systems start and enumerate with it (XP SP3 `halmacpi` on
    q35, 2000 SP4 `halmacpi` on the `pc` machine, two CPUs each), and
    each HAL writes all 120 redirection entries at start (masked,
    vector `FFh`), so both read the input count from the IOAPIC's
    version register.
  - Inputs 24-27 and 116-119 were each translated to an APIC-mode
    vector, granted under `PCIBus` (refused under `Isa` and
    `Internal`), connected exclusively, and quiet while held, on both
    systems; inputs 120 and 121, which do not exist, were refused.
    That they are quiet says nothing: the model gives them no source.
  - The programming is the same on both systems, and on XP the same
    as the second IOAPIC's: level-triggered, active low for a
    `LevelSensitive` connect, edge-triggered, active high for a
    `Latched` one (the emulator's view of the redirection entries,
    sampled once a second while each connection was held); unmasked
    only while connected.

  **Input counts from the datasheets.** The Intel 82093AA has 24: its
  datasheet (order number 290566-001, May 1996) lists "24 Programmable
  Interrupts", section 3.2.4 says there are 24 I/O redirection table
  entries, and the version register's Maximum Redirection Entry field
  reads `17h` (section 3.2.2; the field allows up to 240 inputs). The
  IOAPIC inside recent Intel chipsets has 120: the Intel 100 Series
  Chipset Family PCH datasheet, volume 1 (332690-007EN, October 2020),
  section 22.7 and Table 22-2, lists IRQ 0-119 in APIC mode. The same
  datasheet's section 22.8 still says "24 interrupts" in one sentence
  and "40 APIC interrupts" in another, which its own table contradicts.
  What matters here is what it says the inputs from 24 up are for:
  they are "dedicated", each to one chipset source (GPIO, eSPI, the
  internal ACPI and PCI devices such as the serial I/O and audio
  functions), not shareable, active high, level or edge as configured
  (section 22.7 and the notes of Table 22-2). **So on such a chipset
  inputs 24-119 are not spare inputs**: each may be wired to a chipset
  function whether or not the firmware describes it or a driver uses
  it, which is the very thing the library cannot prove absent.

  **What Windows records for a declared input above 23** (2026-11-11;
  the emulator with a third opt-in machine option that adds test
  devices to the firmware's ACPI namespace, each with a `_HID` no
  driver matches and one Extended Interrupt descriptor in its `_CRS`,
  level-triggered, active high, exclusive, as the datasheet gives the
  sources of inputs 24-119; XP SP3 on q35 and 2000 SP4 on the `pc`
  machine, `halmacpi`, two CPUs, with the wide IOAPIC and again with
  the second one; read with `msgtest`'s `EnumDump` 2, which makes the
  library's own registry walk and prints every interrupt descriptor
  raw, and with `msginst -l`). The question was whether the registry
  walk of section 2.3 can stand in for the AML reader the library does
  not have. The devices:

  | Device | Declares | 2000 and XP, no driver given |
  |---|---|---|
  | present, a static `_CRS` | input 30 | a devnode `ACPI\QEMU8001\1`, not configured (problem 1). `LogConf\BootConfig`: one interrupt, interface type 15 (`PNPBus`), bus 0, share disposition 1 (device exclusive), flags 0 (level-sensitive), **level 1Eh, vector 1Eh**. `LogConf\BasicConfigVector`: one interrupt, minimum and maximum 1Eh. No `Control\AllocConfig` |
  | present, a `_CRS` built when it is evaluated (the method stores the number into the buffer) | input 33 | the same, with 21h |
  | present, a static `_CRS`; the input the machine can assert | input 40 | the same, with 28h |
  | present, the same form on an ISA input (the control) | IRQ 3, edge | the same, with 3 and flags 1 (latched); the picker then gives IRQ 3 the reason `CONFIGURED` |
  | `_STA` returns 0 | input 36 | no devnode, no key |
  | `_STA` returns "present" only where `_OSI("Windows 2009")` is true, and 0 where there is no `_OSI` | input 44 | no devnode, no key, on both systems |

  - **The walk sees a declared input.** For these devices, present
    in the firmware's tables at boot, both systems evaluate the
    firmware's description themselves and record it with no driver
    given, the number intact above 23, in the two values the walk
    already reads, each well within the walk's buffer and of the type
    it expects; the library's own trace of the walk shows the
    descriptors (interface type 15, level and vector 28h). The
    run-time `_CRS` is recorded like the static one. Only the walk's
    "below 16" test keeps these numbers out today.
  - **A PCI device's possible configuration names no input.** In the
    same readings every PCI devnode whose `BasicConfigVector` held an
    interrupt at all held one range, interface type 5 (`PCIBus`),
    minimum 0, maximum FFh (ten devnodes on the XP guest, four on the
    2000 guest; the other PCI devnodes' possible configurations held no
    interrupt, and none held any other range), whatever input the
    device was routed to: a requirement for any interrupt. A rule that took every range with a maximum of 255 or
    below as naming its inputs would name all of them.
  - **The arbiter refuses a declared input by itself.** A detection
    report of input 30, 33 or 40 under `PCIBus` is refused with a
    conflict (`STATUS_CONFLICTING_ADDRESSES` on XP,
    `STATUS_INSUFFICIENT_RESOURCES` on 2000), latched or
    level-sensitive, although the devices have no driver and are not
    started; inputs 26, 28, 29, 31, 32, 34-39 and 41-46 are granted,
    36 and 44 among them. So the boot configuration of an enumerated
    device is reserved, and the claim of section 2.2 already cannot
    take such an input.
  - **Where the two differ.** After the devnodes are uninstalled their
    keys are gone, and the walk no longer sees the inputs (IRQ 3's
    reason changes from `CONFIGURED` to `CONFLICT`): the arbiter still
    refuses all of them until the restart. A rescan in the same boot
    brings the devnodes back, on 2000 with the possible configuration
    only (no `BootConfig` until the restart; XP was not read at that
    point); after a restart the keys are as on the first boot (read on
    2000 with the wide IOAPIC and on XP with the second one). With the
    machine option off again the keys stay,
    without a `Control` subkey and with both values: the walk still
    excludes the inputs (and IRQ 3), and the arbiter grants them. That
    is section 2.3's stale-device case, on the safe side: an input a
    firmware once declared stays excluded until the stale device is
    uninstalled.
  - **A driverless install does not start such a device.** An INF with
    no service made the devnode "configured" (problem 0) and not
    started, with no allocated configuration, so the allocated
    configuration of a started ACPI device with an input above 23 was
    not read; the SCI's own devnode has all three values.
  - **What is not declared to this Windows is invisible to it.** The
    two hidden devices leave no trace, and their inputs are granted and
    connect. The emulator's own firmware tables have no `_OSI` or `_OS`
    test apart from the one this option adds; that a real firmware
    hides devices from an older Windows this way is the mechanism the
    ACPI specification gives firmware (`_OSI`, and `_OS` before it)
    and is not measured here.
  - **An input that fires** (the machine's test line, moved to input
    41, which nothing declares). Under a latched claim the HAL
    programs it edge-triggered, active high: five pulses a second
    apart made five entries, and a line then held high for five
    seconds made one. Under a level-sensitive claim (level-triggered,
    active low as programmed; the emulator's IOAPIC does not apply the
    polarity bit, so "high" asserts either way) a line held high for
    one second made about 7000 entries on each system, and stopped
    when the line fell. On the declared input 40, connected in spite
    of the refused report (the probe only; the library never does
    this), a latched connect was programmed edge-triggered and
    **active low** on both systems, and delivered the five pulses: the
    HAL's programming of a declared input follows more than the
    connect, which is one more reason such an input is excluded.
  - **Placement matters to these systems.** With the test devices
    directly under `\_SB`, a present device with any interrupt
    descriptor, the small form or the extended one, an ISA number or
    one above 23, stops both systems while they start: 2000 with STOP
    1E and XP with STOP 7E, an access violation in `ACPI.sys` each
    time (the small and the extended form on each system).
    The same device with an I/O range and no interrupt starts, and
    under the PCI root (`\_SB.PCI0`) every form starts. The readings
    above are with the devices under the PCI root.
  - **An input that does not exist must not be reported.** On 2000
    SP4 with the second IOAPIC (inputs 24-47), `HalGetInterruptVector`
    for inputs 48, 49 and 50 under `PCIBus` returns vector 0, IRQL 0
    and affinity 0, and the system runs on. A detection report of
    input 48 under `PCIBus` (which the probe makes whatever the
    translation said, and the library never does) stops it: STOP
    000000A5 (00010007, 00000030, 0, 0), and again at every start
    while the probe's setting stays. On XP the same report is refused
    with a conflict, and on the wide
    IOAPIC inputs 120 and 121 were refused on both systems.
  - **The second IOAPIC gives the same readings** as the wide one for
    the recorded configurations, the arbiter's refusals and grants
    (inputs 44 and 47 granted, under `PCIBus` only) and the firing
    input, on both systems; on XP the keys of uninstalled devnodes
    were read back after the restart there, boot and possible
    configurations both.
  - **What the emulator cannot show**: which devices a real firmware
    declares to 2000 and XP on a chipset with a 120-input IOAPIC, and
    with which numbers; whether an input there fires with no driver
    loaded; an input driven by a general-purpose I/O pad or an eSPI
    event that no device declares; the true polarity of such a line
    (the emulated IOAPIC ignores the bit); an MPS HAL. Section 8 lists
    what a bench reading has to bring.

  The grant and the translation work on both systems and for both
  machine shapes, and a latched connect gives the edge-triggered,
  active-high input the ISA claim relies on. The proof that nothing
  is wired to an input is still not to be had, but most of it now is:
  what the firmware declares to the running system, the system records
  where the picker already looks and reserves in the arbiter, with no
  AML read by the library. What remains is an input fed by something
  no device declares, and a device hidden from this Windows and
  enabled all the same. Section 2.9 is the design that follows from
  this, revised: the candidates are the inputs above 23 that no
  devnode configuration names, on any IOAPIC, the single wide one
  included. The owner decided on 2026-11-11 to build it; section 3.5
  has what the built pool did in the same emulator.
- **An IDT gate the library owns** (x86 only): it breaks the invariant
  that the library writes nothing outside the client's device, needs
  HAL-specific IRQL and TPR knowledge (and lazy IRQL on 2003), and the HAL
  may hand the same vector to a device started later. Rejected; it is
  roadmap Q5's problem for PIC-mode HALs.
- **Sharing the device line's vector** with an ownership check: an edge
  MSI accepted while a level interrupt on the same vector is pending
  clears the LAPIC's TMR bit, the EOI is not broadcast, the line's Remote
  IRR stays set and every device on that line stops interrupting; and the
  chained dispatch stops at the first routine that returns `TRUE` (record
  01, section 2a). It serves only a device that has a line. Not
  prototyped. (Section 2.8 shares an edge vector the library claimed,
  which has neither problem.)

## 6. Decision

**Automatic ISA fallback (owner, 2026-11-28).** Sections 2.1 and 2.4
specify the current order and ownership. Own-line eligibility stays
private. Automatic claims are available on the eligible fake-IRQ and
PIC-mode paths. The import contracts, structures and status numbers
stay intact. The version remains 1.0.0.

**Earlier decisions (2026-11-10 to 2026-11-13).** These explain the
explicit-claim design and the builds used for section 3's readings.

- **Candidate A is dropped** (section 1).
- **The claimed ISA interrupt is the strategy for a function with no
  usable line** on 2000 and XP APIC-mode HALs, opt-in in the header
  (`MSI4NT_ISA_LINE`; the client chooses it per device), experimental
  until real boards have been tried (Phase 9).
- **It is xHCI98's default for `XhciInterruptMode 4` on 2000 and XP**
  (owner, 2026-11-10): a controller's own line is almost always shared
  on real machines, so record 01's connection, which needs a private
  pin, would usually refuse. Borrowing the line stays available to the
  client as an explicit choice (section 8).
- **For a device with a private line, record 01 remains the library's
  design**; the choice between the two is the client's.
- **The shared vector (section 2.8): exclusive first, then share**
  (owner, 2026-11-11), two members unless the client sets more (`MaxMembers`, up to sixteen since 2026-11-13, eight before; a claim keeps the lowest cap its members asked for), among one driver's
  functions only; with `MSGIRQ_ISA_FLAG_JOIN_FIRST` (owner, 2026-11-13,
  section 2.12) share first, then exclusive. Experimental until the chained dispatch and the
  membership legs of section 7 have passed on 2000 and XP and the owner's
  bench has checked it; for xHCI98 a user choice whose default becomes on
  only then (section 8).
- **The second pool (section 2.9) is built as designed** (owner,
  2026-11-11): IOAPIC inputs above 23 that no devnode configuration
  names, behind the client's choice of pools (default: the ISA IRQs
  only, so nothing changes for a client that does not ask), a claim
  there always exclusive and latched, tried after the ISA pool, the
  library's default range the whole of 24-255 on every IOAPIC.
  Experimental; xHCI98 narrows its own defaults from a bench reading
  (section 8).

## 7. The test sequence

The sequence below records the explicit-claim tests. The automatic
route and flag checks are in [build and test](../build-and-test.md#automatic-isa-claim).
At the start, `msgtest` with `Isa` claims (`MsgIrqIsaClaim`, the order
from `IsaOrder` or the library's, `IsaOverride` for the flag, `IsaShare`
for the shared option), logs `Result` for every IRQ, then runs:
`isa-second-claim-in-use`, `isa-never-candidate-refused` (IRQ 9),
`isa-with-pin-private` and `isa-with-no-isa` (the connect
refusals), `connect` (the ISA-only call ignores the supplied
`LineInterrupt`), `msi-enabled`, `msi-ping` (1000 messages, each
counted by the ISR and its DPC), `msi-held-at-dirql`,
`msi-ping-other-cpu`, `no-stray`, `second-connect-in-use`,
`isa-release-while-connected`, `rearm`, `isa-query`, `disconnect`,
`msi-disabled`, `no-isr-after-disconnect` (`edu` only), 20 connect and
disconnect `cycles`, and a connection left for the removal path, which
disconnects and releases. On a PIC-mode HAL it checks
`isa-claim-refused`. Stimuli: `Rebalance` (the device asks for a resource
rebalance after its start; the start on a started device keeps the
connection), `LatePing` (a ping of the live connection some seconds
later), `IsaQuarantine` (quarantine at the stop, so the next start must
see `CLAIM_KEPT`), `DriveIrq` with `DriveWhen` (QEMU's `pc-testdev`
toggles an ISA input during the claim, which the listen must hear, or
after the first pings: with `IsaBrake` set low the brake must trip,
`MsgIrqReArm` return `BRAKED`, and the stop path mask, disconnect and
release; a removal right after a trip tears down the same way, since
nothing is scheduled), and the D0 path, which re-arms and pings after a resume. With `IsaShare` on two functions and one candidate IRQ free (or
`IsaOrder` narrowing both to one), the second function's own picker
finds nothing and it joins (`isa-joined`: status `OK`, two members, the
IRQ's reason `JOINED`); with two IRQs free each gets its own
(`isa-own-irq`: one member each); a third function whose every
candidate is gone and whose only joinable claim already has two members
is refused (`ExpectClaim` `NO_VECTORS`, reason `FULL`); a forced IRQ that is not
the claim's is refused and not joined. With `IsaJoinFirst` as well
(section 2.12) a function joins the driver's fullest claim with room
although an IRQ is free (`isa-joined`), and takes a fresh IRQ only when
every claim is full (`isa-own-irq`); `IsaJoinFirst` without `IsaShare`
is refused (`ExpectClaim` `INVALID_PARAMETER`). Each member then pings while the
other counts the entries it did not claim: `isa-shared-chain` passes when every ping of one
function enters the other's routine too, in both orders of connection;
`isa-shared-pings-at-once` (`SharedRace`) pings both functions at once
from two threads, on two CPUs where there are two, and passes when every
ping arrives and the brake does not trip (both members' messages go to
one CPU, so it interleaves their entries without putting two trampolines
on two CPUs at once; that ordering is a host test, below);
`isa-shared-brake-shrink`
(`SharedShrink`) drives the claimed input until `Run` lies between the
one-member and the two-member threshold, takes the other member off the
claim, checks that the lowered threshold alone trips nothing, and passes
when the next unclaimed entry trips the brake. The threshold's product
and its saturation (at 16 and at 1000000 entries, across joins and
departures), the trip at exactly the threshold, the reset by a claimed
entry, the two-CPU orderings of section 2.7 (an unclaimed entry losing to
a reset, two unclaimed entries at once, a reset losing to a count) and
the picker's pure decisions are host tests (`test/host`).
`ExpectPic` marks a guest on a PIC-mode HAL: the claim and the borrowed
line's connect must both return `HAL_UNSUPPORTED`; `ExpectClaim` names
the status a claim must fail with (an override onto a configured IRQ:
`NO_VECTORS`). With `DriveWhen` bit 0
the claim must fail with the driven IRQ `HEARD` (`isa-listen-heard`), and
with bit 1 and enough edges for `IsaBrake` the trip is required
(`isa-brake-tripped`), so a brake that never trips fails the run.
The IOAPIC entries are read from the emulator's monitor (`info pic`),
never from the guest.

**The second pool** (section 2.9) runs the same sequence on an upper
claim, chosen with `IsaPools` (1, 2 or 3), `IsaHighFirst` and
`IsaHighLast`, `IsaHighIoApics`, `IsaHighExclude` (pairs of first and
last) and numbers from 24 up in `IsaOrder`; `IsaV1` makes the claim
with the structures of the header before the pool (bit 0 the options,
bit 1 the result) and checks that nothing is written past them. The
expectations: `ExpectIrq` (the IRQ or input the claim must give),
`ExpectPools` (`PoolsScanned`), `ExpectEnd` (`HighEnd`) and
`ExpectHigh` (pairs of an input and the reason the result must give
it); every claim on an upper input must report one member, its input
`CHOSEN` and the upper pool scanned (`isa-high-exclusive`). In the
sequence itself: an upper candidate and a range in a call without the
upper pool, an inverted range and a candidate of 16-23 must each be
`INVALID_PARAMETER`, a second claim with the earlier structures
must be `IN_USE` with the result's tail untouched, and options or a
result of a size between the earlier one and the present one must be
`INVALID_PARAMETER` with the result untouched. The emulator's test
line (`acpi-irq-test`, moved to an undeclared input by the host over
QMP) drives the claimed input from outside the guest: pulsed during
the claim, the listen must reject the input (`HEARD`); with `HostDrive`
(a window in milliseconds after the first pings) and `IsaBrake` 16, 24
pulses must trip the brake (`ExpectBrake`); and a line held high for
five seconds must make exactly one unclaimed entry (`ExpectStray` 1).
A device that appears later: with the emulator's `prt-high-gsi` and
`prt-high-slot` (one `pc` slot's interrupt routed by `_PRT` and wired
to an input above 23) the claim of that input is made first, then the
device in the slot is hot-plugged or given its driver, and the
device's problem code and, after a restart, its raw interrupt
(`msgtest` traces the start's interrupt resource, raw and translated)
and the claim's reason for the input are read.
The budget and the checks of "A translation allocates": `IsaHighBudget`
sets `HighBudget` and `ExpectNew` / `ExpectSpent` name what the result
must give; a budget of 1 spent at one load must still be spent after
the driver is unloaded and loaded again (the next claim of another
input `NO_VECTORS`, that input `BUDGET`, `HighSpent` 1). `Exhaust`
(a count; test driver only, on a disposable guest) makes the test
driver itself translate that many upper inputs from 24 up with
`HalGetInterruptVector`, as a driver that translates wholesale would,
before the claim (`ExhaustWhen` 0: the claim, of either pool, must
then end `HAL_UNSUPPORTED`) or between the claim and the connect
(`ExhaustWhen` 1: the connect must return `HAL_UNSUPPORTED` with
nothing written to the device, and the release `OK`).
The pure decisions (the call's pools, range, exclusions and
candidates; the MADT's I/O APIC entries; what names an input; the
reasons' order; the claim loop against a fake machine with wide and
second IOAPICs, declared and hidden devices, conflicts, heard and held
inputs, shortages, a failed withdrawal, the budget of translations
(its bounds, the set carried in from an earlier load, the write ahead
and its failures, the clear after a number that does not exist, a
call whose budget is below what was spent) and the agreement of vector
and IRQL in both pools and at the connect; the order of the sources with and
without the share flag) are host tests.

## 8. For xHCI98's `XhciInterruptMode 4`

MSI is not in xHCI98's current release (owner, 2026-11-10); this section
is the design for when it is, and the work in msi4nt continues. The calls
of record 01's connection are in
[integration](../../using/integration.md), "xHCI98"; this section is the
claim's side of it.

xHCI98 chooses its source of a vector on 2000 and XP with
`XhciMsiStrategy` (owner, 2026-11-10): **0, the default, this record's
claim**; 1, record 01's borrowed line (explicit). No other value is
valid: the donor device once numbered 2 is parked (section 5), and an
invalid value fails the start like any other refusal. `XhciMsiIsaIrq`
forces the IRQ for strategy 0.

- **When strategy 0 runs**: mode 4 on a fake-IRQ path (`MsgIrqGetMode`
  `MSGIRQ_MODE_FAKE_IRQ`: 2000, XP, 2003, XP x64 on an APIC-mode HAL).
  It does not depend on the controller's line: a controller with a
  private line could borrow it, but xHCI98 uses strategy 0 unless 1 is
  set. xHCI98 builds the header with `MSI4NT_NO_NATIVE` and keeps its own
  message path on Vista and later, so mode 4 exists only on the systems
  above.
- **No fallback** (owner, 2026-11-10: mode 4 behaves like modes 1 and 3).
  Whatever keeps the claim or the connect from giving a vector fails the
  start with Code 10 and the reason in the log: `HAL_UNSUPPORTED` (a
  PIC-mode HAL), `UNSUPPORTED` (98 SE and ME, Vista and later, the helper
  that resolves kernel routines absent), `NO_VECTORS` (no free ISA
  interrupt, or the forced one refused), `NO_MEMORY`, `NO_MSI_CAP`,
  `IN_USE`, `CONFIG_ACCESS`, `CLAIM_KEPT`, `BRAKED`. xHCI98 never switches
  to its line or to polling on its own; the way back is the user setting
  `XhciInterruptMode` to another value. Section 2.5's "fall back" is what
  a client with a fallback does; for mode 4 read it as "release what is
  held, then fail the start", and its "never fall back" cases as the
  teardown that must come first (disconnect, or quarantine and keep the
  image loaded).
- **The calls**: section 2.5, with `Options.DriverObject` the driver,
  `Flags` `MSGIRQ_ISA_FLAG_OVERRIDE` and `Candidates` = { the value }
  when `XhciMsiIsaIrq` is set (the library's order otherwise), the
  default listen and brake. The claim and the release run in the PnP
  IRPs (system threads). The connect is made with
  `MSGIRQ_CONNECT_FLAG_ISA_LINE` (the test leaves `LineInterrupt` zero), with the
  controller's interrupter causes masked (`USBCMD.INTE` clear, `IMAN.IE`
  clear) and unmasked after; the ISR returns `FALSE` unless `IMAN.IP` (or
  `USBSTS.EINT`) shows an event, which is what the brake counts.
- **A brake** (`MsgIrqReArm` returns `BRAKED`, or the lost-interrupt
  backstop finds events with no interrupt and `MsgIrqIsaQuery` reports
  `Braked`; the dead-line watcher does not run under a message): mask
  the causes, disconnect and release (section 2.5, step 6), log the
  counters, and report the controller failed (`IoInvalidateDeviceState`),
  as the no-fallback rule requires: it does not carry on polled.
- **Sharing** (owner, 2026-11-11): a registry value of xHCI98's, a
  user choice, **default on once the virtual machine legs and the
  owner's bench have passed and not before**; until then it is off and
  a controller that finds no IRQ of its own does not start. With it on,
  xHCI98 passes `MSGIRQ_ISA_FLAG_SHARE` on every claim, so a controller
  takes an IRQ of its own while one is left and shares only when none
  is (two controllers to a claim at most; a further controller joins
  another claim that has room, and when every claim it could join is
  full it does not start, and the log says so). xHCI98's part, in its own code: the
  interrupt routine's readiness gate of section 2.8 (it returns `FALSE`
  without touching the controller while the controller is not started,
  is in D3, or has not re-armed after a resume); and a low-rate
  watchdog per controller that looks for an event left on the ring with
  no interrupt after it (a stranded event), serves it, and counts it:
  a repeated use is a logged failure and the controller is reported
  failed, never a quiet fall to polling.
- **The second pool** (section 2.9; in the header, off
  unless asked for): three more registry values of xHCI98's (owner,
  2026-11-11), each written by the install at its default like every
  value the driver reads. `XhciMsiPools` (DWORD: 1 the ISA IRQs only,
  the default; 2 the IOAPIC inputs above 23 only; 3 both, ISA first)
  becomes `Pools`. `XhciMsiInputFirst` and `XhciMsiInputLast` (DWORD)
  are checked at every start and become `HighFirst` and `HighLast`
  only when `XhciMsiPools` names the upper inputs; with pools 1 xHCI98
  leaves both fields zero, since the library refuses a range without
  the pool. The library's own default is the whole range, 24 to 255 on
  every IOAPIC; **xHCI98's defaults for the two values are not decided
  here**: they are narrowed from the bench reading below, and until
  then the installed values are the library's range with
  `XhciMsiPools` 1, so the pool is not used. `XhciMsiIsaIrq` keeps
  forcing the interrupt and takes a value of 24-255 as a forced upper
  input (`MSGIRQ_ISA_FLAG_OVERRIDE` with that one candidate); a forced
  value outside the pools `XhciMsiPools` names, or outside the range,
  is `INVALID_PARAMETER` from the library and fails the start with the
  reason in the log, as every other refusal does under the no-fallback
  rule; a forced input a device is configured for is `NO_VECTORS`.
  Pools 2 on a machine with no input above 23 fails the start too
  (`NO_INPUTS`); it never falls to an ISA IRQ. Sharing is unaffected:
  a controller on an upper input is alone on it, and with pools 3 and
  sharing on a controller takes an ISA IRQ of its own, then an upper
  input of its own, and only then joins. The log gains the pools
  scanned, the range and IOAPICs used, `HighEnd`, and the reason of
  every upper input that has one (`MSGIRQ_ISA_BUDGET` among them: the
  driver has had its budget of inputs translated in this boot).
  **The budget** (owner, 2026-11-11): a fourth registry value of
  xHCI98's, `XhciMsiInputBudget` (DWORD, installed at 0: the
  library's default of 16; 1 to 32 otherwise, which becomes
  `HighBudget`; a value outside that range fails the start with the
  reason in the log, as `INVALID_PARAMETER` would), passed only when
  `XhciMsiPools` names the upper inputs (the library refuses a budget
  without the pool). With the upper pool xHCI98 also passes its
  `RegistryPath` (the copy it keeps from `DriverEntry`; refused
  without the pool as well), and logs, for every claim that evaluated
  the upper pool, `HighNew` and `HighSpent` beside `HighBudget`: the
  inputs this start was newly charged for, and the driver's charge
  for the boot. `UNSUPPORTED` with `HighDetail` a
  status means the driver's record in the `HARDWARE` hive could not be read or
  written. **Not on XP x64**: xHCI98 does not offer the upper pool
  there (an edge on a claimed upper input reaches no routine there,
  so the listen and the brake do not act, section 2.9; owner,
  2026-11-11). How its values are read there is xHCI98's own design.
  `HAL_UNSUPPORTED` from a claim on an APIC-mode HAL means a
  translation the library will not use: a vector that is not an
  APIC-mode one, or a vector and an IRQL that do not agree (section
  2.9). The start fails and the log says so, with the input and the
  vector (`HighLastInput`, `HighDetail`). On the systems measured the
  second case is what a HAL returns once its vectors have run over,
  which lasts until the restart; on a HAL that has not been measured
  it may be that HAL's ordinary answer, which no restart changes.
- **The log** for each start: the strategy, the claim's status, `Result`
  (the IRQ, `Sci`, `Sources`, and each IRQ's reason and detail), the
  connect's status, the vector and CPU; at stop, `MsgIrqIsaQuery`'s
  counters; a brake as its own line with the counters.

**What `docs/using/tuning.md` must say** (xHCI98's user document):

- Mode 4 on 2000 and XP takes, by default, a free ISA interrupt (IRQ 3-7,
  10 or 11) for the controller's message, because the controller's own
  line is usually shared; the IRQ is reserved for the controller and no
  device started later gets it.
- How it picks: never 0, 1, 2, 8, 9, 12, 13, 14, 15 or the ACPI SCI; not
  an IRQ the firmware overrides or marks level-triggered, one any device
  uses or is configured for, or one the chipset routes a PCI interrupt
  to; then the first of 10, 11, 5, 7, 6, 3, 4 that the system grants and
  that stays quiet while it listens. The log says, for every IRQ, why it
  was taken or not.
- If no IRQ passes, the controller does not start (Code 10) and the log
  says why; set `XhciInterruptMode` back to 0, then disable and enable
  the controller or restart.
- `XhciMsiIsaIrq` (DWORD, 3-7, 10 or 11) forces the IRQ: it is still
  refused when one of the rules above (except a device's possible
  configuration) or the system's own check says no, and the controller
  then does not start. Use it when the log shows the chosen IRQ is wrong
  for the board (for example, a serial port or a sound card the firmware
  does not describe).
- What a wrong IRQ looks like: the log reports a brake (the controller's
  interrupt was entered many times with nothing to do) and the controller
  stops with an error. A source fast
  enough to occupy the processor could instead make the system
  unresponsive; the first boots with this mode on a new machine should be
  watched. Fix it with `XhciMsiIsaIrq` or by disabling the unused legacy
  device in the firmware setup.
- `XhciMsiStrategy` 1 borrows the controller's own line instead (only
  when it is not shared); another `XhciInterruptMode` leaves MSI off.
- The earlier decision called this experimental on real machines until
  the owner's bench had
  passed (Phase 9 of msi4nt).

The shared legs run on 2000 as well as XP, and in each: both orders of
connection (the claim's maker first in the chain, and after it has left
and joined again, last), both senders, a close burst from both at once
(`SharedRace`), an event raised just after the other member's routine
returned `FALSE` (`SharedLate`: a member's routine, entered for the
other's message, makes its own device raise before it returns; the
repeat pass must deliver it), the first member leaving while the other
stays and still receives, the other leaving, the last leaving (the
report withdrawn), a start that fails after joining, a quarantine of
one member (the other keeps receiving, the claim is KEPT), and standby
and hibernation with the members resuming in either order.

**A bench reading for the second pool** (section 2.9; one real machine
with a chipset whose IOAPIC has 120 inputs, 2000 or XP in ACPI mode on
an APIC HAL, before the pool is used on that kind of machine):

- `msgtest` with `EnumDump` 2: every devnode whose boot, allocated or
  possible configuration names an interrupt above 23, with the device
  ID, and whether the key has a `Control` subkey. `msginst -l ACPI`
  beside it: which of them are present, with what problem code.
- The firmware's DSDT and SSDTs, dumped and disassembled on another
  system: every device with an interrupt above 23 in its `_CRS`, and
  for each whether its `_STA` (or the scope it is declared in) depends
  on `_OSI`, `_OS` or a firmware setup option. The difference between
  that list and the first is what this Windows is not told.
- Whether 2000 and XP start at all with those devices declared, and
  where the firmware puts them (the two systems stop on a present
  device with an interrupt directly under `\_SB` in the emulator,
  section 5).
- A listen on every input the arbiter grants in 24-119, a few seconds
  each, latched, with the machine idle and again with its built-in
  devices busy (touchpad, audio, a lid switch, a card reader): any
  input that is heard, and which device it turned out to be.
- The chipset's pad configuration where a tool can read it: which
  general-purpose I/O pads are routed to an IOAPIC input, and whether
  any declared device accounts for each.
- The firmware's PCI routing (`_PRT`): every entry whose target is an
  input above 23, and which slot or device it serves; those inputs go
  into the exclusions (`HighExclude`, or a range that stops short of
  them) whether or not a device is there today: in the emulator a claim
  on such an input kept a device plugged or given its driver later from
  starting (problem code 12) until the restart (section 2.9, "A device
  that appears later"), and a real machine may do otherwise.
- The vectors the HAL has given out on that machine before any claim
  (`!idt`, or the count of devices with an interrupt): how far the
  sixteen translations of one driver are from the HAL's stock there.
- With a kernel debugger, `!ioapic` while one such input is claimed:
  trigger, polarity and mask as the HAL programmed them.

**What a bench kit needs** (the owner's real machines):

- The xHCI98 build with mode 4 strategy 0 and its log, plus `msgtest`
  (`msgtestr.inf`, default and hosted) for a run without the stack.
- A kernel debugger connection (serial or 1394) for `!ioapic` (the
  claimed input's trigger, polarity and mask), `!idt` and `!arbiter 4`
  (the interrupt arbiter's view): the shipping code never reads the
  IOAPIC, so the debugger is the way to see it on a board.
- Per board: the board, chipset, BIOS version, which legacy devices are
  enabled in the firmware (COM, LPT, floppy, PS/2, IDE mode), the HAL
  (`halmacpi`, `halaacpi`), the log's `Result` (each IRQ's reason), the
  chosen IRQ, and the counters after an hour of use with a disk and a
  network adapter busy on USB.
- Each board through: cold and warm boot, S3 and S4 (where the board
  supports them), disable and enable of the controller in Device
  Manager, a forced `XhciMsiIsaIrq` on each IRQ the log shows as free,
  and one forced onto an IRQ with a legacy device enabled (expected: a
  refusal, so no start, or a brake; a hang is possible only with a source
  that saturates the CPU, and is recorded as such).
