# Release history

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
