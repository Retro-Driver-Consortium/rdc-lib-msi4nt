# 16 - The default image and its routine lookup helper

**ISA route (owner, 2026-11-28).** The default image includes
automatic ISA fallback on the fake-IRQ path. It obtains the claim
routines through the same NT lookup. Windows 98 SE and ME still
load and refuse MSI, including the claim route. See
[record 05](05-extra-interrupt.md) for the route and controls.

Status: **built** (2026-11-27), with QEMU readings from 2026-11-28
(section 10). This record owns the default image and helper decision,
superseding earlier build choices in records 03 and 14 and the
default-image stop in record 15.

## 1. Decision

Owner, 2026-11-27: "xHCI98 style". Use one default x86 WDM image that
loads on 98 FE, 98 SE and ME as well as NT. On NT obtain the routine
lookup from a small helper, or from the driver's own resolver. On 9x
refuse MSI cleanly and let the driver use its line interrupt. No
build-choice macro is needed. Q27 is decided by the owner; the former
hosted names remain accepted for compatibility.

## 2. Builds without macros

Include the kit's headers before msi4nt.h. If they define IRP_MJ_PNP,
the header makes the WDM image. Without IRP_MJ_PNP it makes the classic
image, one binary for NT 3.1, 3.5, 3.51 and 4.0 as
[record 15](15-one-classic-image.md) describes. It needs no helper.

