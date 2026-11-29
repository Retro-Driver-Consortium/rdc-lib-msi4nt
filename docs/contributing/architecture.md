# Architecture

**A single header compiled into each client driver.** There is no separate
driver, no service, no `.lib` and no shared state: every copy of the library
works on its own driver's device only.

**x86 first, and amd64 for NT 5.2 x64.** Every NT before Vista is 32-bit
except XP x64 and Server 2003 x64. XP x64 is in the range for drivers that
ship an x64 build (owner, 2026-11-10;
[design record 03](design/03-hosted-builds.md), section 5); the same
binary serves Server 2003 x64, which is in the range as XP x64
(owner, 2026-11-22) and was run in QEMU with XP x64's rows on 2026-11-22
([build and test](build-and-test.md), "Windows Server 2003 x64"). Both
architectures use the xAPIC: 8-bit LAPIC IDs, a 32-bit message address, no
x2APIC path. Vista and later are validated with the same binaries, through
forwarding.

## Why nothing is shared

Delivering MSI by hand usually means owning machine-global interrupt state:
the LAPIC, a vector allocator, IDT entries, the EOI. On an NT **APIC-mode
HAL** the delivery path ([design record 01](design/01-fake-irq.md)) needs
none of it:

| Machine-global job | On the fake-IRQ path |
|---|---|
| Choose and own a vector | a private INTx vector already assigned by the HAL, or a vector from an ISA claim |
| Keep a per-CPU vector bitmap | unnecessary: the HAL already arbitrates the vector |
| Dispatch and EOI | the HAL's |
| Program the MSI/MSI-X capability, Interrupt Disable, Bus Master Enable | the client's own device |
| Read the LAPIC ID, re-target on rebalance | read-only / the client's own device |
| Re-arm after D0 | the client's own device |

Nothing is written outside the client's own device (the exceptions are
the PIC-mode path's EOI to the local APIC, [design record 11](design/11-pic-mode.md)
and [13](design/13-hosted-pic-mode.md), and `MSI4NT_PIC_ENABLE`'s writes of
the spurious-vector register, the LVT entries and the task priority, the
legacy build only, [design record 11](design/11-pic-mode.md), section 13), so
independent copies of
the library - even different versions in different drivers - cannot
conflict. A separately installed driver would add an install step,
boot-start ordering and a discovery protocol, and buy nothing.

Connect tries a private own line first, then a claim after a safe
refusal or for a shared or missing line. It uses the driver's existing
claim or reserves a free ISA interrupt through the system's resource
reporter. Each copy keeps its own state. The system arbitrates reports
from different copies. The driver can force the claim route with
`ISA_LINE` or skip it with `NO_ISA`. The library releases an automatic
claim after safe teardown. See [design record 05](design/05-extra-interrupt.md).

### Several drivers at once

There is no broker, so when several drivers, each with its own copy of the
header (of one version or of several), load and connect at the same time,
what keeps them apart is the system, not the library. The full account,
with what was measured, is
[design record 05](design/05-extra-interrupt.md), section 2.10; in short:

| State | Whose | What serialises it |
|---|---|---|
| The connection list, the claim list and each claim's members, the brake's counters and trip, kept claims and quarantined connections, the lock, the routines resolved at initialisation | each copy's own (statics of the client's image) | the copy's own lock for the lists, atomic operations in the interrupt routine for the brake; no other copy sees or changes any of it |
| Which ISA interrupt (or, from the second pool, which IOAPIC input above 23) is reserved for whom | the system's resource reporter | `IoReportResourceForDetection` or the older NT `IoReportResourceUsage`. An overlapping report from another owner conflicts while the reservation is held. An empty list from the same owner withdraws its report. The library relies on the arbiter deciding each report as a whole |
| The vector of an ISA interrupt or of an input above 23 | the HAL | `HalGetInterruptVector`; every copy gets the same answer for the same interrupt. It is not free: the HAL gives an input that has none a vector for the rest of the boot, out of a finite stock that every copy and every driver draws on. Each driver has at most its budget (16 unless it sets 1 to 32) of different upper inputs translated in a boot; nothing bounds the sum over drivers ([05](design/05-extra-interrupt.md), section 2.9) |
| The published state of each function (design record 07) | the copy: a volatile key of its own, `\Registry\Machine\HARDWARE\msi4nt-state\<copy>`, named by the address of its global block | the copy's publication lock, taken before its own lock by the five calls; nothing reads it back, and no other copy writes under that key ([07](design/07-published-state.md)) |
| The event history of a copy (design record 08): its ring, and its `History` value in the copy's key | the copy (statics of the client's image; its own key) | the ring's flag, taken at `HIGH_LEVEL` with an atomic exchange by every note and read, at any IRQL; the value written under the publication lock, which the queries and the read take only when it is free ([08](design/08-event-history.md)) |
| The upper inputs a driver has been charged for in this boot | the driver: a volatile key of its own, `\Registry\Machine\HARDWARE\msi4nt\<service>` | the copy's own lock while a claim reads and writes it; no other driver reads or writes that key ([05](design/05-extra-interrupt.md), section 2.9) |
| Who is connected to a vector | the kernel | `IoConnectInterrupt` with `ShareVector` FALSE: the listen of a claim, an exclusive claim's connection and a borrowed line's connection fail while any other object holds the vector, and keep any other off it |
| What the firmware and the registry say about each interrupt, the IDT gate of a connected vector, the local APIC's ID | the firmware, the system | only read |
| A PCI function's MSI or MSI-X Enable bit | the function | one driver per function, which PnP enforces |

