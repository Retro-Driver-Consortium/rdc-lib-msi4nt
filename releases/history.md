# Release history

## 1.1.2

Corrects faults that can appear after sleep, or when a card is exchanged:

- An MSI-X table that has moved to another address is found again.
- Another card in the device's place is left alone.
- MSI and MSI-X are never on together, and a disconnect switches off both.
- With a PIC-mode HAL, a local APIC that firmware left off or changed is no
  longer taken for working.

It also corrects the address of an MSI-X table near or above 4 GB, and the
reading of a connect request with an unknown version. An MSI-X table or
ACPI table at an address that Windows cannot map is now refused; before,
other memory was mapped in its place. The limits are:

- 32-bit Windows without PAE: 4 GB;
- Windows 2000 with PAE: 64 GB;
- XP and Server 2003 with PAE: 256 GB. Recent PCs do place USB controllers
  higher;
- XP x64 and Server 2003 x64: 1 TB.

The interface has not changed. Rebuild your driver with the new header to
get the corrections. Four results are new in rare cases:

- `MsgIrqConnect` returns `NO_MSI_CAP` for an MSI-X table that Windows
  cannot map. A driver that gives the library its own `Resolve`
  gets it for every table above 4 GB, unless its `Resolve` finds
  `MmGetPhysicalAddress`.
- `MsgIrqDisconnect` returns `CONFIG_ACCESS` when MSI or MSI-X, whichever
  the connection does not use, is on and cannot be switched off.
- `MsgIrqReArm` returns `HAL_UNSUPPORTED` in PIC mode when the local APIC is
  off or has changed.
- An ISA claim returns `NO_MEMORY` when the ACPI tables can only be found
  at an address that Windows cannot map.

On NT 3.1 to 4.0 an automatic ISA interrupt no longer leaves
resource-conflict errors in the System log for IRQs that other drivers hold,
such as the floppy drive's. An error can still appear when no other IRQ is
left.

With MinGW-w64 the header now compiles without warnings in a driver written
in C++20 or C++23.

The sample `msginfo` now unloads its driver after each run on every Windows;
on XP it stayed loaded until the restart.

The package holds the library and the rebuilt
[MSI4NT Monitor demo](../docs/using/msi4nt-monitor.md), as 1.1.1 did.

## 1.1.1

The header now builds with Open Watcom 2 and MinGW-w64 (GCC 13, x86 and
x64) as well as with Visual C++ 6.0 and WDK 7.1. The
[README](../README.md#compilers) lists the compilers, and the
[developer guide](../docs/using/developer-guide.md#other-compilers) gives
their options and one source change a driver may need with GCC.

The interface has not changed. A driver built with Visual C++ or the WDK
needs no rebuild: the library code they make from this header is the same
as from 1.1.0. The samples' driver builds with the same compilers, and the
README has a short example.

The Monitor's window title is now "RDC MSI4NT Monitor 1.1.1". Its status
says that the firmware gave no interrupt line only when that is so; before,
it said so for every claimed ISA IRQ.

The package holds the library and the rebuilt
[MSI4NT Monitor demo](../docs/using/msi4nt-monitor.md), as 1.1.0 did.

## 1.1.0

A host driver may now state the platform in the optional `Platform` field
at the end of `MSGIRQ_HOST`: `MSGIRQ_PLATFORM_NT` or `MSGIRQ_PLATFORM_VMM`,
each an exact magic value. With an NT answer the library asks the WDM
version only on NT. Any other value, a stray one included, counts as
unknown and takes the detection path of 1.0.0, so a host built for 1.0.0
works unchanged. The [API](../docs/using/api.md#routine-lookup-and-the-helper)
has the contract.

The package holds the library and the rebuilt
[MSI4NT Monitor demo](../docs/using/msi4nt-monitor.md), as 1.0.0 did.

## 1.0.0

First release of msi4nt, a single C header for connecting PCI MSI and
MSI-X from Windows NT drivers. Before Vista it delivers one message per
PCI function, using a private INTx vector or an ISA claim on eligible
HALs. On Vista and later the default build forwards to the native API.

The [platform results](../docs/RESULTS.md) record the QEMU coverage and
the available hardware readings. This package includes the x86
[MSI4NT Monitor demo](../docs/using/msi4nt-monitor.md) for Windows 2000
and XP. Its x86 lookup helper is built separately from the source.
