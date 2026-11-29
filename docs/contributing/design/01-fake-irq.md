# 01 - MSI delivery on NT: the fake-IRQ path

Design record for how the library delivers MSI, roadmap Phase 2 (2000/XP on
APIC-mode HALs), Phase 5 (NT 4.0; NT 3.5x too until 2026-11-17), Phase 6
(PIC-mode HALs, dropped) and Phase 7 (NT 3.1, closed out of reach; NT 3.1 and NT 3.5x
were taken up again by Phase 14 on 2026-11-22: record 11). Status: connect mode is built for 2000, XP and XP x64 (sections
1 to 6, without 2a, and section 10, the copy's end); attach mode (section 2a) is designed, not built; the legacy build
(section 7) is built and read on NT 4.0; the PIC-mode HALs (section 8)
stay dropped for 2000 and XP, and their path for NT 3.1 to 4.0 is built
by records 11 and 13;
the library's own thread for the processor-bound work (section 11;
owner, 2026-11-17) is built, with its runs in section 11.10.
Phase 5's preparation (owner, 2026-11-21; Phase 5 itself not started):
roadmap Q9 from the kits in section 9.1, the replacement for the two
routines NT 4.0 lacks on paper and two proposed macros in section 7.1
(the macros built, for the NT 4.0 load probe, which is built and not
run), and the first step's run plan, a draft, in section 7.2.

**Scope note, 2026-11-16.** The owner has made NT 4.0 and 3.5x (roadmap
Phase 5) an attempt, each version in the range only if it works there,
and has dropped Phase 6: section 8's question is closed as a permanent
refusal on the PIC-mode HALs, and none of its options is built. NT 3.1
(Phase 7) is out of reach with that, since it ships no APIC-mode HAL.
Section 7 and the legacy row of section 9 describe an attempt, not a
commitment; section 8 and the NT 3.1 row of section 9 are left as they
were written. "Not built"
above, of the legacy build, means this: its branches compile and link
under the Windows 2000 DDK (`test/build`), and the image has been loaded
on no system.

**Scope note, 2026-11-17.** The owner has narrowed Phase 5 to NT 4.0,
the one attempt among the older systems, and has dropped NT 3.5 and
NT 3.51, and NT 3.1 (Phase 7) with them: no attempt is made on those
three. `MSI4NT_CLASSIC_NT` stays, for NT 4.0 only; no build under the
NT 3.51 DDK is planned. Section 7 and the legacy row of section 9 are
narrowed accordingly, and the NT 3.1 row of section 9 is marked
dropped. The first step of the attempt on NT 4.0 is to confirm that
the routines of the library's thread and the affinity routine exist
there and behave (section 11.8; roadmap Q9).

## 1. Path selection

Initialization decides the path once, in the driver's start for a WDM
image under WDMHOST (System process), or in `DriverEntry` for a native
driver. Use `MsgIrqInitializeForDriver(Host, DriverObject)` to enable
automatic ISA claims. `MsgIrqInitialize(Host)` suffices for a driver that
only borrows its own line or makes its own claims. See
[record 14](14-one-wdm-image.md) and
[record 05, section 2.1](05-extra-interrupt.md#21-interface).

1. **Vista or later** (WDM builds without `MSI4NT_NO_NATIVE`): native
   forwarding ([API](../../using/api.md), "Vista and later").
2. **An APIC-mode HAL** before Vista: the fake-IRQ path (below).
3. **Standard PC on class 4 with one processor**, with the WDM PIC
   path compiled in and the HAL/local-APIC checks passing: record 13's
   PIC-mode path. The legacy build's PIC path remains record 11's.
4. **Anything else** (a PIC-mode HAL outside those paths, or the mode cannot be told):
   `MSGIRQ_MODE_NONE`; every connect returns `MSGIRQ_STATUS_HAL_UNSUPPORTED`
   and the client uses INTx.

The full order, including Windows 98 and ME, `MSI4NT_NO_NATIVE` on Vista
and later, and routines a hosted build could not resolve, is
[design record 03](03-hosted-builds.md), section 4. The HAL-by-HAL mapping
is the [HAL matrix](../../msi-info/nt-hal-matrix.md).

On NT 3.1 to 4.0 an x86 WDM image may run under any WDM layer answering
the 2000-style names (rdc-winwdm's `WDMHOST.SYS` with record 0045).
WDM 1.10, version major 3 or 4 and the three resolved NT-family names
select class 4 ([12](12-hosted-older-nt.md), section 3.1). Its arrival
look guards every binding: a no-op on two processors cannot make work
run on the wrong processor, and an unreached request fails cleanly;
on one processor a no-op is correct. The PIC path also requires
`KeQueryActiveProcessors() == 1h` and the library's HAL/local-APIC reads.
WDMHOST needs record 0045, sections 3.1, 3.2 and 3.7 (no release yet);
an older host missing `KeGetCurrentProcessorNumber` is refused. The
legacy build works without any WDM layer. MSI only when the driver
asks through msi4nt's connect; no registry switch.

**Telling an APIC-mode HAL from a PIC-mode one** (roadmap Q6; designed,
verified per HAL in Phase 2). What the fake-IRQ path needs is a HAL that
receives the line through the IOAPIC and dispatches its vector through the
local APIC, so that a message carrying the same vector is dispatched the
same way. The probe decides from two facts, refusing whenever either is
inconclusive:

1. **The processor's local APIC is enabled.** CPUID exists (on x86 the
   `EFLAGS.ID` toggle) and leaf 1 reports a local APIC (`EDX` bit 9). On
   family 6 and later `IA32_APIC_BASE` bit 11 (global enable) is set and
   gives the base; on family 5 the base is the fixed `FEE00000h`
   ([MSI background](../../msi-info/background.md), "The local APIC"), and
   its x2APIC enable (bit 10) is clear: in x2APIC mode the page does not
   answer and IDs are not 8-bit, so such a processor is refused. The
   LAPIC page, mapped uncached, answers: the version register (`30h`) reads
   neither `00000000h` nor `FFFFFFFFh`, and the spurious-interrupt vector
   register (`0F0h`) has its software enable (bit 8) set. A processor
   without this is refused at `MsgIrqInitialize` (`MSGIRQ_MODE_NONE`).
   **A local APIC in x2APIC mode is refused the same way** (owner,
   2026-11-10): `IA32_APIC_BASE` bit 10 set means the registers are not
   memory mapped and a destination ID need not fit the message address's
   eight bits, so the mode is `MSGIRQ_MODE_NONE` and a connect returns
   `MSGIRQ_STATUS_HAL_UNSUPPORTED`. No Windows before Vista runs the
   LAPIC that way; the check is there for firmware that hands it over so.
2. **The line's vector is not a PIC-mode vector** (checked at each connect,
   before anything is written). A PIC-mode HAL gives the line of IRQ *n* the
   vector `PRIMARY_VECTOR_BASE + n`, which the DDK defines as `30h`, so its
   device vectors are `30h` to `3Fh`. An APIC-mode HAL hands out device
   vectors from its own pool, above the vectors of the software IRQLs
   (`DISPATCH_LEVEL` and below, priority class 4 and lower). The library
   therefore takes a line only when its IDT vector (section 2, step 1) is
   `50h` or above, and returns `MSGIRQ_STATUS_HAL_UNSUPPORTED` otherwise.

   **The vector and the IRQL must also agree** (built 2026-11-22;
   decided: owner, 2026-11-22: "Accept: check every connect (Recommended)", to the question "MSI4NT finding 5: a borrowed-line connect skips the vector/IRQL agreement check that claimed lines get (a bad pairing can hang). Built as a proposal: check every connect, refuse inconsistent pairs. All recorded pairs on every system agree, Server 2003 x64 included (not run with the change)."; the option read: "Refuse inconsistent pairs on every connect, every build."), as they must for a claimed line
   ([05](05-extra-interrupt.md), section 2.9, "A translation
   allocates"): on x86 the IRQL is the vector's priority class (its
   high four bits) less one, on amd64 the class. Until then a client's
   own line was checked only for an APIC-mode vector and an IRQL above
   `DISPATCH_LEVEL`. A HAL whose vector bands another driver has run
   over gave a PCI device's own line a pair that breaks the rule (XP,
   `193h` at IRQL 7, record 05, section 2.9), and an interrupt connected
   with such a pair is entered above the IRQL its driver synchronises
   at. The check is made at every fake-IRQ connect, a client's own line
   and a claimed one alike, in every build, before anything is
   allocated, connected or written, and refuses with
   `MSGIRQ_STATUS_HAL_UNSUPPORTED` (published detail: the vector); the
   client falls back to INTx. Every pair in the rig's expected files
   (`test/qemu/expected`, read 2026-11-22) agrees with it: on x86
   `81h` and `82h` at 7, `71h`, `72h`, `172h` and `173h` at 6, `51h` at
   4, `183h` at 7, `1B2h` at 10, and `B2h` at 10 on NT 4.0's `halapic`
   and `halmps`; on amd64 `161h` at 6, `171h` at 7, `1A1h` and `1A2h` at
   10, `1B2h` at 11; and Server 2003 x64's rows, which were not run with
   the check (their pairs `161h` at 6, `171h` at 7, `1A1h` and `1A2h` at
   10, all agreeing). Server 2003's x86 HALs were never run: on a HAL
   with another pairing every connect would be refused. Host tests:
   `TestRoute` in `test/host/test_core.c`, every vector and IRQL on
   both rules.

A PIC-mode HAL on a board that left the LAPIC enabled passes step 1 and is
refused by step 2. **Neither step depends on the number of processors**:
the ACPI Uniprocessor HAL (`halaacpi`) receives lines through the IOAPIC and
dispatches them through the local APIC exactly as the Multiprocessor one
(`halmacpi`) does, and the probe, the connect (whose CPU is the lowest of
the line's affinity, CPU 0 on a uniprocessor), the IDT confirmation and the
drain take it the same way. The [HAL matrix](../../msi-info/nt-hal-matrix.md)
lists both. The probe does **not** watch the Task Priority Register
change with IRQL: Server 2003's HALs raise IRQL lazily, recording it in
software and programming the TPR only when an interrupt arrives below the
current level, so a TPR read after `KeRaiseIrql` would misclassify them.
Nothing else in the design relies on eager TPR updates: the drain (section
2) needs only that a CPU running at `PASSIVE_LEVEL` has dispatched every
interrupt it had pending above that level, which holds whether the HAL
masks by TPR at once or defers and replays. The probe only reads the
LAPIC (and, on x86, one IDT gate at connect). On amd64 every HAL is APIC-mode and device vectors are at or above
`50h` as well ([03](03-hosted-builds.md), section 5).

## 2. The fake-IRQ path (APIC-mode HALs)

**Route decision (owner, 2026-11-28).** The own-line steps below apply
when the line is device-exclusive or the driver asserts it private.
Connect tries that line first. If it is absent, ineligible or safely
refused, connect uses the function's existing claim or automatically
claims ISA. `ISA_LINE` skips the own line and `NO_ISA` skips claims.
The library releases its own claims at safe teardown. Record 05,
sections 2.1 and 2.4, gives the flags and ownership, including on the
classic and eligible PIC-mode builds. The guest results below used
the earlier route policy.

**The IRQ borrowed is the client device's own INTx line** (owner,
2026-11-01). The PnP manager (or, on legacy NT, the HAL) has already
assigned it to the device, and a function with MSI enabled no longer asserts
INTx, so the line's vector is free for the device's MSI to use.

Connect:

1. Take the vector, IRQL, affinity and mode of that line from the client's
   `LineInterrupt` (owner, 2026-11-01): the translated interrupt resource on
   2000/XP, the client's own `HalGetInterruptVector` result on NT 4.0. No
   line supplied fails the connect with `MSGIRQ_STATUS_NO_VECTORS`.

   **The vector the message carries is the IDT vector, not the system
   vector.** The value a translated resource (or `HalGetInterruptVector`)
   gives, and `IoConnectInterrupt` takes, is the HAL's *system vector*. On
   an x86 MP HAL it is not the IDT vector: XP's `halmacpi` gave the `edu`
   test device system vector `183h` and dispatched it through IDT gate
   `83h` (observed 2026-11-10, design record 02's test driver). The
   library takes the IDT vector to be the system vector's low byte and, on
   x86, confirms it after the exclusive connect (step 4) by reading the
   IDT: the gate for that vector must lead into the interrupt object just
   connected, else the connect is undone and returns
   `MSGIRQ_STATUS_HAL_UNSUPPORTED` before any device write. On amd64 the
   kernel's gates do not lead into the object, so there is no such check.
   The x64 HAL hands out system vectors above `FFh` too: XP x64 SP2's gave
   ISA IRQ 3 system vector `1B2h`, and a message with data `B2h` reached
   the service routine connected to it (measured 2026-11-10, design record
   05, section 3.1). The library therefore takes the low byte on both
   architectures. **Measured** (roadmap Q15, 2026-11-21, in QEMU, three
   starts of each image; [build and test](../build-and-test.md), "The rows of Q3, Q15, Q16 and Q14"):
   on the x86 APIC-mode images of 2000 and XP (the four HALs of each,
   switched and installed) exactly one gate of the target processor's
   IDT led into the connection's interrupt object, the gate at the
   system vector's low byte, which was also the message's data, and the
   confirmation above passed: system vector `183h` and gate `83h` on
   XP's ACPI HALs, `172h` and `72h` on its MPS HALs; on 2000, whose
   system vectors are one byte there, `81h` on its ACPI HALs, `82h` on
   `halmps.dll` and on the switched `halapic.dll`, `72h` on the
   installed `halapic.dll`. One of the fourteen images did not connect:
   2000 installed on `halaacpi.dll` refused the exclusive connect on the
   device's own line, as it did in Phase 4, and that HAL is covered by
   the switched image. On XP x64 SP2 the system vector was `171h` (IRQL
   7) at each start, and the message whose data is its low byte, `71h`,
   reached the routine connected to it. On amd64 the mapping rests on
   those measurements and on each client's first message, not on a
   check at connect.
   Every check below on "the vector", and the message data, use the IDT
   vector.
2. Check the function is free: if the capability's MSI Enable (or MSI-X
   Enable) bit is already set, or this copy of the library holds any live
   connection on the function (section 2a, "Ownership"), return
   `MSGIRQ_STATUS_IN_USE` (section 3).
3. Accept the line only when its pin is private: its `ShareDisposition` is
   `CmResourceShareDeviceExclusive`, or the client passes
   `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE` (below, "The pin may be shared").
   Every other value - `CmResourceShareShared`,
   `CmResourceShareDriverExclusive` (exclusive to a driver, which may still
   share the pin among its own devices), `CmResourceShareUndetermined` and
   any reserved value - is refused with `MSGIRQ_STATUS_NO_VECTORS` before
   anything is written. Attach mode applies the same rule (section 2a).
   This stands until roadmap Q11 finds a way to prove a pin private. The
   client must not hold an INTx connection on the line while it asks for
   MSI: it connects INTx only as the fallback after a failed connect.
4. `IoConnectInterrupt` on that vector with `ShareVector = FALSE`, the
   library's own trampoline as the service routine, the client's `SpinLock`
   (or NULL) and the larger of its `SynchronizeIrql` and the line's IRQL,
   so the ISR runs under the lock and IRQL the client asked for. That is
   what
   establishes exclusivity: the call fails if another driver already holds
   an interrupt object on the vector, and no later shared connect can join
   it. A resource's share disposition only says whether sharing is
   permitted, which is why step 3 refuses it but step 4 does not rely on
   it. On failure the library re-reads the function's Enable bit: set now
   means another copy won a race for this function and the connect returns
   `MSGIRQ_STATUS_IN_USE`; still clear means the vector is taken by someone
   else and the connect returns `MSGIRQ_STATUS_NO_VECTORS`, this copy having
   written nothing. The re-read closes the window only partly: a racing
   copy may hold the vector and not yet have reached step 5. That race is
   the PnP-less misconfiguration of section 3, and it is still harmless to
   the loser's fallback, because the winner holds the vector exclusively,
   so the loser's shared INTx connect on the same line fails in
   `IoConnectInterrupt` and the loser fails its start. No INTx is ever
   enabled against a function whose MSI another copy has armed. Every
   allocation and mapping the connect needs (`Info`, the LAPIC page, an
   MSI-X table) is made before this step, so that no status before step 5
   can leave the device changed.
5. Program the device's MSI address register with the LAPIC ID of one CPU
   in the line's affinity (section 4), and the data register with the
   vector; then set MSI Enable. A function with MSI enabled does not assert
   INTx: that is PCI 2.2's rule and is what the design relies on. Where the
   device also implements the command register's Interrupt Disable bit (bit
   10, added in PCI 2.3; probed by writing it and reading it back), the
   library sets it as well, but a PCI 2.2 device without it is fully
   supported. Before the enable, the library checks the command register's
   Bus Master Enable bit (bit 2) and sets it if clear: a message is a memory
   write by the device, and a function without bus mastering sends none,
   even if it never does DMA. **The order** (owner, 2026-11-10): MSI (or
   MSI-X) Enable cleared; the address, and the upper address set to zero
   where the capability is 64-bit; the data; Interrupt Disable and Bus
   Master Enable; then MSI Enable; then the read-backs. The exact MSI/MSI-X
   programming sequence is [design record 04](04-msi-programming.md).

**The trampoline.** The HAL calls a two-argument `KSERVICE_ROUTINE`; the
library's trampoline gets the connection as its context and calls the
client's `(Interrupt, Context, MessageID)` routine with `MessageID` 0 and the
client's own context, returning its result. The `InterruptObject` the client
receives is the `KINTERRUPT` from step 4.

**The device's interrupt sources are quiet whenever the line changes
hands.** The client enables its device's interrupt causes only after a
connect has succeeded, and masks them before it calls `MsgIrqDisconnect`,
keeping them masked until its INTx fallback (if any) is connected - the same
rule `IoDisconnectInterrupt` imposes on any driver. A connect that fails
after step 4 has therefore never seen an enabled cause, and rolls back the
same way as a disconnect.

Disconnect, and every failure after step 4: keep Interrupt Disable set
(setting it again where the function has it, in case the bus driver cleared
it), clear MSI Enable, read Message Control back, drain,
`IoDisconnectInterrupt`, in that order. The order matters. The read-back cannot complete before the function's earlier message
writes have reached the host (a completion never passes a posted write from
the same function), so once it returns no new message can arrive. A message
the LAPIC has already accepted may still be pending in its IRR while the
target CPU runs at or above the line's IRQL, so the library then drains: it
runs at `PASSIVE_LEVEL` on the target CPU (section 4's single-CPU binding),
which that CPU reaches only after every pending interrupt of higher priority
has been dispatched - to the still-connected trampoline. Only then does the
interrupt object go, so no message lands on whoever connects the vector
next. What the drain rests on was measured on the APIC-mode images of
2000 and XP and on XP x64, each of the eight HALs among them (roadmap Q3,
2026-11-21, in QEMU, three starts each, the same images as the gate in
step 1; [build and test](../build-and-test.md), "The rows of Q3, Q15, Q16 and Q14"): a message sent
while the target processor's IRQL is at the line's, or at `HIGH_LEVEL`,
waits in the local APIC's request register, the routine not entered, for
the 20 ms it is held, and is delivered exactly once when IRQL drops, the
routine at the line's IRQL and the in-service bit clear after it, ten
times at each level in each start.

**Interrupt Disable stays set at teardown** (owner, 2026-11-10). An
earlier rule cleared it where the library had set it, so that a client
falling back to INTx after a disconnect found its line working. The owner's
order keeps it set: a released function that implements the bit then
asserts INTx neither while MSI is being turned off nor afterwards,
whatever its causes do, and the library never has to undo a bit it set
(for a function without the bit, what keeps INTx silent is the client's
masking of its causes before every disconnect, as before). The cost is the client's: one that
connects INTx after a successful disconnect clears the bit itself first
([API](../../using/api.md), "Rules for clients"). A connect that fails
before its first device write has not touched the bit. Attach mode, when
built, is the exception: there the port driver's line must work again
after a disarm, so its disarm clears the bit (section 2a).

In attach mode the library cannot drain at disarm, which may run at DIRQL.
A message accepted before the disarm reaches the port driver's ISR, still
connected, once the target CPU's IRQL drops - provided that happens before
the port driver disconnects. Whether that is guaranteed, including after a
failed disarm, and how to drain where it is not, is part of roadmap Q12;
attach mode is not called supported until Q12 settles it. The client may
connect INTx and unmask its device only when the read-back confirmed MSI
disabled: a connect that failed at step 5 returns `MSGIRQ_STATUS_CONFIG_ACCESS`
when it could not, and a disconnect returns it likewise, and in both cases
the client fails the device instead ([API](../../using/api.md), "Rules for
clients", "Which failures permit INTx fallback"). A connect that fails at
step 5 and confirms the disable rolls back fully and returns no `Info`;
one that cannot confirm it returns `MSGIRQ_STATUS_CONFIG_ACCESS` together
with `Info` for a connection that stays live, as below.

**A connection ends only once its MSI is proven off; otherwise it is
quarantined.** If the disable or its read-back fails (the function is
in D3, or not answering), the library does not disconnect: without the
read-back the drain proves nothing, and a message still in transit would
reach a vector with no interrupt object, or one the HAL has since given to
another device. `MsgIrqDisconnect` then returns
`MSGIRQ_STATUS_CONFIG_ACCESS` and changes nothing - the interrupt object
stays connected, `Info` stays valid and the client's causes stay masked -
and the client retries later. A single vendor ID read of `FFFFh` is
treated the same way: a configuration transaction that fails or times out
also returns all ones, so one such read proves neither that the function
is gone nor that its MSI is off.

**A function proven absent is released** (owner, 2026-11-10). A function
that is gone sends nothing more, and one that comes back - replugged, or
powered up again behind its port - comes out of reset with MSI Enable
clear, so it cannot send to the old vector either. What a removal leaves
open is messages posted before it that are still in the bridges between
the function and the processor; the owner takes the proof below, which
spans tens of milliseconds of reads through the same path, as covering
them, and the drain still covers whatever a LAPIC has accepted. So a client
may pass `MSGIRQ_DISCONNECT_ABSENT_OK` to `MsgIrqDisconnect` (the client's
permission, because only it knows that a removal is plausible: a surprise
removal, a tunnel that went down; it passes the flag only at a removal
Windows reported, never at a stop or a power transition). When the
function's vendor ID reads `FFFFh` - a function that answers with its real
vendor ID is present, and a disable of it that then fails leads to the
quarantine, never to the proof - the library then reads the function's first dword (vendor and device ID)
three times, 10 ms apart, through the connection's own configuration route
(the client's routine, where it gave one, which must reach the bus on every
call rather than answer all ones from what it believes). When **every** read succeeds
and returns `FFFFFFFFh`, the function counts as absent and its MSI as off:
the library drains and disconnects as after a confirmed disable, and
returns `MSGIRQ_STATUS_OK`. A failed read, or any value other than all
ones, proves nothing, and the call returns `MSGIRQ_STATUS_CONFIG_ACCESS`
as before. The pause is a timed wait on an event, at `PASSIVE_LEVEL`, so it
needs no import beyond the hosted set ([03](03-hosted-builds.md), section
2). The residual case the owner accepts is a function that is present but
reads all ones, successfully, three times over about 20 ms, at a removal
Windows reported, and later answers again with its MSI still enabled: it
would then send to a released vector. Nothing in configuration space can
tell that case from a removal; excluding it would need a platform signal
(a downstream port's presence detect or link state, or a reset the client
can prove), which the library does not have on these systems. The flag is not combined with
`MSGIRQ_DISCONNECT_QUARANTINE`. (An earlier draft's
`MSGIRQ_DISCONNECT_NO_HARDWARE`, value `1`, which released a vector on the
client's word alone, stays withdrawn and the value is never reused.)

**What the configuration routes return for a function that is gone**
(roadmap Q16, measured 2026-11-21 in QEMU; [build and test](../build-and-test.md), "The rows of Q3, Q15, Q16 and Q14").
A function was taken away by the emulator without Windows being asked
(behind a PCI Express port on `q35` for XP SP3 and XP x64 SP2, ejected
from the root bus of the i440FX machine for 2000 SP4), and Windows found
it missing when it enumerated the bus again and sent the surprise
removal and then the removal; three starts each:

- `IRP_MN_READ_CONFIG` to the top of the PDO's stack (the WDM default
  route, and the route of a client's own routine that sends it, as the
  test driver's and xHCI98's do), sent while the driver handles
  `IRP_MN_SURPRISE_REMOVAL`, **completes with success and four bytes of
  all ones** on the three systems. The proof holds there: the
  connection was released with `MSGIRQ_STATUS_OK`, and an exclusive
  connect of another routine on its vector succeeded afterwards.
- The same request sent at the `IRP_MN_REMOVE_DEVICE` that follows the
  surprise removal **fails**, `STATUS_NO_SUCH_DEVICE` (`C000000Eh`), with
  no bytes, on the three systems. A client that leaves its teardown to
  that removal proves nothing: the test driver's connection, ended there
  on purpose, was refused with `MSGIRQ_STATUS_CONFIG_ACCESS` twice and
  quarantined, its vector held. The proof belongs in the surprise
  removal's handler, which is where the [integration
  guide](../../using/integration.md) puts the teardown.
- `HalGetBusDataByOffset` with the function's bus and slot returns **two
  bytes**, `FFFFh`, for a read of four, at both requests: the HAL's
  answer for an empty slot. The legacy route takes a read as done only
  when every byte asked for was read (section 5), so on it the proof's
  reads of the first dword fail and a gone function is quarantined,
  never released. The legacy build is for NT 4.0, whose HAL was not
  run; on 2000 and XP that route is no build's. **A known limit of the
  legacy route, left open** (owner, 2026-11-21: "Decide inside Phase
  5", asked what the legacy route should do, given that it can never
  prove absence on such a read and so always quarantines): what it
  should do instead is decided within Phase 5, once the NT 4.0 attempt
  shows whether the route works at all; until then a removed function
  on that route is quarantined, as above.

A function that only stops answering was produced too (XP and XP x64:
the emulator kept the device behind its port without power, reading all
ones, and Windows then disabled it, a removal of a device that no longer
answered, with no surprise removal before it): `IRP_MN_READ_CONFIG` at
that removal also completed with all ones, and the connection was
released. That is the residual case above, which configuration space
cannot tell from a removal; in the emulator such a device comes back from
reset, with its MSI off. Not shown: a function that answers again with
its MSI still enabled, a removal on 2000 behind a PCI Express port (2000
has no APIC-mode image with ACPI on `q35`, and on its MPS HALs there it
left the port unstarted, Code 12), and a real device (roadmap Q16 keeps
the bench).

**Absent only** (`MSGIRQ_DISCONNECT_ABSENT_ONLY`, `0x8`; owner,
2026-11-13). With `ABSENT_OK`, a function that answers is disabled as at
any disconnect: Interrupt Disable set where it has the bit, then MSI or
MSI-X Enable cleared. That is safe only for a client that made the
function quiet first (its causes masked). A client that cannot - its
removal path runs with the device in an unknown state, or the function
has no Interrupt Disable bit, so that clearing the Enable hands any
pending cause to INTx, which on a shared line another driver then sees as
its interrupt - asks for absence and nothing else: with `ABSENT_ONLY` the
library reads the vendor ID and, only when it reads `FFFFh`, runs the
same absence proof as `ABSENT_OK` (three reads of the first dword, 10 ms
apart, every one succeeding and all ones). Proven absent, the connection
is released exactly as with `ABSENT_OK` and the call returns
`MSGIRQ_STATUS_OK`. Otherwise - the function answered with a real vendor
ID, a read failed, or the proof did not hold - the call **writes nothing
to the function** (it made configuration reads only), leaves the
connection live and `Info` valid, and returns
`MSGIRQ_STATUS_CONFIG_ACCESS`, the status by which every client already
knows that a disconnect did not happen. The flag is not combined with
`ABSENT_OK` or `QUARANTINE`, and like `ABSENT_OK` it is passed only at a
removal Windows reported (surprise removal, remove): the absence proof's
accepted risk (above) is the owner's for a reported removal only. It and
the quarantine that may follow it are the disconnects a client may call
**without** having masked its causes first (the rule for every other
disconnect, [API](../../using/api.md), "Rules for clients"): it writes
nothing unless the function is proven gone, and the quarantine writes
nothing to the function and stops the calls to the client's routine. The client's teardown with it: `MsgIrqDisconnect(Info,
ABSENT_ONLY)`; on `CONFIG_ACCESS` the connection, its routine and its
context stay as they are, and the client may retry, and at its final
teardown quarantines (`MSGIRQ_DISCONNECT_QUARANTINE`, which writes
nothing either) and keeps its image loaded. The flag is for the
fake-IRQ path: on a native connection (Vista and later, where
`IoDisconnectInterruptEx` lets Windows disable the function) it is
refused with `MSGIRQ_STATUS_UNSUPPORTED` before anything is disconnected,
`Info` still valid, and the history notes a REFUSED. The history notes
the outcome on the fake-IRQ path (record 08, kind 128, `ABSENT_ONLY`: 0
proven absent and released, 1 the function answered, 2 a read failed, 3
the proof did not hold), after the call's DISCONNECT. Existing callers,
and `ABSENT_OK`, are unchanged.

Making the function quiet for now is **not** enough to release its vector.
Clearing Bus Master Enable or putting the function in D3 stops it sending
today, but neither clears its MSI capability: the next owner of the
function (this driver started again, another driver after a rebind, or a
D3hot function returned to D0 with its configuration kept) may restore bus
mastering and its causes, and a message would then go to the old vector.
So a function that is present and whose Enable could not be confirmed
clear is never released; it is quarantined (below). A client may still
clear Bus Master Enable first, so that the function sends nothing in the
meantime.

**A device whose MSI cannot be proven off is quarantined, never
released.** When the function is present but its Enable cannot be
confirmed clear at the client's final teardown, nothing proves it will not
send another message to this vector, now or under a later owner, so the
vector must not be freed: a message on a released vector would reach
whatever the HAL gives that vector to next. The quarantine keeps the vector
held by an interrupt object that claims anything arriving on it, so even a
later owner that re-enables the function's bus mastering sends only to the
quarantined trampoline (and that owner's own INTx connect on the line
fails, which is visible, not silent).
 The client then calls
`MsgIrqDisconnect(Info, MSGIRQ_DISCONNECT_QUARANTINE)`, which writes
nothing to the device and:

- switches the trampoline, atomically, to claim every interrupt on the
  vector (return `TRUE`) without calling the client's ISR, and then
  synchronises with the interrupt object (`KeSynchronizeExecution`), so
  that once the call returns no ISR of the client's is running or will run
  and its context and routine are no longer referenced;
- keeps the interrupt object connected, the vector held exclusively, and
  the library's own small record (the trampoline's context, allocated with
  the connection) and any MSI-X table mapping alive for the rest of the
  boot. The interrupt object still takes the spin lock it was connected
  with on every dispatch, so a client-supplied `SpinLock` must stay valid
  for the rest of the boot too; with a NULL `SpinLock` the lock is the
  kernel's own, inside the interrupt object;
