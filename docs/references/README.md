# References

Every specification and datasheet the project relies on. The documents
themselves are third-party and not tracked: fetch them yourself into this
folder, which `.gitignore` keeps out of the repository but for this file
(suggested names: `intel-82093aa-ioapic-290566-001.pdf`, SHA-256 `0fdf5f2631181d3093ff2feb31d599f7f3714ab70d162357c97f0704c4fe9c84`;
`intel-100-series-pch-datasheet-vol1-332690-007EN.pdf`, SHA-256 `591bd83700bb0cb52a07ccfaa9a59d1d4a3ff2d96a3bc5f7333557c6e1700c56`). When code
starts relying on a document, add its exact version or revision number here
([legal and provenance](../contributing/legal-provenance.md), section 3).

| Document | Used for | Version |
|---|---|---|
| Intel 64 and IA-32 Architectures Software Developer's Manual | local APIC, `IA32_APIC_BASE`, the MSI address/data format | to record |
| PCI Local Bus Specification 2.2 | the MSI capability | to record |
| PCI Local Bus Specification 2.3 | the command register's Interrupt Disable bit | to record |
| PCI Local Bus Specification 3.0 | the MSI-X capability, table and PBA | to record |
| PCI Express Base Specification | capability layouts on PCIe | to record |
| MultiProcessor Specification 1.1 / 1.4 | the MPS HALs (NT 4.0, and `halapic`/`halmps` on 2000 and XP) | to record |
| Advanced Configuration and Power Interface Specification | the RSDP, RSDT/XSDT, the FADT's `SCI_INT` and the MADT's interrupt source overrides, for the ISA claim's picker ([design record 05](../contributing/design/05-extra-interrupt.md), section 2.3) | sections 5.2.5, 5.2.9 and 5.2.12 as numbered in revisions 3.0 to 6.x; exact revision to record |
| Intel I/O Controller Hub 9 (ICH9) Family Datasheet | `PIRQx_ROUT`, ELCR1/ELCR2, and which sources feed IOAPIC inputs 0-15, for the ISA claim's picker | 316972-004 |
| Intel 82093AA I/O Advanced Programmable Interrupt Controller (IOAPIC) datasheet | the 24 inputs of a discrete IOAPIC, for the inputs-above-15 measurements ([design record 05](../contributing/design/05-extra-interrupt.md), section 5) | order number 290566-001, May 1996 (read 2026-11-11 from a course mirror, `pdos.csail.mit.edu/6.1810/2006/readings/ia32/ioapic.pdf`) |
| Intel 100 Series Chipset Family Platform Controller Hub (PCH) Datasheet, volume 1 | the 120 inputs (IRQ 0-119) of the IOAPIC in recent Intel chipsets and what inputs 24-119 are for (record 05, section 5) | 332690-007EN, October 2020 (read 2026-11-11 from Intel's content page for document 332690) |
| Intel 82574L / 8257x datasheets | `ICS`/`ICR`, BAR layout for the `e1000e` back-end | to record |
| QEMU `edu` device spec (`docs/specs/edu.rst` in the QEMU tree; `edu.txt` in older releases) | the `edu` back-end | to record |
| QEMU `rocker` register description (`docs/specs/rocker.rst` in the QEMU tree) and `pc-testdev` (its I/O ports, from the device's behaviour) | the test driver's pinless MSI-X function and its ISA-input stimulus | to record |
| Public Windows DDK documentation | `IoConnectInterrupt(Ex)`, `HalGetInterruptVector`, `HalGetBusData`, `IoGetDeviceProperty`, `IRP_MN_READ_CONFIG`, KMDF 1.x | per DDK |
| Microsoft KB articles on HAL selection | the [HAL matrix](../msi-info/nt-hal-matrix.md) | per article |
| Microsoft documentation on `MSISupported` / `MessageNumberLimit` | the Vista+ INF entries | per article |
