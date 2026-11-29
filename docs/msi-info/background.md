# MSI background

Settled facts the design rests on. They are not re-opened; a change here
would change the project, not a document.

## When MSI arrived

- MSI entered the PCI specification in **PCI 2.2 (1999)**.
- MSI-X arrived in **PCI 3.0 (2004)**.
- PCI Express arrived in **2003**. A PCIe function that generates interrupts
  implements MSI, MSI-X, or both - so an MSI-X-only function is legal, and
  capability discovery must look for either. PCIe carries legacy INTx as
  messages for software that uses neither, but INTx is optional for a PCIe
  endpoint: a function without it has no line for a pre-Vista OS to assign,
  and so nothing for the library to borrow or the client to fall back to.

## Which Windows delivers MSI

- **Native Windows MSI support starts with Vista / Server 2008**:
  `CM_RESOURCE_INTERRUPT_MESSAGE`, `IoConnectInterruptEx`, and an MSI-aware
  `pci.sys` and HAL.
- **XP, 2003, 2000, NT 4 and NT 3.x have no MSI support.** A device that
  advertises MSI is driven through legacy INTx, where the device has it.
  NT 3.x and 4 also have no PnP.
- There is **no "NT 3.0"**; NT begins at 3.1.

## Why a driver can supply MSI for its own device

MSI is a kernel/HAL feature, not a device-driver feature, and pre-Vista
kernels cannot be patched (there is no source). But MSI needs nothing from
the OS: it is a memory write to `0xFEEx_xxxx` that makes the local APIC raise
a vector. Whoever programs the device's MSI capability decides which vector
and which CPU.

On an **APIC-mode HAL** the HAL already owns the LAPIC, the IDT vectors and
the EOI. A driver can therefore:

1. connect its device's own INTx line exclusively, which makes the HAL
   dispatch that line's IDT vector to the driver's ISR;
2. write the device's MSI or MSI-X capability with that vector and the LAPIC
   ID of the CPU the HAL bound it to (below, "Message address and data"),
   then the enable bit.

The device's message then lands on the same vector, and the HAL does
everything else. That is the library's fake-IRQ path
([design record 01](../contributing/design/01-fake-irq.md)).

On a **PIC-mode HAL** the HAL treats the LAPIC as absent, so the driver
would have to enable the LAPIC, take an IDT vector of its own and write the
EOI itself - machine-global state that several drivers would share. The
library does not do it on 2000 and XP, whose PIC-mode HALs it refuses
(owner, 2026-11-16; [design record 01](../contributing/design/01-fake-irq.md),
section 8). On NT 3.1 to 4.0's Standard PC HAL the PIC-mode path
([design record 11](../contributing/design/11-pic-mode.md),
[13](../contributing/design/13-hosted-pic-mode.md)) writes the local
APIC's EOI from its trampoline instead.

## The local APIC

- `IA32_APIC_BASE` (MSR `1Bh`) holds the LAPIC's physical base (default
  `FEE00000h`) and its global-enable bit (bit 11) on family 6 and later
  processors. Software reads the base there rather than assuming the
  default. A Pentium (family 5) has no such MSR: its LAPIC, enabled or not
  at reset by the board, sits at the fixed base `FEE00000h`.
- Registers, as offsets from that base: ID `20h` (xAPIC ID in bits 31:24),
  EOI `0B0h`, spurious-interrupt vector `0F0h` (bit 8 is the software
  enable).
- On an APIC-mode HAL the library only **reads** the LAPIC (the ID of the
  CPU it targets). It never writes LAPIC registers there; the PIC-mode
  path writes the EOI register from its trampoline
  ([design record 11](../contributing/design/11-pic-mode.md),
  [13](../contributing/design/13-hosted-pic-mode.md)).
- The IDs are xAPIC IDs: 8 bits, which is all a 32-bit message address can
  carry, on x86 and on amd64 alike. x2APIC is outside the project's scope
  ([architecture](../contributing/architecture.md)).
- On a PIC-mode HAL, enabling a LAPIC the BIOS left disabled is not free:
  where the 8259's output reaches the CPU through LINT0 (virtual-wire mode),
  the LVT entries for LINT0 and LINT1 decide whether the timer, keyboard and
  NMI still arrive. It is one of the reasons the library refuses on 2000
  and XP's PIC-mode HALs; on NT 3.1 to 4.0 the PIC-mode path takes that
  state, and with `MSI4NT_PIC_ENABLE` enables a software-disabled LAPIC
  in virtual-wire mode.

## Message address and data

For the ordinary case - fixed delivery, physical destination mode, one xAPIC
target:

- **Address** = `FEE00000h | (APIC_ID << 12)`: bits 31:20 are `FEEh`, bits
  19:12 the destination APIC ID, bit 3 (redirection hint) and bit 2
  (destination mode) zero. The upper 32 bits, where the capability has them,
  are zero.
- **Data** = the vector in bits 7:0, delivery mode `000b` (fixed) in bits
  10:8, trigger mode 0 (edge) in bit 15.

How the library programs the MSI and MSI-X capabilities around that
encoding is [design record 04](../contributing/design/04-msi-programming.md).

## What APIC mode changes

ACPI itself is irrelevant to MSI; **whether the HAL runs the interrupt
controllers in APIC mode** is what matters. The HAL-by-HAL breakdown is the
[HAL matrix](nt-hal-matrix.md).