- frees the rest of `Info` and returns `MSGIRQ_STATUS_OK`.

The trampoline is code in the client's image, so a client that quarantined
a connection keeps its image loaded for the rest of the boot: a legacy
driver registers no `DriverUnload` and, if the quarantine happens inside
`DriverEntry`, returns success from it anyway (with the device left
disabled), since an image whose `DriverEntry` fails is unloaded; a WDM
driver, which connects only from its PnP routines, sets its
`DriverObject->DriverUnload` to NULL before it deletes its last device
object, since the I/O manager does not unload a driver that has no unload
routine. **Verified** (roadmap Q14, 2026-11-21, in QEMU on 2000 SP4, XP SP3
and XP x64 SP2, three starts each; [build and test](../build-and-test.md), "The rows of Q3, Q15, Q16 and Q14"): a WDM
driver that quarantined its connection at a removal and set
`DriverUnload` to NULL before deleting its last device object stayed
loaded (a thread of its image ran five seconds after that deletion, and
the service controller reported its service running), and the vector
stayed held: an exclusive connect of another routine on it failed, before
and after the last device object went. **A driver that cannot set
`DriverUnload` to NULL** keeps its image by a device object of its own,
created at the quarantine and never deleted: with that object and its
unload routine left in place the driver stayed loaded, its unload routine
was not called, and the vector stayed held, on the same three systems. A
driver whose unload routine is set and that keeps no object is unloaded
at its last device's removal (the removal rows whose connection was
released). It records the event. The
vector stays out of use until restart, which is the price of never
delivering a stray message to another driver.
In attach mode the port
driver's object holds the vector and the library has no trampoline to keep,
so a failed disarm on a device that cannot be silenced has no safe ending

the library can provide; that is part of roadmap Q12, and one reason attach
mode is not yet supported.


A connect that failed with `MSGIRQ_STATUS_IN_USE` (step 2) has changed
nothing. Either the function's MSI belongs to another connection and stays
enabled, so the device will not assert INTx, or this driver's own copy of
the library already holds a live connection on the function, in either
mode and whatever the Enable bit says (section 2a, "Ownership"), so the
function is spoken for. In both cases the client must not connect INTx and treats the status as a
configuration error, not as a fallback case.

The IOAPIC input for the line stays as the HAL programmed it; the library
never touches the IOAPIC. With the device's INTx silent, that pin never
asserts. The library connects with the interrupt mode the client passes in
`LineInterrupt`; a WDM client passes the translated resource's,
level-sensitive on every row run. **Decided** (owner, 2026-11-21: "Keep
the reported mode, as now"; the mode question of roadmap Q3): the
library keeps connecting with the mode Windows reports for the device's
line, and the connect path is not changed; `Latched` is recorded as
working too. Both were
**measured** (2026-11-21, in QEMU, on the same images as the drain above,
three starts each), a connect with `Latched` in place of the
level-sensitive mode took 100 of 100 messages and disconnected as the
other does; with the level-sensitive connect the message was accepted by
the target's local APIC as an edge (its trigger-mode bit clear, so its
EOI goes to no I/O APIC); and the idle pin and the message did not
interfere through the connect, a thousand messages, the disconnect and
twenty connect cycles. Across a resume that was first seen on XP and XP
x64 only, with the samples' driver (Phase 4's hibernation rows); on
2000 it was seen on 2026-11-21, with the samples' driver too (a
hibernation on `halmacpi.dll`, the round after the wake passing and a
connection kept across it and re-armed delivering every trigger;
[design record 02](02-sample-drivers.md), sections 6.1 and 6.3).