MSI4NT_CLASSIC_NT is an advanced override for a classic driver built
with a later kit. MSI4NT_NT4_DDK is detected when _BASETSD_H_ is absent
in the classic image; its override stays accepted. Neither is a normal
build step. The old HOSTED, LOADS_ON_9X, LEGACY_NT, NT35, NT31 and
PIC_MODE names are documented in the [API](../../using/api.md#deprecated-names).

## 3. The default image's imports

The x86 image imports only names 98 FE, 98 SE and ME export. The exact
manifest is test/build/imports-default.txt. It contains:

```
HAL.dll!KeGetCurrentIrql
HAL.dll!KfLowerIrql
HAL.dll!KfRaiseIrql
ntoskrnl.exe!ExAllocatePoolWithTag
ntoskrnl.exe!ExFreePool
ntoskrnl.exe!IoAllocateIrp
ntoskrnl.exe!IoBuildDeviceIoControlRequest
ntoskrnl.exe!IoConnectInterrupt
ntoskrnl.exe!IoDisconnectInterrupt
ntoskrnl.exe!IoFreeIrp
ntoskrnl.exe!IoGetAttachedDeviceReference
ntoskrnl.exe!IoGetDeviceObjectPointer
ntoskrnl.exe!IoIsWdmVersionAvailable
ntoskrnl.exe!IofCallDriver
ntoskrnl.exe!KeGetCurrentThread
ntoskrnl.exe!KeInitializeEvent
ntoskrnl.exe!KeQueryInterruptTime
ntoskrnl.exe!KeQuerySystemTime
ntoskrnl.exe!KeSetEvent
ntoskrnl.exe!KeSynchronizeExecution
ntoskrnl.exe!KeWaitForSingleObject
ntoskrnl.exe!MmMapIoSpace
ntoskrnl.exe!MmUnmapIoSpace
ntoskrnl.exe!ObfDereferenceObject
ntoskrnl.exe!ObfReferenceObject
ntoskrnl.exe!PsCreateSystemThread
ntoskrnl.exe!PsTerminateSystemThread
ntoskrnl.exe!RtlInitUnicodeString
ntoskrnl.exe!ZwClose
ntoskrnl.exe!ZwCreateKey
ntoskrnl.exe!ZwOpenKey
ntoskrnl.exe!ZwSetValueKey
```

MmGetSystemRoutineAddress is obtained through the helper or the driver's
MSGIRQ_HOST.Resolve. KeQueryActiveProcessors, HalGetBusDataByOffset
and HalSetBusDataByOffset are resolved instead of imported. The image
does not import KeNumberProcessors or ExFreePoolWithTag. Vista's
native interrupt routines remain resolved at run time.

**2026-11-28.** NT 3.51 and NT 4.0 dereference the starting offset in
the FSD request builder. A NULL offset in the sample's start-time
query-interface request caused STOP 0x1E under WDMHOST. The WDM library
and samples now allocate their own PnP IRPs at PASSIVE_LEVEL, seed the
status with STATUS_NOT_SUPPORTED, and retain the completed IRP until
they have read its status and information. The default image can
send configuration IRPs under WDMHOST when the client supplies a PDO
and no configuration callback. WDMHOST supplies the referenced
stack-top lookup on these kernels. The helper lookup still uses a
buffered internal device-control IRP.

`src/samples/msgtest/msgtest.c` defines the internal switch
`MSGIRQP_SAMPLE_PNP` to include the PnP helpers when the header builds
in hosted or classic mode. This keeps the WDM test drivers
`msgtesth.sys` and `msgtestl.sys` building in those modes.

## 4. The helper, its protocol and the NT test

MSI4HLPR.SYS is an x86 kernel driver, native on 2000 and later. Source,
the NT-only INF fragment, build script and import manifest live in
src/helper; build with src\helper\build.cmd. Install the msi4hlpr
service as a kernel driver with system start in the client's NT INF
sections. The [README](../../../README.md#shipping-msi4hlprsys) gives
the shipping steps.

The protocol declarations are MSI4HLPR_* in msi4nt.h:

- MSI4HLPR_DEVICE_NAME is L"\\Device\\Msi4Hlpr".
- MSI4HLPR_IOCTL_QUERY is an internal device control, METHOD_BUFFERED.
- MSI4HLPR_QUERY has Size, Magic, Version and Reserved.
- MSI4HLPR_REPLY has Size, Magic, Version, Reserved and FindRoutine.
- MSI4HLPR_MAGIC identifies the protocol; MSI4HLPR_VERSION is 1.

The query supplies its size, magic, version and zero Reserved. The
reply supplies the routine lookup address. MsgIrqpHelperReplyOk checks
the returned length, size, magic, version and non-NULL pointer before
it is used;
a wrong version or an unusable reply supplies no lookup.

The WDM image first checks the platform. Zero-initialize the host
table before filling it in. The optional trailing `MSGIRQ_HOST.Platform`
field accepts exactly `MSGIRQ_PLATFORM_NT` (0x544E346D) and
`MSGIRQ_PLATFORM_VMM` (0x4D56346D). A table that ends before the field,
`MSGIRQ_PLATFORM_UNKNOWN` (0) and every unrecognized value all supply
no answer. With no answer the x86 image reads CS and requires NT's
kernel selector, 0008h. The amd64 image defaults to NT.

A VMM answer or a rejected x86 selector gives class 0 before the library
asks the WDM level, probes the registry or looks up a routine. This
also covers Windows 98 with the WDM 1.20 supplement. On NT, WDM 1.10
still gates MSI and the 6.0 test still selects the native path on a
qualified system. The WDM minor argument is hexadecimal.
[Microsoft's WDM version table](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-ioiswdmversionavailable)

With no host answer, after the x86 selector and WDM 1.10 checks the
default and deprecated hosted images confirm NT by opening
`\Registry\Machine\System\CurrentControlSet\Control\ProductOptions`.
The SYSTEM hive is present at boot on NT 3.1 and later. The deprecated
hosted path keeps record 03's imports and asks its resolver for
`ZwOpenKey` and `ZwClose` for this confirmation. The amd64
compatibility image also confirms the key when the host has no platform
answer. An explicit NT fact bypasses the key probe.

## 5. Without a lookup

On NT without a lookup, the image loads and the driver can keep working
through its line interrupt. MSI is unsupported (MSGIRQ_MODE_NONE).
State and history record InitReason 8, MSGIRQP_HAL_NO_LOOKUP,
"no routine lookup". An absent helper must not become a load failure
or an attempt to call an unchecked pointer.

## 6. Under winwdm

The same WDM image serves Windows 95 and NT 3.1 to 4.0 under winwdm.
The tested WDMHOST.SYS build answers the helper's protocol on
\Device\Msi4Hlpr with its own resolver (rdc-winwdm record 0046).
A host that lacks the endpoint can load MSI4HLPR.SYS as a hosted
image. Section 10 records the NT 3.1 guest reading.

Record 14's class-4 name, affinity-arrival and HAL/local-APIC checks
still apply. The protocol does not waive them. The WDM image cannot
run on NT 3.1 to 4.0 without winwdm: those systems have no Plug and
Play manager. A driver using the system's own kit gets the classic
image instead.

## 7. Why not without a helper

The investigation recorded on 2026-11-27 found no documented, safe
route from 98's shared imports to an NT routine lookup:

- 98/ME export neither MmGetSystemRoutineAddress nor a documented
  module-base lookup or the page test MmIsAddressValid.
- Stepping down from an import to find the kernel's PE header without
  a page test assumes that no freed or absent page intervenes; a wrong
  assumption can stop the system.
- MmProbeAndLockPages under exception handling does not document a
  safe probe of every unmapped kernel address in KernelMode.
- A hosted import may point into WDMHOST's own tables. Reading the
  host's or kernel's PE exports cannot recover the host's answer.
- Reading a kernel file does not establish that it is the running
  kernel (/KERNEL=, PAE and copied multiprocessor kernels matter), and
  the file system may not be available for an early driver.

The earlier stop rejected an image with no helper. The owner's final
decision accepts a helper, following the route rdc-usb-windows's
rdcuxhci.sys takes with its own companion driver. A driver can instead
pass that lookup through MSGIRQ_HOST.Resolve. The classic image can
import MmIsAddressValid and keeps its separate reader (record 15).

## 8. amd64

The amd64 default imports MmGetSystemRoutineAddress directly and needs
no helper. Its import list is unchanged. There is no 9x amd64 target.
The classic image and MSI4HLPR.SYS are x86 only.

## 9. Tests

Host tests count WDM queries for explicit NT and VMM answers and
for x86 selector fallback, with WDM 1.10 both available and unavailable.
They also check old and partial host tables, and helper replies with
valid and malformed lengths, fields or versions. Configuration builds hold
the image imports to test/build/imports-default.txt. The
test/build/check-98.py check compares them with the 98 FE, 98 SE and
ME export table. Classic imports and their export checks remain as
record 15 describes.

These tests establish the decisions and import contract, not a
successful guest load or message delivery.

## 10. Guest readings

**2026-11-28, QEMU.**

- Stock 98 SE and ME started the default x86 WDM sample. On both,
  `msgping` reported mode `none`, connect `UNSUPPORTED` and route
  `INTx fallback`, delivered 1,000 of 1,000 interrupts and printed
  `RESULT FALLBACK PASS`. [Guest readings](../../RESULTS.md#windows-98-se-and-me-intx-fallback)
- The same x86 sample with MSI4HLPR.SYS passed plain `msgping`
  over ISA on Windows 2000 and XP x86, and `msgping /own` on XP x86.
  [Sample regression on NT](../../RESULTS.md#9x-compatible-sample-regression-on-nt)
- Separately, XP SP3 x86 hosted `msgtest` passed all nine `IsaAuto`
  checks on IRQ 3 with MSI4HLPR running
  (`halmacpi.dll`, one CPU). The XP x64 SP2 run passed the same checks
  on IRQ 3 with one CPU. [Route results](../../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides)
- Under WDMHOST, the 9x-compatible x86 sample passed plain `msgping` over
  ISA on NT 3.1, 3.51 and 4.0 SP1. `msgping /own` also passed on NT 3.1
  and 4.0 SP1. The tested WDMHOST build on NT 3.1 supplied the
  routine-lookup endpoint.
  [Sample regression on NT](../../RESULTS.md#9x-compatible-sample-regression-on-nt)

**Remaining checks.**

- 98 SE and ME with winwdm's WDM 1.20 opt-in.
- 2000 and XP without a lookup: load, refuse cleanly, InitReason 8 in
  state and history.