The consequences: two copies that want the last free ISA interrupt at the
same moment get it once, and the other ends with
`MSGIRQ_STATUS_NO_VECTORS`; a claim is never joined across drivers; one
copy's brake, quarantine or unload changes nothing in another, except that
an interrupt kept for the boot stays unavailable to all; and two drivers
that both assert `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE` on a line their devices
in fact share get at most one connection on that line. The other can
try an ISA claim. What the
versions of the header must keep in common is therefore not a protocol
between copies but the form of what each tells the system
([implementation invariants](implementation-invariants.md)).

The x86 WDM image serves NT 3.1 to 4.0 under a WDM layer that answers
the 2000-style names (rdc-winwdm's `WDMHOST.SYS` with its record 0045).
Class 4 requires WDM 1.10, `PsGetVersion` major 3 or 4 and resolved
`KeSetSystemAffinityThread`, `KeQueryActiveProcessors` and
`KeGetCurrentProcessorNumber`; the arrival look guards every binding.
The PIC path additionally requires `KeQueryActiveProcessors() == 1h`
and the library's own HAL/local-APIC reads. Any layer passing the checks
is eligible. WDMHOST needs record 0045, sections 3.1, 3.2 and 3.7 (no
release yet); an older host missing the processor-number name is refused,
while a no-op affinity routine is correct on one processor. The legacy
build works without any WDM layer. MSI only when the driver asks through
msi4nt's connect; no registry switch ([12](design/12-hosted-older-nt.md),
section 3.1; [13](design/13-hosted-pic-mode.md), section 3.3).

## What the library owns

- Detecting, once, which path applies: native (Vista and later), fake IRQ
  (an APIC-mode HAL before Vista), the PIC-mode path (the Standard PC HAL
  of NT 3.1 to 4.0, compiled into the classic image,
  compiled into x86 WDM class-4 builds unless `MSI4NT_NO_PIC_MODE`;
  [record 14](design/14-one-wdm-image.md)), or none.
- On the fake-IRQ path: route selection, automatic claims, connecting the
  chosen vector, the MSI
  or MSI-X capability programming, the Interrupt Disable bit where the
  device has it, the trampoline from the HAL's two-argument ISR to the
  client's three-argument one, re-targeting, re-arm, and teardown.
- (Reserved; unsupported in the first release, roadmap Phase 13.) On
  the fake-IRQ path in **attach mode**, for a client whose interrupt
  object belongs to a port driver (a SCSIport, Storport or NDIS miniport):
  the capability programming split into a passive prepare and an
  any-IRQL arm/disarm, re-targeting, re-arm and teardown. The library
  connects nothing; the message lands on the vector the port driver already
  services, and the port driver calls the miniport's interrupt callback as
  it would for INTx. The pin must be private in fact
  ([design record 01](design/01-fake-irq.md), section 2a).
- On the native path: forwarding to `IoConnectInterruptEx` /
  `IoDisconnectInterruptEx`, resolved at run time.
- In a **hosted build**, nothing it can take from the client: pool,
  configuration access and every kernel routine outside a small fixed
  import set come from the client's `MSGIRQ_HOST` table and per-device
  `MSGIRQ_CONFIG_ACCESS` ([design record 03](design/03-hosted-builds.md)).

## What clients own

- Their ISR and deferred work (their own DPC).
- INTx fallback, when a connect fails; after a successful disconnect it
  starts by clearing the Interrupt Disable bit the library left set.
- Masking their device's interrupt causes whenever a connection is made or
  broken.
- Calling `MsgIrqReArm` after their device returns to D0.
- Supplying their device's INTx line, PCI location and, for WDM, the PDO;
  and, in a hosted build, the host table and configuration routines.
- Asserting a pin private (`MSGIRQ_CONNECT_FLAG_PIN_PRIVATE`) when its
  resource says shared, and only from a setting that is off by default.
- Passing `MSGIRQ_DISCONNECT_ABSENT_OK` only at a removal Windows
  reported (surprise removal, removal), never at a stop or a power
  transition ([API](../using/api.md), `MsgIrqDisconnect`), and
  keeping their image loaded after quarantining a present device that could
  not be silenced.
- In attach mode: arming only after the port driver has connected and
  disarming before it disconnects, so that the port driver's connection
  covers the whole armed lifetime (prepare may precede it and release may
  follow it), and servicing the message inside the port driver's interrupt
  callback.
- Running on **one message** before Vista. A multi-queue device (several
  event rings or completion queues) gets one vector on the fake-IRQ path and
  demultiplexes its queues in the ISR, exactly as it would on INTx; the API
  carries `MessagesWanted` and `MessageCount` so that the same client gets
  more on Vista and later, or if a later phase finds a second source of
  vectors, without changing its code.
