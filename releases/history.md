# Release history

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
