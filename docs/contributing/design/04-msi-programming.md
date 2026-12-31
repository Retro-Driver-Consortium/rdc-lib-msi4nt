# 04 - Programming the MSI and MSI-X capabilities

Design record for roadmap Q1: how the fake-IRQ path writes a function's
MSI or MSI-X capability, in what order, and how it undoes it (Phases 1 and
2). The message encoding itself (address `FEE00000h | ID << 12`, data = the
vector, fixed, edge) is [MSI background](../../msi-info/background.md),
"Message address and data"; the connect and teardown around these steps is
[design record 01](01-fake-irq.md), section 2. Status: built, and run by
the host tests against a simulated function (`test/host`).
Sources: PCI Local Bus Specification 3.0, section 6.8 (MSI and MSI-X), and
section 6.2.2 (the command register).

## 1. Finding the capability

The status register's Capabilities List bit (bit 4 of offset `06h`) gates
the walk; the list starts at the byte at `34h`, each entry's next pointer
is the byte after its ID, and the low two bits of every pointer are masked
off. The walk ends at a zero pointer. A nonzero pointer below `40h`, or a
49th entry (a loop: 192 bytes of capabilities hold at most 48 at four
bytes each), makes the list malformed, and the walk then fails with
`MSGIRQ_STATUS_CONFIG_ACCESS` (2026-11-12; until then it
stopped there and reported what it had found). A capability the walk did
not find is therefore one the list does not have, never one it did not
reach: section 7's "no PM capability counts as D0", the choice between
MSI and MSI-X and the check that neither is already enabled all rely on
that. A connect and `MsgIrqQuery` on a function with a malformed list
return `MSGIRQ_STATUS_CONFIG_ACCESS` before any write (not
`NO_MSI_CAP`: the library cannot tell that the function has no MSI).
MSI has ID `05h`, MSI-X `11h` and power management `01h`; only the first
of each is used. Every
read goes through the connection's configuration route
([03](03-hosted-builds.md), section 3), within the first 256 bytes; an access past
them fails, whatever the route.

`MSGIRQ_MESSAGE_ANY` takes MSI when the function has it and MSI-X only when
it has no MSI. The fake-IRQ path grants one message, for which MSI needs
nothing outside configuration space, while MSI-X needs a mapping of the
function's BAR. (This reverses the earlier choice of MSI-X first; a client
can still ask for `MSGIRQ_MESSAGE_MSIX` by name.)

## 2. MSI

The capability: Message Control at `+2` (bit 0 MSI Enable; bits 3:1
Multiple Message Capable; bits 6:4 Multiple Message Enable; bit 7 64-bit
address capable; bit 8 per-vector masking capable), Message Address at
`+4`. With a 64-bit address the upper half is at `+8` and the data at
`+0Ch`; otherwise the data is at `+8`. With per-vector masking the Mask
Bits follow the data's DWORD (`+0Ch` or `+10h`) and the Pending Bits the
DWORD after.

**Arm**, in the owner's order (2026-11-10), from whatever state the
function is in (Enable clear at connect, as step 2 checked; anything at a
re-arm, section 6):

0. The capability ID at the cached offset still reads `05h`, and Message
   Control's 64-bit and per-vector-masking bits match what the connect
   found; otherwise (a function that reads all ones, say) the arm fails
   before any write.
1. Message Control: MSI Enable = 0, Multiple Message Enable = 0.
2. Message Address = the encoded address; with a 64-bit capability, the
   upper address = 0.
3. Message Data (16 bits) = the vector, the rest zero.
4. With per-vector masking: Mask Bits = all ones except bit 0, so only
   message 0 can be sent.
5. Command register: Interrupt Disable (bit 10), where the function
   implements it, and Bus Master Enable (bit 2), in one read-modify-write
   ([01](01-fake-irq.md), section 2, step 5).
6. Message Control: Multiple Message Enable = 0 (one message, whatever the
   capability offers), MSI Enable = 1, every other writable bit as read.