**The pin may be shared.** On 2000/XP ACPI HALs, and on QEMU `q35`
(the ICH9 routes the slots' INTx lines onto its eight PIRQs), one IOAPIC pin
and vector commonly serve several devices, and a PCI device's interrupt
resource says `CmResourceShareShared` whether or not another device is on
its pin. Step 4's exclusive connect has two effects on a pin that really is
shared, which the fallback path does not repair: if the library connects
first, every later driver's connect on that vector fails and its device
does not start; and if another device asserts the level-sensitive line
while the library holds the vector, the HAL dispatches the trampoline, the
client's ISR declines it, the HAL EOIs, and the still-asserted line
re-fires without end. The exclusive connect proves only that no interrupt
object holds the vector now, not that the pin is physically private.

So a shared disposition is refused unless the client passes
`MSGIRQ_CONNECT_FLAG_PIN_PRIVATE`. The flag is the client's assertion, not
a proof: it means the client (or the person who configured it, through a
setting that is off by default) has established that no other device is
wired to the pin, and accepts both effects above if that is wrong. Since
the resource of a PnP PCI device on 2000/XP is normally marked shared, a
WDM client gets MSI on this path only with the flag. How a driver could
prove a pin private, and so drop the assertion, is roadmap Q11.

MSI bypasses the IOAPIC and lands in the IDT; the HAL dispatches and EOIs,
so on this path the library issues **no** EOI of its own.

**One borrowed IRQ per message.** A device has one INTx line to lend, so it
gets **one message** on this path, whatever `MessagesWanted` asks for. More
messages would need another source of exclusive vectors, which this design
does not have; the API is shaped so that a client written for one message
takes more when they exist ([architecture](../architecture.md), "What
clients own"). With MSI-X and one message the library programs table entry
0 and masks the rest, and the client routes every queue to entry 0
([design record 04](04-msi-programming.md), section 3).

**The roll-back and the EOI, read** (design, 2026-11-22; the two
items of roadmap Q3 that Phase 2 still lacked, which the owner chose to
have read in QEMU before the phase closes: "Read the two Q3 items in
QEMU, then close", 2026-11-22). Two legs of the test driver, built into
its hosted image only (`msgtestq.sys`, `MSGTEST_Q3_LEGS`; the hosted build
because there the pool and the configuration access are the driver's
own and can be made to fail), run at the device's start, after the
usual legs, on each APIC-mode HAL of 2000 and XP and on XP x64, one
processor each (the `-q3` rows of `test/qemu/images.ini`; [build and
test](../build-and-test.md), "The rows of Q3, Q15, Q16 and Q14").

*The roll-back.* A connect is made to fail at each point at which the
library can fail it, one point per attempt, and the state the
connect may touch is read before the attempt and after it, on the
line's lowest processor: the IDT gate of the line's vector, the
function's MSI capability (its first 24 bytes) and command register,
the library's mode, whether the library still lists the function, the
number of blocks of the client's pool it holds, and the vector's
request and in-service bits in the local APIC. The points are: (1) each
allocation of the connect in turn, the client's allocation routine
answering NULL once (status `NO_MEMORY`); (2) each configuration access
of the connect in turn, the client's routine failing that one access,
until a connect is made with none failing (whatever status results; a
connect that succeeds without what the failed access would have told it
must then deliver ten messages and disconnect); (3) the kernel's
connect, the line being held by an exclusive connect of the driver's
own (status `NO_VECTORS`, and the device's INTx must still reach that
connection, ten of ten); (4) on x86, the IDT confirmation of step 4,
made to fail by a test hook of the header (`MSI4NT_TEST_IDT_REJECT`,
test builds only), as for a gate that leads elsewhere (status
`HAL_UNSUPPORTED`; amd64 has no such confirmation and no such point).
After a failed attempt everything read must be as before, with two
allowances that follow from rules above: Interrupt Disable may be left
set (the teardown's rule: a failure after the first device write rolls
back as a disconnect does, and a disconnect keeps the bit set), and the
address and data registers may have been written (with MSI Enable
clear they mean nothing); both are counted and reported, not hidden.
At points (3) and (4), which come before any device write, neither is
allowed. The leg ends with INTx on the line (a hundred of a hundred)
and a connection with its hundred messages, so that nothing the
failures left behind stands in the way of the next owner.

*Exactly one EOI.* The local APIC's EOI register cannot be read, so a
guest cannot count EOIs; what the guest can see, it checks: in the
routine the message's vector is in service, and after the routine it
is not (which shows that an EOI was not missing, not that it was not
doubled). The count is the emulator's: the script that runs the guest
switches three of the emulator's trace events of the local APIC on
(deliveries, local deliveries, register writes, among them the EOI
register at offset `B0h` and the interrupt command register) between
the leg's two marks on the debug console, and after the run counts the
EOI writes between one delivery of the message's vector and the next.
For that the leg sends its thousand messages one at a time, each
awaited, with its thread bound to the target processor at
`DISPATCH_LEVEL`, so that no software interrupt is serviced between two
messages, and the routine queues no DPC while the leg runs; an
interval that holds another interrupt (or follows one) is set aside,
since that interrupt's own EOI is in it. The reading passes when every
message was delivered once, at least half the intervals are free of
other interrupts, and every free interval holds exactly one EOI write.
One processor, so that every EOI write in the trace is the target's.

The expected files are made once from a run and matched by two more
(section 2's other rows were read on three starts each); they hold the
verdicts and the script's block, not the counts, which vary from run
to run and are kept beside each run.

**Read** (2026-11-22, in QEMU 11.1.2 with TCG, one processor; the nine
`-q3` rows, three runs each, the first making the expected file and the
other two compared with it; [build and test](../build-and-test.md),
"The `-q3` rows"). On XP SP3 on `halmacpi.dll` (switched) and on
`halaacpi.dll`, `halmps.dll` and `halapic.dll` (installed), on 2000 SP4
on `halmacpi.dll` (switched) and on `halaacpi.dll` (installed, started
without its adapter), `halmps.dll` and `halapic.dll` (installed), and on
XP x64 SP2, every verdict of both legs passed in every run.

- *The roll-back*, the same on every image and in every run: a connect
  makes two allocations of the client's pool, and either failing
  failed it with `MSGIRQ_STATUS_NO_MEMORY`; it makes 24 configuration
  accesses, and a failure of any one of them failed it with
  `MSGIRQ_STATUS_CONFIG_ACCESS`, no connect going on without the
  access; the line held by the driver's own exclusive connect failed
  it with `MSGIRQ_STATUS_NO_VECTORS`, and the device's INTx reached that
  connection ten times of ten; on x86 the IDT confirmation made to fail
  failed it with `MSGIRQ_STATUS_HAL_UNSUPPORTED`. After each of those
  attempts the IDT gate, the MSI capability with MSI Enable clear, the
  command register, the library's mode and list, its blocks of the
  pool and the vector's request and in-service bits were as before,
  but for one allowance: the failures from the eleventh access on, which
  come after the library has set Interrupt Disable, left it set (14 of
  the 24), as the teardown's rule has it; the earlier failures, the
  kernel's connect and the IDT confirmation left it as it was. Then INTx
  on the line took 100 of 100, and a connection 100 messages of 100. The
  address and data registers held what the leg's earlier connects had
  written, the values a connect writes, so a write of them in an attempt
  could not show; with MSI Enable clear they do not matter.
- *Exactly one EOI*: each of the thousand messages was delivered once,
  the routine entered once for it with the vector in service and the
  vector no longer in service after it. In the emulator's trace the
  vector (83h on XP's ACPI HALs, 72h on its MPS HALs and on 2000's
  installed `halapic.dll`, 81h on 2000's ACPI HALs, 82h on its
  `halmps.dll`, 71h on XP x64) was delivered once for each message, and
  of the 999 intervals between two deliveries 926 to 998 in each run read had
  no other interrupt in them or in the one before; each of those held
  exactly one EOI write, in every run on every image: no interval with
  none, none with two. On the fake-IRQ path the one EOI is the HAL's,
  as section 2 says, and the library adds none.

In one of XP x64's compared runs the emulator's trace was switched off
late, 25 seconds after it was switched on where the other runs took 12,
by which time the leg's next hundred messages (after its second mark)
had reached the trace: 1,100 deliveries, each interval free of other
interrupts again holding one EOI write. The script now counts the
leg's own messages, the first as many deliveries as it sent, and names
the later ones in `apictrace.txt` (`m4nqemu.py`); a delivery beyond the
messages during the leg would have entered the routine twice, which
the driver's own verdict catches. With that change two more compared
runs on XP x64 matched.

**Q3 is answered** with these readings: its mode is decided, the idle
pin, the held message and the drain are measured above, and the
roll-back and the single EOI are read on each APIC-mode HAL of 2000 and
XP and on XP x64. Not read: more than one processor (the trace does not
tell the processors' EOI writes apart), MSI-X (the `edu` device has MSI
only), a failure inside a disconnect, the claimed ISA interrupt's
connect, NT 4.0 (Phase 5), and a real machine.

## 2a. Attach mode: a client without an interrupt object of its own

**Reserved; unsupported in this release** (owner, 2026-11-16). The first
release closes on connect mode: the flag, `MsgIrqArm` and `MsgIrqDisarm`
keep their value and declarations and return `MSGIRQ_STATUS_UNSUPPORTED`,
and this section is a provisional design, outside the supported
contract, until attach mode is taken up (roadmap Phase 13, after a first
release, sooner if a miniport client appears). Its open parts are
roadmap Q12; settling them may change the calls and the parameter block
described here.

A miniport under a port driver (SCSIport on 2000/XP, Storport on 2003, NDIS)
never calls `IoConnectInterrupt`: the port driver connects the line and
calls the miniport's interrupt callback from its own ISR. Such a client
cannot use the connect above, but delivery does not need the library's own
interrupt object. A message programmed with the vector and target CPU of the
line the port driver connected lands in the same IDT slot, the kernel
dispatches that vector's interrupt object, the port driver's ISR calls the
miniport, and the HAL EOIs once.

**The pin must be private in fact.** That is a stronger requirement than
in connect mode, not a weaker one. On a shared level-sensitive vector the
kernel's chained dispatch stops at the first ISR that returns `TRUE`. If a
foreign device's INTx and this device's message become pending together
(both set the same LAPIC IRR bit while the vector is masked), one dispatch
serves both; when the foreign ISR claims it the chain ends, and the message
device, which asserts no level, is never serviced. Exclusivity in connect
mode rules this out; attach mode cannot have it, so attach mode is allowed
only when no other interrupt object will ever share the vector: the
resource's disposition is `CmResourceShareDeviceExclusive`, or the client
proves the pin private by another means roadmap Q11 may admit. Every other
value - `CmResourceShareShared`, `CmResourceShareDriverExclusive` (exclusive
to a driver, not to a device), `CmResourceShareUndetermined` and any
reserved value - is refused in attach mode. The share
disposition the port driver used for its own connect is immaterial; what
matters is that nothing else ever joins the chain.

In **attach mode** (`MSGIRQ_CONNECT_FLAG_ATTACH`) the connect is split in
two, because a storage miniport may touch configuration space only in its
discovery callback, before the port driver connects the interrupt, and its
later callbacks run at DIRQL:

1. **Prepare** (`MsgIrqConnect` with the flag; `PASSIVE_LEVEL`, from the
   miniport's discovery callback such as `HwScsiFindAdapter`, where
   configuration access is allowed). The client supplies `LineInterrupt`
   (vector, IRQL, affinity, mode, share disposition) and no
   `MessageServiceRoutine`; `SpinLock` and `SynchronizeIrql` must be 0, since
   the library cannot impose them on a port-owned object. Steps 2 and 3 of
   the connect apply; step 4 is skipped; step 5 applies **without either
   enable**: Bus Master Enable, address and data for one CPU of the affinity
   (section 4) and the MSI-X entry are written, MSI Enable stays clear and
   the command register's Interrupt Disable bit is **not** set. The device
   therefore keeps asserting INTx exactly as before, so the port driver's
   connect still finds a working line. The connection is now **prepared**.
2. **Arm** (`MsgIrqArm(Info)`; any IRQL up to DIRQL, from the first callback
   that runs after the port driver has connected, such as `HwInitialize`,
   with the device's causes still masked). Two configuration writes: MSI or
   MSI-X Enable, then Interrupt Disable where the device has it, each read
   back. The function now asserts no INTx and delivers messages; the client
   unmasks its causes only after Arm has returned `MSGIRQ_STATUS_OK`. The
   connection is **armed**. **If any write or read-back fails** the call
   returns `MSGIRQ_STATUS_CONFIG_ACCESS` and the connection is treated as
   armed, the conservative state, since Enable may have taken effect: the
   client keeps its causes masked and calls `MsgIrqDisarm`, whose success
   returns the connection to prepared (then retry or release) and whose
   failure follows the failed-disarm escape in step 3. Whether configuration
   space can be written at DIRQL on every target is part of Q12: the PDO's
   IRP route cannot be used there (section 5), so attach mode needs
   `HalSetBusData` or a client routine that works at DIRQL
   ([03](03-hosted-builds.md), section 3).
3. **Disarm** (`MsgIrqDisarm(Info)`; any IRQL; causes masked first): clears
   Interrupt Disable, clears Enable, reads both back; INTx is live again
   and the connection is back to prepared. The client disarms before the
   port driver disconnects the line, from a callback that is guaranteed to
   run before that (`HwAdapterControl` stop and remove on SCSIport; Q12
   names them per port driver), and before the device leaves D0. **If the
   read-back fails** (`MSGIRQ_STATUS_CONFIG_ACCESS`) the connection stays
   armed as far as the library knows, and MSI may still be enabled: the
   client retries, with its causes masked. If it keeps failing there is
   **no safe ending yet**: the port driver's object holds the vector and
   will release it when the port driver disconnects, the library has no
   object of its own to quarantine with, and clearing Bus Master Enable or
   entering D3 is not enough (section 2). Finding one - for example a
   library-owned interrupt object that takes the vector over after the port
   driver's disconnect - is part of Q12, and attach mode is not supported
   until it is; the drain is Q12 (b3).
4. **Resume.** `MsgIrqReArm` in attach mode is the passive restoration of a
   prepared connection: it rewrites Bus Master Enable, address, data and the
   MSI-X entry and leaves both enables as they were before the power
   transition, which is clear, since the client disarmed before D3. The
   client then arms again from the callback that follows the port driver's
   own reconnect. If the port driver comes back with a different line
   (vector, CPU), the cached routing is stale: the client releases and
   prepares again with the new `LineInterrupt`; `MsgIrqReArm` never changes
   the vector it was prepared with.
5. **Release** (`MsgIrqDisconnect(Info, Flags)`), from the prepared state:
   the device-side half of the normal teardown with nothing to disconnect
   (an armed connection is disarmed first, by the same call).

**Ownership of a prepared function.** A prepared or disarmed connection has
MSI Enable clear and no interrupt object, so neither of section 3's two
marks of ownership is visible. Within one driver the library therefore
keeps **every live connection's** PCI function in a list of its own (per
copy, so still nothing shared between drivers), from a successful connect
or prepare until the disconnect that consumes its `Info`, whatever the mode
and whatever the Enable bit says at the moment (a connect-mode connection
whose re-arm failed may have Enable clear and still be live). Any connect
or prepare on a listed function returns `MSGIRQ_STATUS_IN_USE`. Across drivers the
prerequisite is the one PnP already enforces and section 3 states: one
function, one driver. Two copies of the library in two drivers preparing
the same function is the misconfiguration, not a case the library detects.

**State machine.** released -> prepared (`MsgIrqConnect`) -> armed
(`MsgIrqArm`) -> prepared (`MsgIrqDisarm`) -> released (`MsgIrqDisconnect`
from either state). `MsgIrqReArm` is valid only in the prepared state and
leaves it prepared; on an armed connection it returns
`MSGIRQ_STATUS_INVALID_PARAMETER`, since the client must have disarmed
before the device left D0. The client
serialises all five calls on one connection with each other; `MsgIrqArm`
and `MsgIrqDisarm` may be called at DIRQL, so the serialisation is the
client's and is typically the port driver's own synchronisation.

`Info->MessageInfo[0].InterruptObject` is NULL and `UnifiedIrql` is 0:
synchronisation and its IRQL are the port driver's
(`ScsiPortNotification`, `StorPortSynchronizeAccess`,
`NdisMSynchronizeWithInterrupt`), and the library does not know the IRQL the
port driver's object was connected at. Where a miniport receives only the
bus-relative interrupt level from its port driver, `MsgIrqTranslateLine`
wraps `HalGetInterruptVector` to produce `LineInterrupt`; whether that
reproduces the vector and target CPU the port driver actually connected is
roadmap Q12. On Vista and later attach mode returns
`MSGIRQ_STATUS_UNSUPPORTED`: the port drivers there take MSI natively.

## 3. One connection per PCI function, without a shared registry

Nothing shared between drivers keeps a list of connections, and nothing
needs to:

- **The device itself records ownership.** A function whose MSI or MSI-X
  Enable bit is set is owned; connect step 2 refuses it with
  `MSGIRQ_STATUS_IN_USE`. This works across drivers and across library
  versions, because every copy reads the same bit.
- **The vector is exclusive.** Step 4's `ShareVector = FALSE` connect fails
  for any second taker of the same line.
- Within one driver, the library serialises its own connect and disconnect
  calls, so the check-then-set in steps 2-5 cannot race with itself. Two
  drivers driving the same PCI function is already a configuration error
  that PnP prevents; should two copies nevertheless race on one function
  (a legacy NT driver pair with no PnP), the Enable bit is not an atomic
  lock, but step 4's exclusive connect of the same line is: only one of
  them reaches step 5. The other has written nothing; it reports
  `MSGIRQ_STATUS_IN_USE` if the winner has already set Enable, else
  `MSGIRQ_STATUS_NO_VECTORS`, and in the latter case its INTx fallback
  fails too, on the same exclusively held vector (step 4). Either way the
  loser never drives INTx against an MSI-armed function.
- Everything else is the client's to serialise: `MsgIrqReArm` and
  `MsgIrqDisconnect` on one connection never run concurrently with each
  other, and `MsgIrqReArm` runs with the device's causes masked, since it
  rewrites the capability while the vector is live. The ISR and
  `KeSynchronizeExecution` may run throughout; they use the `KINTERRUPT`,
  which the library does not touch between connect and disconnect. A failed
  re-arm leaves the connection in place with MSI possibly unarmed; the
  client retries or disconnects, and never unmasks until a re-arm has
  succeeded.

A firmware or earlier boot stage that left MSI Enable set makes a function
look owned; the library refuses it and leaves clearing it to a client that
knows it is the function's only driver
([design record 04](04-msi-programming.md), section 5).

## 4. LAPIC ID and affinity

The LAPIC ID is read from the ID register (base + `20h`, bits 31:24) on the
CPU the vector is bound to, not parsed out of ACPI or MP tables, not taken
from CPUID leaf 1 (`EBX` bits 31:24 give the *initial* APIC ID, which
firmware or a HAL may have changed since), and never the Windows processor
number, which is only an index into the affinity mask and need not equal
the APIC ID. The message carries it with fixed delivery, physical
destination mode and no redirection hint, so exactly that one CPU
receives it ([MSI background](../../msi-info/background.md), "Message
address and data"); `Info->MessageInfo[0].Affinity` is that CPU's single
bit. The base
comes from `IA32_APIC_BASE`; `FEE00000h` is only its default
([MSI background](../../msi-info/background.md), "The local APIC"). Reading
it means running on that one CPU: `KeSetSystemAffinityThread` with a
single-bit mask (the chosen CPU, never the whole line affinity, which would
let the thread land on any of them), then the read through a `MmMapIoSpace`
mapping of the LAPIC page. The library never writes the LAPIC. The same
binding runs the disconnect's drain (section 2) and the IDT confirmation.

**Which thread is bound** (owner, 2026-11-17): a thread of the library's
own, never the caller's. Section 11 is the design: the thread is made by
`MsgIrqInitialize` and joined by `MsgIrqUninitialize`, the three
operations are requests to it, the caller's affinity is not touched, and
the thread, being the library's, is never reverted. A hosted build takes
the routines from the client's resolver ([03](03-hosted-builds.md),
section 2); without them the fake-IRQ path is unavailable.

**The option of the build**, `MSI4NT_CALLER_AFFINITY` (section 11.7), is
the method this section had until then: the calling thread is bound,
and `KeRevertToUserAffinityThread` follows on every exit, success or
failure. Those two routines neither nest nor restore a system affinity
that was in force: the revert returns the thread to its user affinity.
So in that build `MsgIrqConnect`, `MsgIrqReArm` and `MsgIrqDisconnect`,
and `MsgIrqIsaClaim` when it makes its listen (section 11.7), are
called from a thread on which no system-affinity override is in
force ([API](../../using/api.md), "Rules for clients").

On a Pentium (family 5), whose local APIC has a fixed base at `FEE00000h`
and no `IA32_APIC_BASE` MSR, the library uses that fixed base and reads no
MSR; it reads `IA32_APIC_BASE` only on family 6 and later
([MSI background](../../msi-info/background.md), "The local APIC").

On an MP HAL the kernel installs the vector on every CPU in the line's
affinity, so the line is not bound to a single CPU: the library picks the
lowest-numbered CPU in that mask, reads its LAPIC ID there, and the message
is pinned to it. Whether an MP HAL (`halmacpi`) ever rebalances the line to another CPU,
and if so how the library notices and re-targets the MSI address register,
is the question recorded in section 6 (roadmap Q2).

## 5. PCI configuration access

The library reads and writes the capability through configuration space,
by one route per connection (roadmap Q7, settled here):

- **The client's routines**, when it passes a `MSGIRQ_CONFIG_ACCESS`
  ([03](03-hosted-builds.md), section 3). Required in a hosted build.
- **WDM default**: `IRP_MN_READ_CONFIG` / `IRP_MN_WRITE_CONFIG` with
  `PCI_WHICHSPACE_CONFIG`, sent synchronously at `PASSIVE_LEVEL` to the top
  of the PDO's device stack (`IoGetAttachedDeviceReference`), the route the
  DDK documents for a function driver. The client's own dispatch routine
  passes the IRP down like any PnP request it does not handle.
- **Legacy default** (`MSI4NT_CLASSIC_NT`, no PDO): `HalGetBusData` /
  `HalSetBusData` on `PCIConfiguration` with the client's bus and slot.

Attach mode's DIRQL writes are the exception: Q12. MSI-X tables live in a
BAR and are reached with `MmMapIoSpace` ([04](04-msi-programming.md),
section 3).


## 6. Resume

**Q2.** Can interrupt rebalancing on `halmacpi` with two or more
processors change the vector or its destination, and what should the
library do after sleep? The answer follows.

> maintainers: "Keep the guarded policy for vectors after CPU sleep, and record an S3 comparison."

The re-arm checks below stand. The two-processor soaks saw a stable vector and
LAPIC ID 0 during the runs ([02](02-sample-drivers.md), section 6.4, and
[results](../../RESULTS.md)). The [S3 comparison](../../../test/qemu/s3.md)
was unobtainable on the tested emulator. WHPX failed during firmware
wake. TCG reported a wake, but the sample trace ended at device D3
with no S0 or D0 request or re-arm before the run limit. Whether the
HAL rebalances the route after standby remains unmeasured. The
comparison needs a two-processor XP SP3 system on `halmacpi.dll`,
a suitable MSI test device and a working S3 resume on hardware or
under emulation.

**The client's `MsgIrqReArm`, called from its own D0 path, is the only
re-arm** (owner, 2026-11-01). A system-resume notice does not mean each
device is configurable yet, and only the client sees its device's D0
transitions, so the library does no automatic re-arm and takes no
power-management role. `MsgIrqReArm` re-writes that connection's capability
registers and command bits and re-reads the target LAPIC ID; it is
idempotent. On the way to D0 `pci.sys` restores the command register from
its cache, which can clear Interrupt Disable, while the function's MSI
capability may have reset to zero; the re-arm writes everything in the
connect's order (MSI Enable cleared; address, upper address zero, data;
Interrupt Disable and Bus Master Enable; MSI Enable) and reads it all back
([04](04-msi-programming.md), section 6). NT 4.0
has no S3, and hibernation/resume there is a non-goal.

**The route at a re-arm** (built 2026-11-22; decided: owner, 2026-11-22: "Accept as built (Recommended)", to the question "MSI4NT finding 4: re-arm after sleep does not re-check that the interrupt still routes to our connection (no known HAL changes it). Built as a proposal: before re-arming, re-translate the claimed line and, on x86, re-read the interrupt gate; if the route no longer holds, nothing is armed and re-arm fails (HAL_UNSUPPORTED), the version number unchanged."; the option read: "Both checks on x86, the line re-translation only on amd64; fails safe; costs one bound request per re-arm."; the answer settles the version and the status as built: `MSI4NT_VERSION` unchanged, `MSGIRQ_STATUS_HAL_UNSUPPORTED` reused).
Until then `MsgIrqReArm` read the LAPIC ID again and armed against the
cached vector without the checks a connect makes of the route: on x86
the IDT confirmation of section 2, step 1, and for a claimed line the
translation made again ([05](05-extra-interrupt.md), section 2.4). A
resume that left the vector's dispatch elsewhere would have had
messages enabled into it. No HAL is known to do that; the gap was
found by reading the code, not by a run. The proposal, built: after the
LAPIC-ID read and before anything is written, a claimed line is
translated again (the vector, the IRQL, the agreement rule and the
target processor, as at connect), and on x86 the gate is read again on
the target processor by the library's thread, with three answers kept
apart: it leads into the connection's object (or, for a shared claim,
into a member's), it leads elsewhere, or it was not read (the request
did not reach that processor). Leading elsewhere, or a claimed line no
longer what the HAL gives: nothing is armed, the function is disabled
as after a failed arm ([04](04-msi-programming.md), section 6), the
connection stays the client's, and the call returns
`MSGIRQ_STATUS_HAL_UNSUPPORTED`, or `MSGIRQ_STATUS_CONFIG_ACCESS` when
the disable is not confirmed; the published detail is the connect's
(the IDT gate; the claim's line changed). Not read:
`MSGIRQ_STATUS_NO_THREAD` with nothing written, as for the LAPIC-ID
read. The cost is one more bound request per re-arm on x86. No status
code and no detail code is new and the header's version is unchanged;
neither changes (the owner's answer above). Host tests: `TestRoute` in `test/host/test_core.c` (the
gate's three answers; the refused re-arm's writes for MSI and MSI-X; a
disable that fails or reads back wrong). Not run in a guest: no HAL
known moves a route, and the rig has no means to move one.

**amd64.** No gate is read on amd64, at connect or at a re-arm: the
kernel's gates do not lead into the object there (section 2, step 1).
What the amd64 build checks is the line: an APIC-mode vector, an IRQL
above `DISPATCH_LEVEL`, the agreement of the two (section 1, decided
2026-11-22), and for a claimed line the translation made again at
connect and at a re-arm. That the HAL dispatches the vector
to the connection's object is not checked there; it rests on the
measurements of section 2, step 1, and on each client's first message.

## 7. Legacy NT (NT 4.0)

NT 4.0 only (owner, 2026-11-17): until then this section named NT 3.5x
beside it, and NT 3.5 and 3.51 were dropped (Phase 14 took them up again
on 2026-11-22: record 11). The fake-IRQ path needs
nothing 2000/XP-specific:

| Need | NT 4.0 |
|---|---|
| An APIC-mode HAL | NT 4.0 ships `halapic.dll` and `halmps.dll` ([HAL matrix](../../msi-info/nt-hal-matrix.md)) |
| The device's line | `HalGetInterruptVector` from the driver's own PCI scan |
| Exclusive connect | `IoConnectInterrupt(ShareVector = FALSE)`, present since 3.1 |
| Configuration access | `HalGetBusData` / `HalSetBusData` (3.5+) |
| BAR mapping | `MmMapIoSpace` |
| Synchronisation | `KeSynchronizeExecution` |

The only build difference is `MSI4NT_CLASSIC_NT`, which compiles out every
import NT 4.0 lacks - in particular the Vista+ forwarding's
`IoIsWdmVersionAvailable` and `MmGetSystemRoutineAddress`, which a WDM build
imports statically and which would stop the driver loading on NT 4.0.
Whether NT 4.0 has every routine the build does import is not
established (roadmap Q9): the routines of the library's thread and the
affinity routine (section 11.8) are the first thing the attempt
confirms there.

**The first step, from the kits and the documentation** (2026-11-17;
the table is in the [HAL matrix](../../msi-info/nt-hal-matrix.md),
"NT 3.x and 4.0"). Of the legacy build's 24 imports the NT 4.0 DDK
declares and carries 22: the thread's creation and end, the object
reference routines, the interrupt connect and disconnect, the wait and
the events are all there. `KeSetSystemAffinityThread` and
`KeQueryActiveProcessors` are not, and Microsoft's reference gives
both as beginning with Windows 2000. Nothing was loaded on NT 4.0 for
this.

**The plan of the attempt** (not started):

1. *A guest.* NT 4.0 Workstation with Service Pack 1 installed from
   the medium at hand, first on the emulator's `pc` machine (an IDE
   controller NT 4.0 has a driver for), then, if it installs there, on
   `q35` with the added IDE controller of the 2000 and XP guests
   (roadmap Q4). One image per HAL: "MPS Uniprocessor PC" (`halapic`,
   one processor), "MPS Multiprocessor PC" (`halmps`, two) and
   "Standard PC" (`hal.dll`), each chosen at Setup, which is that
   system's documented way to choose a computer type.
2. *The load probe.* The legacy image `test/build` makes today is
   **not** a probe: it is linked for subsystem version 5.00, and its
   `DriverEntry` always returns `STATUS_UNSUCCESSFUL`, so a service
   start that fails says nothing about its imports. The probe is a
   pair of images of its own, built for this step, linked for
   subsystem version 4.00 (and with whatever else of the image's
   version fields NT 4.0's loader is found to look at), each a kernel
   service started by hand:
   - a *control*, which imports only names the NT 4.0 DDK carries,
     and whose `DriverEntry` does one harmless, recognisable thing
     and returns success: it writes one line that names it to the
     debug output (`DbgPrint`) and, so that the outcome can be read
     without a debugger, creates a named device object the start's
     caller can then open, with an unload routine that deletes it;
   - the *probe*, the same image with the legacy build's library
     linked in and every public routine referenced.

   *The two import lists.* Being observable costs the control imports
   of its own (`DbgPrint`, `IoCreateDevice`, `IoDeleteDevice` for
   what is described above, with whatever else its entry and its
   unload routine turn out to need), and none of those is among the
   library's 24. So the probe's import table is not "the legacy
   build's, 24 names", as this step said before: it is **the
   control's imports and the library's 24 together**, and each list
   is checked by itself, in `test/build`, as the library's is today:
   - *the control's manifest*: the names the control imports, every
     one of which the NT 4.0 DDK declares and carries. The control
     image must import exactly that list;
   - *the library's manifest*: `test/build/imports-legacy.txt`, the 24
     names, unchanged;
   - the probe image must import exactly the union of the two, no
     name more and none fewer. A name of the union that both lists
     hold is counted once and named as shared.

   Without the two lists kept apart, a probe that fails to load could
   not be laid to the library's names: a name the control's part
   brought would do the same.

   *What the outcomes show, and what they do not.* If the control
   starts and its device is there, the loader takes an image built
   this way, the control's own imports resolve, and an entry that
   runs is seen to run. If the probe then fails to start and its
   entry's sign is absent, that establishes **a failure before the
   entry, and no more**. An unresolved import is one cause of such a
   failure, the expected one and not the only one: the image may be
   refused for something else in which the two images differ (its
   size or layout, a section, a relocation, a header field the
   library's code changed), or the start may fail for a reason of the
   service's configuration or of memory. "Control good, probe entry
   absent" is therefore **not** recorded as "an import did not
   resolve". What is recorded, each time:
   - the error as the system gives it, at every place it gives one:
     the code the service controller returns for the start, the
     system event log's entry for the failed start with its text and
     data, and what the debug output shows when a debugger is
     attached (a checked build or the loader's own messages, where
     the system has them). The error actually seen is written down,
     not the one expected;
   - whether that error is one the system documents for an import
     that could not be found, and if it is not, the diagnosis is
     "failed before entry, cause not established".

   An import-resolution diagnosis is stated only when it is
   **corroborated**, by images and not by reading the kernel:
   - a probe built without the two names the DDK lacks (the calls to
     `KeSetSystemAffinityThread` and `KeQueryActiveProcessors` taken
     out of the build, everything else the same, its manifest the
     union less those two) starts where the full probe does not; and
   - the two names are told apart by a probe with one of them put
     back at a time, each with its own manifest.

   If the reduced probe fails as well, the names are not shown to be
   the cause, and the search goes on with the control as the base and
   the library's imports added in groups, each image's list checked,
   until the step that turns a start into a failure is found; what is
   recorded is that step, and what it does and does not show. If the
   probe's entry ran, every import of the union resolved. A probe
   that starts shows only that those names resolve: it says nothing
   of how any of the routines behaves there, the 22 the DDK carries
   included.
3. *The legacy x86 import contract.* One contract for NT 4.0, 2000
   and XP is preferred, if it can be made correct and verified on all
   three: a second binary and import list for NT 4.0 alone is more to
   maintain and test. Keeping one binary is no reason, though, to
   hide a difference between the systems or to keep an affinity
   method that is not shown to work. What takes the two names' place
   is not settled, and each candidate is a thing to investigate, not
   a drop-in:
   - *Which processors are there.* `KeNumberProcessors` is a count,
     not a mask of active processors, and it moves nothing. Before XP
     it is a pointer to an 8-bit count and from XP it is the count
     itself (Microsoft's reference page of
     `KeQueryActiveProcessors`): one binary for the three systems
     must read it by the system's version, and a declaration from one
     kit cannot simply be used on the other form. Making a mask of a
     count assumes that processors are numbered from 0 without gaps,
     which has to be justified for these systems, and must not shift
     by the mask's full width.
   - *Binding the library's thread.* `ZwSetInformationThread` with
     the `ThreadAffinityMask` class is the candidate to investigate.
     That the thread is the library's own makes it simpler (nothing
     of a client's has to be restored). But the present reference
     page of the routine documents the priority classes, and gives no
     word that on NT 4.0 the thread is running on the processor asked
     for when the call returns; `KeSetSystemAffinityThread`'s
     guarantee of that (below `DISPATCH_LEVEL`) is that routine's and
     does not carry over because both set an affinity. To be
     established: the handle form for the current thread that the
     kit in use supports (not the thread object's pointer, and not
     the creation handle, which the library closes); that the call
     is made at `PASSIVE_LEVEL`, from the thread itself; a non-zero
     mask of pointer size; the status checked, and what a failure
     leaves; the affinity the containing (system) process permits;
     and **when the migration is complete**, since the LAPIC ID read,
     the IDT confirmation and the drain are only right on the target
     processor.
   - *`KeSetTargetProcessorDpc`* chooses the processor a DPC is
     queued to. It does not move the thread, runs at
     `DISPATCH_LEVEL`, and so cannot stand in for the drain, whose
     point is a processor at `PASSIVE_LEVEL`, nor for the thread's
     connect and disconnect. At most it could carry a small read on
     one processor.
   - One processor only (`halapic`) needs no binding at all, and is
     the smallest form the attempt could take.

   Whatever is chosen gets its import list in `test/build`, and the
   thread's legs of the test driver are run with it on 2000 and XP
   too, on processor 1 as well as 0, before anything is built on it
   for NT 4.0.
4. *The legacy sample driver and the programs*, only after the
   thread's binding is shown on NT 4.0 with two processors, the run
   on processor 1 and the drain included. NT 4.0 has no Plug and
   Play: the sample finds the `edu` by its own scan and takes its line
   from `HalGetInterruptVector` (the table above); how it claims its
   resources and knows its line private is open (below); `msginfo` and
   `msgping` run against it, and Q6's probe is read on the three HALs.
5. *The end.* `msgping` passes on NT 4.0, or the attempt ends with
   the reason recorded (roadmap, Phase 5).

**Not known** (each is settled by the step named, none by reading a
binary): whether NT 4.0 with Service Pack 1 exports either of the two
routines (step 2); whether its loader takes an image linked by Visual
C++ 6.0's linker for subsystem version 4.00, which image settings it
needs, and whether the load probe's result reads as reliably as step 2
supposes (step 2); which error NT 4.0 gives for a driver image with an
import it cannot find, where it gives it (the service controller's
code, the event log, the debug output), and whether that error can be
told from the other failures before an entry (step 2); which names the
control needs beyond the three named, and whether the NT 4.0 DDK
carries each (step 2); how the replacement affinity class behaves: what it
returns and leaves on a failure, when the migration is complete, and
how it sits with the connect and the disconnect made on the same
thread (step 3); how one binary handles the two forms of
`KeNumberProcessors` and what it may assume of processor numbering
(step 3); whether the structures the kits define and the compiler's
and linker's assumptions agree between the Windows 2000 DDK's build
and NT 4.0, beyond the presence of the import names (steps 2 and 3);
how a sample without Plug and Play establishes that it owns its
resources and that its interrupt is really private, which finding a
PCI function and translating its line does not show (step 4); what
the legacy programs need of user mode on NT 4.0, imports and run-time
library, and how they reach a driver that has no Plug and Play
(step 4); whether NT 4.0's connect and disconnect of an interrupt
object bind and release the calling thread as was observed on 2000 and
XP (section 11.1; step 3); whether NT 4.0 at this service-pack level
installs and starts on either emulated machine, with which disk
controller, and which HAL its Setup picks there by itself (step 1);
whether the `edu`'s line is private on an MPS HAL there, and which
vector the HAL gives it (steps 1 and 4); whether the console programs
as built today start on NT 4.0 (step 4); whether the probe classifies
NT 4.0's three HALs correctly (Q6, step 4).

### 7.1 The replacement for the two routines, on paper (2026-11-21)

Phase 5's preparation (owner, 2026-11-21; section 9.1). **Nothing in
this section is built or run**, except the two macros of the probe
named at its end. The kit facts are section 9.1's and those cited
here; what follows from them is reasoning, and each piece names what a
run must show before anything is built on it.

**What the two routines do for the library.** `KeSetSystemAffinityThread`
puts the library's thread on the request's processor before the three
bound operations (the LAPIC-ID read, the IDT confirmation, the drain;
section 11.1). `KeQueryActiveProcessors` is the pre-check that the
request's processor is one of the system's (section 11.4): nothing is
posted for any other. Neither is called anywhere else. The
`MSI4NT_CALLER_AFFINITY` option needs `KeRevertToUserAffinityThread`
as well, which NT 4.0's kit lacks too: the option is not proposed for
NT 4.0.

**The binding: `ZwSetInformationThread` with `ThreadAffinityMask`,
then a check that the thread has arrived.** Kit facts: the NT 4.0
DDK's `NTDDK.H` declares `ZwSetInformationThread` (a thread handle, an
information class, a buffer and its length) and its `NTOSKRNL.LIB`
carries it; `THREADINFOCLASS` has `ThreadAffinityMask` as its fifth
value (4), as the Windows 2000 DDK's has; `NtCurrentThread()` is
`(HANDLE)-2` in both kits; `KAFFINITY` is a `ULONG` on x86; and on x86
`KeGetCurrentProcessorNumber` is an inline routine of both kits'
headers that reads the processor number from the processor's own
control region, so it imports nothing. The design:

1. The thread, at `PASSIVE_LEVEL`, for a bound request on processor
   *n* (already checked against the mask, below), calls
   `ZwSetInformationThread(NtCurrentThread(), ThreadAffinityMask, &m,
   sizeof(KAFFINITY))` with *m* the single bit *n* built in
   `KAFFINITY`'s width. The current-thread form is the kit's own
   pseudo-handle, not the thread object's pointer and not the creation
   handle (which the creator has closed). The thread is the library's
   and in the system process, so nothing of a client's is changed.
2. The status is checked. A failure answers the request **not
   reached**, and nothing of the operation is done.
3. **The arrival is checked, not assumed.** No kit says when the
   thread runs on the processor asked for after the call returns, and
   `KeSetSystemAffinityThread`'s documented migration does not carry
   over (section 7, step 3). So the operation itself checks where it
   runs: for the LAPIC-ID read and the IDT confirmation it raises to
   `DISPATCH_LEVEL` (where the thread cannot be moved), reads
   `KeGetCurrentProcessorNumber()`, and does the read only if that is
   *n*; for the drain the number is read at `PASSIVE_LEVEL`, which is
   the drain's point (an instruction that ran on *n* at
   `PASSIVE_LEVEL`), and the drain keeps its comparison of the LAPIC
   ID with the message's destination (section 11.4). Not there: the
   thread lowers its IRQL, makes one short timed wait on an event
   nobody sets (as the absence proof's pause does; no new import), and
   looks again, a small bounded number of times (proposed: 16 waits
   of the smallest relative interval). Still not there: **not
   reached**.
4. **"Not reached" is an answer of its own.** Today a posted request
   is always served, and its answer's LAPIC ID starts at 0, which is a
   valid ID (commonly the boot processor's). So the request record
   gains a flag set only when the operation ran on *n*, and the
   callers read that flag: the LAPIC-ID read fails the connect before
   any device write (as a request that found no thread does), the IDT
   confirmation does not confirm, and the drain does not count (the
   disconnect is not made, the connection stays live,
   `MSGIRQ_STATUS_CONFIG_ACCESS`; section 11.4). Nothing is ever done
   on a processor the thread did not reach.

Why this is sound without a migration guarantee: a single-bit affinity
lets the thread run on *n* only, once it has taken effect, and the
check reads where it runs at a level at which it cannot move; the
bounded wait turns "the system did not move it" into a refusal, never
into work on the wrong processor. What it does **not** know: whether
NT 4.0 accepts the pseudo-handle and the class from a kernel caller
for a system thread, which status it gives for a mask outside the
system process's affinity, and whether one wait is enough in practice.
The kernel's connect and disconnect (section 11.1) were seen on 2000
and XP to leave a thread bound with `KeSetSystemAffinityThread` free
again; with this method it is the thread's own affinity that is set,
so what those calls leave on NT 4.0 is not known either, and does not
matter: every bound request sets it again first.

**The mask: from `KeNumberProcessors`.** Kit facts: both the NT 4.0
DDK's and the Windows 2000 DDK's headers declare `extern PCCHAR
KeNumberProcessors;` (no import attribute), and both kits' import
libraries define that C name at the import address slot itself (the NT
4.0 library: the symbol `_KeNumberProcessors` in the same `.idata$5`
section as `__imp__KeNumberProcessors`; the Windows 2000 library: an
import of type "const"); WDK 7.1's library for XP gives the name as a
"data" import, and its header declares `extern NTSYSAPI CCHAR
KeNumberProcessors;` for XP and later. In each case the code reads
one byte at the address the loader stores in the import slot. So the
difference between "a pointer before XP" and "the count from XP"
(section 7, step 3, from Microsoft's reference page) is, as far as the
kits show, a difference in how the declaration is written and not in
what the kernel exports, and **a legacy image built with the NT 4.0
or the Windows 2000 DDK reads `*KeNumberProcessors` the same way on NT
4.0, 2000 and XP, without a test of the version.** That corrects
step 3's "must read it by the system's version", as an inference from
the kits that a run must confirm (below). The mask is then the low *c*
bits for a count *c* (1 to 32; all 32 bits when *c* is 32, never a
shift by the full width), which assumes processors numbered from 0
without gaps. That assumption is **not** what keeps the method safe:
the mask is the pre-check, the arrival check of the binding is the
proof, and a processor that is not there is never reached. The target
is in any case the lowest processor of the line's affinity, which the
HAL gave. Looked at and not proposed: the system process's affinity
through `ZwQueryInformationProcess` (in the NT 4.0 DDK's library, not
declared by its header; more unknowns than the count);
`KeSetAffinityThread` (in the library, in no header);
`KeSetTargetProcessorDpc` (moves no thread; section 7, step 3).

**Imports.** With both replacements the legacy build would import 24
names: the present 24 less `KeSetSystemAffinityThread` and
`KeQueryActiveProcessors`, plus `ZwSetInformationThread` and
`KeNumberProcessors` (a data import), all of them in the NT 4.0 DDK's
libraries and in the Windows 2000 DDK's. It would be checked in
`test/build` as every build is, with a list of its own.

**One contract or two** (section 7, step 3, prefers one). Built this
way the legacy image would be meant for NT 4.0, 2000 and XP alike, and
its thread's legs would be run on 2000 and XP, on processor 1 as well
as 0, before anything is built on it for NT 4.0. The default (WDM)
build would keep `KeSetSystemAffinityThread` and
`KeQueryActiveProcessors`, which are documented from 2000 and shown
there. The arrival check could be given to every build later (it
imports nothing); that is not proposed here.

**Risks**, each settled by a run, none by reading a kernel:
`ZwSetInformationThread` refusing the pseudo-handle or the class from
kernel mode on NT 4.0 (then there is no binding, every bound request
is refused, and only a uniprocessor `halapic.dll` system could take the
path, where the thread is always on processor 0); the migration not
happening within the bound (the same refusal: a fallback pass, not a
fault of delivery); `KeNumberProcessors` not being the count on one of
the systems (the pre-check then wrong one way or the other: too small
refuses a real processor, too large is caught by the arrival check);
a gap in the processor numbering (a refused request, not a wrong one);
and the image's other 22 names behaving otherwise on NT 4.0 than on
2000, which no load probe shows.

**What a run must show before this is built on** (Phase 5, step 3;
the first two points run on 2026-11-21 by a probe of their own,
section 7.4; the third not started):

- on NT 4.0 with Service Pack 1 on `halmps.dll` with two processors:
  that `ZwSetInformationThread` with the pseudo-handle and a single
  bit succeeds for each processor, and fails, with its status
  recorded, for a bit past the count; that the thread is then seen on
  that processor (`KeGetCurrentProcessorNumber`, and the local APIC ID
  read there, a different ID on each), and after how many waits; and
  that `*KeNumberProcessors` is 2 there and 1 on `halapic.dll`;
- on 2000 SP4 and XP SP3 (x86, two processors): the same, and that
  `*KeNumberProcessors` as the legacy image reads it equals the number
  of bits of `KeQueryActiveProcessors()` as a default image reads it on
  the same system (the check of the reading above);
- then the test driver's legs of the thread (section 11.10) with the
  replacement on 2000 and XP, processor 1 and the drain's comparison
  included, before the legacy sample driver is written for NT 4.0
  (section 7, step 4).

**The macros** (built behind them only; nothing else in the header
changed). Their names are accepted (owner, 2026-11-21: "Merge, accept
the names"), as proposed here:

- **`MSI4NT_NT4_DDK`**: the legacy build is compiled against the NT 4.0
  DDK's headers. The header then declares for itself the two things
  that kit lacks (section 9.1), `ULONG_PTR` and
  `KeQueryActiveProcessors`; it changes nothing the image imports or
  does. Refused outside `MSI4NT_CLASSIC_NT`, on amd64, and with a kit
  whose headers have `basetsd.h` (the Windows 2000 DDK's and later).
  The alternative, recognising the kit by the absence of `basetsd.h`'s
  guard with no macro, was not taken: a named switch says what the
  client means and fails loudly otherwise.
- **`MSI4NT_TEST_LEGACY_OMIT`** (test builds only, with
  `MSI4NT_TEST_BUILD`, in the legacy build with the library's thread):
  1 takes `KeSetSystemAffinityThread` out of the image, 2
  `KeQueryActiveProcessors`, 3 both, for the reduced load probes of
  section 7, step 2. A name taken out is replaced by nothing: every
  bound request is then refused before it is posted, everything else
  is compiled and reached as in the legacy build, and the images'
  imports differ from the full probe's by exactly the names taken out
  (`test/build`, `run.cmd nt4`).

The replacement itself would need a third switch or a change of the
legacy build's own method; which was put to the owner (roadmap Q9).
Neither is built.

**Decided** (owner, 2026-11-21: "One method for the legacy build",
asked how the replacement should go into the library once the probe
had shown it working on NT 4.0, 2000 and XP): the legacy build uses
the replacement on every system it targets, one contract, with no
third switch; the legacy build's thread tests are read again on 2000
and XP before it is accepted. Not built yet.

### 7.2 The first step of Phase 5, as a run plan (2026-11-21; run the same day: section 7.3)

**Phase 5 is open** (owner, 2026-11-21: "Start once Phase 4 closes";
Phase 4 closed that day). This is the plan for step 2 of section 7,
with what was built for it, as drafted before the phase opened.

*The images* (`test\build\run.cmd nt4`, into `out\configs\nt4\`;
[build and test](../build-and-test.md), "The Phase 2 test driver and
the host tests"). Each driver is linked for operating system, image
and subsystem version 4.00 with section alignment `20h`, as the NT 4.0
DDK links a driver, and each image's imports are checked exactly
against its manifest (sizes as built on 2026-11-21):

| Image | What it is | Imports | Bytes |
|---|---|---|---|
| `m4nctl.sys` | the control: a debug line, the device `\Device\m4nctl` with the link `\DosDevices\m4nctl`, an unload routine | 6 (`imports-probe-control.txt`) | 1,504 |
| `m4nprb.sys` | the probe: the control and the legacy build (NT 4.0 DDK, `MSI4NT_NT4_DDK`), every public routine referenced, none called | 30: the control's 6 and the library's 24, none shared | 20,256 |
| `m4nprb0.sys` | the probe without the two names (`MSI4NT_TEST_LEGACY_OMIT=3`) | 28 | 20,160 |
| `m4nprbs.sys` | the probe with `KeSetSystemAffinityThread` and without `KeQueryActiveProcessors` (`=2`) | 29 | 20,256 |
| `m4nprba.sys` | the probe with `KeQueryActiveProcessors` and without `KeSetSystemAffinityThread` (`=1`) | 29 | 20,256 |
| `m4nprbk.sys` | the full probe compiled and linked with the Windows 2000 DDK alone | 30, the same names as `m4nprb.sys` | 20,288 |
| `m4nload.exe` | starts one image as a kernel service, opens its device, stops and deletes the service, and prints the system's error number at each step; the NT 4.0 DDK's user-mode libraries, no C run-time library | 17 (`imports-probe-load.txt`) | 16,384 |

The probes' two names that the NT 4.0 DDK lacks are linked from the
Windows 2000 DDK's `ntoskrnl.lib`, named after the NT 4.0 DDK's
libraries so that nothing else can come from it; their import hints
are therefore that kit's, which the loader is to treat as a hint
before it looks the name up (the PE format's definition of the hint).

*The guest.* NT 4.0 Workstation with Service Pack 1 from the medium at
hand (section 7, step 1; the medium's HALs are in the
[HAL matrix](../../msi-info/nt-hal-matrix.md)): first on the
emulator's `pc` machine with its IDE controller, one installation per
HAL chosen at Setup: "MPS Multiprocessor PC" (`halmps.dll`) with two
processors offered as two sockets (the way two processors were had on
that HAL on 2000 and XP; [build and test](../build-and-test.md), "The
installed images"), and "MPS Uniprocessor PC" (`halapic.dll`) with
one. A Standard PC installation is not needed for this step (no image
asks the HAL anything); it belongs to the attempt's later refusal row.
`q35` follows only if `pc` installs (roadmap Q4). The images and
`m4nload.exe` reach the guest on a disk image made on the host, as
the tools of the 2000 and XP guests do, and the drivers are copied to
`%SystemRoot%\System32\drivers`; `m4nload` is given the relative path
`System32\drivers\<file>` (whether NT 4.0's service controller also
takes a full path for a driver is not known, and is not needed).

*The cells*, on each of the two installations, each image started by
itself with `m4nload <name> System32\drivers\<name>.sys`, in this
order, the guest started afresh before each probe so that a failed
image leaves nothing behind for the next:

1. `m4nctl`: must start and open. If it does not, nothing after it is
   read: the image's settings or the service's creation are then the
   matter, and the next step is to vary them (section 7, "Not
   known"), not to try the probes.
2. `m4nprb` and `m4nprbk`: the full probe from each kit.
3. `m4nprb0`: without the two names.
4. `m4nprbs` and `m4nprba`: one name at a time.

Recorded for each cell, as the system gives it (section 7, step 2):
`m4nload`'s lines (the start's and the open's error numbers), the
system event log's entry for the start (its text and its data), and,
where a debugger or the debug port is attached, the image's own line
(`<name>: entry`) and anything the loader writes. Each cell is run
twice; a cell whose two runs differ is run a third time and the
difference recorded.

*What counts as "works" for this step.* The step does not ask whether
msi4nt works on NT 4.0; it asks which of these images NT 4.0 with
Service Pack 1 takes. It is **done** when every cell has its recorded
result on both installations, and its findings are stated only as far
as the outcomes carry them:

- the control starts and opens: the loader takes an image built this
  way, and the control's six names resolve;
- `m4nprb0` starts where `m4nprb` does not, and each of `m4nprbs` and
  `m4nprba` fails as `m4nprb` does: the two names are shown to be the
  cause, each by itself; with any other pattern the search goes on as
  section 7, step 2 says, from the control in groups;
- `m4nprb` starts: both names resolve on that kernel, which the kits
  did not lead anyone to expect, and section 7.1's replacement is not
  needed for loading (it may still be for behaviour, which a load
  probe does not show);
- `m4nprbk` starting or failing as `m4nprb` does answers the first
  half of Q9 for the Windows 2000 DDK's build.

Nothing in this step shows how a routine behaves on NT 4.0; the runs
of section 7.1, "What a run must show", come after it.

### 7.3 The first step's runs (2026-11-21)

Section 7.2's plan, run on Phase 5's opening day (owner, 2026-11-21:
"Start once Phase 4 closes"). **QEMU readings** (QEMU 11.1.0, TCG, the
`pc` machine, IDE, `-cpu pentium`, 64 MB), an emulation only. How the
guests were made and how a cell is run is in
[build and test](../build-and-test.md), "NT 4.0's load probe"; the
images are the C images of `test\build\run.cmd nt4` as section 7.2
lists them.

*The two installations, and how they differ from the plan's.* The plan
asks for one installation per HAL, each chosen at Setup. What was run:

- **`halapic.dll`, one processor: an installation whose Setup chose
  "MPS Uniprocessor PC"**, NT 4.0 Workstation with Service Pack 1
  installed on the `pc` machine (its Setup's log and the installed
  bytes both give `halapic.dll` and `ntoskrnl.exe`).
- **`halmps.dll`, two processors (two sockets): a switched
  installation**, that same system with the medium's `HALMPS.DLL` and
  `NTKRNLMP.EXE` written over its HAL and kernel, and the medium's own
  `ntdll.dll`, `kernel32.dll` and `win32k.sys` over the copies Setup
  had modified for a uniprocessor system (without them the
  multiprocessor kernel stops at its first start with STOP `c0000249`,
  "UP/MP Image Mismatch", naming `ntdll.dll`). The system reports two
  processors (`NUMBER_OF_PROCESSORS` 2) at every start. It is **not**
  an installation whose Setup chose "MPS Multiprocessor PC": what such
  a Setup would do otherwise was not known then, and a fresh
  installation was thought to need a product key (the owner's to
  decide, roadmap Phase 5). Such an installation was made on 2026-11-22,
  its Setup asking for no key: section 7.6.

*The cells.* Each cell twice, each run from a fresh copy of the
installation; in each cell the second run matched the first's
expected file (`test/qemu/expected/nt4-<variant>-<cell>.txt`), and
the two installations gave the same in every cell but the processor
count the system reports (1 on `halapic.dll`, 2 on `halmps.dll`):

| Cell | `m4nload` start | Open | System event log | The system's message box |
|---|---|---|---|---|
| `m4nctl` | ok | ok (`\.\m4nctl`) | nothing for the service (only the event log's start, 6005) | none |
| `m4nprb` | error 127 | not tried | Service Control Manager 7000: "The m4nprb service failed to start due to the following error: The specified procedure could not be found." (strings `m4nprb`, `%%127`; no data) | "System Process - Driver Entry Point Not Found: The \SystemRoot\System32\drivers\m4nprb.sys device driver could not locate the entry point KeSetSystemAffinityThread in driver ntoskrnl.exe." |
| `m4nprbk` | error 127 | not tried | 7000, the same text for `m4nprbk` | the same, for `m4nprbk.sys`, naming `KeSetSystemAffinityThread` |
| `m4nprb0` | ok | ok | nothing for the service | none |
| `m4nprbs` | error 127 | not tried | 7000, the same text for `m4nprbs` | the same, for `m4nprbs.sys`, naming `KeSetSystemAffinityThread` |
| `m4nprba` | error 127 | not tried | 7000, the same text for `m4nprba` | the same, for `m4nprba.sys`, naming **`KeQueryActiveProcessors`** |

Error 127 is `ERROR_PROC_NOT_FOUND`. The box is the system's own,
raised while the start waits; the start's answer comes after it is
dismissed. No debugger was attached: the images' own debug lines were
not read, and the device each opened (`m4nctl`, `m4nprb0`) is the sign
that its entry ran.

*What the outcomes allow.*

- The control starts and opens on both: NT 4.0 with Service Pack 1
  takes an image built as section 7.2 says (Visual C++ 6.0, the NT 4.0
  DDK, versions 4.00, alignment `20h`), and the control's six names
  resolve.
- `m4nprb0` starts and opens where `m4nprb` does not, and `m4nprbs`
  and `m4nprba` fail as `m4nprb` does: by section 7.2's rule **the two
  names are shown to be the cause, each by itself**, on both
  installations; corroborated by the system's own words, which name
  the missing entry point. So on this kernel (the uniprocessor one
  and the multiprocessor one of NT 4.0 Service Pack 1)
  `KeSetSystemAffinityThread` and `KeQueryActiveProcessors` are not
  exported, and the other 22 names of the legacy build's imports, and
  the control's six, resolve (`m4nprb0` imports all of them).
- `m4nprbk` fails as `m4nprb` does: the first half of Q9 is answered
  for the Windows 2000 DDK's legacy build as it stands: it does not
  load on NT 4.0 SP1, for the same missing name; nothing in its image
  other than that name was seen to matter (it was not tried without
  the two names).
- A legacy image needs section 7.1's replacement, or something else in
  the two names' place, to load on NT 4.0 at all.

*What is not shown.* How any of the 22 names behaves on NT 4.0 (the
probes call nothing of the library); `*KeNumberProcessors` as an image
reads it, and `ZwSetInformationThread` with `ThreadAffinityMask` from
kernel mode: **the probes as built report neither** (the next probe,
below, run the same day: section 7.4); a
`halmps.dll` system whose Setup chose that HAL; any later service
pack; `q35`; the debug output. That `KeQueryActiveProcessors` is
missing is shown by `m4nprba` and `m4nprbs` together (the box of
`m4nprb` names only the first name the loader did not find).

*The next probe* (as proposed after these runs; built and run the same
day, with its readings returned through its device instead: section
7.4): a driver
of the same kind, `m4nbind.sys`, whose entry creates a system thread
that reads `*KeNumberProcessors` through the import slot, then for
each bit *n* from 0 to the count calls
`ZwSetInformationThread(NtCurrentThread(), ThreadAffinityMask, &m,
sizeof(KAFFINITY))` with *m* = 1 << *n*, records the status, and for
a success reads `KeGetCurrentProcessorNumber()` at `DISPATCH_LEVEL`
after 0 to 16 short waits, and the local APIC ID there; the thread
ends itself and the entry returns success once it is done, with the
readings made visible without a debugger (written as values under the
service's key, which `m4nload` or a small program prints). Run on the
two installations here, and on 2000 SP4 and XP SP3 with two processors
beside a default image's `KeQueryActiveProcessors()`, as section 7.1
asks. It imports `ZwSetInformationThread`, `KeNumberProcessors` and
the thread's routines, all in the NT 4.0 DDK's libraries.

### 7.4 The binding probe's runs (2026-11-21)

Section 7.3's next probe, built and run on the same day, Phase 5 being
in progress (owner, 2026-11-21). It answers the first two points of
section 7.1's "What a run must show" for the method of section 7.1,
called by a probe of its own; **the library is not changed** (the
legacy build still imports the two names). **QEMU readings**, an
emulation only: NT 4.0 with QEMU 11.1.0, 2000 and XP with QEMU 11.1.2,
all under TCG. How a run is made is in [build and
test](../build-and-test.md), "NT 4.0's load probe".

*The probe* (`test/build/bind.c`, built by `test\build\run.cmd nt4` as
C and as C++, the guests given the C images). `m4nbind.sys` is built
with the NT 4.0 DDK alone and imports exactly 20 names
(`imports-probe-bind.txt`), among them `ZwSetInformationThread` and
`KeNumberProcessors` as a data import; `m4nbinq.sys` is the same source
built with the Windows 2000 DDK, which also calls
`KeQueryActiveProcessors` (21 names, `imports-probe-binq.txt`) and is
run on 2000 and XP only. The entry creates the device
`\Device\<name>`, creates a system thread and waits for it and then
for the thread object itself. The thread:

1. reads the processor count as the legacy build would, one byte at
   the address in the import slot (`*KeNumberProcessors`, the `PCCHAR`
   both kits declare); `m4nbinq.sys` reads `KeQueryActiveProcessors()`
   too and counts its bits;
2. maps the local APIC's page at `FEE00000h` (its default address, the
   emulator's on every machine here) uncached;
3. for each bit *n* from 0 to the count, the last one past it, calls
   `ZwSetInformationThread(NtCurrentThread(), ThreadAffinityMask, &m,
   sizeof(KAFFINITY))` with *m* the single bit *n*, and writes the
   status; after a success it raises to `DISPATCH_LEVEL`, reads
   `KeGetCurrentProcessorNumber()` and the local APIC's ID register
   (offset `20h`, bits 31 to 24), lowers, and when the number is not
   *n* waits once for the shortest relative interval on an event nobody
   sets and looks again, at most 16 times, writing the number, the ID
   and the waits;
4. with more than one processor binds to bit 0 once more ("again"),
   after the refused bit, which is a move to a lower processor.

The text is returned to an I/O control request of the device, which
`m4nload <name> <path> read` sends between its open and its stop and
prints; no debugger is attached.

*Where.* NT 4.0 SP1: section 7.3's two variants, `halapic.dll` as its
Setup installed it with one processor, and the switched `halmps.dll`
system with two (two sockets). 2000 SP4 and XP SP3, two processors:
each on its ACPI multiprocessor HAL (`halmacpi.dll`; 2000 on the `pc`
machine, XP on `q35`) and each installed by its Setup on `halmps.dll`
(two sockets, `q35`), `m4nbind.sys` and then `m4nbinq.sys` in one run.
Each cell and row was run twice: the first run made the expected file
(`test/qemu/expected/nt4-<variant>-m4nbind.txt`,
`<image>-bind-2cpu.txt`), which leaves the number of waits open, and
the second matched it.

*What they gave*, the same in both runs of each:

| System, HAL | Processors the system reports | `*KeNumberProcessors` | `KeQueryActiveProcessors()` | bit 0 | bit 1 | bit past the count | bit 0 again |
|---|---|---|---|---|---|---|---|
| NT 4.0 SP1, `halapic.dll` (Setup's) | 1 | 1 | not called | success, processor 0, APIC ID 0 | `C000000Dh` (past) | - | - |
| NT 4.0 SP1, `halmps.dll` (switched) | 2 | 2 | not called | success, processor 0, ID 0 | success, processor 1, ID 1 | bit 2, `C000000Dh` | success, processor 0, ID 0 |
| 2000 SP4, `halmacpi.dll`; 2000 SP4, `halmps.dll` (Setup's); XP SP3, `halmacpi.dll`; XP SP3, `halmps.dll` (Setup's): both images | 2 | 2 | `3h`, 2 bits (`m4nbinq.sys`) | success, processor 0, ID 0 | success, processor 1, ID 1 | bit 2, `C000000Dh` | success, processor 0, ID 0 |

`C000000Dh` is `STATUS_INVALID_PARAMETER`. Every success found the
thread on the processor asked for at its first look: **no wait was
taken in any run**. The two images read the same count on 2000 and
XP. On NT 4.0 each start, open, read, stop and delete succeeded, with
no message box and nothing in the System log but the event log's own
start (6005).

*What the outcomes allow.*

- `ZwSetInformationThread` with the current-thread pseudo-handle and
  `ThreadAffinityMask` works from a kernel-mode system thread on NT 4.0
  SP1 (its uniprocessor and its multiprocessor kernel), 2000 SP4 and XP
  SP3: it succeeds for each processor's bit and refuses a bit past the
  count with `STATUS_INVALID_PARAMETER`. Section 7.1's first risk (the
  pseudo-handle or the class refused from kernel mode) did not occur
  here, and a refused call left the thread able to be bound again.
- After a successful call the thread was on the processor asked for
  when it next looked at `DISPATCH_LEVEL`, moving up (0 to 1) and down
  (1 to 0), and the two processors gave two different local APIC IDs,
  each equal to the processor's number on these machines. The arrival
  check of section 7.1 held at once; its bounded wait was never needed
  here, which shows neither that it is never needed nor that 16 waits
  are enough.
- `*KeNumberProcessors`, read through the import slot by an image of
  the NT 4.0 DDK, is the processor count on NT 4.0 (1 on `halapic.dll`,
  2 on `halmps.dll`), 2000 and XP, and on 2000 and XP it equals the
  number of bits of `KeQueryActiveProcessors()` (`3h`). Section 7.1's
  inference from the kits, that a legacy image reads it the same way
  on the three without a test of the version, holds on these systems.
- An image built with the NT 4.0 DDK alone loads and runs on 2000 and
  XP as on NT 4.0.

*What is not shown.* The replacement inside the library, which is not
built (the header is unchanged), and with it the third point of
section 7.1's list: the test driver's legs of the library's thread
(section 11.10) with the replacement on 2000 and XP, processor 1 and
the drain's comparison included. More than two processors, a gap in
the numbering, a local APIC ID that differs from the processor number,
a thread that does not arrive at once (under load, or on hardware);
a `halmps.dll` NT 4.0 system whose Setup chose that HAL; uniprocessor
2000 and XP; real hardware.

### 7.5 The replacement in the library: the design detail, proposed (2026-11-21)

**Proposed, not decided** (2026-11-21). The method is decided (section
7.1, "Decided": one contract for the legacy build, no third switch, its
thread tests read again on 2000 and XP before it is accepted); this
section fills in what section 7.1 leaves open, before the code is
written. Each point is a proposal for the owner to accept or change.

1. **Where.** Only the legacy build with the library's thread
   (`MSI4NT_CLASSIC_NT` without `MSI4NT_CALLER_AFFINITY`) changes. The
   default (WDM) and hosted builds keep `KeSetSystemAffinityThread`
   and `KeQueryActiveProcessors`, their imports and their behaviour;
   in them a served request is always reached, as today. The legacy
   option build (`MSI4NT_CLASSIC_NT` with `MSI4NT_CALLER_AFFINITY`,
   18 imports) keeps the earlier method on the caller's thread and is
   therefore not for NT 4.0, as section 7.1 said of the option; it is
   neither changed nor refused (a question for the owner below; it is
   refused by the compiler since 2026-11-22, "The three choices, as
   built").
2. **The binding.** For each of the three bound requests the thread,
   at `PASSIVE_LEVEL`, calls `ZwSetInformationThread(NtCurrentThread(),
   ThreadAffinityMask, &m, sizeof(KAFFINITY))` with *m* the request's
   single bit; both kits declare the routine, the class and the
   pseudo-handle, so the header declares none of them. A failed status
   answers "not reached" with nothing done. The connect and the
   disconnect (requests 5 and 6) set no affinity, as now.
3. **The arrival check, per operation** (section 7.1, step 3). The
   LAPIC-ID read and the IDT confirmation: raise to `DISPATCH_LEVEL`,
   read `KeGetCurrentProcessorNumber()` (inline in both kits, no
   import), and only when it is the request's processor do the read
   there, still at `DISPATCH_LEVEL`, then lower. So in the legacy
   build the ID register is read at `DISPATCH_LEVEL` (today it is read
   at `PASSIVE_LEVEL` after the binding). The drain: the number read at
   `PASSIVE_LEVEL` must be the processor (that instruction is the
   drain's point); then, at `DISPATCH_LEVEL`, the number once more and
   the ID for the drain's comparison (section 11.4), so that the ID
   compared is certainly read on the processor that drained.
4. **The bounded wait.** One look before any wait; when it fails, one
   wait of the shortest relative interval (-1 in 100-nanosecond units,
   which the kernel rounds up to its clock) on an event of the thread's
   own that nobody sets, at `PASSIVE_LEVEL`, and a new look; at most
   16 waits (section 7.1's number), so 17 looks; still not there: not
   reached. The loop is one routine of the pure core, given the look
   and the wait as routines, so that the host tests drive it.
5. **"Not reached" as an answer of its own.** The request record gains
   `Reached`, set by the thread only when the operation ran on the
   processor (in the default and hosted builds after every bound
   operation, which `KeSetSystemAffinityThread` guarantees there), and
   cleared by the poster before each request. The callers read it: the
   LAPIC-ID read not reached fails the connect before any device write
   with `MSGIRQ_STATUS_NO_THREAD` (the status of a request that found
   no thread: the library's thread could not do its work; no new
   status, so the API is unchanged), with a trace line naming the
   processor; the IDT confirmation not reached does not confirm, so the
   connect is undone as for a gate that leads elsewhere; the drain not
   reached does not count (section 11.4: the disconnect is not made,
   the connection stays live, `MSGIRQ_STATUS_CONFIG_ACCESS`). An ID of
   0 from a request not reached is never read.
6. **The mask.** In the legacy build the pre-check's mask is made at
   each request from `*KeNumberProcessors`, read as an unsigned byte
   through the kits' `PCCHAR` declaration: a count of 0 gives no
   processor (nothing is posted), a count *c* below `KAFFINITY`'s width
   the low *c* bits as `(1 << c) - 1`, and a count at or above the
   width every bit, so that no shift is ever by the full width. A pure
   routine of the core, host-tested at 0, 1, 2, 31, 32 and above.
7. **Imports.** The legacy build's 24 names become the present 24 less
   `KeSetSystemAffinityThread` and `KeQueryActiveProcessors`, plus
   `ZwSetInformationThread` and `KeNumberProcessors` (a data import), as
   section 7.1 predicted; `test/build/imports-legacy.txt` and the
   documents that list it follow. `MSI4NT_NT4_DDK` then declares only
   `ULONG_PTR`, and `KeQueryActiveProcessors` only for the test macro
   of point 8.

   **Publication update (owner, 2026-11-27).** Publication is enabled on NT
   3.1 to 4.0, both class 4 under any WDM layer passing the checks and the
   legacy build; `MSI4NT_NO_PUBLISH` opts out ([record 07](07-published-state.md), section 8). The earlier import counts and guest readings below
   remain history. The legacy publication imports add `KeQuerySystemTime`,
   `ZwCreateKey` and `ZwSetValueKey`; `ZwClose` was already imported.
   `MSI4NT_NO_PUBLISH` keeps the three additions out. Publication guest
   readings are still owed on NT 3.1, 3.5, 3.51 and 4.0, under rdc-winwdm
   and with the legacy build alone.
8. **The load probe's images.** Section 7.3's images were built with
   the earlier method, and their expected files (and the comparison of
   a Setup-chosen `halmps.dll` installation with the switched one) need
   them unchanged. A test macro `MSI4NT_TEST_LEGACY_EARLIER` (with
   `MSI4NT_TEST_BUILD`, in the legacy build with the library's thread
   only) keeps the earlier method in such a test build;
   `MSI4NT_TEST_LEGACY_OMIT` then requires it, its meaning unchanged.
   `m4nprb`, `m4nprbk`, `m4nprb0`, `m4nprbs` and `m4nprba` are built with
   it and keep their manifests (`imports-legacy-earlier.txt`, the
   earlier 24). A new probe, `m4nprbn.sys`, is the legacy build as it
   now is (NT 4.0 DDK, `MSI4NT_NT4_DDK`), held to the control's names
   and the new `imports-legacy.txt`, and a cell of its own on NT 4.0.
9. **The thread legs on 2000 and XP.** The test driver built as the
   legacy build with its thread legs, `msgtestl.sys` (Windows 2000 DDK,
   `MSI4NT_CLASSIC_NT`, `MSGTEST_THREAD_LEGS`), installed under the name
   and INF of `msgtest.sys`: the legs of section 11.10 that the legacy
   build has (the target on processor 1 with the caller bound to
   processor 0, the drain that does not count at a disconnect, the
   refusals of the library's own thread, and the usual sequence before
   them). This historical test image omitted the ISA legs and the
   hosted build's failed-connect leg. Classic images now include ISA
   claims ([record 05](05-extra-interrupt.md)). The rows: 2000 SP4 and XP SP3, each on
   `halmacpi.dll` and on `halmps.dll`, with one and with two
   processors.

**Questions for the owner** (answered on 2026-11-22; "The three
choices, as built", at the end of this section):
whether the legacy option build (`MSI4NT_CALLER_AFFINITY` with
`MSI4NT_CLASSIC_NT`) should be refused by the compiler, now that the
legacy build is meant for NT 4.0 and that option build cannot load
there; whether "not reached" should keep `MSGIRQ_STATUS_NO_THREAD` or
have a status of its own; and whether the earlier method's test macro
(point 8) is wanted, or the load probes should be rebuilt on the new
method and their NT 4.0 cells read again.

**Built as proposed** (2026-11-21 and 2026-11-22; the points above stand
as proposals until the owner answers): `msi4nt.h` (`MSGIRQP_LEGACY_BIND`,
the request's `Reached`, `MsgIrqpArrive`, `MsgIrqpMaskOfCount`), the
host tests of the answers not reached, of the wait's bound (reached at
the first look with no wait and at the seventeenth with 16, never
after) and of the mask at 0, 1, 2, 31, 32 and more processors; the legacy
image imports exactly the 24 names of point 7, as C and as C++
(`test\build\run.cmd`); the default (WDM), hosted and option builds'
imports are the same names as before (compared with images of the
header before the change). `MSI4NT_TEST_LEGACY_EARLIER`, its refusals and
`imports-legacy-earlier.txt` as point 8 says; `m4nprbn.sys`, linked from
the NT 4.0 DDK's libraries alone, holds to the control's names and the
new list.

**The thread legs on 2000 and XP with the legacy build** (2026-11-22,
**QEMU readings**, QEMU 11.1.2 under TCG; [build and
test](../build-and-test.md), "NT 4.0's load probe"). The
rows `xp-halmacpi-legacy`, `xp-halmps-inst-legacy`, `w2k-halmacpi-legacy`
and `w2k-halmps-inst-legacy` (`msgtestl.sys` as `msgtest.sys`), each with
one and with two processors, each run three times: the first made the
expected file, the two after it matched it.

| Row | Two processors | One processor |
|---|---|---|
| XP SP3, `halmacpi.dll`; XP SP3, `halmps.dll` (Setup's); 2000 SP4, `halmacpi.dll`; 2000 SP4, `halmps.dll` (Setup's) | 43 verdict lines, all PASS, `RESULT PASS fails 0`: the target leg (the connection on processor 1, message address `FEE01000h`, the IDT confirmation and the LAPIC-ID read made there by the legacy thread's binding, 100 messages, a re-arm, a run, the disconnect whose drain counts only when the thread read ID 1 there, the caller bound to processor 0 throughout), the drain made not to count at a disconnect, the four refusals of the library's own thread, the usual sequence | 34 verdict lines, all PASS: the same less the target leg, which has no second processor |

The first build of `msgtestl.sys` failed one check in every start,
`history-read`: the test driver expected the history's time unit of the
other builds (the interrupt time) where the legacy build's history has
no time stamps, as documented. The check was corrected in the test
driver (the library unchanged) and every row was run again; the table
is of that build. So the legacy build's thread, bound by
`ZwSetInformationThread` and checked on arrival, passes the legs that
2000 and XP ran for the default build (section 11.10), on processor 1 as
well as 0: section 7.1's third point, and section 7.1's "read again on
2000 and XP", are met in QEMU. Not shown: a request not reached (the
answer exists and is host-tested; no run produced one), a thread that
needed a wait, more than two processors.

**The three choices, as built** (2026-11-22). The questions above are
answered (owner, 2026-11-22: "Adopt the recommendations", to the
question "MSI4NT library: three small technical choices from the NT 4.0 work": (1) the compiler refuses the legacy build combined with MSI4NT_CALLER_AFFINITY, which cannot load on NT 4.0; (2) a request that does not reach its processor keeps status NO_THREAD; (3) one msgsmpl source with #ifdefs for the NT 4.0 sample, as record 02 planned; the earlier probe images are rebuilt on the new method and the test macro MSI4NT_TEST_LEGACY_EARLIER dropped), and the header and the tests follow:

1. *The legacy option build is refused.* `MSI4NT_CLASSIC_NT` with
   `MSI4NT_CALLER_AFFINITY` does not compile: an `#error` at the head of
   `msi4nt.h`, beside the other refusals of a combination, says that
   the legacy build's image must load on NT 4.0. `test\build\run.cmd`
   holds the refusal: the configuration that until then was built and
   held to an import list of its own (`legacycaller`) must now be
   refused by the compiler, as C and as C++, with and without the
   history and for the declarations alone, and the compiler's output
   must hold the header's message, so that another error does not pass
   for it. The code that only that combination compiled (the direct
   calls of the affinity pair in a legacy build) is taken out. Nothing
   else changed: every other configuration's image, x86 and amd64, C
   and C++, is byte for byte what the header before the change gave
   (compared with the link time stamp and the checksum zeroed).
2. *A request that does not reach its processor keeps
   `MSGIRQ_STATUS_NO_THREAD`.* Point 5 stands as built, and the
   [API](../../using/api.md)'s row for the status says so. No status is
   added and `MSI4NT_VERSION` stays 1.
3. *The load probes are rebuilt on the new method, and the test macro
   is gone.* `MSI4NT_TEST_LEGACY_EARLIER` is removed from the header,
   with the method it kept. `MSI4NT_TEST_LEGACY_OMIT` goes with it: it
   took the earlier method's two routines out and by its own rule
   required that macro, and the legacy build as it is has neither
   routine to take out. So of point 8's images `m4nprb.sys` (NT 4.0
   DDK, `MSI4NT_NT4_DDK`) and `m4nprbk.sys` (Windows 2000 DDK alone) are
   now the legacy build as it is, each held to the control's names and
   `imports-legacy.txt`; `m4nprb.sys` is what `m4nprbn.sys` was, so that
   name and its cell are retired; and the reduced probes `m4nprb0.sys`,
   `m4nprbs.sys` and `m4nprba.sys`, with their cells, the list
   `imports-legacy-earlier.txt` and the Windows 2000 DDK's library in
   the NT 4.0 probes' link, are gone. Taking out
   `MSI4NT_TEST_LEGACY_OMIT` and the reduced probes is a consequence
   this work drew from the owner's choice, not a choice of the owner's.
   **What it would have cost**: with no library image holding the two
   names, section 7.3's finding (an image with them does not start on
   NT 4.0 SP1, each name shown by itself) could no longer have been read
   again from the tree. Two name probes keep it readable: `m4nnams.sys`
   and `m4nnamq.sys` (`test/build/probe.c` with `PROBE_NAME_AFFINITY` or
   `PROBE_NAME_ACTIVE`, built by `run.cmd nt4` from the NT 4.0 DDK) are
   the control with one reference more, of their own and not the
   library's, to `KeSetSystemAffinityThread` or to
   `KeQueryActiveProcessors`, never called; each image's imports are
   the control's and that one name, checked exactly. Their cells are
   read below.

**The three choices, re-read** (2026-11-22, QEMU readings; [build and
test](../build-and-test.md), "The legacy build's own cells"). Every
NT 4.0 cell the choices touch was run again with the images of the
tree as it now is, each expected file made from one run where it is
new, and every cell matched by two runs:

- `m4nprb` and `m4nprbk`, the legacy build as it is from the NT 4.0
  DDK and from the Windows 2000 DDK alone, on `halapic.dll`, the
  switched `halmps.dll` system and the installation whose Setup chose
  `halmps.dll` (section 7.6): each image is loaded, its entry runs and
  its device opens, on all three. `m4nprb`'s expected files are the
  former `m4nprbn` files but for the name. **New**: `m4nprbk`, compiled
  and linked with the Windows 2000 DDK alone (subsystem version 4.00),
  starts on NT 4.0 SP1, so for the legacy build as it now is the NT 4.0
  DDK is not needed for its image to load there (roadmap Q9).
- `m4nctl` and `m4nbind` matched their existing expected files on the
  same three systems.
- `msgsmpl`, the samples' legacy driver now built from the one source,
  matched its existing expected files on `halapic.dll`, `halapic.dll`
  on `q35`, the Standard PC HAL (`halpc`), the switched `halmps.dll`
  system, the installation whose Setup chose `halmps.dll` and that
  installation on `q35`; `msgsmplh` on the two `halmps.dll` systems.
- `m4nnams` and `m4nnamq` on `halapic.dll`: neither starts. The start
  fails with error 127 (the procedure could not be found), the System
  log holds the service controller's event 7000 with that text, and the
  system's box was answered once in each run; each expected file was
  made from one run and matched by two. The box names the entry point
  on the screen, but its record was not in the runs the expected files
  were made from, so the files do not name it: what ties each image's
  failure to its name is that the image differs from the control,
  which starts, by that one name.

Three starts of the two-processor variants stopped before the batch,
no image of the cell loaded, and were repeated as failures of the run
(section 7.6): twice `STOP 0x0000001E` in `win32k.sys` on the switched
`halmps.dll` system, a kind not seen there before, and once the `STOP
0x0000000A (0, 2, 0, 80116EBE)` of section 7.6 on the installation
whose Setup chose `halmps.dll`.

### 7.6 An installation whose Setup chose `halmps.dll` (2026-11-21 and 2026-11-22)

Section 7.3's `halmps.dll` system was a switched one. This is NT 4.0
Workstation with Service Pack 1 installed afresh by its own Setup, from
the same medium, on the emulator's `pc` machine with IDE, `-cpu
pentium`, 64 MB and **two processors offered as two sockets** (QEMU
11.1.0): text-mode Setup driven from the screen's text, GUI-mode Setup
by hand, FAT, `\WINNT`, Administrator with a blank password, no
network ([build and test](../build-and-test.md), "NT 4.0's load
probe"). **Setup asked for no product key or CD key**; none was entered.

*What Setup chose.* On the screen "Setup has determined that your
computer contains the following hardware and software components" it
offered **"Computer: MPS Multiprocessor PC" by itself**; the item was
opened and "MPS Multiprocessor PC" taken from the list, the same type
(the inspection prompt at which F5 is offered passed before the script
saw it, so F5 was not tried). Setup's log (`repair\setup.log`) gives
`hal.dll` from `halmps.dll` and `ntoskrnl.exe` from `ntkrnlmp.exe`;
the installed `hal.dll` and `ntoskrnl.exe` are byte for byte the
medium's `I386\HALMPS.DLL` and `I386\NTKRNLMP.EXE`, and the system
starts with "2 System Processors [64 MB Memory] MultiProcessor Kernel"
and reports `NUMBER_OF_PROCESSORS` 2. Its `ntdll.dll`, `kernel32.dll`
and `win32k.sys` are byte for byte the copies section 7.3 wrote into the
switched system from the medium (the same SHA-256), as are its HAL and
kernel: **the switched installation's five system files are the ones
this Setup installs**. What else differs between the two (the registry,
files no start reads) was not compared.

*Its readings* (the variant `halmps-setup`, every cell of sections 7.3,
7.4, 7.5 and 7.7, each run twice, the first making the expected file
and the second matching it; QEMU readings):

| Cell | Result | Against the switched system |
|---|---|---|
| `m4nctl` | starts and opens | the same |
| `m4nprb`, `m4nprbk`, `m4nprbs` | error 127, event 7000, the box naming `KeSetSystemAffinityThread` | the same |
| `m4nprba` | error 127, the box naming `KeQueryActiveProcessors` | the same |
| `m4nprb0` | starts and opens | the same |
| `m4nbind` | `KeNumberProcessors` 2; bits 0 and 1 bound and reached at once (processors 0 and 1, local APIC IDs 0 and 1), bit 2 refused with `C000000Dh`, bit 0 again | the same |
| `m4nprbn` (the legacy build as section 7.5 built it) | starts and opens | the same |
| `msgsmpl` | starts; `msgping`: connect `NO_VECTORS` (the line `B2h`, IRQL 10, shared, affinity 3), INTx fallback, 1000 of 1000, `FALLBACK PASS`; `msgping /own`: connect `OK` through msi4nt (address `FEE00000h`, processor 0), 1000 sent and delivered, 0 lost, 0 duplicate, disconnect `OK`, **`RESULT PASS`** | the same |

So **every finding of sections 7.3, 7.4 and 7.7 made on the switched
system holds on a system whose Setup chose `halmps.dll`**, and those
sections' results stand beside this one rather than being replaced.

*A STOP at logon, on two processors.* Of some thirty starts of the two
two-processor variants on 2026-11-22 (the switched one and this one),
seven did not reach the batch: five stopped with `STOP 0x0000000A (0, 2,
0, 80116EBE) IRQL_NOT_LESS_OR_EQUAL` in `ntoskrnl.exe` with
`Fastfat.sys` on the stack, as the logon's batch looked for the transfer
disk, before the cell's image was loaded (one on the switched system,
four on this one, in four different cells), and two starts with the
emulator's single-threaded TCG (`[local] accel`, tried as a diagnostic)
each ended in a reset of the guest, so that setting does not avoid it. Every cell was run again
after such a start, and the readings above are of runs that ended
cleanly. On 2026-11-21 none of the switched system's starts stopped so.
The cause is **not established**: the same address every time points at
one path of the multiprocessor kernel; that it came with six to ten
emulators running on the host, and the switched system's earlier runs
with fewer, suggests a timing that the host's load exposes, in the
kernel or in the emulator's multi-threaded TCG; no debugger was attached
and it was not reproduced on purpose. It is not a result of any cell and
it says nothing of msi4nt, which was not loaded; it is recorded as a
property of these guests in this emulator, and a reason a two-processor
NT 4.0 row may need a repeat. (The cause was found in roadmap Phase 8:
section 7.9.)

### 7.7 The legacy sample driver and the first connect on NT 4.0 (2026-11-22)

Step 4 of section 7, after the thread's binding was shown on NT 4.0 with
two processors (section 7.4) and the library's legacy build with it on
2000 and XP (section 7.5). **QEMU readings** (QEMU 11.1.0, TCG, the `pc`
machine, IDE, `-cpu pentium`, 64 MB, QEMU's `edu` at 0:5.0), an
emulation only.

*The driver* (as read here `src/samples/platform/nt-legacy/msgsmpl.c`, a
source of its own; since 2026-11-22 the samples' one source,
`src/samples/platform/msgsmpl.c`, compiled with `MSGSMPL_LEGACY_NT`;
built by `platform/nt-legacy/build.cmd` with Visual C++ 6.0 and the NT 4.0 DDK alone,
`MSI4NT_NT4_DDK`, linked 4.00 with alignment `20h`; 26,208 bytes; its
imports the library's 24 of `imports-legacy.txt` and 21 of its own,
`imports-glue.txt`, all from that kit's libraries). The client flow of
section 9.1: `DriverEntry` creates `\Device\MsgSmpl0` (link `MSGSMPL0`),
calls `MsgIrqInitialize(NULL)`, finds the first function of a back-end
by its own scan (`HalGetBusData` on `PCIConfiguration`, bus by bus,
slot by slot), claims its resources with `HalAssignSlotResources`
(the registry path, the driver and its device object, `PCIBus`), maps
BAR0 (`HalTranslateBusAddress`, `MmMapIoSpace`), and translates the
claimed descriptor's bus-relative level and vector with
`HalGetInterruptVector`; the line is level-sensitive, with the claimed
descriptor's share disposition. The library is given no device object
(`PhysicalDeviceObject` NULL) and reaches configuration space through
the HAL with the bus and slot. It answers `msgsmpl.h`'s INFO and PING,
so `msgping.exe` of the x86 build runs against it unchanged; a run is
made on a system thread of the driver's own, bound to the target
processor with `ZwSetInformationThread`, with the WDM driver's trial
protocol, counts and verdict (record 02, sections 2.3 and 5). (Until
2026-11-22 that thread was created for each run by the request, in
the calling program's process: on 2000 outside the system process the
creation asks for, and on 2000 and XP with the thread's handle in that
process's table until it was closed, since the legacy build has no
kernel handle. Since then the driver creates one run thread in
`DriverEntry`, which runs in the system process, as the library's own
thread is created; a request hands it the run and waits for it, and
the thread binds itself for the trials and makes itself eligible on
every processor again after them. A creation that fails is reported
by every run request.) There is
no Plug and Play, power or claim machinery, one run at a time, and no
unload routine. It was first a source of its own in
`platform\nt-legacy`, where record 02, section 3 planned one `msgsmpl`
source with `#ifdef`s for both, since most of the WDM file is the
Plug and Play, power and claim handling NT 4.0 does not have; that was
put to the owner, and **the plan of record 02 holds** (owner,
2026-11-22: "Adopt the recommendations", the third of the three choices
of section 7.5):
the two are one source, `src/samples/platform/msgsmpl.c`. The run, the
trial protocol, the interrupt routine, the clock and the end of a
connection are written once; under `MSGSMPL_LEGACY_NT` are how the
device is found, how configuration space is reached, the thread that
makes a run and its binding, and the WDM build's lifecycle, power and
claim handling, whose questions to a run (may it begin, has the device
gone, is it asked to end) have one fixed answer each in the legacy
build. The WDM builds' text after the preprocessor is what it was,
but for the file name and line numbers the remove lock's macro
records on x86; every image of either build imports the names it
imported before.

*The cell* (`test/qemu/nt4.ini`, cell `msgsmpl`, listed under `keep`):
the image copied to `System32\drivers`, `m4nload msgsmpl ... keep`
(started and left running), `msgping` (the line as the HAL reported
it) and `msgping /own` (the line asserted private), then `m4nevt`. On
section 7.3's two installations, each run twice: the first made the
expected file, the second matched it.

*What it gave*, the same in both runs of each:

| | `halapic.dll`, one processor (Setup's) | `halmps.dll`, two processors (switched) |
|---|---|---|
| start | ok, no message box, nothing in the System log but its start | the same |
| INFO | 00:05.0, `1234:11E8`, back-end edu; initialise OK, mode fake IRQ; query OK, MSI 1, MSI-X 0 | the same |
| the line (`HalAssignSlotResources`, `HalGetInterruptVector`) | vector `B2h`, IRQL 10, level, **shared**, affinity 1 | vector `B2h`, IRQL 10, level, shared, affinity 3 |
| `msgping` | connect `NO_VECTORS` (a shared line without the client's assertion), INTx fallback: 1000 sent, 1000 delivered, `RESULT FALLBACK PASS` | the same |
| `msgping /own` | connect `OK` through msi4nt: vector `B2h`, address `FEE00000h` (LAPIC ID 0), data `00B2h`, affinity 1, processor 0; 1000 sent, 1000 delivered, 0 lost, 0 duplicate, 0 late, 1000 routine entries each with the device's cause; disconnect `OK`, MSI Enable clear after it; **`RESULT PASS`** | the same, the connection's affinity 1 out of the line's 3 |

So **`msgping` passes on NT 4.0 with Service Pack 1 in QEMU**, on
`halapic.dll` installed by its Setup and on the switched `halmps.dll`
system with two processors, with the line asserted private: the
library's legacy build, as section 7.5 built it, initialises there,
connects the function's MSI on the line `HalGetInterruptVector` gave
(its vector at or above `50h`, so Q6's probe let it through; its IDT
gate confirmed), delivers every message once to processor 0, and
disconnects with MSI shown off. Without the assertion the connect is
refused, because `HalAssignSlotResources` reports the PCI interrupt as
shared, as section 9.1 expected it might; the driver then runs over the
device's own line, as a client does.

*What it does not show.* That the line is private: the assertion of
`/own` is the test's, made knowing the emulator's machine, and **how a
non-PnP client shows that its line is private is still open** (section
9.1); a target on processor 1 on NT 4.0 (the test hook of section 11.10
is in the test driver, which is a WDM driver; here the target is
processor 0, the lowest of the line's affinity); `msginfo` (its driver
is WDM); the legacy route's two-byte read of a removed function, which
stays the known limit of section 2; `q35`; Standard PC's refusal; real
hardware. The result on the installation whose Setup chose
`halmps.dll` is in section 7.6; processor 1, `q35` and Standard PC were
read afterwards, section 7.8.

### 7.8 Processor 1, `q35`, Standard PC, and a look at the STOP (2026-11-22)

What section 7.7 left unknown that could be read without a decision.
**QEMU readings** (QEMU 11.1.0, TCG), each cell run once to make its
expected file and once more to match it; [build and
test](../build-and-test.md), "NT 4.0's load probe", has the variants.

*A target on processor 1.* `msgsmplh.sys` is section 7.7's driver as a
test build with the header's hook `MSI4NT_TEST_TARGET_HIGHEST` (section
11.10), so that the connect takes the highest processor of the line's
affinity; it is in no release. On the switched `halmps.dll` system and
on the one whose Setup chose it, two processors: `msgping /own`
connects through msi4nt with affinity 2, address **`FEE01000h` (LAPIC
ID 1)**, data `00B2h`, the run bound to processor 1 by the driver's
thread; 1000 sent, 1000 delivered, 0 lost, 0 duplicate, disconnect `OK`,
**`RESULT PASS`**, on both, in both runs. So the legacy thread's
LAPIC-ID read, IDT confirmation and drain are made on processor 1 of NT
4.0 as well (they are what a connect and a counted disconnect need).
One thing differs: the driver's clock calibration, bound to processor 1,
read no advance of PIT channel 2 (`msgping` prints "latency not
measured (clock 0 and 0 counts/s)"), where on processor 0 it measured;
the latency is no part of the verdict, and why is not established.

*`q35` with the added IDE controller* (roadmap Q4's route for 2000 and
XP, [design record 09](09-q35-boot-disk.md); for NT 4.0 an item of
Phase 5). The two installations' disks on a `piix3-ide` at 0:30.0 of the
`q35` machine, no other change: **NT 4.0 SP1 starts and logs on**, with
`halapic.dll` and one processor and with the Setup-chosen `halmps.dll`
and two. `msgsmpl`: the `edu` at 0:5.0 found, the line vector `B2h`,
IRQL 10, shared, as on `pc`; `msgping` refused (`NO_VECTORS`) and
`FALLBACK PASS`; **`msgping /own` connects through msi4nt and passes**,
1000 of 1000, on both. As with processor 1, the calibration read no
clock advance on `q35` ("latency not measured"), also not established.
The guests were installed on `pc` and only moved: whether NT 4.0's
Setup installs on `q35` was not tried.

*Standard PC* (`hal.dll`; the refusal row of section 7, step 1). A
switched installation: the medium's `HAL.DLL` written over the
`halapic.dll` base's `hal.dll`, its uniprocessor kernel kept; it starts
and logs on. `MsgIrqInitialize` returns OK with **mode fake IRQ**: the
local APIC is enabled in its base register on this machine although the
HAL drives the 8259s, so section 1's first check passes. The line is
vector `3Ah`, IRQL 17, shared. `msgping`: `NO_VECTORS` (the shared line,
before anything else), `FALLBACK PASS`; **`msgping /own`: connect
`HAL_UNSUPPORTED`**, the refusal by the line's vector below `50h` (Q6's
probe; until now it was host-tested only, no guest with a PIC-mode HAL
leaving the local APIC enabled having been run), nothing written to the
device, then the INTx fallback, 1000 of 1000, `FALLBACK PASS`. The
refusal is the stated behaviour on a PIC-mode HAL. Not read: an
installation whose Setup chose "Standard PC".

*The two-processor STOP of section 7.6, one bounded look.* `m4nctl`, a
first run and five compared runs on each of: the Setup-chosen
`halmps.dll` system with **one** processor (the multiprocessor kernel and
HAL, `halmps-setup-1`); the same with two processors and `-cpu pentium3`
in place of `pentium` (`halmps-setup-p3`); the same system with
**Service Pack 6a** applied in the guest (`halmps-sp6a`, two processors;
its kernel and HAL are SP6a's `ntkrnlmp.exe` and `halmps.dll`; no key
was asked for); and, at the same time, the unchanged two-processor
variant five times as a baseline. **None of the 23 starts stopped,
the baseline's included.** About four emulators ran on the host meanwhile,
against six to ten when the STOPs of section 7.6 came. One start in
the same session did stop so, at the same address with `Fastfat.sys` on
the stack: the second run of `msgsmpl` on the two-processor `q35`
variant (repeated, and the repeat matched), so the STOP is not a matter
of the `pc` machine's chipset. This look does not tell the variants
apart: it shows each of them starting cleanly six times, and the STOP
once in 27 two-processor starts of the multiprocessor kernel in this
session against five in some thirty before it. The cause stays not
established, and a run that stops so is repeated (section 7.6). It was
investigated to a cause in section 7.9.

### 7.9 The two-processor STOP, investigated (2026-11-22)

Roadmap Phase 8's investigation of the STOP of sections 7.6 and 7.8
(owner, 2026-11-22: "Investigate the NT 4.0 STOP further", to "What
further reading do you want?").
The kernel image identifies the faulting instruction, one memory dump
shows the state at the STOP, and controlled series of starts in QEMU
measure how often it comes; **QEMU readings** (QEMU 11.1.0, TCG, the `pc`
machine, IDE, `-cpu pentium`, 64 MB), the series' tool a scratch
script and not part of the tree.

*The faulting instruction.* The installed `ntoskrnl.exe` of the
`nt4mps` installation is the medium's `I386\NTKRNLMP.EXE` (section 7.6),
time stamp `3255A937h`, image base `80100000h`. The medium's
`SUPPORT\DEBUG\I386\SYMBOLS\EXE\NTKRNLMP.DBG` carries the same time
stamp and checksum, and its COFF symbols place `80116EBEh` at
**`KeWaitForSingleObject+56h`**: `cmp byte ptr [edi], 2`, with `EDI` the
routine's first argument, the object to wait on. It is the routine's
first read of the object's header, made after the dispatcher lock is
held, hence IRQL 2 in the STOP's second parameter; the first parameter,
the address read, is 0: **the object was NULL**.

*The state at the STOP* (a dump of the guest's 64 MB taken with the
emulator stopped at the STOP screen, read through the guest's page
tables; the symbols as above). The faulting thread's stack, from the
return addresses in its frames: `NtCreateSection` ->
`MmCreateSection` -> `MiCreateImageFileMap+1A5h` ->
`MiMapImageHeaderInHyperSpace+7Ch` -> `KeWaitForSingleObject(NULL, 0,
0, 0, NULL)`: a thread creating an image section, mapping the image's
header. `MmWorkingSetList` (`8014FB44h`) points at `C0502000h`, whose
field at `+2Ch` is 0; the hyperspace PTE the header mapping uses
(`C0301400h`) is 0; `MmPfnLock` is free and `KiDispatcherLock` is held;
processor 1 is in `KiFreezeTargetExecution`, frozen by the STOP.

*`Fastfat.sys` is not in the chain.* The four `Fastfat.sys` addresses
the STOP screen lists (`80297C05h`, `80298800h`, `80296359h`,
`80296377h`: inside `FatFsdRead` and its exception handler) lie in the
trap frame's debug-register slots, which the kernel does not write for
a thread without debug registers in use: values left on that kernel
stack by an earlier read. Section 7.6's "`Fastfat.sys` on the stack"
is so, and says nothing of the cause.

*The window, read from the code.* `MiMapImageHeaderInHyperSpace`, with
the PFN lock held, finds the header PTE in use by another thread; it
stores the address of `MmImageMappingPteEvent` into
`MmWorkingSetList+2Ch` if that field is NULL, takes the dispatcher lock,
**releases the PFN lock**, and only then loads the field again and
pushes it as the wait's object. `MiUnmapImageHeaderInHyperSpace`, on
another processor and under the PFN lock, reads the field, sets it to
NULL, frees the PTE, releases the lock and pulses the event it read. If
the unmap runs in the ten instructions between the mapper's release of
the PFN lock and its reload of the field, the mapper waits on NULL and
the system stops exactly so. Two threads of the system creating image
sections at once (a start's logon runs many) are what it takes; the
emulator's processors are threads of the host, and one that the host
deschedules inside that window widens it from nanoseconds to
milliseconds. With one processor the unmap cannot run inside the window
(the mapper holds the PFN lock at raised IRQL until the dispatcher lock
is taken, and nothing else runs until its wait).

*Service Pack 6a.* Its `ntkrnlmp.exe` (time stamp `37E80077h`, from the
service pack's own files) has the same sequence at `80131FB8h`: the
field reloaded after the PFN lock is released and pushed as the wait's
object. The service pack does not close the window.

*The series* (each start a fresh overlay of the variant's image, run
until the logon's batch ended, a STOP screen, a reset or 480 seconds;
a STOP is counted only from the screen's text, its code and fourth
parameter read from video memory; the first series' starts, before the
script read the text, were classified afterwards from their saved
screens). "Loaded": one lane of these starts, twelve host processes
spinning on the host's processors, two or three more emulators of this
work and five to seven of other work on the same host. "Lighter": no
spinning processes, two other emulators of this work and other work's
guests; a host with nothing else on it could not be had, so no series
is idle. Two starts are left out, each disturbed by a second
invocation of the script that rewrote its transfer disk while it ran
(one `icount`, one "lighter" `base`).

| Series | Setting | Starts | 0xA at 80116EBE | other STOP | reset | clean |
|---|---|---|---|---|---|---|
| base, loaded | two processors, `tcg,thread=multi` (the installation whose Setup chose `halmps.dll`, `pc`) | 30 | 1 | 1 (`0x1E`) | 0 | 28 |
| base, three lanes loaded | the same, three lanes at once beside the spinning processes | 12 | 1 | 0 | 0 | 11 |
| base, lighter | the same | 28 | 3 | 0 | 0 | 25 |
| wthru, loaded | the same, both disks `cache=writethrough` | 30 | 0 | 1 (`0x1E`) | 0 | 29 |
| sp6a, loaded | Service Pack 6a's kernel and HAL, two processors | 30 | 0 | 0 | 0 | 30 |
| mp1, loaded | the multiprocessor kernel and HAL with one processor | 30 | 0 | 0 | 0 | 30 |
| up, loaded | the medium's uniprocessor kernel and `halapic.dll` written over the same installation (`halmps-setup-up`), two processors offered | 30 | 0 | 0 | 0 | 30 |
| single, loaded | two processors, `tcg,thread=single` | 30 | 0 | 0 | 29 | 1 |
| icount, loaded | two processors, `tcg,thread=single` and `-icount shift=auto` | 30 | 0 | 13 (`0x1E`) | 0 | 14 (and 3 still at the start's screen at 93 s, read before the script waited on: not counted either way) |

The two-processor Service Pack 1 kernel on `tcg,thread=multi` stopped
so in 5 of 70 starts (about 7 in 100), loaded or lighter, and the load
made no difference that these counts show (1 in 30 loaded, 3 in 28
lighter). None of 30 starts stopped so with one processor, with the
uniprocessor kernel, with Service Pack 6a, or with the disks written
through; for the last two, at that rate no stop in 30 starts would
happen about once in nine series by chance, so they are not shown to
avoid it, and SP6a's code has the window (above). The single-threaded
TCG does not start the system at all: the loader counts its 30 seconds
down, hands over to the kernel, the screen goes black and a few
seconds later the machine resets, before the kernel's banner, and the
same again (29 of 30; a screen every three seconds of one start); why
it resets was not read. With `-icount` the multiprocessor kernel
started, but 13 of 30 starts stopped with **another STOP**, `0x1E
(C0000005, A000DF46, 0, 4)` in `win32k.sys`, which came once each in
the base and writethrough series as well: a read of address 4 through
a pointer loaded from a global of `win32k.sys` that is NULL (`mov eax,
[A0121F2C]` then `mov edx, [eax+4]`), before the logon's batch began;
the routine and the global are not named here, the medium's
`WIN32K.DBG` not lining up with the loaded image's data, and its cause
is **not established**.

**What the evidence supports.** The STOP is a defect of NT 4.0's
multiprocessor kernel: a race between two threads mapping and unmapping
an image header, in which the mapper reads the wait object after
releasing the lock that guards it. It is present in Service Pack 1 and,
by its code, in Service Pack 6a. The emulator makes it likely by
letting a processor's thread be descheduled inside the window; it is
not a fault of `Fastfat.sys`, of the disk path or of the emulator's
device model, and nothing of msi4nt is loaded when it comes. No rig
setting that keeps two processors avoids it: the single-threaded TCG
does not start the system, `-icount` brings another STOP, and the
writethrough cache and Service Pack 6a are not shown to help. A run that stops so
stays a failure of the run, repeated (section 7.6); a row on one
processor (the multiprocessor kernel with one processor offered) does
not meet it.

## 8. PIC-mode HALs (open)

On a PIC-mode HAL (`hal.dll`, `halacpi.dll`) the HAL treats the LAPIC as
absent, and its own vectors are PIC vectors whose dispatch sends a PIC EOI,
never a LAPIC one, so the fake-IRQ path cannot work there. Delivery would
need:

- the LAPIC enabled without breaking PIC (virtual-wire) and NMI delivery;
- an IDT vector of the library's own, checked unused and never the LAPIC's
  spurious vector;
- an NT-compatible interrupt entry and exit, so the client's ISR runs at
  DIRQL under its spin lock with the kernel's interrupt-exit processing, as
  it would natively;
- a `KINTERRUPT` or equivalent for `KeSynchronizeExecution`;
- the LAPIC EOI.

The first two are **machine-global**, so independent copies of the library
in different drivers would have to agree on them. The options are a frozen
peer protocol (an atomic claim of the IDT gate with a recognisable stub, an
idempotent never-disable LAPIC enable), a data-only shared record behind a
permanent named kernel object, or a small resident helper after all. PIC
HALs are uniprocessor, which removes cross-CPU races. Until roadmap Q5
chooses, the library returns `MSGIRQ_STATUS_HAL_UNSUPPORTED` on these HALs.

**Decided, 2026-11-16** (owner; the former roadmap question Q5): none of
the options is taken. The refusal is permanent and is the stated
behaviour on a PIC-mode HAL; the client uses INTx there. What weighed:
the LAPIC enable and the IDT gate are machine-global, so any option gives
up the rule that the library writes nothing outside the client's own
device; the interrupt entry and exit would rest on kernel conventions no
DDK documents; and machines that run a PIC-mode HAL and have an
MSI-capable device are few. The refusal's two checks are section 1's.

**Revived for Phase 14** (owner, 2026-11-22: "Can we revive PIC-mode
path? But still allow MPS option in theory?"; NT 3.1 added the same
day): for NT 3.5, 3.51 and 3.1 on the Standard PC HAL, in the legacy
build only, by [design record 11](11-pic-mode.md), which takes the
line's own PIC vector rather than a vector of the library's own, and so
writes no IDT gate and needs no interrupt entry of its own. The text
above stands as written for 2000 and XP.

## 9. Builds

| Build | Toolchain | Covers |
|---|---|---|
| WDM | Windows 2000 DDK + Visual C++ 6.0 | 2000, XP, 2003; Vista and later through forwarding |
| Legacy NT (`MSI4NT_CLASSIC_NT`) | the 2000 DDK where its output loads on NT 4.0; else the NT 4.0 DDK (roadmap Q9). A build under the NT 3.51 DDK is no longer planned (owner, 2026-11-17) | NT 4.0 (an attempt), 2000, XP. Until 2026-11-17: NT 3.5x-XP |
| NT 3.1 (**dropped**, owner, 2026-11-17; the row as it was written) | NT 3.1 DDK, a separate export set | if the PIC path ever exists (the former roadmap Q5) and NT 3.1 has no APIC-mode HAL (the former roadmap Q8) |
| WDM, amd64 | WDK 7.1, `x64` `WNET` environment | XP x64 and Server 2003 x64; Vista x64 and later through forwarding ([03](03-hosted-builds.md), section 5) |
| Hosted (`MSI4NT_LOADS_ON_9X`, with either WDM build) | as the WDM build it modifies | the same systems, plus loading (and refusing) on Windows 98 and ME ([03](03-hosted-builds.md)) |

Since the library is compiled into the client, these are the client's
builds; the library's own tests build its sample drivers each way
([build and test](../build-and-test.md)).

### 9.1 Roadmap Q9 from the kits, not run (2026-11-21)

Phase 5's preparation, which the owner allowed on 2026-11-21 (owner,
2026-11-21: the probe and control images of section 7 built, and the
replacement for the routines NT 4.0 lacks worked out on paper; Phase 5
itself not started, no guest started). **Everything here is from the
kits and was not run**: the import tables of the images `test/build`
makes (`link /dump /imports`) against the NT 4.0 DDK's (4.0.1381)
`NTOSKRNL.LIB` and `HAL.LIB`, free and checked, which list the same
names, and its `NTDDK.H`. No binary of NT 4.0 was read and nothing was
loaded on NT 4.0.

**The images built for 2000 and XP (x86), against the NT 4.0 DDK's
libraries:**

| Image (configuration of `test/build`) | Imports | Not in the NT 4.0 DDK's libraries |
|---|---|---|
| default (WDM): `default`, `isa` | 32 | 5: `MmGetSystemRoutineAddress`, `IoIsWdmVersionAvailable`, `IoGetAttachedDeviceReference`, `KeQueryActiveProcessors`, `KeQueryInterruptTime` |
| default without publishing (`nopublish`) | 29 | the same 5 |
| default without the history (`nohistory`) | 31 | 4: the same less `KeQueryInterruptTime` |
| default, `MSI4NT_CALLER_AFFINITY` (`caller`) | 27 | 4: `MmGetSystemRoutineAddress`, `IoIsWdmVersionAvailable`, `IoGetAttachedDeviceReference`, `KeQueryInterruptTime` |
| hosted | 12 | 1: `IoIsWdmVersionAvailable` |
| legacy (`MSI4NT_CLASSIC_NT`; also `legacynohist`) | 24 | **2: `KeSetSystemAffinityThread`, `KeQueryActiveProcessors`** |
| legacy, `MSI4NT_CALLER_AFFINITY` (`legacycaller`) | 18 | 2: `KeSetSystemAffinityThread`, `KeRevertToUserAffinityThread` |

So the survey's finding of 2026-11-17 is confirmed and there is **no
third name**: of the legacy build's 24 imports the NT 4.0 DDK's
libraries carry 22, and every HAL import (`HalGetBusDataByOffset`,
`HalSetBusDataByOffset`, `KeGetCurrentIrql`, `KfRaiseIrql`,
`KfLowerIrql`) is among them. The WDM builds are no candidates for NT
4.0 at all: they import the version test and the run-time resolver
that the legacy build exists to leave out, and resolve
`KeSetSystemAffinityThread` through the second; that is the reason for
the legacy build (section 7), now shown for every configuration. Over
every x86 configuration the images import 35 different names, and the
NT 4.0 DDK lacks 7 of them: the 5 of the default build, the affinity
routine and the revert routine.

**The header under the NT 4.0 DDK.** Compiled against the NT 4.0 DDK's
headers, the legacy build needs two things the kit does not give:
`ULONG_PTR` (the kit has no `basetsd.h`) and a declaration of
`KeQueryActiveProcessors`. Nothing else in the header failed to compile.
Both are behind `MSI4NT_NT4_DDK` (section 7.1; proposed that day, the
name accepted by the owner on the same day), and the
image built that way imports the same 24 names as the Windows 2000
DDK's legacy build (`ObfReferenceObject` and `ObfDereferenceObject`,
`KeGetCurrentThread`, `KfRaiseIrql` and `KfLowerIrql` included: the
two kits' macros come to the same names).

**What the kits say of the HAL's part.** `HalGetInterruptVector` and
`HalAssignSlotResources` are declared by the NT 4.0 DDK's `NTDDK.H`
with the parameters the Windows 2000 DDK gives them (the interface
type, bus number, bus-relative level and vector, and the IRQL and
affinity returned; the registry path, driver and device object, bus
type, bus and slot number, and the `CM_RESOURCE_LIST` returned) and
are in its `HAL.LIB`, as are `HalGetBusData`, `HalSetBusData`,
`HalTranslateBusAddress` and the two by-offset routines the library
imports; `IoReportResourceUsage`, `IoAssignResources` and
`IoQueryDeviceDescription` are in its `NTOSKRNL.LIB`.
`CM_SHARE_DISPOSITION` has the same three values as in the Windows
2000 DDK. The x86 interrupt object's dispatch code length is 106 in
both kits' headers (`NORMAL_DISPATCH_LENGTH`), which says that the
interrupt object carries its own dispatch code on NT 4.0 as on 2000:
the IDT confirmation's window (section 2, step 4) is no less grounded
there, and is not shown there. **How the two HAL routines behave on
`halapic.dll` and `halmps.dll` is not in the kits** (the NT 4.0 DDK at
hand carries no documentation): which vector and IRQL the MPS HALs
give a PCI line, whether the vector is at or above `50h` (Q6's probe),
whether a PCI line is ever private there, and what
`HalAssignSlotResources` gives as the interrupt's share disposition.
Those are read on a guest at step 4 of section 7, after the first
step (section 7.2), which asks the HAL nothing.

**What NT 4.0 lacks of Plug and Play, and what a driver gives the
library instead.** NT 4.0 has no PnP manager: no physical device
object, no start request with translated resources, no
`IRP_MN_READ_CONFIG`, no PnP interrupt arbiter and no rebalance.
The classic ISA claim reserves the interrupt through the older
resource reporter described below. A non-PnP NT 4.0 client finds its
function by its own scan (`HalGetBusData` on
`PCIConfiguration`, bus by bus and slot by slot, for its vendor and
device ID), claims its resources with `HalAssignSlotResources` (which
records them for the driver and returns them, raw), translates the
interrupt with `HalGetInterruptVector` from the bus-relative level and
vector in that list (`PCIBus`), and hands the library what a WDM
client hands it: `PhysicalDeviceObject` NULL, the bus, device and
function, and `LineInterrupt` (the vector, IRQL and affinity returned,
level-sensitive, and the share disposition of the claimed
descriptor). The library's side of that is built: configuration
access is `HalGetBusDataByOffset` and `HalSetBusDataByOffset` with the
client's bus and slot (section 5). The older classic build excluded
ISA claims. The owner removed the build split on 2026-11-28, with
classic routine lookup through the export reader and reservation
through `IoReportResourceUsage` (record 05, section 2.6). What no kit
settles in the earlier account is whether that call order is right on
the MPS HALs, and **how such a client shows that its
line is private** (section 7, step 4): if `HalAssignSlotResources`
gives a PCI interrupt as shared, only the client's
`MSGIRQ_CONNECT_FLAG_PIN_PRIVATE` can admit it, and the client must
know what it asserts; the kernel's refusal of an exclusive connect
where another driver is connected on the vector (seen on 2000) covers
drivers connected now, not a device without a driver on the same
input.

## 10. The copy's end: `MsgIrqUninitialize`

Decided by the owner (2026-11-16). `MsgIrqInitialize` on the fake-IRQ
path maps the local APIC page (section 1, step 1) and keeps the mapping
for the LAPIC-ID reads of every connect and re-arm (section 4). Until
this call existed nothing gave the mapping back, so every load of a
client that unloads left one page of system address space mapped on an
APIC-mode HAL. `ULONG MsgIrqUninitialize(VOID)` ends the copy: it unmaps
the page and returns the copy to "not initialised", so that
`MsgIrqInitialize` may be called again in the same image.

**When it is legal, and what it returns.**

| The copy | Result | What changed |
|---|---|---|
| the caller is above `PASSIVE_LEVEL` | `MSGIRQ_STATUS_INVALID_PARAMETER` | nothing |
| not initialised: `MsgIrqInitialize` never ran, failed (`INVALID_PARAMETER` for its table), or the copy was ended already | `MSGIRQ_STATUS_OK` | nothing: there is nothing to end |
| initialised and holding a live connection (either path, connect or attach mode, armed or not, including one a failed disconnect left live), an ISA claim held or kept or a function's membership of one, or any connection quarantined since the image was loaded | `MSGIRQ_STATUS_IN_USE` | nothing: the mapping stays, the mode stays, every `Info` stays valid |
| initialised and holding none of these | `MSGIRQ_STATUS_OK` | the copy is ended (below) |

The first test is the IRQL, so the answer above `PASSIVE_LEVEL` does not
depend on the copy's state. `IN_USE` is one answer for all three kinds
of holding because the client's remedy is one: end what it holds and
call again, or, where what it holds is for the boot, stay loaded. A
**quarantined** connection and a **kept** claim are for the rest of the
boot (section 2; record 05, section 2.4): their interrupt object, their
trampoline record and, for a claim, its owner object and its report stay
and point into the image, so a copy that has quarantined or kept
anything is never ended, and the client that got `IN_USE` for that
reason has already set its `DriverUnload` to NULL. A quarantined
connection leaves the connection list when its `Info` is consumed, so
the copy counts its quarantines in its global block (a count that is
never reset: once it is not 0 nothing ends the copy, so no later
`MsgIrqInitialize` can run in this image); a kept claim stays on the
claim list.

**What ending the copy does**, in order: under the library's lock the
copy is marked not initialised, its mode becomes `MSGIRQ_MODE_NONE` and
the mapping's address is taken out of the global block; the lock is given
back; the page is unmapped (`MmUnmapIoSpace`, which is in every build's
import set already); the history notes UNINIT ([record 08](08-event-history.md),
kind 129) and is copied into the registry one last time; the published
state is switched off and the client's `MSGIRQ_HOST` table is dropped, so
no routine of the client's is called after the return. After it the
calls answer as before the first start: `MsgIrqGetMode` says
`MSGIRQ_MODE_NONE`, `MsgIrqReadHistory` reads the ring, and a call that
needs a started copy returns `MSGIRQ_STATUS_NOT_INITIALIZED`.

**Nothing was mapped.** On a PIC-mode HAL refused at initialization (no local APIC, or one that does not answer or is software-disabled), with an x2APIC, on Windows 98
and ME, on Vista and later (the native path, or `MSGIRQ_MODE_NONE` in a
`MSI4NT_NO_NATIVE` build) and in a copy whose affinity routines a hosted
build could not resolve, `MsgIrqInitialize` kept no mapping (where it
mapped the page for the probe and then refused the HAL, it unmapped the
page itself). A PIC-mode HAL whose local APIC is enabled is not refused at initialization: `MsgIrqInitialize` maps the page and starts the thread, a PIC vector is refused only at a connect, and the mapping and the thread stay until `MsgIrqUninitialize`. The call is the
same there: it refuses on the same conditions (a native connection is a
live connection), and otherwise marks the copy not initialised and
unmaps nothing. A client therefore calls it on every system without
asking the mode. It is **idempotent**: a second call finds the copy not
initialised and returns `OK`.

**Everything else the copy got at its start**, and who owns it:

| Resource | Where it comes from | At `MsgIrqUninitialize` |
|---|---|---|
| the local APIC page's mapping | `MsgIrqInitialize`, the fake-IRQ path | unmapped |
| the library's thread (section 11; not in a `MSI4NT_CALLER_AFFINITY` build) | `MsgIrqInitialize`, the fake-IRQ path | told to end, joined on its thread object, the reference dropped; before the unmap |
| the addresses of resolved kernel and HAL routines (the affinity pair, the native pair, the registry routines, the claim's routines, the time) | `MsgIrqInitialize`, through `MmGetSystemRoutineAddress` or the host's `Resolve` | nothing to release; resolved again by the next start |
| the copy of the client's `MSGIRQ_HOST` table | `MsgIrqInitialize` | dropped: not called again |
| the two locks | events in the global block, initialised by `MsgIrqInitialize` | no kernel resource; initialised again by the next start |
| the event history's ring and the staging buffer | the global block, in the image | kept: `MsgIrqReadHistory` still reads the ring, and a later start goes on with its sequence numbers |
| the published state's keys and the `History` value (`HARDWARE\msi4nt-state\<copy>`) | written at the calls, each write opening and closing its own handles (record 07, section 10) | no handle is held; the keys are volatile and stay until the restart, as the last report of what the copy did, the UNINIT event at its end |
| the driver's record of upper translations (`HARDWARE\msi4nt\<service>`, record 05, section 2.9) | written at a claim, its handle closed in the same call | stays: it is the driver's for the boot, across unloads, by design |
| a connection's interrupt object, trampoline record, `Info` and MSI-X table mapping | `MsgIrqConnect` | owned by the connection: released by the `MsgIrqDisconnect` that consumes `Info`, or kept for the boot by a quarantine; while one exists the call refuses |
| a claim's owner device object and its report to the system | `MsgIrqIsaClaim` | owned by the claim: released by `MsgIrqIsaRelease`, or kept for the boot; while one exists the call refuses |
| the firmware tables a claim reads (mappings), the thread's affinity | within one call | released before that call returns |

So the mapping and, since 2026-11-17, the thread are what the copy's
start acquires that needs a release. The call itself added no import;
the thread's are section 11.8's.

**Serialisation is the caller's.** The caller guarantees that no other
call of this copy is in progress or can start until
`MsgIrqUninitialize` has returned, and that after an `OK` nothing but
`MsgIrqInitialize` follows. The call takes the library's two locks for
its check and its state change, so it sees the lists whole and waits for
a call that already holds a lock; it does **not** hold off a call that
has passed its own "initialised" test and has not yet taken the lock,
and such a call would go on against an unmapped page. The library does
not close that window, for two reasons. Closing it needs a rundown
reference taken and dropped by every entry point, including those that
run at DIRQL, which is a cost on every call for a guarantee the two
places this call belongs in already have: in `DriverUnload` every device
object is gone and Windows runs no dispatch routine of the driver, and
in a `DriverEntry` of the usual Plug and Play shape that is about to
fail no device object exists yet. A `DriverEntry` that has itself
created an object or connected an interrupt before it fails must first
withdraw what it exposed and wait out any caller, as an unload does.
The first initialization runs on one thread before any other library
call. A later `MsgIrqInitializeForDriver` at `PASSIVE_LEVEL` can supply
or replace the driver object for automatic ISA claims and keeps the
copy's existing host settings. The client must stop its threads, work
items, timers and DPCs that call the library before its image goes.

**Where a client calls it.** Last in its `DriverUnload`, after every
device object's teardown has ended its connection and released its
claim, and in a `DriverEntry` that fails after initialization succeeded
(Windows calls no `DriverUnload` then). A client whose
`DriverUnload` is NULL because the library keeps something never
reaches the call and needs none. **The call is required** wherever
initialization chose the fake-IRQ path. It ends and joins the
library's thread (section 11.5), which runs code of the image. (Until
that thread existed, 2026-11-17, a client that omitted the call was
correct and one page of mapping poorer per load; in a
`MSI4NT_CALLER_AFFINITY` build that is still all it costs.)

**A second start.** Initialization after an `OK` decides the path
again and maps again. It is a new start to the published state (a new
`LoadTime`, record 07, section 3, and a table with no entries) and
another INIT in the same ring.

**The header's version.** `MSI4NT_VERSION` is not changed by this
addition: no version has been released, and what the number is and how
it moves is decided at the first release cut (owner, 2026-11-16). The
cut gives the header that has this call its number, and the release
notes of that version name the call as part of what the number means.
Until then a client that must compile against a header with or without
the call tests `#ifdef MSGIRQ_CALL_UNINITIALIZE`, which the header
defines with it.

**Tests.** The decision (every refusal alone and together, the no-op
cases, start, end and start again with the mapping counted, a refusal
changing nothing, a quarantine refusing for good) is `MsgIrqpUninitDecide`
in the header's pure part, run by the host tests
(`test/host/test_core.c`). The kernel half is exercised by the test
driver, whose unload ends its copy, starts it again and ends it again
and logs each result ([build and test](../build-and-test.md)).

**Run, 2026-11-16** (XP SP3, `halmacpi`, QEMU `q35`, two processors; no
other system or HAL yet). The default and the hosted test driver were
installed over each other on the `edu` device sixteen times, so that
each install unloaded the other image. Every one of the sixteen unloads
wrote `uninit-init-uninit PASS` (the end, a second start in the mode of
the first, the second end, and an end of the ended copy, each `OK`) and
`uninit-mapping-released PASS` (the page's address valid before the end,
not valid after it, and a mapping made again by the second start); each
of the seventeen starts wrote `uninit-while-connected-in-use PASS`
(`IN_USE`, the mode unchanged, the pings after it delivered) and
`RESULT PASS`. The system's count of free page table entries
(`\Memory\Free System Page Table Entries`) read 37290 before the
sixteen switches and 37290 after them; the header before this call
would have left one page mapped for each of the loads unloaded.

## 11. The library's thread: the processor-bound work

Decided by the owner (2026-11-17), closing the roadmap's former question
Q17: **the library does its processor-bound work on a thread it owns.
The caller's thread affinity is never touched, and the default build
does not refer to `KeRevertToUserAffinityThread` at all.** The method of
section 4 (bind the caller's thread, then revert it) is kept as an
option of the build, chosen by a macro. If the library's thread cannot
be created the operations that need it fail with a status of their own;
there is no automatic fallback to the caller's thread.

**Status: built** (2026-11-17; the design was reviewed and revised
before the code), in the default, hosted and legacy builds, with the
option. Host-tested, compiled in every configuration, and run in QEMU
on Windows 2000, XP and XP x64 (11.10).

**Decided by the owner as well** (2026-11-17): that the thread is
created in `MsgIrqInitialize` (11.2), with the requirement on
`MsgIrqUninitialize` that follows from it (11.5: before the image goes,
and after a `DriverEntry` that fails once `MsgIrqInitialize` has
succeeded); that `MsgIrqInitialize` returns `OK` when the thread cannot
be created (11.6); the macro's name, `MSI4NT_CALLER_AFFINITY` (11.7);
and that `MSI4NT_VERSION` stays 1 (11.9).

**Decided by the owner** (2026-11-17, later the same day, after the
change had been built, run and reviewed): **in the default build the
library's thread also makes the kernel's connect and disconnect of an
interrupt object**, at every site (the exclusive connect, the
release's disconnect, the disconnect after a refusal at the IDT
confirmation, the connect and the disconnect of the claim's listen;
11.1), so that a client of the default build on the fake-IRQ path that
keeps the calling rules may rely on these library operations
preserving its thread's existing affinity override. The option's build
(11.7) keeps making the two calls on the caller's thread; that it can
discard a caller's system-affinity override there, in
`MsgIrqIsaClaim`'s listen connect and disconnect too, is a documented
limitation of the option. What a client may **not** assume: that
Windows' own calls preserve a thread's affinity, that a thread that is
not bound returns on the processor it called on, that the client's own
callbacks preserve it, or that the native path (Vista and later) or
the option's build inherits the guarantee. How the change came about:
the first run with the caller bound to a processor (11.10) showed that
the three operations were not all that touches the calling thread's
affinity. A bound caller was found free again after
`IoConnectInterrupt` and after `IoDisconnectInterrupt` on its own
thread, so the caller's affinity was still lost at a connect and at a
disconnect.

Why: at three places the library must run on one particular processor.
Doing that on the caller's thread needs two routines the Windows 2000
driver kit's headers do not declare. Microsoft documents the first,
`KeSetSystemAffinityThread`, from Windows 2000, with the migration it
performs below `DISPATCH_LEVEL`; no Windows 2000 contract was found for
the second, and reverting to the *user* affinity discards a system
affinity the caller had set, which put a rule on every caller (section
4). A thread of the library's own has no affinity anyone else set, so
it needs the first routine only and gives nothing back.

### 11.1 What is bound work, and who asks for it

Three operations, all on the fake-IRQ path only, each asked for by a
call that holds the library's lock at `PASSIVE_LEVEL`:

| Operation | What it does on the target processor | Asked for by |
|---|---|---|
| the LAPIC-ID read (section 4) | reads the ID register through the copy's mapping | `MsgIrqConnect`, before the exclusive connect; `MsgIrqReArm` |
| the IDT confirmation (section 2, step 4; x86 only) | at `DISPATCH_LEVEL`, reads the IDT's gate for the vector and compares its target with the interrupt object just connected | `MsgIrqConnect`, after the exclusive connect, and its check of a shared claim's first member (record 05, section 2.8) |
| the drain (section 2) | runs there at `PASSIVE_LEVEL`, once | whatever releases a connection: `MsgIrqDisconnect`, and the unwind of a connect that failed after its first device write and confirmed the disable |

**Two more calls are made by the thread, bound to no processor of the
library's choosing**: `IoConnectInterrupt` and `IoDisconnectInterrupt`,
wherever the fake-IRQ path makes them (the exclusive connect of
`MsgIrqConnect`; the disconnect of a release and of a connect refused
at the IDT confirmation; the connect and the disconnect of the claim's
listen, record 05). No contract was found for what the two do to the
affinity of the thread that calls them. Observed (11.10, on the systems
named there, with two processors): a thread bound to one processor with
`KeSetSystemAffinityThread` is no longer bound when either call has
returned. The explanation taken for it, that the kernel binds the
calling thread to the interrupt's processors in turn and then reverts
it to its user affinity, is an inference from that observation on the
systems tested and **not a documented guarantee**: the public
documentation of the two routines establishes their external behaviour
only, and says nothing of the calling thread's affinity either way.
Made on the caller's thread they would undo exactly what this
section exists to leave alone, and a build that never names
`KeRevertToUserAffinityThread` would still have its effect. So the
caller posts each as a request like the others (the arguments and the
answer in the global block, the same two events, the lock held), and
the thread makes the call without binding itself first: whatever the
kernel does to the calling thread's affinity it does to the library's
thread, which the next bound request binds again. A disconnect request
that finds no thread (only a caller that broke the exclusion around
`MsgIrqUninitialize`, 11.5) is made on the caller's thread rather than
not at all: an interrupt object is never left connected behind a record
that is being freed. A connect request that finds none fails, with
nothing connected.

Nothing else in the library is bound or handed to the thread: not the
query, not the claim's report or its release, not the quarantine, not
the native path.

The entry points, checked one by one in the header: `MsgIrqInitialize`,
`MsgIrqUninitialize`, `MsgIrqConnect`, `MsgIrqReArm` and
`MsgIrqDisconnect` each test `KeGetCurrentIrql() == PASSIVE_LEVEL`
and return `MSGIRQ_STATUS_INVALID_PARAMETER` above it, before they
take a lock or touch a device; the three that ask for bound work take the library's lock
(an event waited for without limit) before they reach it. `MsgIrqArm`
and `MsgIrqDisarm`, the only calls allowed above `PASSIVE_LEVEL`, are
reserved, do nothing and ask for nothing. So **no request to the thread
is ever made, and no wait for it ever happens, above `PASSIVE_LEVEL`**.

**`PASSIVE_LEVEL` is necessary and not sufficient.** The calls that
take the library's lock (`MsgIrqConnect`, `MsgIrqReArm`,
`MsgIrqDisconnect`, `MsgIrqUninitialize`, and the claim's two) block,
and the IRQL test cannot see the rest of what blocking needs. The
caller's contract, which the library does not and cannot check:

- *A context in which waiting is allowed*: a non-arbitrary thread
  context (`DriverEntry`, `DriverUnload`, a PnP or power dispatch at
  `PASSIVE_LEVEL`, a system worker, a thread of the client's own), as
  Microsoft requires of a wait without a zero timeout. A routine that
  runs in whatever thread happened to be current is not one.
- *No entry into the same copy from within one of its calls.* The
  library's lock is an event, not a recursive lock: a second entry on
  the thread that holds it waits for itself. That covers the client's
  own routines the library calls (pool, configuration access, the
  resolver, the trace hook), and a kernel APC of the client's delivered
  to the calling thread: the library's waits are not alertable, which
  does not hold off a kernel-mode APC, and the lock does not either.
- *No lock of the client's held across the call that raises the IRQL*
  (a spin lock, an ordinary fast mutex: the call would then not be at
  `PASSIVE_LEVEL`), **and none on which a dependency could close**: a
  lock that the client's interrupt routine, one of the routines above,
  a configuration operation's completion or a concurrent teardown of
  the same device also takes. A lock that sleeps and is taken by none
  of those may be held.
- *The library's thread is not a caller.* It never enters an API call,
  never posts a request and never joins itself: its routine calls
  nothing of the client's and nothing of the API, so this cannot arise
  from the library's own code. The posting and the joining routines
  nevertheless compare the current thread with the library's before
  they take any lock and refuse (a request: failed; a join: skipped,
  `MSGIRQ_STATUS_INVALID_PARAMETER` from `MsgIrqUninitialize`), so a
  client that somehow got its code onto that thread gets a refusal and
  not a wait for itself.

### 11.2 The thread's life

**Created by `MsgIrqInitialize`**, as its last step on the fake-IRQ
path: after the system, the routines and the HAL probe have all said
that the path is available, and before the mode is set. **Ended and
joined by `MsgIrqUninitialize`.** Between the two the copy has exactly
one such thread, idle (waiting on an event) except while a request is
served, and the copy's mode is `MSGIRQ_MODE_FAKE_IRQ` exactly when the
thread exists. On every other path (Vista and later, a PIC-mode HAL,
Windows 98 and ME, a hosted build whose resolver lacks a routine) no
thread is created. A hosted build asks its resolver for the thread's
routines on the fake-IRQ branch only; a default or legacy build has
them as static imports of the image whatever path is chosen at run
time (11.8), and calls none of them elsewhere.

*Why at the start and not at first need.* Three places were weighed:

| Created | For | Against |
|---|---|---|
| in `MsgIrqInitialize` (chosen) | The caller is `DriverEntry`: documented to run in a system thread at `PASSIVE_LEVEL`, which is what `PsCreateSystemThread` wants on Windows 2000 (a handle made outside the system process there belongs to that process). One caller, by the call's existing contract, so the creation races with nothing and needs no lock. One place where it can fail, before any device is known. A connect, a re-arm and a disconnect can then never find the thread missing halfway: every unwind of section 2 keeps its present form | An idle thread (a kernel stack and a thread object) in every client image on an APIC-mode HAL before Vista, also in one that never connects. `MsgIrqUninitialize` becomes **required** before the image goes wherever the fake-IRQ path was chosen (11.5) |
| lazily, in the first connect that needs it, ended in `MsgIrqUninitialize` | No thread in a copy that never connects | The creation happens under the library's lock in whatever context the client connects from: a new rule on `MsgIrqConnect`'s caller on Windows 2000 (system process), which a hosted build could not check. A second failure point inside the connect. `MsgIrqUninitialize` is required all the same once a connect was made, so the obligation is the same and harder to state |
| with the first live fake-IRQ connection, ended and joined when the last one goes | A client that ends its connections and omits `MsgIrqUninitialize` stays safe to unload; no idle thread | A creation and a join at every start and stop of a single-device driver, the join made under the library's lock inside the disconnect; the Windows 2000 context rule on every connect; the most states to test |

The first is taken because the calling context is the documented one
and the failure is single and early. The price is the requirement of
11.5, which the [API](../../using/api.md) already states as a rule
("Call `MsgIrqUninitialize` before the image goes") and every sample
already follows.

*How it is made, and the reference a join needs* (the rules design
record 02, section 5.1, "How a thread is made, joined and unmade",
arrived at; they apply here unchanged):

1. `MsgIrqInitialize` initialises the two events (synchronisation
   events, **not signalled**) and the request record in the copy's
   global block, then calls `PsCreateSystemThread` with a NULL
   `ProcessHandle` (the system process) and no client ID (WDM builds:
   with `OBJ_KERNEL_HANDLE`, which exists from Windows 2000 and does
   **not** lift Windows 2000's requirement that the creation be made
   in the system process: it is the caller being `DriverEntry` that
   meets it; the legacy build: with no attributes, 11.8). The thread's
   routine, the request record and the events are in the image's
   ordinary non-paged code and data, never in a section that is
   discarded after initialisation.
2. The thread's first act is to reference its own thread object
   (`PsGetCurrentThread`, `ObReferenceObject`: a reference by pointer
   has no failure), store the pointer in the global block and set the
   *done* event. It then waits for work.
3. The creator waits for that event, without limit (it depends on
   nothing but the new thread being scheduled), and closes the handle
   in the context that opened it. From here on the thread can always
   be joined. The handle is not what is joined on: a wait through the
   handle would need a routine the Windows 2000 DDK does not declare,
   and `ObReferenceObjectByHandle` can fail.
4. If `PsCreateSystemThread` fails there is no thread and nothing of
   one to undo: 11.6.

*How it ends.* `MsgIrqUninitialize`, when it has decided that the copy
ends (nothing held, section 10), takes the thread's pointer out of the
global block under the library's lock together with the mapping's
address, gives the lock back, posts the request *end*, **waits without
limit for the thread object itself** and then drops the reference. The
thread ends only through `PsTerminateSystemThread`, which does not
return: its last instructions are the kernel's, not the image's. There
is no "exited" event, because a thread that set one would still be
inside the image when the waiter went on. Only after the join is the
local APIC page unmapped (the thread reads through that mapping), and
only then does the call return. A call that refuses (`IN_USE`) leaves
the thread as it is.

The thread stays bound to whichever processor its last request named.
It is the library's own, nothing else runs on it, and it is idle
between requests, so nothing needs it "returned": the library calls
`KeSetSystemAffinityThread` with a single bit before each request's
work and never widens the mask again itself (which would take
`KeQueryActiveProcessors`, one more routine, for no effect). After a
request for the kernel's connect or disconnect (11.1) the thread's
affinity is whatever the kernel left; the next bound request sets it.

### 11.3 A request, and how the caller waits

The copy's global block holds one request record (the operation, the
processor, and for the IDT confirmation the vector and the interrupt
object's address; the answer: the LAPIC ID, or confirmed or not), a
*work* event and a *done* event, both synchronisation events. Beside
the record it holds the arguments of the kernel's connect, the object
of its disconnect, and the connect's status and object (11.1).

Both events start not signalled. Every wait is
`KeWaitForSingleObject(..., Executive, KernelMode, FALSE, NULL)` and
every signal `KeSetEvent(..., 0, FALSE)`. A synchronisation event
keeps its signal until one waiter consumes it, so a post made before
the other side waits loses nothing, and the creator's consuming of the
start-up signal leaves *done* clear for the first request.

The caller, at `PASSIVE_LEVEL` and holding the library's lock: fills
the record (for the kernel's connect or disconnect, the arguments
beside it), sets *work*, and waits for *done* without limit and not
alertably. The thread wakes on *work*, serves the request, writes the
answer and sets *done*. The caller reads the answer and goes on.

**Two classes of request**, which the thread serves differently:

- *The three bound operations* (the LAPIC-ID read, the IDT
  confirmation, the drain; 11.1). The thread first binds itself to the
  request's processor (below `DISPATCH_LEVEL` the routine returns with
  the thread running there) and then does the operation, which is a
  few instructions of the library's own that wait for nothing (a
  register read; a raise, a table read and a lower; nothing). What can
  delay such a request is the binding: the target processor not coming
  down to `PASSIVE_LEVEL`, which delayed the caller-thread method
  equally.
- *The kernel's connect and disconnect* (11.1). The thread does **not**
  bind itself. It calls `IoConnectInterrupt` or `IoDisconnectInterrupt`
  with what the caller put in the block and stores what comes back.
  These are not a few instructions of the library's: they are calls
  into the kernel's interrupt connection machinery, which has its own
  internal synchronisation that the library neither sees nor controls.
  Nothing is claimed here about how long they take or about what they
  wait for inside the kernel. The library relies on what Microsoft
  documents of the two routines: they are called at `PASSIVE_LEVEL`,
  which the thread supplies, and the interrupt object is connected, or
  disconnected, when they return. The caller made the same two calls
  on its own thread, under the same lock, before this change; what
  changed is which thread is inside the kernel, not what is waited
  for.

Common to both:

- **No timeout**, for either class. The reason is not that a request
  is short; for the second class that is not known. It is, first,
  *synchronous completion*: the thread sets *done* only after the
  operation, or the kernel's call, has returned, so when the caller's
  wait ends the answer is final and nothing of the request is still in
  progress. It is, second, *lifetime protection*: a caller that gave
  up would leave a request the thread may still serve, writing into a
  record and an argument block the next caller has reused, or
  connecting an interrupt object for a caller that has already unwound
  and freed what the object points at. So the wait lasts as long as
  the request does. The library promises neither a bound on that time
  nor that the kernel's two calls do not block.
- **The record is in the global block**, not on the caller's stack, so
  the thread never touches a caller's stack and the record's lifetime
  is the image's.

**The lock.** Every request is made by a call that holds the library's
lock (and, in a build that publishes, the publishing lock above it:
record 07). The order is: publishing lock, library lock, then the
request. **The thread takes no lock of the library's: neither the
library's lock nor the publishing lock.** It reads the request
record and the mapping's address, and for the IDT confirmation the
processor's own IDT, and it calls none of the client's routines (no
pool, no configuration access, no resolver, no trace hook); for the
kernel's connect it hands the kernel what the caller put in the block
(the library's trampoline, the client's spin lock pointer). So the
work is done *without* the library's lock by the thread while the
caller *keeps* it, and **the thread itself adds no order among the
library's locks**: it acquires neither of them, and between requests
it waits for nothing but its own *work* event.

**That is not a statement about the kernel's internal
synchronisation.** In a bound operation the thread waits for nothing
once it is bound. In a request for the kernel's connect or disconnect
it is inside the kernel's routine until that returns, and takes part
in whatever that routine uses internally, exactly as the caller's
thread did when it made the same call. What the design can say is
narrower: the caller holds the library's lock (and the publishing
lock, in a build that publishes) across the call, as it did before,
and no code that runs because of the call asks for either lock. The
claim's listen routine only counts, and a client's interrupt routine
must not enter the copy (11.1's rule, which stays necessary).

Nor is it a statement about the caller: what the caller may hold
across the call is 11.1's rule, and a caller that breaks it can still
deadlock, with or without the thread.
What the held lock gives the thread is that
nothing it reads can change under it: the connection is not on its way
out, the interrupt object compared against stays connected, and the
mapping stays (it is unmapped only after the join).

**Concurrent callers.** There are none at the record: the library's
lock already serialises connects, re-arms and disconnects of one copy
against each other, so one record and one pair of events are enough,
and a second caller waits for the lock exactly as it does now. Two
client drivers are two images, two copies and two threads, and share
nothing (the invariant of section 3).

### 11.4 The drain still runs on the target processor, before the teardown goes on

The drain's meaning is section 2's and does not change: after the
function's enable bit has read back clear, something of the library's
must have run at `PASSIVE_LEVEL` on the target processor before
`IoDisconnectInterrupt`, because that processor reaches `PASSIVE_LEVEL`
only after every interrupt pending above it has been dispatched, to the
still-connected trampoline.

With the thread: the releasing call (lock held, the enable bit read
back clear, or the function proven absent) posts the request *drain*
for the connection's processor and **waits for *done***. The thread
binds itself to that processor, is then executing there at
`PASSIVE_LEVEL`, and sets *done* from there. `IoDisconnectInterrupt`
is called only after the wait returns. So the order "disable confirmed,
ran on the target processor at `PASSIVE_LEVEL`, disconnect" is kept
exactly; what changes is which thread did the running. That it is not
the caller's makes no difference to the argument, which is about the
processor's pending interrupts and not about a thread.

*What the argument rests on, as before.* Microsoft's documentation of
`KeSetSystemAffinityThread` establishes one thing: called below
`DISPATCH_LEVEL` with a valid mask, it returns with the thread running
on a processor of the mask. It documents a migration, **not a way to
drain a message**. That a thread running at `PASSIVE_LEVEL` on the
target means every accepted message has been dispatched is this
design's inference, from interrupts being enabled there and from
section 2's order (the disable confirmed by its read-back, a
completion not passing the function's earlier posted writes) and its
assumptions about the HAL's dispatch; it is what roadmap Q3 validates
on each APIC-mode HAL, and the thread neither strengthens nor weakens
it. Q3's runs stay a separate matter from the migration.

*An acknowledgement only from the target.* The request is refused
before it is posted when the processor number is not a bit of
`KAFFINITY` (the single-bit mask is built in that type's width, never
as a 32-bit shift on amd64) or not one of the system's active
processors (`KeQueryActiveProcessors`): a connect whose line names no
active processor fails before any write (`MSGIRQ_STATUS_NO_VECTORS`,
as for an empty affinity). After the binding the thread reads the
local APIC's ID where it runs; for a drain the caller compares it with
the destination the connection's message carries (a re-arm reads the
ID to program it, and has nothing to compare it with), and
a drain whose answer is not that ID **does not count**: the disconnect
is not made, the connection stays live and the call returns
`MSGIRQ_STATUS_CONFIG_ACCESS`, as when the disable could not be
confirmed. On the systems in range (no processor groups, no processor
added or removed while the system runs) this cannot be met; it is
there so that a stale or absent target can never produce a drain that
was not one.

On a uniprocessor system, or with a line whose affinity is one
processor, the request is made in the same way: the thread running at
all at `PASSIVE_LEVEL` is the drain.

**The unwind of a failed connect** keeps its cases (section 2):

| The connect failed | Bound work in the unwind |
|---|---|
| before the exclusive connect (a check, an allocation, the mapping) | none; the LAPIC-ID read, if made, has returned |
| at `IoConnectInterrupt` | none: nothing is connected |
| at the IDT confirmation | none: no message was ever enabled, so there is nothing to drain (as now) |
| after the first device write, the disable confirmed | the drain, by request, then the disconnect: the same release as a disconnect's. **If the drain does not count** (below), nothing is disconnected or freed: the connect returns `MSGIRQ_STATUS_CONFIG_ACCESS` **with a live `Info`**, its MSI disabled, exactly as when the disable is not confirmed |
| after the first device write, the disable not confirmed | none: the connection stays live and is returned with the status |

Because the thread exists whenever the mode is the fake-IRQ path, none
of these can meet a missing thread. One of them did gain a failure,
and a disconnect gained the same one: a release whose drain does not
count (below) is not made. So a **successful disable is no longer
always followed by a release**: the disconnect, or the failed connect,
then returns `MSGIRQ_STATUS_CONFIG_ACCESS` with the connection live,
`Info` valid, the interrupt object connected, the claim (if any) still
held and nothing freed; the client retries the disconnect, and
`MsgIrqUninitialize` refuses with `IN_USE` until one succeeds. This is
the library's-thread build only: in a `MSI4NT_CALLER_AFFINITY` build
the three operations are as they always were, the processor is not
checked against the active ones, the drain's processor is not compared
and the drain cannot fail (11.7).

### 11.5 Unload: the thread runs the client's image

The header is compiled **into** the client, so the thread's routine is
code of the client's image. A thread still inside that code when the
image is unloaded would execute freed memory. **The join in
`MsgIrqUninitialize` is what makes the unload safe**: when the call
returns `OK` the thread has ended inside the kernel and holds nothing of
the image. So, wherever `MsgIrqInitialize` chose the fake-IRQ path:

- `MsgIrqUninitialize` is **required** before the image goes: last in
  `DriverUnload`, and in a `DriverEntry` that fails after
  `MsgIrqInitialize` (Windows calls no `DriverUnload` then). Section
  10's sentence that a client omitting the call is "correct, and one
  page of mapping poorer" stops being true with this change: such a
  client would crash the system at its unload.
- A copy that got `MSGIRQ_STATUS_IN_USE` keeps its thread, and by
  section 10 its image stays loaded for the rest of the boot (a
  quarantine, a kept claim) or the client ends what it holds and calls
  again. Either way no image goes while a thread lives.
- The call is unchanged on the other paths (no thread exists there),
  so a client still calls it everywhere without asking the mode.
- The caller's existing guarantee (no other call of the copy running or
  able to start, section 10) is what lets the end be posted without a
  race, and nothing here replaces it. The posting routine does test the
  thread's pointer under the lock and fails a request that finds none,
  which keeps a late call from waiting on a thread that has gone; it
  is **not** a promise of safety to a caller that breaks the
  guarantee: such a call can still run against a copy that is being
  ended, an unmapped page or an image on its way out, exactly as
  section 10 says.

### 11.6 If the thread cannot be created

`PsCreateSystemThread` can fail; why is the system's to say, and the
library treats it as a **creation failure**, not as a shortage of some
particular resource. Then, in `MsgIrqInitialize`: the local APIC page
is unmapped again, the mode is `MSGIRQ_MODE_NONE`, the copy's reason
(record 07, section 6, `InitReason`; the INIT event of record 08)
is a new value, 7, "no thread" (the first value of that field that is
not a judgement of the HAL), the creation's `NTSTATUS` is kept for
diagnosis (a REFUSED event of the copy follows the INIT event, call
`MsgIrqInitialize`, status 15, the `NTSTATUS` as its detail; and the
trace hook prints it),
and the call **returns `MSGIRQ_STATUS_OK`**, as it does whenever it
has decided ([03](03-hosted-builds.md), section 4): the copy is
initialised, its path unavailable, and the end call is the ordinary
one. From then on, for a call that is otherwise valid (the checks of
the copy's initialisation, of the IRQL and of the parameters come
first and keep their own statuses):

| Call | Result |
|---|---|
| `MsgIrqConnect` | `MSGIRQ_STATUS_NO_THREAD` (15, new), before anything is read or written: the device is as the client handed it over, so this status **permits the INTx fallback**, with the others of that list |
| `MsgIrqIsaClaim`, `MsgIrqIsaRelease` | `MSGIRQ_STATUS_NO_THREAD`: nothing is claimed that could not be connected |
| `MsgIrqQuery`, `MsgIrqReadHistory`, `MsgIrqGetMode` | as ever (the mode is none) |
| `MsgIrqReArm`, `MsgIrqDisconnect` | there is no connection to pass. (On a live connection `MsgIrqReArm` returns `MSGIRQ_STATUS_NO_THREAD`, nothing written, when a request finds no thread - a caller that broke the exclusion around `MsgIrqUninitialize` - or the LAPIC-ID or the IDT read does not reach its processor, section 6, class 4's bounded arrival included) |
| `MsgIrqUninitialize` | `OK`; nothing to join |

There is **no fallback to the caller's thread** and no second attempt
within this start of the copy: the path was decided once, as every
other part of the path is. A client that wants another attempt ends
the copy and starts it again.

*How a client should react.* Exactly as to `HAL_UNSUPPORTED`: it is a
refusal before any write, the system's and not the device's. The
samples' rule of which statuses permit the fallback gains this one:
the driver reports the status of the connect, and `msgping` then
makes its INTx run ("FALLBACK PASS") unless it was told
`/nofallback`. A host controller driver connects its INTx line, logs
the status, and does not fail `DriverEntry` or the device's start for
it; it does not retry the connect in the same start of the copy.

Decided (above): `MsgIrqInitialize` returns `OK` here and not
`MSGIRQ_STATUS_NO_THREAD`, so that a client which fails `DriverEntry`
on any failure of the call does not lose its device, INTx included,
to a failure that only costs it MSI, and so that "initialised, path
unavailable" stays the one model the end call has to serve.

A hosted build whose resolver does not answer one of the thread's
routines is a different case and keeps its present status: the path is
unavailable and a connect returns `MSGIRQ_STATUS_UNSUPPORTED`
([03](03-hosted-builds.md), section 4).

### 11.7 The option of the build: the caller's thread

The name (owner, 2026-11-17): **`MSI4NT_CALLER_AFFINITY`** (alternatives
considered: `MSI4NT_NO_THREAD`, which reads like the status;
`MSI4NT_AFFINITY_ON_CALLER`). Defined before the include, like every
configuration macro, in any build (default, hosted, legacy). Its exact
effect:

- No thread is created; none of the thread's routines is imported,
  declared or resolved; `MSGIRQ_STATUS_NO_THREAD` is never returned and
  reason 7 never recorded.
- The three operations of 11.1 run on the caller's thread as section 4
  describes: `KeSetSystemAffinityThread` with the single bit, the work,
  `KeRevertToUserAffinityThread` on every exit. Both routines are
  resolved by name (default and hosted builds) or declared by the
  header and imported (legacy), as now; without either the fake-IRQ
  path is unavailable, as now.
- Section 4's rule on the caller returns with it, in full:
  `MsgIrqConnect`, `MsgIrqReArm` and `MsgIrqDisconnect`, **and
  `MsgIrqIsaClaim` when it makes its listen connect and disconnect**
  (record 05: an exclusive connect of the kernel's and its disconnect,
  made in this build on the thread that called the claim), are called
  on a thread on which **no system-affinity override is in force**, set
  by the client or by anyone before it, and the client does not rely
  on one being restored: the revert returns the thread to its user
  affinity and nothing else. `DriverEntry`, a PnP dispatch and a work
  item are the usual such contexts; being one of them does not by
  itself prove that nobody bound the thread, and the client that
  chooses this build answers for it. The rules of 11.1 on blocking and
  on entering the copy again apply to this build as to the other. That
  no Windows 2000 contract was found for the revert routine stays the
  limitation of this method; it is why it is the option.
- `MsgIrqUninitialize` is as section 10 has it (nothing to join).
- Nothing of 11.4's checks applies: the three operations are the code
  every build had before the thread (bind, work, revert), with no test
  of the processor against the active ones and no comparison after the
  drain, and none of them can fail. `IoConnectInterrupt` and
  `IoDisconnectInterrupt` are called on the caller's thread, where they
  always were.
- **The observation, and the option's limitation** (owner,
  2026-11-17). Observed (11.10; Windows 2000 SP4, XP SP3 and XP x64
  SP2 in an emulator, two processors): a thread bound to a processor
  with `KeSetSystemAffinityThread` was no longer bound after
  `IoConnectInterrupt`, and no longer bound after
  `IoDisconnectInterrupt`, made on that thread. So in this build a
  caller's system-affinity override can be discarded by those two
  calls alone, apart from what the three operations' revert does: in
  `MsgIrqConnect`, in `MsgIrqDisconnect`, in the unwind of a failed
  connect, and in `MsgIrqIsaClaim` when it makes its listen connect
  and disconnect. The build does nothing against it and cannot keep
  the override: that is its documented limitation, and the reason the
  rule above names the claim. This build was not run with a bound
  caller (11.10).
- The build's bits (record 07's `Build`, record 08's INIT) gain
  `0x10` for it, so a snapshot says which method a copy uses.

Without the macro, **the library emits no reference to
`KeRevertToUserAffinityThread`**: no call, no import, and no string
handed to a resolver. (Whether a kit's own header declares the routine
is the kit's affair; the Windows 2000 DDK's do not.)

### 11.8 What each build needs

The thread needs: `PsCreateSystemThread`, `PsTerminateSystemThread`,
a reference and a dereference by pointer, `ZwClose`, the current
thread, a wait on an object and `KeSetSystemAffinityThread`. All but
the last are declared by the Windows 2000 DDK's headers, by `wdm.h`
(which is all a hosted build includes) as by `ntddk.h`; neither
declares `KeSetSystemAffinityThread` or
`KeRevertToUserAffinityThread`. The configuration builds of
`test/build` compile every build after each header and are the check
of that. `KeSetSystemAffinityThread` stays as it is today: not
declared by that kit, documented by Microsoft from Windows 2000. The
active-processor mask (11.4) is `KeQueryActiveProcessors`, declared by
both headers.

| Build | How it gets them | Change to its imports |
|---|---|---|
| default (WDM) | static imports, by the kit's own names (`ObReferenceObject` and `ObDereferenceObject` are the kit's macros for `ObfReferenceObject` and `ObfDereferenceObject`; `PsGetCurrentThread` for `KeGetCurrentThread`, which on amd64 is inline); `KeSetSystemAffinityThread` resolved by name with `MmGetSystemRoutineAddress`, as now | adds `PsCreateSystemThread`, `PsTerminateSystemThread`, `ObfReferenceObject`, `KeQueryActiveProcessors` and on x86 `KeGetCurrentThread`; `ZwClose` becomes an import of every default build (until now only the publishing and claim code brought it, so a build with those compiled out had none); `ObfDereferenceObject` and `KeWaitForSingleObject` are imported already. The imports are in the image whatever path the run chooses. `KeRevertToUserAffinityThread` is no longer resolved |
| hosted | **nothing is imported**: the hosted set of record 03, section 2, does not change. Each routine is asked of the client's `Resolve` by its exported name, on the fake-IRQ branch of `MsgIrqInitialize` only (so never on Windows 98 or ME, where the branch is not reached): `KeSetSystemAffinityThread`, `KeQueryActiveProcessors`, `PsCreateSystemThread`, `PsTerminateSystemThread`, `ObfReferenceObject`, `ObfDereferenceObject`, `ZwClose`, and on x86 `KeGetCurrentThread`. The pointers the answers are called through have the kit's own conventions: on x86 the `Obf` pair is fast-call, the rest standard-call. A name not answered makes the fake-IRQ path unavailable (`MSGIRQ_STATUS_UNSUPPORTED`), never a call through NULL | none. The client's resolver must answer the seven (on x86 eight) names in place of the two it answers now; `KeRevertToUserAffinityThread` is no longer asked for |
| legacy (`MSI4NT_CLASSIC_NT`) | static imports by the names of the kit it is built with; `KeSetSystemAffinityThread` declared by the header, as now; `PsCreateSystemThread` is called with no object attributes, because `OBJ_KERNEL_HANDLE` does not exist before Windows 2000, so the creation must be in the system process (`DriverEntry`) | adds the thread's routines; **drops `KeRevertToUserAffinityThread`** |

*The older NT the legacy build is meant for* is NT 4.0, and NT 4.0
only (owner, 2026-11-17; until then NT 3.51 and 3.5 as well, which are
dropped). Nothing here is established for NT 4.0 but what its load
probe showed (section 7.3, 2026-11-21): NT 4.0 with Service Pack 1
does not export `KeSetSystemAffinityThread` or `KeQueryActiveProcessors`,
and resolves the legacy build's other 22 names, the fast-call `Obf`
pair among them; how any of them behaves there is not shown.
Which of the thread's routines NT 4.0 exports, what the NT 4.0 DDK's
own macros expand to, and whether `KeSetSystemAffinityThread` exists
there at all (it is not in that kit's import libraries, roadmap Q9)
are part of Q9 and stay with Phase 5's attempt. **They are its first
step** (owner, 2026-11-17): before anything else is built for NT 4.0,
confirm that the thread's routines and the affinity routine exist
there and behave. The change takes one doubtful routine of two off
that list and adds the thread's, which are ordinary kernel services of
every NT; it does not make the legacy build any more proven than it
was. If `KeSetSystemAffinityThread` is missing on NT 4.0, neither
method works there and the attempt has to find another way to run on a
chosen processor.

*Another project vendors this header.* The hosted client record 03 was
written for carries its own copy and will have to take this change
with it. **For whoever updates a vendored copy, the two things that
break silently if missed**: the resolver must answer the new names (a
missing one turns the fake-IRQ path off with
`MSGIRQ_STATUS_UNSUPPORTED`), and `MsgIrqUninitialize` must be called
on every way out of the image, a failed `DriverEntry` included (a
missing call crashes the system at unload). Its import audit sees no
new import.

### 11.9 The header's version

The contract changes: `MsgIrqUninitialize` becomes a requirement where
it was a courtesy; the caller's-affinity rule of section 4 goes (in the
default method); a status (15) and a reason (7) are added; a hosted
client's resolver is asked for other names. **`MSI4NT_VERSION`
stays 1** (owner, 2026-11-17), by the standing decision that no version has been released
and that the number is settled at the first release cut (owner,
2026-11-16; section 10). A client that must compile against a header
with or without this change tests `#ifdef MSGIRQ_STATUS_NO_THREAD`,
which the header defines in every build that has this section's
design, the option's too: the test identifies **the revised
contract**, not that a thread exists in the build at hand. The release notes of the first version name
the thread, the requirement and the macro.

### 11.10 Tests and runs

**Host tests** (`test/host/test_core.c`, `TestThread`): the decisions
the kernel half makes through the pure core. What `MsgIrqInitialize`
makes of the path with the thread created, not created, and in the
option's build (mode, status 15, reason 7; never the other method in
place of the missing thread); the validity of a bound request's processor
over every bit of the mask's width, and past it; that a drain counts
only when it was served and the ID read equals the message's
destination, for every ID; the IDT confirmation's window, without a
wrap; and of the six requests' codes, four: 1 to 4 (the three bound
operations and the end), each nonzero and all distinct. **Requests 5
and 6, the kernel's connect and disconnect, have no host test**:
neither their codes nor the protocol of their arguments and their
answer (what the caller puts in the global block, what the thread
stores there, what a request that finds no thread returns) is covered
by `TestThread` or by any other host test. The thread's own routine,
the events and the join are kernel code and are not host-tested
either: the runs below are the only test of all of these.

**The configuration builds** (`test/build`): every configuration again
with `MSI4NT_CALLER_AFFINITY` (default, with the claim, hosted after
each header, legacy; default and hosted on amd64), each image's imports
against its list (the hosted list unchanged; the default list with the
thread's routines; the legacy list without the revert routine, and a
list of its own for the legacy option build, which the compiler
refuses since 2026-11-22: section 7.5), and `noname.c`, which
searches every linked image for `KeRevertToUserAffinityThread` as ASCII
and as UTF-16: absent from every image built without the option,
present in every image built with it. The hosted configurations compile
after `wdm.h` alone as after `ntddk.h`, so both headers of the Windows
2000 DDK declare what the thread uses. The header's three test hooks
(the creation's status, the processor a connect takes, a drain that
does not count) are each compiled with `MSI4NT_TEST_BUILD` and must be
refused by the compiler without it; the drain's hook must be refused in
an option build as well, where the drain cannot fail.

**The first runs, 2026-11-17**, made before the thread also made the
kernel's connect and disconnect (11.1), in QEMU under TCG: Windows 2000 SP4 (`pc`,
`halmacpi`), XP SP3 and XP x64 SP2 (`q35`), each started with two
processors and again with one processor (the same multiprocessor HAL:
no uniprocessor HAL image was run), the `edu` device at 0:5.0. The
line's affinity was both processors, or the one; the target was
processor 0 each time.

| Leg | 2000 SP4 | XP SP3 | XP x64 SP2 |
|---|---|---|---|
| The test driver, default and hosted builds installed over each other, 18 starts and 17 unloads in a boot (two such boots with two processors, one with one): each start connects (the LAPIC-ID read and, on x86, the IDT confirmation by request), pings, re-arms, disconnects (the drain by request), makes 20 more connect and disconnect cycles, and each unload ends its copy, starts it again and ends it again | every start `RESULT PASS`, 468 checks passed and none failed in each boot, among them `rearm`, `uninit-init-uninit` and `uninit-mapping-released` 18 times each | the same | the same |
| the system's free page table entries around 16 of those unloads and loads (after the first install, and at the end), one processor | not read (no such tool on 2000) | 37410 and 37410 | 2085853 and 2085853 |
| The samples' driver, the tree's build: `msgping /own`, `/isa` (the claim, the connect with the IDT confirmation, the release), no option, `/nofallback`, runs of 200; two and one processor | `PASS`, `PASS`, `FALLBACK PASS`, no run; `PASS` | the same | the same |
| a disable and a removal two seconds into a run of 100000 (`/own`, no option, `/isa`), each followed by a run of 50: the drain by request inside a query-remove | the four runs "ended early: a stop was asked", the next run passing each time; two and one processor | the same | the runs were over before the tool arrived, and passed |
| eight loads and unloads of the samples' driver in a boot, a `/own` and a `/isa` run in each | 17 runs of 17 `PASS`; two and one processor | the same | the same |
| the creation forced to fail (the samples' driver built with `MSI4NT_TEST_THREAD_STATUS`, a macro for test builds only): `msgping /own`, `/isa`, no option, `/nofallback` | mode none; connect `NO_THREAD`, and with `/isa` claim `NO_THREAD` with no connect; `FALLBACK PASS` each time, and no run with `/nofallback`; the device removed, the tree's build installed and a run passing in the same boot; two and one processor | the same | the same |
| the option, the samples' driver built with `MSI4NT_CALLER_AFFINITY`: the runs and the mid-run legs of the rows above; two processors | as the tree's build | as the tree's build | as the tree's build (runs over before the tool) |

No leg hung and no guest crashed.

*Legs that were discarded and repeated.* In the first round with two
processors the forced-failure leg, the option's leg and the eight
loads and unloads were run in the boot in which the tree's build had
just made its mid-run `/isa` leg. That leg leaves a release behind,
and the image then stays loaded until the restart (record 02, section
5.2), so installing another build over it loaded nothing new: those
three batches ran the tree's build again and showed nothing about the
builds they were meant for. They were discarded on all three systems
and repeated after a restart, with the leg that keeps the image last
in the boot; the table has the repeated legs only.

**Runs with the test hooks, 2026-11-17**, of the header as it is now
(the kernel's connect and disconnect on the thread), on the same three
guests, each started with two processors and again with one. The test
driver built with `MSGTEST_THREAD_LEGS` (`msgtesta.sys` from the default
build, `msgtestb.sys` from the hosted one) runs its usual sequence and
then legs that use two hooks of the header which exist in a test build
only: `MSI4NT_TEST_TARGET_HIGHEST` (a connect takes the highest active
processor of the line's affinity, not the lowest) and
`MSI4NT_TEST_DRAIN_REJECT` (a drain that was made is taken as one that
does not count). A boot has six starts of the driver: the build the
boot before left installed, at system start-up and once more after a
removal and a rescan; then the default build, the hosted build over it,
the default build again, and that once more after a removal and a
rescan. Each start runs every leg its build has; each install over
another build unloads the one before.

*The caller's affinity cannot be read.* Neither kit declares a routine
that returns a thread's affinity, so the leg establishes it by what the
thread can do. A thread of the test driver's, bound to processor 0 and
above the caller's priority, keeps that processor for 400 ms; the
caller meanwhile sleeps 40 ms. A caller that may run elsewhere is back
while the other thread still runs; a caller bound to processor 0 is
back only when it has ended. In every start counted below but the one
set aside the probe told the three states apart: the caller as it arrived (free), bound by
the test driver (bound), reverted by the test driver (free).

| Leg (checks in a start) | 2000 SP4 | XP SP3 | XP x64 SP2 |
|---|---|---|---|
| **The target on processor 1, the caller bound to processor 0** (9; two processors only). The connect returns `OK` with the message's address `FEE01000h` (LAPIC ID 1) and affinity 2, on x86 after the IDT confirmation made on processor 1; 100 messages; a re-arm and 100 more; a run of 1000; the disconnect, whose drain counts only when the thread read ID 1 where it ran. The client's routine was entered on processor 1 only; the caller was on processor 0 after every call, and the probe found it still bound after the last | 9 of 9 in each of 11 starts in two boots; the twelfth is under "Runs set aside" | 9 of 9 in each of 6 starts | 9 of 9 in each of 6 starts |
| **A drain that does not count, at a disconnect**, the function's own line (10). `MsgIrqDisconnect` returns `CONFIG_ACCESS`; `Info` is still the connection's, with the same interrupt object, the trampoline and the function's entry in the list; MSI is off; `MsgIrqUninitialize` returns `IN_USE`; a second connect `IN_USE`; a second disconnect is refused in the same way; `MsgIrqReArm` returns `OK` and 100 messages arrive through the kept object. With the hook cleared the disconnect returns `OK`, MSI is off, and `MsgIrqUninitialize` returns `OK` (the copy is then started again) | 10 of 10 in each of 18 starts (12 with two processors, 6 with one) | 10 of 10 in each of 12 starts (6 with two processors, 6 with one) | 10 of 10 in each of 12 starts (6 and 6) |
| **The same in the unwind of a failed connect** (10, and 2 for its control; hosted build, whose configuration routine fails the first read after MSI Enable was written, so that the arm fails with the message enabled and the disable is then confirmed). `MsgIrqConnect` returns `CONFIG_ACCESS` **with a live `Info`**; the rest as in the row above. The control, the same failed arm with the drain left alone: `CONFIG_ACCESS`, no `Info`, one drain made, the function not in the list | 10 of 10 and 2 of 2 in each of the 3 hosted starts | 10 of 10 and 2 of 2 in each of the 2 hosted starts | 10 of 10 and 2 of 2 in each of the 2 hosted starts |
| **Both again on a claimed ISA interrupt** (13 each; IRQ 3 each time). As above, and the claim stays: `MsgIrqIsaQuery` returns `OK` and `MsgIrqIsaRelease` `IN_USE` while the connection lives; after the retried disconnect the release returns `OK`, and then `MsgIrqUninitialize` | 13 of 13 at the disconnect in each of 18 starts; 13 of 13 in the failed connect in each of the 3 hosted starts | 13 of 13 at the disconnect in each of 12 starts; 13 of 13 in the failed connect in each of the 2 hosted starts | 13 of 13 in each of 12 starts; 13 of 13 in each of the 2 hosted starts |
| **The refusals of the library's own thread as a caller** (6). No call can be made on that thread, which runs nothing of a client's; so for the length of seven calls the copy's record of its thread is made to name the caller, with a live connection on a claim, where each call would otherwise answer something else: connect, re-arm, disconnect, uninitialize, claim, release and the claim's query each return `INVALID_PARAMETER`. With the record put back the same calls answer `IN_USE`, `OK`, `IN_USE`, `IN_USE` and `OK`, 100 messages arrive, and no later call hung (a check that returned with a lock held would hang the next) | 6 of 6 in each of 18 starts | 6 of 6 in each of 12 starts | 6 of 6 in each of 12 starts |
| The test driver's usual sequence before the legs, and each unload (`uninit-init-uninit`, `uninit-mapping-released`) | `RESULT PASS` in 17 starts of 18 (the other failed on the two probe readings set aside below and on nothing else); 15 unloads, both checks passed each time | `RESULT PASS` in each of 12 starts; 10 unloads, both checks passed each time | `RESULT PASS` in each of 12 starts; 10 unloads, both checks passed each time |

No leg hung and no guest crashed.

*What the first such run found, and what was changed.* With only the
three operations of 11.1 on the thread, the first leg failed on 2000
and on XP (two processors): the caller, bound to processor 0 before the
calls, was free again after `MsgIrqDisconnect`, and in some starts
already after `MsgIrqConnect`. A control at the end of the leg shows
why, on the three systems, in every start that ran it: the test driver
binds its thread, makes its own `IoConnectInterrupt` or
`IoDisconnectInterrupt` with no call of the library's, and after either
the probe finds the thread no longer bound. The library's thread now
makes both calls (11.1); with that the leg passes, and the table is of
that header. The runs before the change are not in it.

*The IDT confirmation with the target on processor 1* (x86). It was
expected that it might refuse there, because it compares the gate read
on the target processor with the one interrupt object
`IoConnectInterrupt` returned. It did not: on 2000 SP4 and on XP SP3
the unchanged comparison confirmed in every start, so the gate read on
processor 1 lay within the window that starts at that object. Nothing
is claimed from this about how the system lays out its objects for
several processors; the check was neither widened nor skipped.

*Runs set aside.* One boot of the XP x64 guest that was started with
two processors came up with one active (the driver read the active
mask as 1; the first leg has nothing to bind there and did not run).
**The boot was repeated at once and the repeat came up with both
processors active** (active mask 3, the line's affinity 3): its six
starts each ran the first leg and passed it 9 of 9, with every other
leg passing. Both of those boots were of the build before the last
one; the six two-processor starts counted for XP x64 in the table are
a later boot of the header as it is, which also came up with both
processors active. The probe at first
left the caller's priority alone: in two starts at system start-up on
2000 it read a caller as free that the driver had just bound, before
any call of the library's, because that start runs above the other
thread's priority; the probe now gives the caller an ordinary priority
for its length, and a further boot of 2000 with two processors, that build installed at start-up, read the bound caller as bound in each of its six starts.

**What the runs do not show.**

- *The target, without the hook.* The library takes the lowest
  processor of the line's affinity, which was processor 0 in every run;
  a target on processor 1 was produced only by the test hook, on two
  processors, in an emulator. More than two processors, and a line
  whose affinity leaves processor 0 out, were not run.
- *A drain that does not count by itself.* The hook discards the answer
  of a drain that was really made; a drain whose processor answered
  with another ID, a request refused for an inactive processor, a
  request that finds no thread, and the disconnect made on the caller's
  thread when there is none (11.1) were not produced. That no
  `IoDisconnectInterrupt` was made for a refused release is concluded
  from the object still delivering after the re-arm and from the
  record, not from watching the kernel. The failed connect was produced
  in the hosted build only: the default build has no configuration
  routine of the client's to fail.
- *The kernel's connect and disconnect on the thread* were added after
  the run that showed the need, then reviewed, and accepted by the
  owner (2026-11-17). What those two calls do to the calling thread is
  an observation on three systems in an emulator, not a contract.
- *The samples' legs of the first table with one processor* were made
  before that change and not repeated with it. With two processors
  they were repeated on the same day with the header as it is (the
  forced creation failure, the eight loads and unloads, the runs and
  the disable and removal with a run in progress, then the option's
  build in a boot of its own), with the first table's results on 2000
  SP4 and XP SP3. On XP x64 the boot started with two processors
  for the forced creation failure, the loads and unloads and the runs
  came up with one processor active (every line's affinity read 1),
  with the first table's results; **that boot was repeated and the
  repeat came up with both processors active** (the line's affinity
  read 3), again with the first table's results; the option's build,
  in its own boot, came up with both active the first time, with the
  first table's results (on XP x64 the runs were over before the tool
  arrived, in each of these boots).
  The test driver's sequence was repeated in every start of the second
  table.
- *The refusals of the library's own thread* were produced by changing
  the copy's record, not by a call on that thread. *The option's
  unchanged sequence* (11.7) is kernel code read against the code
  before the thread, function by function, and not run by a host test:
  the host tests compile the pure core only. The option's build was run
  in the first table's legs and not with a bound caller.
- *The thread's end, by itself.* The unloads were clean, the mapping
  was released each time, and the free page table entries read the
  same after sixteen unloads and loads as before them. That is an
  observation consistent with the thread having ended each time; it is
  **not proof** of it, and the system's thread count was not read.
- *A hosted resolver that declines one of the new names* (the path
  unavailable with `MSGIRQ_STATUS_UNSUPPORTED`): not run. The test
  driver's hosted build answers every name.
- *The re-arm after a real D3*, the uniprocessor and MPS HALs, the
  legacy build on any system, a real machine, and Q3's validation of
  the drain itself on each HAL: where the roadmap has them.
- The earlier runs of sections 2 to 10 and of the other records were
  made with the caller-thread method and have not all been repeated.
