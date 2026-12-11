# Implementation invariants

Rules every code change must preserve. Each one points at the document that
explains it; if a change needs to break one, change that document first.

## The library

- **Nothing outside the client's own device is written.** No IDT entry, no
  LAPIC or IOAPIC register, no HAL data, no global named object, no
  registry value. The LAPIC is only read, and so is the IDT (on x86, the
  one gate that confirms a line's IDT vector at connect). This is what lets independent
  copies coexist. ([architecture](architecture.md), "Why nothing is shared")
  It holds on every path: the PIC-mode path, which needed its own frozen
  rules, is built and is the third exception below (records 11 and 13). **The first exception is the ISA
  claim** ([05](design/05-extra-interrupt.md)): it
  creates a device object of the client's driver and reserves one
  ISA interrupt (or, from the second pool, one IOAPIC input above 23) for
  it with `IoReportResourceForDetection` or the older NT
  `IoReportResourceUsage`, so the system's resource map holds
  an entry the library asked for. The older reporter requires a name
  for that owner object ([05](design/05-extra-interrupt.md), section 2.2).
  That is the system's own bookkeeping,
  reached through its documented routine; the claim still writes no IDT
  entry and no LAPIC or IOAPIC register, and only reads the firmware
  tables, the ELCR, the ISA bridge and the registry, with one registry
  write of its own: a claim that reaches the second pool keeps the
  driver's record of upper translations for the boot in the volatile
  `HARDWARE` hive, `\Registry\Machine\HARDWARE\msi4nt\<service>`
  (the last component of the client's `RegistryPath`), value
  `HighInputs`, and writes no other key of that root. Each driver writes only its own
  key, so nothing is shared between copies ([05](design/05-extra-interrupt.md),
  section 2.9). **The second exception is the published state**
  ([07](design/07-published-state.md), every build but `MSI4NT_NO_PUBLISH`):
  on NT 3.1 to 4.0 (class 4 under any eligible WDM layer and the legacy
  build) and on 2000 and later each copy writes, at
  `PASSIVE_LEVEL` in its connect, disconnect, re-arm, claim and release,
  one diagnostic `Snapshot` per function under
  `\Registry\Machine\HARDWARE\msi4nt-state\<copy>\<function>`
  (volatile), which nothing in the library reads back and which plays no
  part in choosing, claiming or connecting an interrupt; a failed write
  never changes a call's result. The interrupt path takes no lock for
  it and only counts. Beside the snapshots each copy writes one
  `History` value in its own `<copy>` key, the event history of
  [08](design/08-event-history.md), at its calm points
  (`MsgIrqInitialize`, `MsgIrqUninitialize`, those five calls, the two
  queries and
  `MsgIrqReadHistory` at `PASSIVE_LEVEL`, a call refused at that level),
  equally diagnostic, never read
  back, never changing a result. Before 2000 no handle uses
  `OBJ_KERNEL_HANDLE`; every registry or thread handle is opened and
  closed within the same library call, in the calling process's table
  only for that call. Every classic image closes the thread's creation
  handle at once and holds an object reference (record 15). On
  2000 and later the attribute remains. This
  supersedes the class-4 and legacy exclusions (owner, 2026-11-27).
  **The third exception is the PIC-mode
  path** (`MSI4NT_PIC_MODE`, legacy build, and since design record 13
  the hosted x86 build, now every x86 WDM class-4 build unless
  `MSI4NT_NO_PIC_MODE` ([14](design/14-one-wdm-image.md)); roadmap Phase 14, owner, 2026-11-22;
  [11](design/11-pic-mode.md)): its trampoline writes the
  local APIC's EOI register when its own vector is the highest in
  service, and nothing else outside the device (no MSR or IDT gate; the
  LVT entries, the task priority and the spurious-vector register are
  written only by `MSI4NT_PIC_ENABLE`, the legacy build's option that
  enables a software-disabled local APIC, [11](design/11-pic-mode.md),
  section 13).
- **The published state's form is a contract between versions**: the
  key layout and the version-1 snapshot of record 07 section 3 (200
  bytes); fields are only appended, and a later version keeps every
  offset ([07](design/07-published-state.md)). Likewise the `History`
  value's header and 32-byte record (record 08, sections 3 and 5).
- **The event history is noted at any IRQL without waiting**: a note
  raises to `HIGH_LEVEL`, takes the ring's flag with an atomic exchange
  (no import, a 386 has it), copies one record and releases; nothing
  under the flag waits, calls out, takes a lock or touches pageable
  memory. `PubLock` is never taken with `MsgIrqpG.Lock` held, and the
  queries and the read never wait for it. The library defers the history
  to nothing: no DPC or work item ([08](design/08-event-history.md),
  sections 2 and 5). The library's own thread (record 01, section 11)
  does the processor-bound work and the kernel's connect and disconnect,
  and, on the PIC-mode path (`MSI4NT_PIC_MODE`; owner, 2026-11-22;
  [11](design/11-pic-mode.md), section 15), while a PIC-mode connection
  lives it looks at each one about every 10 ms and, for a message the
  HAL dropped, runs the trampoline through `KeSynchronizeExecution`.
- **Every access to the MSI-X table and to the local APIC is one 32-bit
  access at the aligned address of the entry or register** (a local APIC register: 16-byte aligned), through the header's accessor, never a C expression
  the compiler may narrow to a byte: the PCI specification asks for
  DWORD or QWORD accesses to the table, and an emulator refuses
  narrower ones. ([04](design/04-msi-programming.md), section 3)
- **The MSI-X table is touched only in D0 with Memory Space Enable set**,
  both read in configuration space by the same operation before its first
  table access (`MsgIrqpTableReachable`; the client does not change the
  power state meanwhile): a function without the PCI
  power management capability counts as D0, a failed PMCSR read as not
  D0. "Without" is the verdict of a complete capability walk: a malformed
  list (a loop, a pointer into the header) fails the walk with
  `MSGIRQ_STATUS_CONFIG_ACCESS`, so nothing is connected on it. An arm or a re-arm that finds it unreachable writes nothing at all
  and returns `MSGIRQ_STATUS_CONFIG_ACCESS`; a disarm leaves out the
  table and disables through configuration space alone. BAR memory has
  no other use in the library. ([04](design/04-msi-programming.md),
  section 7)
- **Never patch, replace or hook `hal.dll`, `pci.sys` or the kernel.**
  ([AGENTS.md](../../AGENTS.md), non-goals)
- **While a message can be delivered, an interrupt object holds its
  vector**: the library's own exclusive `IoConnectInterrupt`
  (`ShareVector = FALSE`) for the whole life of a connect-mode connection
  (on a shared ISA claim, [05](design/05-extra-interrupt.md) section 2.8,
  every member's own object on the claim's edge vector, connected with
  `ShareVector = TRUE` among the members of one driver only);
  the port driver's for the whole time an attach-mode connection is
  *armed*, which the client guarantees by arming only after the port
  driver's connect and disarming before its disconnect. A *prepared*
  attach-mode connection has address and data written but both enables
  clear, so no message can be sent and no handler is needed yet. An
  attach-mode function whose disarm keeps failing has no safe ending yet
  (roadmap Q12).
- **A vector is never released while its device may still send.** A
  present device whose MSI cannot be proven off is quarantined, even if it
  is in D3 or its Bus Master Enable is clear, since a later owner may wake
  it with the stale route (`MSGIRQ_DISCONNECT_QUARANTINE`): the interrupt
  object stays connected for the rest of the boot, the trampoline stops
  calling the client, and the client keeps its image loaded. A function
  proven absent - with the client's `MSGIRQ_DISCONNECT_ABSENT_OK` at a
  removal, a vendor ID of `FFFFh` and then three
  successful all-ones reads of its first dword 10 ms apart through the
  connection's route - counts as MSI off and is released (owner,
  2026-11-10). A single all-ones read, or a failed read, proves nothing.
  ([01](design/01-fake-irq.md), section 2)
- **Only a private pin is borrowed**: a line whose disposition is
  `CmResourceShareDeviceExclusive`, or one the client asserts private with
  `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE`; every other disposition is refused
  for borrowing before the first device write. The connect can then
  select a claim.
  ([01](design/01-fake-irq.md), sections 2 and 2a)
- **Connect tries the acceptable own line first.** On a safe refusal
  or when no private line is available, it uses the driver's claim or
  claims ISA automatically. `ISA_LINE` skips the own line and
  `NO_ISA` skips any claim. The client retains ownership of its
  explicit claim. The automatic claim is withdrawn on safe teardown
  or a failed connect without a live connection.
  ([05](design/05-extra-interrupt.md), sections 2.1 and 2.4,
  owner, 2026-11-28)
- **An ISA interrupt is claimed before it is connected.** The candidate
  must pass translation checks before any report. An eligible NT
  3.x/4.0 PIC-mode system can use the ISA pool with the PIC vector and
  IRQL checks. The upper pool requires an APIC-mode translation.
  A claim whose withdrawal fails, or whose connection was quarantined,
  is kept for the rest of the boot with its owner object.
  ([05](design/05-extra-interrupt.md), sections 2.2 and 2.4)
- **An input above 23 is translated only immediately before it is
  reported, never reported without an APIC-mode translation, and a
  driver has at most its `HighBudget` (16 unless it sets 1 to 32)
  different ones translated in a boot**, charged ahead of each
  translation in its record in the `HARDWARE` hive, so that neither a
  reload nor a reinstall of the driver gives the budget back (an input
  the HAL returns no vector for is charged and then cleared). A report of an input
  that does not exist stops Windows 2000; a translation gives an input a
  vector for the rest of the boot, and translating them wholesale was
  measured to damage the IRQLs the HAL returns to every driver. A
  translation whose vector and IRQL do not agree is never used, in
  either pool, at the claim or at a connect, and every connect of a
  claim translates its interrupt again and connects only on the
  claim's own vector and IRQL, with its target processor still among
  those the HAL returns. A
  claim on such an input is always exclusive and latched: never
  `LevelSensitive`, never shared, never joined.
  ([05](design/05-extra-interrupt.md), section 2.9)
- **The driver's record of upper translations has one form in every
  version of the header**: the key
  `\Registry\Machine\HARDWARE\msi4nt\<service>` (volatile, named by the
  last component of the driver's `RegistryPath`), the value `HighInputs`,
  `REG_BINARY`, 32 bytes, bit *n* mod 8 of byte *n*/8 set for every input
  charged, bits 0-23 clear. A later version reads it as it is and only
  adds bits to it (it clears none but the one it set itself just before
  a translation that gave no vector), so a driver updated within a boot
  keeps its charges; a value of another form is refused (`UNSUPPORTED`), never
  rewritten. ([05](design/05-extra-interrupt.md), section 2.9)
- **The form of a claim's report is the same in every version of the
  header**: one interrupt descriptor, InterfaceType `Isa` for an ISA IRQ
  and `PCIBus` for an input above 23 (the only type the arbiter grants
  there), bus 0,
  `CmResourceShareDeviceExclusive`, `CM_RESOURCE_INTERRUPT_LATCHED`, level
  and vector the IRQ or input, every processor in the affinity, reported
  for an owner device object of the claim's own. Copies of the library in
  different drivers, of whatever versions, are kept off each other's
  interrupt only by the arbiter's conflict between such reports, and that
  conflict has been measured for this form only: a version that reported
  an interrupt in another form (another disposition, another interface
  type) would have to show again that the arbiter refuses it against a
  copy of every earlier version, and the other way round. The same goes
  for the exclusive listen and the exclusive connect of a claim made
  without `MSGIRQ_ISA_FLAG_SHARE`.
  ([05](design/05-extra-interrupt.md), section 2.10)
- **Every image carries the signature**: one constant string per image
  (`MSI4NT_SIGNATURE`: name, `MSI4NT_VERSION`, the original author's name), in
  read-only data, kept by the linker, never read at run time, with no
  macro to omit it. `build.cmd` fails when a built image lacks it.
  ([API](../using/api.md), "The signature")
- **The brake only stops calling the client.** It writes nothing,
  schedules nothing and never disarms; the teardown is the client's.
  ([05](design/05-extra-interrupt.md), section 2.7)
- **Exactly one EOI per physical interrupt**, and on the fake-IRQ path it is
  the HAL's: the library writes none. On the PIC-mode path it is the
  library's: written by the trampoline only when the vector is the
  highest in service, the read and the write with interrupts disabled
  ([11](design/11-pic-mode.md), sections 4 and 15).
- **One connection per PCI function**, enforced by the device's own MSI /
  MSI-X Enable bit across drivers and, within one copy, by its list of every
  live connection's function, kept until the disconnect that frees `Info`. ([01](design/01-fake-irq.md),
  sections 2a and 3)
- **MSI and INTx are never enabled at once.** Connect-mode arm and re-arm
  order (owner, 2026-11-10): clear MSI or MSI-X Enable; address, upper
  address zero, data; Interrupt Disable (where implemented) and Bus Master
  Enable; then Enable; then read back. Connect-mode teardown: keep
  Interrupt Disable set, clear Enable, read back (the flush), drain, then
  `IoDisconnectInterrupt`; the library never clears Interrupt Disable in
  connect mode. Attach-mode arm: Enable, then Interrupt Disable; disarm:
  Interrupt Disable, then Enable, then read back.
  ([01](design/01-fake-irq.md), sections 2 and 2a;
  [04](design/04-msi-programming.md))
- **INTx is never part of the API.** Fallback is the client's.
- **Re-arm only through the client's `MsgIrqReArm`.** The library never
  re-arms by itself and takes no power-management role.
- **Bus Master Enable is checked, and set if clear, at connect and re-arm.**
  Without it the function sends no message writes. ([01](design/01-fake-irq.md), section 2)
- **A connection ends only once its MSI is proven off.** Without a flag,
  `MsgIrqDisconnect` releases the vector only when Enable read back clear
  (with `MSGIRQ_DISCONNECT_ABSENT_OK`, also when the function is proven
  absent; with `MSGIRQ_DISCONNECT_ABSENT_ONLY`, only then, and that
  disconnect makes configuration reads only, never a write);
  otherwise it returns `MSGIRQ_STATUS_CONFIG_ACCESS` and leaves the
  connection live, and the client retries or, at its final teardown,
  quarantines (`MSGIRQ_DISCONNECT_QUARANTINE`). A connect
  that fails after its first device write without confirming the disable
  returns `MSGIRQ_STATUS_CONFIG_ACCESS` with a live `Info`.
  ([01](design/01-fake-irq.md), section 2)
- **The processor-bound work runs on the library's own thread**, never
  on the caller's, and so do `IoConnectInterrupt` and
  `IoDisconnectInterrupt`, which were seen to leave the thread that
  calls them unbound: the caller's affinity is not touched, the thread
  takes no lock of the library's and calls nothing of the client's but,
  on the PIC-mode path, the client's routine through the trampoline run
  under `KeSynchronizeExecution` for a message the HAL dropped
  ([11](design/11-pic-mode.md), section 15)
  (inside the two kernel calls the kernel's own synchronisation
  applies, which the library does not describe), a request is posted
  only under the library's lock at `PASSIVE_LEVEL`, and the thread is
  joined on its thread object by `MsgIrqUninitialize` before the page
  it reads is unmapped. Without `MSI4NT_CALLER_AFFINITY` the library
  emits no reference to `KeRevertToUserAffinityThread`
  (`test/build` checks every image).
  ([01](design/01-fake-irq.md), section 11)
- **The LAPIC ID is read on exactly one CPU**, bound with a single-bit
  system affinity (the library's thread; in a `MSI4NT_CALLER_AFFINITY`
  build the caller's, reverted on every exit), from that CPU's ID
  register: never the processor number or CPUID's initial APIC ID. The
  message is fixed delivery, physical destination, to that one CPU; an
  x2APIC-mode processor is refused.
  ([01](design/01-fake-irq.md), section 4)

## The API

- Every function returns an `MSGIRQ_STATUS_*` (`MSGIRQ_STATUS_OK` is 0),
  except `MsgIrqGetMode`. A released value is never renumbered or reused.
  ([API](../using/api.md))
- The ISR takes `(Interrupt, Context, MessageID)`: exactly Vista's
  `PKMESSAGE_SERVICE_ROUTINE` shape.
- On the fake-IRQ path a connect grants up to `MessagesWanted` messages,
  reports the number in `MessageCount`, and fails only when it can grant
  none. On Vista and later the native connect grants what PnP allocated,
  which may exceed `MessagesWanted`; `MessageCount` is authoritative
  everywhere.
- Device interrupt sources are masked whenever a connection is made or
  broken: the client unmasks only after a successful connect (attach mode:
  after a successful `MsgIrqArm`) and masks before disconnect, disarm and
  re-arm.

## Imports and builds

- **No build-choice macro is needed.** The kit's IRP_MJ_PNP selects
  WDM; without it the classic image is selected. MSI4NT_CLASSIC_NT is
  an advanced override for a classic driver built with a later kit.
  MSI4NT_NT4_DDK is detected without _BASETSD_H_; its override stays.
- **The default x86 image imports only names 98 FE, 98 SE and ME export
  (test/build/imports-default.txt, check-98.py).** NT lookup comes from
  MSI4HLPR.SYS or MSGIRQ_HOST.Resolve. MmGetSystemRoutineAddress,
  KeQueryActiveProcessors and the two HAL ByOffset routines are never
  statically imported by this image. The amd64 image imports
  MmGetSystemRoutineAddress directly and needs no helper.
- **The platform verdict precedes the WDM version probe.** VMM uses
  the client's line even when a supplement reports WDM 1.20. Only the
  two platform magic values supply a host answer. On x86 with no host
  answer, the NT selector and WDM 1.10 checks precede
  `ProductOptions`. On qualifying NT without lookup the image loads,
  MSI is unsupported, and state/history report
  InitReason 8, MSGIRQP_HAL_NO_LOOKUP ([16](design/16-default-image-and-helper.md)).
- **Classic imports serve all four NT systems.** The 26 names of
  imports-classic.txt are exported by NT 3.1, 3.5, 3.51 and 4.0.
  imports-classic-nopub.txt omits KeQuerySystemTime, ZwCreateKey and
  ZwSetValueKey. NtSetInformationThread is imported, used only by the
  library's own system thread and only with more than one processor.
  PsGetVersion and HalGetBusDataByOffset/HalSetBusDataByOffset are
  resolved by the classic reader; tagged allocation is not used.
  CALLER_AFFINITY remains refused with classic
  ([15](design/15-one-classic-image.md)).
- **Deprecated hosted names keep record 03's import set.** HOSTED and
  LOADS_ON_9X use the driver's Resolve, including ZwOpenKey and ZwClose
  for the NT test; LEGACY_NT aliases CLASSIC_NT. NT35, NT31 and PIC_MODE
  are accepted and ignored where formerly used. These are compatibility
  names, not build choices ([API](../using/api.md#deprecated-names)).
- **Class 4 requires the standard-name checks and the arrival look.**
  Only an x86 WDM build (default or hosted) without
  `MSI4NT_CALLER_AFFINITY` can take it: WDM 1.10, `PsGetVersion` major
  3 or 4 and `KeSetSystemAffinityThread`, `KeQueryActiveProcessors` and
  `KeGetCurrentProcessorNumber` all resolving. Any WDM layer passing
  these checks is eligible. Names are asked after the WDM floor, only
  when no version or a major below 5 is answered; 2000 and later never
  ask on that branch. The processor-number routine and `PsGetVersion`
  are never imported. Every binding is guarded by the arrival look;
  publication on class 4 is enabled unless `MSI4NT_NO_PUBLISH` (owner,
  2026-11-27), with the optional routines and handle rule of record 07.
  The legacy build stays independent of a WDM layer.
  ([12](design/12-hosted-older-nt.md), sections 3.1, 3.2 and 3.4)
- **The WDM PIC path requires class 4 and one processor.**
  `KeQueryActiveProcessors() == 1h` is checked at connect, on class 4
  only, plus the library's HAL and local-APIC reads. Every eligible x86
  WDM build carries the path unless `MSI4NT_NO_PIC_MODE`;
  `MSI4NT_PIC_ENABLE` remains classic-only. Otherwise the line is refused
  `MSGIRQ_STATUS_HAL_UNSUPPORTED`. Imports are unchanged.
  ([13](design/13-hosted-pic-mode.md), sections 3.1 to 3.3;
  [14](design/14-one-wdm-image.md))
- **MSI only when the driver asks through msi4nt's connect; no registry switch.**
- **x86 and amd64, xAPIC only.** amd64 serves NT 5.2 x64 and forwards on
  Vista x64 and later ([03](design/03-hosted-builds.md), section 5); no
  x2APIC path on either, and a local APIC found in x2APIC mode is refused
  at initialisation ([01](design/01-fake-irq.md), section 1). On x86, MSR reads (`IA32_APIC_BASE`) only after
  CPUID has confirmed the MSR instruction and a family 6 or later
  processor: a Pentium (family 5) has the MSR instruction but no
  `IA32_APIC_BASE`, and its LAPIC sits at the fixed base `FEE00000h`. NT
  4.0 also runs on CPUs without an APIC at all. amd64 code uses
  compiler intrinsics, never inline assembly.

- **Teardown drains before it disconnects.** After MSI Enable reads back
  clear, the library runs at `PASSIVE_LEVEL` on the target CPU (its own
  thread, bound there; the drain counts only when the LAPIC ID read
  there is the message's destination) before
  `IoDisconnectInterrupt`, so a message already accepted by the LAPIC is
  dispatched to the still-connected trampoline.
  ([01](design/01-fake-irq.md) section 2)
  ([architecture](architecture.md))
- The header compiles as C89 and C++, includes no DDK header itself, uses no
  CRT and no floating point, and places all its code in non-paged sections.
- Every symbol the header defines carries the `MsgIrq`, `MSGIRQ_` or
  `MSI4NT_` prefix, and everything with linkage is defined only under
  `MSI4NT_IMPLEMENTATION`.

## ISRs

- An ISR runs at the IRQL the connect was made with (the line's DIRQL, or
  the client's higher `SynchronizeIrql`) and never blocks; the client defers
  real work through its own DPC. The library offers no deferral of its own.
  On the PIC-mode path the routine may also be entered from the
  library's thread, under `KeSynchronizeExecution` at the same IRQL with
  the same lock, for a message the HAL dropped
  ([11](design/11-pic-mode.md), section 15).
- The client's `SpinLock` and `SynchronizeIrql` reach `IoConnectInterrupt`
  on the fake-IRQ path exactly as they reach `IoConnectInterruptEx` on the
  native one. ([API](../using/api.md), "Rules for clients")
- The trampoline does the minimum: call the client's routine with
  `MessageID`, return its result.

## Every source file

- An `SPDX-License-Identifier` as the first comment line, including
  `.h`, `.c`, `.inf`, `.def`, `SOURCES`/makefiles and scripts: `MPL-2.0` with
  the copyright line after it
  ([legal and provenance](legal-provenance.md)).
- Nothing from the never-in-the-repo list in
  [legal and provenance](legal-provenance.md).