7. Read back Message Control, the address, the upper address, the data,
   the Mask Bits where the capability has them, and the command register.
   Enable not set, an address, upper address or data that did not take,
   message 0 still masked, or Bus Master Enable or (where implemented)
   Interrupt Disable not set, is a failed arm: the library disarms (below)
   and returns `MSGIRQ_STATUS_CONFIG_ACCESS`, with the connection left live
   if that disarm is not confirmed ([01](01-fake-irq.md), section 2).

Enable is cleared first so that no message goes out with a half-written
address or data, and address and data are written before the enable
because a function may send a message as soon as it is enabled. Interrupt
Disable is set before the enable, so INTx is off before MSI is on; with
the client's causes masked there is nothing to lose in between.

**Disarm:**

1. Command register: Interrupt Disable set, where the function implements
   it (already set by the arm; set again in case the bus driver cleared
   it), and read back: a bit that will not stay set fails the disarm. It
   stays set (owner, 2026-11-10; [01](01-fake-irq.md), section 2).
2. Message Control: MSI Enable = 0, Multiple Message Enable = 0.
3. Read back Message Control. Enable read back clear is the proof
   [01](01-fake-irq.md) section 2 relies on; the read-back is a
   configuration read, which completes only after the function's earlier
   posted message writes, so it is also the flush.

Address, data and mask bits are left as they are: with Enable clear they
do nothing.

## 3. MSI-X

The capability: Message Control at `+2` (bits 10:0 table size minus one;
bit 14 Function Mask; bit 15 MSI-X Enable), Table Offset/BIR at `+4`, PBA
Offset/BIR at `+8` (BIR in bits 2:0, the offset in the rest, 8-byte
aligned). A table entry is 16 bytes: address low, address high, data, and
Vector Control (bit 0 the mask).

**Where the table is.** The BIR names a BAR register (`10h + 4 x BIR`, BIR
0 to 5). It must be a memory BAR; a 64-bit BAR takes the next register as
its upper half. The table's physical address is the BAR's base plus the
offset: on the PC platforms in scope a PCI memory address is the processor's
physical address, so no translation applies. The library maps the whole
table (16 bytes an entry, at most 32 KB) with `MmMapIoSpace`, uncached,
before the exclusive connect ([01](01-fake-irq.md), section 2, step 4), and
unmaps it at the disconnect. The PBA is never written and not mapped. A BIR above 5, an I/O
BAR, or a BAR whose base reads 0 fails the connect with
`MSGIRQ_STATUS_NO_MSI_CAP`, before any write. Since 1.1.2 the offset is
added with its carry into the upper half, and the same status answers a
table that ends past 4 GB behind a 32-bit BAR, or that lies above 4 GB on
an x86 kernel without PAE, where `MmMapIoSpace` would map other memory. The client's own mapping of
the same BAR is unaffected: two uncached mappings of one device page are
coherent.

**With PAE and on x64 there is a limit too.** A page table entry holds only so many
bits of the address, and `MmMapIoSpace` does not say that it dropped the
rest. The [published layouts](https://www.geoffchappell.com/studies/windows/km/ntoskrnl/api/mm/mi/mmpte/hardware.htm)
give a frame number of 24 bits on Windows 2000 (addresses below 64 GB) and
of 26 bits from XP on (below 256 GB), and on x64 28 bits before Vista
(below 1 TB). Firmware for recent processors does
place controllers higher: [a B760 board's](https://linux-hardware.org/?log=lspci_all&probe=ca937e17a7)
USB controller is at `6001100000h`, above 384 GB, which 26 bits would turn into
`2001100000h`. The library keeps no table of versions. Since 1.1.2:

1. An address wider than the processor's own (CPUID leaf `80000008h`, bits
   7:0; 36 bits where that leaf does not exist) is not mapped.
2. After an address above 4 GB is mapped, and before anything is read or
   written there, `MmGetPhysicalAddress` is asked where the first and the
   last byte are. If either is elsewhere, the mapping is given back and the
   answer is `MSGIRQ_STATUS_NO_MSI_CAP`.

Readings of 2026-12-31 (QEMU, a throwaway probe driver) show both halves
of this. `MmMapIoSpace` refused nothing on any of the three systems:

| Kernel | Asked | The kernel's answer after the mapping |
|---|---|---|
| XP SP3, PAE | up to `3FFFFFFFFFh` | as asked |
| | `4001100000h` | `0001100000h` |
| | `6001100000h` | `2001100000h` |
| XP x64 SP2, Server 2003 x64 SP1 | up to `FFFFFFFFFFh` | as asked |
| | `10001100000h` | `0001100000h` |
| | `16001100000h` | `6001100000h` |

For two pages that cross the limit the first byte's answer was right and
the last byte's was not, so both are asked for.

The routine is looked up by name with the others (no image imports more
than before) and asked only above 4 GB, so never on NT 3.1 to 4.0, whose
kernels have no PAE; where it is not found, the address is refused. It takes
any valid non-paged address, whatever the size of the page behind it, and
the table is at most 32 KB. Both steps run after the local APIC was found,
so on a processor with CPUID and CR4. The ACPI tables of an ISA claim are
mapped under the same rule. On Vista and later Windows itself programs
the function and nothing here is mapped.

**Every access to the table is one aligned 32-bit access.** The PCI Local
Bus Specification 3.0, section 6.8.2, asks software to use aligned full
DWORD or QWORD transactions for every field of the MSI-X table and PBA,
and leaves anything else undefined; QEMU's model answers only 4- and
8-byte accesses (a narrower read returns 0 and a narrower write is
dropped). A C expression on a `volatile ULONG` does not ensure that:
Visual C++ 6.0 compiles a test of one bit of Vector Control, such as
`(Table[3] & 1)`, into a one-byte test of the entry's byte `+0Ch`, and a
read-modify-write of the mask bit can become a byte `or`/`and` on memory
(found 2026-11-11 in a twin of this routine, and the same expressions in
this header; the byte read passed in QEMU only because the refused read
returns 0, the value the check expects). So every read and write of the
table goes through one accessor of the header that makes a 32-bit access
the compiler cannot narrow: on x86 an inline `mov` of a doubleword to or
from the entry, on amd64 a `volatile` doubleword moved through a
`volatile` local (the amd64 compiler keeps the width of a volatile
access; the built images are checked for narrower accesses to the
table). The value is then tested or changed in a register and written
back whole. The same accessor reads the local APIC's registers, so that
taking the ID's top byte cannot become a byte read of the register: the
Intel 64 and IA-32 Architectures Software Developer's Manual, volume 3A
(order number 253668, the edition of 2016; the section on the local
APIC's register address space, 10.4.1 there), asks for 32-bit accesses at
the 16-byte-aligned address of each register, which the three registers
the library reads (ID `20h`, version `30h`, spurious vector `F0h`) are. The library reads no PBA and no IOAPIC register. The host
tests route the accessor through a counting stand-in and check that
every table access of the arm, the re-arm and the disarm is one; with
the accessor the MSI-X legs of the test driver pass on 2000 SP4 and XP
SP3 in QEMU (record 05, section 3.5).

**The table must be reachable.** The table is device memory, which the
function decodes only in D0 with the command register's Memory Space
Enable (bit 1) set. The library does not enable decoding (the bus driver
does at start, and the client owns its device's power state); it checks
the bit at connect, before any write, and refuses a function in D0 with
decoding off with `MSGIRQ_STATUS_NO_MSI_CAP` (MSI-X unusable now; a
function out of D0 is refused first, with `MSGIRQ_STATUS_CONFIG_ACCESS`,
section 7), and at re-arm,
where the same finding is `MSGIRQ_STATUS_CONFIG_ACCESS`. Clients call both
only with the function in D0 ([API](../../using/api.md), "Rules for
clients").

**Arm** (Memory Space Enable checked set; the capability ID at the cached
offset checked `11h` before any write), in the owner's order (2026-11-10)
with Function Mask standing in for the enable:

1. Message Control: Function Mask = 1, MSI-X Enable = 0, so whatever a
   previous state left enabled is off.
2. Message Control: Function Mask = 1, MSI-X Enable = 1. With the function
   masked no entry can send; some functions accept table writes only with
   MSI-X enabled, which is why the table is written in this state.
3. Every entry of the table: Vector Control mask = 1, so that no entry
   but the one granted can send, whatever a previous owner left in it.
4. Entry 0: address low = the encoded address, address high = 0, data =
   the vector; then Vector Control mask = 0.
5. Read entry 0 back - address, data and Vector Control - which also
   orders the writes before it. Anything that did not take (a table that
   reads all ones, say) is a failed arm, found while the function is still
   masked.
6. Command register: Interrupt Disable, where implemented, and Bus Master
   Enable, in one read-modify-write.
7. Message Control: Function Mask = 0, the effective enable. Read Message
   Control and the command register back; Enable not set, Function Mask
   still set, or a command bit of step 6 not set, is a failed arm, handled
   as for MSI.

**Disarm** (configuration space only, so it works whatever the
function's decoding):

1. Command register: Interrupt Disable set, where implemented; it stays
   set, as for MSI.
2. Message Control: Function Mask = 1, then MSI-X Enable = 0 and Function
   Mask = 0 in one further write.
3. Read back Message Control; Enable read back clear is the proof, and the
   read the flush, as for MSI.
4. Then, only where Memory Space Enable is set, **the function is in
   D0** (section 7) and the table is still where it is mapped (section 6),
   entry 0's Vector Control: mask = 1, as tidiness for
   the next owner; its outcome does not affect the result.

## 4. The command register

- **Bus Master Enable** (bit 2) is set at connect and re-arm, before the
  enable, and read back ([01](01-fake-irq.md), section 2, step 5). The
  library never clears it: the client does that, and reads it back, when it
  must make the function silent.
- **Interrupt Disable** (bit 10) is probed at connect by writing it set and
  reading it back, before the capability is touched; the result is kept
  per connection. Where it holds it is not restored: the library sets it
  before the enable, confirms it at every arm and re-arm, and keeps it set
  at the disable and after the disconnect (owner, 2026-11-10;
  [01](01-fake-irq.md), section 2, "Interrupt Disable stays set at
  teardown"). A client that connects INTx after a disconnect clears it
  itself. A PCI 2.2 function, whose bit 10 is reserved and reads 0, is
  armed without it.
- Every command-register write is a read-modify-write of the 16-bit
  register that changes only the bits named; the status register beside it
  is never written (its bits are write-1-to-clear).

## 5. An Enable left set by firmware

A function whose MSI or MSI-X Enable is already set at connect is refused
with `MSGIRQ_STATUS_IN_USE` ([01](01-fake-irq.md), section 3), and the
library does not clear it: it cannot tell a stale enable from another
driver's live one. A client that knows it is the function's only driver -
a WDM function driver on its own PDO - and finds the bit set before its
first connect may clear it itself (Enable = 0, read back) with its causes
masked and no interrupt connected, then connect.

## 6. Re-arm

`MsgIrqReArm` repeats the arm against the cached vector and the LAPIC ID
read again on the bound CPU ([01](01-fake-irq.md), sections 4 and 6), from
whatever state the function is in: a function that lost its configuration
in D3 is armed from scratch, and one that kept it is written with the same
values. The case it is built for is the return to D0 under `pci.sys`,
which restores its cached command register (Bus Master Enable and Memory
Space Enable as they were, Interrupt Disable possibly clear) while the
capability may have reset (Enable, address, upper address, data and mask
bits zero): step 1 of the arm clears an Enable that a function kept, steps
2 to 5 rewrite the address, the upper address (zero), the data, the mask
bits, Interrupt Disable and Bus Master Enable, step 6 enables, and step 7
reads all of it back. The MSI-X table is written again too, since a
function returning from D3hot may have reset it. The host tests simulate
exactly this state (`test/host/test_core.c`, `TestReArm`). A re-arm whose arm fails
is disarmed like a failed arm at connect (a re-arm refused before any
write, such as record 05's `BRAKED`, touches nothing); the connection stays
whether or not that disable is confirmed, and the client retries or
disconnects.

**What may have changed meanwhile (1.1.2).** The connection keeps the
function's vendor and device ID, the table's physical address and the places
of both capabilities.

| Found at a re-arm | Result |
|---|---|
| Another vendor and device ID, or none, or another capability at one of the two places | nothing is written; `MSGIRQ_STATUS_CONFIG_ACCESS` |
| The MSI-X table at another address | mapped there, then the old mapping given back and the function armed; when it cannot be mapped, nothing is written and the old mapping stays: `MSGIRQ_STATUS_CONFIG_ACCESS` |
| The other mechanism (MSI for an MSI-X connection, or the reverse) enabled | cleared first; not armed when it does not read back clear |
| PIC mode: the local APIC software-disabled | enabled again in a `MSI4NT_PIC_ENABLE` build; otherwise as in the next row |
| PIC mode: the local APIC no longer as [record 11](11-pic-mode.md), section 3, asks at a connect (a pending message of the vector's own aside) | not armed, the function disabled: `MSGIRQ_STATUS_HAL_UNSUPPORTED` |

A disable (a disconnect, a failed arm, a refused re-arm) covers both
mechanisms: the other one, left on by firmware, would keep the function's
line interrupt silent and make the next connect `IN_USE`. It leaves the
table alone when the table is no longer where it is mapped. It writes
nothing to another device in the function's place: the disconnect ends when that device has neither
MSI nor MSI-X enabled, since no message can then come from that place, and
is `MSGIRQ_STATUS_CONFIG_ACCESS` otherwise. Two equal cards cannot be told
apart.

Tests: `TestResume` and `TestTableAt` in
`test/host/test_core.c`; whole calls in `test/host/test_calls.c`.

## 7. The power state (owner, 2026-11-13)

A function in D1, D2 or D3hot still answers configuration accesses, but
its BAR memory need not: the PCI Bus Power Management Interface
Specification 1.2 (section 5.4, the states' tables) allows a function
outside D0 to stop decoding memory and I/O while Memory Space Enable
reads set, and an access to the MSI-X table then is a transaction the
function may answer with all ones, ignore, or treat as unsupported (on
PCI Express, an Unsupported Request that a root port may report as an
error). A disconnect from a driver's remove or stop path can come with
the function already in D3hot (the bus driver may have powered it down
first, or the driver did at its own D3 transition), so Memory Space
Enable alone is not enough.

**The rule.** The library touches the MSI-X table (or any BAR memory)
only when Memory Space Enable is set and the function's power state is
D0. The power state comes from the PCI power management capability (ID
`01h`, found by the capability walk with MSI and MSI-X): its PMCSR at
`+4`, bits 1:0 PowerState (0 = D0). It is read once per operation (an
arm, a re-arm, a disarm), right before that operation's first table
access, never cached from the connect: the state changes between calls.

**What the check can promise.** It is an observation, not a lock: the
function could leave D0, or stop decoding, between the PMCSR read and the
table access. The library's calls are already serialized with the
client's own power transitions by the rules for clients (a client
connects, re-arms and disconnects only from its PnP and power paths,
which run one at a time, and does not power the function down while one
of these calls runs: [API](../../using/api.md), "Rules for clients");
under that contract the observation holds for the whole operation. What
stays is an asynchronous change no driver controls (a surprise removal, a
link that goes down): the access then meets a function that may answer
with all ones or with an error, as any driver's access to a vanished
device does; the check narrows that window to the operation's own length
and does not close it.

- **No PM capability:** the function is in D0 whenever it answers
  configuration reads. A function without the capability supports only
  D0 and D3cold (the specification's section 3 on functions that do not
  implement it), and in D3cold it does not answer at all; so it counts as
  in D0. The caller's Memory Space Enable check still applies. "No PM
  capability" means a complete walk did not find one: a malformed list
  fails the walk (section 1), so a PM capability hidden behind a bad
  link never reads as absent.
- **A failed PMCSR read:** counts as not in D0 (nothing is proven, and the
  table is not touched).

**Each path:**

| Path | Table access | Out of D0 (or PMCSR unreadable) |
|---|---|---|
| connect, MSI-X | the whole table masked, entry 0 written and read back | `MSGIRQ_STATUS_CONFIG_ACCESS`, checked before **any** write of the connect and before its decoding and BAR checks (before the Interrupt Disable probe, before the interrupt object is connected), so a function out of D0 with decoding off or an unassigned BAR is not sent to INTx either, so nothing is to be undone and nothing is connected. Not `NO_MSI_CAP`: that status tells a client to fall back to INTx, and a function that is only out of D0 for now has not shown that; the client brings the function to D0 and connects again |
| re-arm, MSI-X | the same | `MSGIRQ_STATUS_CONFIG_ACCESS`, refused before any write, and then **not** disarmed either (a refusal before any write touches nothing, as section 6 says for `BRAKED`): the function's state is unchanged, which may still be armed (a power transition need not clear the enable, and an unreadable PMCSR proves nothing). The client keeps its causes masked and retries after D0, or disconnects |
| disarm, MSI-X (disconnect, a failed connect or re-arm) | entry 0's mask, tidiness only | skipped; the disarm's result is its configuration-space proof, as before |
| MSI arm, re-arm, disarm | none: configuration space only | unchanged |
| the snapshot and the history | none: memory of the image only | unchanged |
| the MSI-X table's mapping and unmapping | `MmMapIoSpace`, no access | unchanged |

**For an existing caller** the only change is on an MSI-X connection:
a disconnect out of D0 no longer writes the table (its result is the
same); a connect out of D0 (or with an unreadable PMCSR) returns
`MSGIRQ_STATUS_CONFIG_ACCESS` before any write instead of writing a
table the function may not decode; a re-arm out of D0 returns
`MSGIRQ_STATUS_CONFIG_ACCESS` before any write and is no longer followed
by a disarm. A client that follows the rules (connect and re-arm in D0)
sees no difference.

**Tests (host):** PM capability absent, D0, D1, D2, D3hot, Memory Space
Enable off, a failed PMCSR read, each on the arm, the re-arm and the
disarm, with the counting accessor showing no table access where the
rule forbids one.

**Tests (guest, 2026-11-12):** `msgtest` with `PmLeg = 1` on QEMU's
`nvme` (a PM capability at 60h, MSI-X at 40h, no MSI), the function put
in D3hot and back through PMCSR by the test itself, default and hosted
builds, on XP SP3 (`q35`, `halmacpi`, `-smp 2`) and on 2000 SP4 (`pc`,
`halmacpi`, `-smp 2`); all passed on both. A connect in D0 then a
disconnect in D3: `OK`, MSI-X Enable read back clear, and the library's
trace says the table's tidiness write was left out (QEMU unmaps the BARs
of a function out of D0, so the trace is the evidence, not the
emulator). A connect in D3, also with Memory Space Enable off:
`CONFIG_ACCESS` (`0Ah`), nothing connected, MSI-X Enable still clear. A
re-arm in D3: `CONFIG_ACCESS`, MSI-X Enable still set (not disarmed),
then a disconnect in D3 `OK`. `MSGIRQ_DISCONNECT_ABSENT_ONLY` on the
present function: `CONFIG_ACCESS`, MSI-X Enable still set, history kind
128 with outcome 1 and first dword `00101B36h`, then an ordinary
disconnect `OK`; in the hosted build, on a removal its own configuration
routine simulates by answering all ones (the function itself stays
present): `OK`, released, kind 128 with outcome 0 and `FFFFFFFFh`. No
real surprise removal was run.
