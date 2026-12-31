# Integration

How to add msi4nt to an existing driver. The calls themselves are in the
[API](api.md). Follow the [README's three steps](../../README.md#using-msi4nt)
and [helper shipping instructions](../../README.md#shipping-msi4hlprsys).
The library is inside the driver; the default x86 WDM image uses
MSI4HLPR.SYS on NT unless you supply MSGIRQ_HOST.Resolve.

## Getting the header

Take `src/include/msi4nt.h` from a release and put it in the driver's
source tree. Two ways, both fine:

- **Copy the file** (vendoring). Simplest, and fits old build setups that
  know nothing of git. `MSI4NT_VERSION` in the file says which release it
  is.
- **A git submodule**, with the driver's include path pointing at
  `msi4nt/src/include`.

The built driver carries the library's signature, a string of a few
dozen bytes with its name, version and the original author's name
([API](api.md), "The signature"); leave it in the image, together with
the licence notice.

The header is under the Mozilla Public License 2.0 (`LICENSE`), a
file-level copyleft: a driver that includes or links it can be under any
licence, and only the header file (and any change you make to it) is
covered. Keep the notice in the file. When you distribute a built driver,
make the header's source (with any change you made to it) available to the
recipients and inform them how to obtain it (MPL-2.0 section 3.2(a)), for
example with a line in the driver's readme pointing to the msi4nt source.
Changes you keep private need not be shared.

Upgrading is replacing the file and rebuilding. Every driver carries its own
copy, so drivers built with different releases coexist on one machine.

## Build changes

No build-choice macro is needed. Include the kit's headers first:
IRP_MJ_PNP present selects the default WDM image; absent selects the
classic image for NT 3.1 to 4.0, with no helper. Use the system's kit
for a classic driver; the advanced CLASSIC_NT override permits a later
kit. See [record 15](../contributing/design/15-one-classic-image.md).

The default x86 WDM image loads on 98, 98 SE and ME and refuses MSI
there, including with winwdm's WDM 1.20 supplement. On NT it uses
MSI4HLPR.SYS or your MSGIRQ_HOST.Resolve. Without lookup it loads but
reports MSI unsupported, InitReason 8, "no routine lookup". The same
image runs on Windows 95 and NT 3.1 to 4.0 under winwdm. The tested
WDMHOST build supplies the helper protocol. A host that lacks the
endpoint can load the helper as a hosted image.
The WDM image needs winwdm on NT 3.1 to 4.0 because those systems
have no Plug and Play manager. The amd64 default needs no helper.

The WDM image checks the platform before asking for WDM 1.10.
Without a host platform answer on x86, the image checks the kernel
code selector and confirms NT with `ProductOptions` before MSI routine
lookup. Class 4 still requires the standard names,
version, arrival and HAL checks of record 14. The PIC path needs class
4, one processor and the local APIC/HAL checks; it never enables the
local APIC in WDM. Call `MsgIrqInitializeForDriver(Host, DriverObject)` in
the System process under WDMHOST and `MsgIrqUninitialize` before unloading.
[Record 16](../contributing/design/16-default-image-and-helper.md) lists
the remaining guest checks for the WDM image and helper. INTx fallback
remains the client's job.

In exactly one `.c` file of the driver:

```c
#include <ntddk.h>                  /* include your kit's headers first */

#define MSI4NT_IMPLEMENTATION
#include "msi4nt.h"
```

Every other file that calls the API includes `msi4nt.h` without
`MSI4NT_IMPLEMENTATION`. Configuration macros
([API](api.md), "Advanced") go before every include, or on the
compiler command line.

- **`build.exe` (NT 4.0 / 2000 / XP / 2003 DDKs, WDK 7.1):** no
  change to `SOURCES` unless the implementation is put in a new `.c` file,
  which is then added to `SOURCES=`. Configuration macros can go in
  `C_DEFINES`.
- **A hand-written makefile (for example VC6 with the DDK's headers):** the
  same; nothing to link.
- **C++ drivers:** the header declares everything `extern "C"` under
  `__cplusplus`; the implementation file is compiled as C or C++. The
  Windows 2000 DDK's `ntddk.h` and `wdm.h` do not declare the kernel's
  routines `extern "C"`, so a C++ file includes them inside an
  `extern "C" { ... }` block (WDK 7.1's headers declare them so
  themselves); otherwise the kernel's routines are looked for under C++
  names and the link fails. `test/build` compiles and links every
  configuration as C++ that way.
- The code is C89, uses no CRT and no floating point, and lives in
  non-paged sections; it makes no compiler helper calls ("Imports",
  below).

## Imports

What the library imports, by build, as `module!routine`; a client's
image imports nothing else on the library's behalf. A driver with an
import audit (xHCI98's gate, a 98 SE loader check) adds these pairs to
its list. `test\build\run.cmd` fails the build when an image of the
library imports anything outside its build's list
(`test/build/imports-<build>.txt`, the same lists).

- **No compiler helpers.** The header never makes the compiler call its
  own runtime: no 64-bit multiply, divide, remainder or shift by a
  variable on x86 (`_allmul`, `_alldiv`, `_aulldiv`, `_allrem`,
  `_aullrem`, `_allshl`, `_allshr`, `_aullshr`), no local large enough
  for `__chkstk`, no `memcpy`/`memset` from a structure copy or
  initialiser, no CRT and no floating point. A timeout is computed in 32
  bits from a bounded value and then widened.
- **Default x86 WDM:** test/build/imports-default.txt contains only
  names 98 FE, 98 SE and ME export. check-98.py checks that contract.
  MmGetSystemRoutineAddress is obtained through the helper or Resolve;
  KeQueryActiveProcessors and the HAL ByOffset routines are resolved.
  [Record 16](../contributing/design/16-default-image-and-helper.md)
  lists the exact imports.
- **Classic x86:** imports-classic.txt contains 26 names all four NT
  versions export, including NtSetInformationThread; the nopub list
  omits KeQuerySystemTime, ZwCreateKey and ZwSetValueKey. PsGetVersion
  and the two HAL ByOffset routines are resolved by its reader.
  [Record 15](../contributing/design/15-one-classic-image.md) owns the
  exact list and its export checks.
- **Compatibility hosted names:** imports-hosted.txt retains record
  03's set; Resolve also supplies ZwOpenKey/ZwClose for the NT test.
- **amd64:** the previous list is unchanged; lookup is imported directly.

## WDM drivers (2000 and XP; NT under WDMHOST; Vista and later forward natively)

| Driver point | What to do |
|---|---|
| `DriverEntry`, before any other library call | `MsgIrqInitializeForDriver(Host, DriverObject)`, once for the copy, with NULL `Host` or the driver's `MSGIRQ_HOST` with its own Resolve. Under WDMHOST the caller must be in the System process. A start that fails after initialization keeps the copy until `DriverUnload`, which calls `MsgIrqUninitialize()` |
| `DriverUnload` | `MsgIrqUninitialize()`, last, once nothing of the driver can call the library any more: on an APIC-mode HAL before Vista, and on the PIC-mode path, it unmaps the local APIC page the copy mapped, and wherever initialization mapped nothing (a refusal at initialization, Vista and later, Windows 98/ME) it does nothing, and either way it returns `MSGIRQ_STATUS_OK`. Every device object is gone by then, so every connection has been ended and every claim released by the removal rows below. The routine is not reached when the driver set `DriverObject->DriverUnload` to NULL for a quarantine or a kept claim: the image and the copy stay ([API](api.md), "Rules for clients") |
| `IRP_MN_START_DEVICE`, after the lower drivers complete it | find the translated `CmResourceTypeInterrupt` descriptor; fill `MSGIRQ_CONNECT_PARAMS`: the PDO, `LineInterrupt` from that descriptor (vector, level, affinity, mode and share disposition), `Bus/Dev/Func` from `IoGetDeviceProperty`, `MessageType`, `MessagesWanted`, the ISR and context. Call `MsgIrqConnect`. Automatic acquisition and withdrawal may wait for resource arbitration. If the PnP path cannot wait for arbitration, use `NO_ISA` or use a claim obtained outside the PnP/power wait chain and release it outside that chain. On a status in the fallback list ([API](api.md), "Which failures permit INTx fallback"), and only when the descriptor is a line (not `CM_RESOURCE_INTERRUPT_MESSAGE`), connect INTx with that descriptor through the driver's existing `IoConnectInterrupt` code; on `MSGIRQ_STATUS_IN_USE` or `MSGIRQ_STATUS_CONFIG_ACCESS` fail the start. A `CONFIG_ACCESS` that returned `Info` leaves a live connection: keep `Info`, keep the causes masked, and end it on the removal that follows the failed start (below) |
| `MsgIrqConnect` returns `MSGIRQ_STATUS_CLAIM_KEPT` or `MSGIRQ_STATUS_BRAKED` at start | On `CLAIM_KEPT`, fail the start, set `DriverObject->DriverUnload` to NULL, and do not fall back to INTx. On `BRAKED`, disconnect any live connection on the claim and release the claim before continuing without MSI |
| after a successful connect (or INTx fallback) | unmask the device's interrupt causes |
| set-power out of D0 (D1 to D3), before passing it down | mask the device's causes and keep the connection: nothing of msi4nt is called, and MSI stays enabled through the sleep with the causes masked; the re-arm at D0 repairs what the bus or the firmware reset meanwhile |
| set-power to D0 | in the completion routine after the bus driver (at `DISPATCH_LEVEL`) return `STATUS_MORE_PROCESSING_REQUIRED` and queue a work item; in the work item, with the device's causes still masked, `MsgIrqReArm` (if connected through msi4nt), then unmask and complete the power IRP. A failed re-arm is handled there too: retry, or mask and `MsgIrqDisconnect(Info, 0)`, then connect INTx only if that disconnect returned `MSGIRQ_STATUS_OK` (MSI confirmed disabled), clearing the command register's Interrupt Disable first (the library leaves it set), else fail the device |
| `IRP_MN_QUERY_STOP_DEVICE` | mask the device's causes, then release the active interrupt path: `MsgIrqDisconnect(Info, 0)` for MSI, `IoDisconnectInterrupt` for an INTx fallback. On `MSGIRQ_STATUS_CONFIG_ACCESS` fail the query: the connection stays live, the device stays started, and the driver records that the query did not release it; a stop must release the interrupt, so it may only follow a query that did |
| `IRP_MN_CANCEL_STOP_DEVICE` | if the query released the interrupt, connect again as at start with the same resources (MSI, or INTx on a fallback status), then unmask. If the query failed and the connection is still live, `MsgIrqReArm` it (causes masked) and unmask only when that succeeds. Either way succeed the IRP, as Windows requires; if neither restores delivery, report the device failed with `IoInvalidateDeviceState` |
| `IRP_MN_STOP_DEVICE` | nothing left to disconnect: the query released it, whichever path was active. The `IRP_MN_START_DEVICE` that follows connects with the new resources |
| `IRP_MN_SURPRISE_REMOVAL` | mask what can still be masked, then release the active interrupt path before passing the IRP down, since the hardware resources must be released here and remove may not come until every handle closes: `IoDisconnectInterrupt` for an INTx fallback, or `MsgIrqDisconnect(Info, MSGIRQ_DISCONNECT_ABSENT_OK)` for MSI, which succeeds if MSI disables or the function is proven absent. On `MSGIRQ_STATUS_CONFIG_ACCESS` the function is present (or not proven absent) and its MSI not proven off: clear its Bus Master Enable (so it sends nothing meanwhile), then `MsgIrqDisconnect(Info, MSGIRQ_DISCONNECT_QUARANTINE)`, keep the driver loaded (set `DriverObject->DriverUnload` to NULL before the last device object is deleted) and log it ([design record 01](../contributing/design/01-fake-irq.md), section 2). A driver that cannot mask its causes here passes `MSGIRQ_DISCONNECT_ABSENT_ONLY` instead of `ABSENT_OK`: it releases only a function proven absent, and on `MSGIRQ_STATUS_CONFIG_ACCESS` has written nothing to the function and left the connection live, to be quarantined as above ([API](api.md), "Surprise removal") |
| `IRP_MN_REMOVE_DEVICE` (without a surprise removal before it) | if an INTx fallback is still connected: mask, `IoDisconnectInterrupt`. If an msi4nt connection is still live: mask, `MsgIrqDisconnect(Info, MSGIRQ_DISCONNECT_ABSENT_OK)`; on `MSGIRQ_STATUS_CONFIG_ACCESS` retry once; if it still fails, clear the function's Bus Master Enable, `MsgIrqDisconnect(Info, MSGIRQ_DISCONNECT_QUARANTINE)`, set `DriverObject->DriverUnload` to NULL before deleting the device object, and log it ([design record 01](../contributing/design/01-fake-irq.md), section 2). All of this before passing the IRP down; no live `Info` survives remove |
| ISR | `BOOLEAN __stdcall Isr(PKINTERRUPT Interrupt, PVOID Context, ULONG MessageID)`. `__stdcall` is required on the ISR and on any wrapper, whatever the build's default convention, to match `MSGIRQ_MESSAGE_SERVICE_ROUTINE`. An existing INTx ISR is reused through a wrapper that ignores `MessageID` |
| code that synchronises with the ISR | `KeSynchronizeExecution(Info->MessageInfo[i].InterruptObject, ...)`, as before |

An automatic ISA claim runs synchronously in `MsgIrqConnect`, with
up to seven 500 ms quiet listens. After an `OK` disconnect,
`MsgIrqIsaRelease` with valid parameters confirms withdrawal with
`INVALID_PARAMETER` only when the connection used an automatic ISA
claim. Check the connected route in the snapshot or `msgping` output.
The same status is returned for a function that never held a claim.
`CLAIM_KEPT` is the failure result and requires keeping the image loaded.
Unload requires `MsgIrqUninitialize` to return `OK`. See the
[pre-Vista interrupt route](api.md#pre-vista-interrupt-route).

A driver that already supports Vista-native MSI keeps its ISR and replaces
`IoConnectInterruptEx` with `MsgIrqConnect`; on Vista and later the library
calls `IoConnectInterruptEx` for it.

A driver that does not need the native path (2000/XP only), or that has a
Vista+ message path of its own, defines `MSI4NT_NO_NATIVE`; on Vista and
later the library then reports `MSGIRQ_MODE_NONE` and refuses every connect
with `MSGIRQ_STATUS_UNSUPPORTED`.

## Choosing the interrupt route

On the fake-IRQ path, pass the translated line if your device has one.
Connect tries it first if the resource is device-exclusive or your
driver knows the pin is private. PCI resources on 2000/XP are usually
marked shared. With a shared or missing line, or after a safe refusal
of a private line, connect uses the driver's existing claim for the
function or claims a free ISA IRQ, trying 10, 11, 5, 7, 6, 3 and 4 and
listening for quiet. Call `MsgIrqInitializeForDriver` in `DriverEntry`
to give the library the driver object it needs for automatic claims.

| `MessageBased.Flags` | Effect |
|---|---|
| 0 | Device-exclusive own line first, then ISA |
| `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE` (0x2) | Assert that the line is private and try it first, with ISA fallback |
| `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE \| MSGIRQ_CONNECT_FLAG_NO_ISA` | Try only the asserted private line |
| `MSGIRQ_CONNECT_FLAG_ISA_LINE` (0x4) | ISA only, using an existing or automatic claim. `LineInterrupt` is ignored |
| `MSGIRQ_CONNECT_FLAG_NO_ISA` (0x8) | Try only a device-exclusive own line. Neither claim nor use an ISA IRQ |

`ISA_LINE` combined with `PIN_PRIVATE`, `NO_ISA` or the reserved `ATTACH` flag returns
`MSGIRQ_STATUS_INVALID_PARAMETER`. Use `PIN_PRIVATE` only when no other
device shares the pin. A driver with a preferred IRQ or ordered list
calls `MsgIrqIsaClaim` first with `MSGIRQ_ISA_FLAG_OVERRIDE`,
`CandidateCount` and `Candidates`, then connects with the default flags
or `ISA_LINE`. The upper IOAPIC pool is also selected through an
explicit claim.

On NT 3.1 to 4.0 Windows writes a resource-conflict error (event 24) with
your driver's name to the System log when a claim asks for an IRQ that
another driver holds. The library first looks up which IRQs are held and
passes those over. The error can still appear when no other IRQ is left,
when another driver takes one at that very moment, or when Windows' list
does not show that an IRQ is held. It is harmless.

The library releases its automatic claim when disconnect safely ends
the connection or a failed connect leaves no live connection. Release
an explicit claim with `MsgIrqIsaRelease` after its connection ends;
you can keep it across a stop query and cancellation. If withdrawal
fails or MSI is quarantined, keep the driver loaded as the API
requires. With no route available, the driver can use plain INTx on a
fallback status. The library supplies MSI delivery.

The sample `msgping` prints the route taken. Use `/own` to assert
privacy and try the own line first, `/own /noisa` for only that line,
`/noisa` to skip ISA without asserting privacy, `/isa` for ISA only,
and `/irq:N[,N...]` for an explicit list.

## A driver's own lookup and services

Zero-initialize `MSGIRQ_HOST`, set `Size` to `sizeof(MSGIRQ_HOST)`, set
`Resolve`, and pass the host table and driver object to
`MsgIrqInitializeForDriver` if your driver already gets NT routines
through its own helper, as rdc-usb-windows's rdcuxhci.sys does. This
avoids shipping MSI4HLPR.SYS. Allocation and
configuration callbacks remain available; the [API](api.md#routine-lookup-and-the-helper)
defines the contract.

A WDM driver that already knows whether it is running on NT or VMM
can pass that answer in `MSGIRQ_HOST.Platform`, with or without its own
lookup where the build allows it. Use `MSGIRQ_PLATFORM_NT` or
`MSGIRQ_PLATFORM_VMM` for a known platform. The zero-initialized value
(`MSGIRQ_PLATFORM_UNKNOWN`) lets the library detect the platform.
A VMM answer uses the driver's INTx path without a WDM version probe.
An NT answer still requires WDM 1.10.

The deprecated HOSTED and LOADS_ON_9X names keep the earlier hosted
import set with the driver's services. They are compatibility names,
not required for loading on 98/ME. With no host platform answer, that
path asks Resolve for ZwOpenKey and ZwClose to confirm ProductOptions
after the platform and WDM 1.10 checks.
[Record 16](../contributing/design/16-default-image-and-helper.md)
owns the NT test and missing-lookup behaviour.

## Classic NT drivers (NT 3.1 to 4.0; also 2000/XP)

**NT 3.1, 3.5, 3.51 and 4.0 are in the range, read in QEMU only** (NT
4.0: roadmap Phase 5 is closed: the attempt worked and is kept; owner,
2026-11-22: "Yes, /own passing counts"; the attempt itself was decided
2026-11-16 and 2026-11-17. NT 3.1, 3.5 and 3.51: roadmap Phase 14;
owner, 2026-11-22: "Supported, QEMU-read (Recommended)"): the classic
build is ONE image for all four ([design record
15](../contributing/design/15-one-classic-image.md)), compiled and linked
under the system's kit, or with the classic override under a later kit, linked as version 3.10 with section alignment `200h`.
It imports no `KeSetSystemAffinityThread` or `KeQueryActiveProcessors`
([design record 01](../contributing/design/01-fake-irq.md), section 7.3:
NT 4.0 does not export them): its thread binds itself with
`NtSetInformationThread` on its own system thread, only with more than
one processor (record 15). In QEMU the samples' classic
driver (`src/samples/platform/nt-legacy`, the flow below) passes
`msgping /own` on NT 4.0 SP1 (section 7.7) and `msgsoak` there on
`halapic.dll` and `halmps.dll`. In those runs plain `msgping` fell
back to INTx because `HalAssignSlotResources` reported the line shared.
Under the route decision of 2026-11-28 the shared line can use ISA. A
classic driver may assert privacy when it knows the pin is its own.

Build with the system's kit, with no build-choice macro: one image for NT 3.1, 3.5, 3.51 and
4.0, PIC or APIC mode chosen at run time. It leaves out the imports of
the WDM build that NT 4.0 lacks.

| Driver point | What to do |
|---|---|
| `DriverEntry`, start | `MsgIrqInitializeForDriver(NULL, DriverObject)`. A `DriverEntry` that fails after it, with no connection made or every connection ended with `OK`, calls `MsgIrqUninitialize()` before it returns the failure: the image is unloaded, and the copy's mapping of the local APIC page would stay otherwise |
| `DriverEntry`, after the driver's own PCI scan (`HalGetBusData`), `HalAssignSlotResources` and `HalGetInterruptVector` | fill `LineInterrupt` from `HalGetInterruptVector`'s vector, IRQL and affinity, mode `LevelSensitive` (PCI), and a share disposition of `CmResourceShareShared` unless the driver knows the line is its own; `PhysicalDeviceObject = NULL`; call `MsgIrqConnect`, else connect INTx on a status in the fallback list ([API](api.md), "Which failures permit INTx fallback"), never after `MSGIRQ_STATUS_IN_USE` or `MSGIRQ_STATUS_CONFIG_ACCESS` |
| `DriverEntry` failing after a connect | if any connect returned `Info` (including a failed one with `MSGIRQ_STATUS_CONFIG_ACCESS`), end every such connection as in the `DriverUnload` row below before returning the failure: Windows calls no `DriverUnload` for a `DriverEntry` that fails. If any of them had to be quarantined, do **not** return the failure: an image whose `DriverEntry` fails is unloaded, and the quarantined interrupt object points into it. Return success instead, with the device left disabled and no `DriverUnload` registered, and log it |
| `DriverUnload` | **none.** A classic driver that holds an msi4nt connection registers no `DriverUnload`: once an unload has begun nothing can keep the image, and a device whose MSI cannot be proven off at that point would leave a quarantined interrupt object pointing into an unloaded image ([design record 01](../contributing/design/01-fake-irq.md), section 2). Such a driver stays loaded until restart, as classic NT drivers commonly do. Where it must stop using the device earlier (a shutdown notification, say), it masks and calls `MsgIrqDisconnect(Info, 0)`; on `MSGIRQ_STATUS_CONFIG_ACCESS` it clears the function's Bus Master Enable, then `MsgIrqDisconnect(Info, MSGIRQ_DISCONNECT_QUARANTINE)` and logs it |

NT 4.0 has no S3, so there is no D0 re-arm to place. There the HAL
must be an MPS HAL for the connect to succeed
([HAL matrix](../msi-info/nt-hal-matrix.md)), unless the driver is built
with the PIC-mode path (below; read on NT 4.0's Standard PC HAL in QEMU).

### NT 3.5, 3.51 and 3.1 on the Standard PC HAL (the PIC-mode path)

**Supported, read in QEMU only** (owner, 2026-11-22: "Supported, QEMU-read (Recommended)"); every message delivered in QEMU, NT 3.51 with the one condition stated below.

Roadmap Phase 14 ([design record 11](../contributing/design/11-pic-mode.md)):
build the classic driver with the system's kit and no build-choice macro (the PIC-mode
path is compiled in, PIC or APIC mode chosen at run time; [design record
15](../contributing/design/15-one-classic-image.md)), and follow the
table above; the samples' classic driver (`src/samples/platform/nt-legacy`,
built into `out\samples\classic\msgsmpl.sys`) is the worked example.
On NT 3.5x the line the HAL gives a PCI device is vector `30h` + n with
IRQL 27 - n, reported shared. Use `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE`
to try a line the driver knows is its own first. The default route for
a shared line is an ISA claim. The
[route results](../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides)
give the guests tested and the checks still due.
Read in QEMU: `msgping /own` passes on NT 3.5, NT 3.51 and NT 3.1
(20,000 of 20,000) and on NT 4.0's Standard PC HAL.

**Limits.** One processor; a local APIC the firmware left enabled
(`MSI4NT_PIC_ENABLE` enables a software-disabled one and leaves it on);
lines 0, 2, 7, 8, 13 and 15 refused.

**NT 3.51's lost message is fixed** (owner, 2026-11-22: "Update docs;
build recovery (Recommended)"; [design record
11](../contributing/design/11-pic-mode.md), sections 14 and 15): in QEMU
every message is delivered on NT 3.5, NT 3.51 and NT 3.1, and on NT
4.0's Standard PC HAL. NT 3.51's HAL dropped a deferred interrupt of a
line connected level-sensitive; the library now connects the line's
interrupt object edge-triggered (`Latched`), and NT 3.51's soaks pass
(QEMU readings, 2026-11-22).

**One condition remains, on NT 3.51 and on NT 4.0's `hal.dll`.** If your
driver itself connected the same line level-sensitive earlier in the
same boot (its own INTx connection, such as a fallback tried before
msi4nt), that HAL keeps its level handling of the line until Windows
restarts, and it can still drop a message that arrives while it is busy
at or above the line's IRQL. The library's recovery covers that case:
while a PIC-mode connection exists, the library's own thread looks at it
about every 10 ms, and a message found still in service at two looks,
with no entry of your routine between them, is ended by calling your
routine for it and then writing the local APIC's EOI. The message is
delivered late, some 10 to 30 ms after it arrived, not lost, and the
device keeps interrupting; messages the device sends meanwhile wait and
coalesce into one entry. Read in QEMU (2026-11-22): after `msgping`'s
INTx fallback in the same boot, every run of 22,000 messages delivered
every one, with 1 to 4 recovered per run, the largest latency 29 ms,
and every disconnect `OK`. **To avoid even that delay, connect through
msi4nt before you ever connect the line yourself, or restart in
between.** Your routine may therefore also be entered from the library's
thread, through `KeSynchronizeExecution` at the connection's synchronize
IRQL with its lock held, as the kernel enters it.

**Earlier decisions, as taken** (the statements they led to stood until
the fix): NT 3.51 kept with the limit stated plainly (owner, 2026-11-22:
"Keep, state it plainly"; [design record
02](../contributing/design/02-sample-drivers.md), section 6.6); and
before it (owner, 2026-11-22: "Allow it, document the loss", to the question "MSI4NT on NT 3.51 (PIC-mode path): about one message in several thousand is lost (the NT 3.51 HAL seems to drop a message arriving while it is busy; NT 3.5 and 3.1 don't). The teardown catches it and quarantines. What should the first release do on NT 3.51?"; the option read: "Connect works on 3.51; the loss and quarantine are documented limits.").

## KMDF drivers (KMDF 1.x on 2000 SP4 / XP)

**This recipe is not yet valid** (roadmap Q10). KMDF owns the interrupt
objects it creates, so for the MSI path the driver would create **no**
`WDFINTERRUPT` for the line and decide between MSI and INTx in
`EvtDevicePrepareHardware`. But a `WDFINTERRUPT` can be created from
`EvtDevicePrepareHardware` only from KMDF 1.11, which needs Vista; the last
KMDF for 2000 is 1.7 and for XP 1.9, and on those every interrupt is created
in `EvtDriverDeviceAdd`, before the resources are known. The sequence below
is the target shape; Q10 decides how the fallback is made on 1.9 and
earlier (for example a `WDFINTERRUPT` created in `EvtDriverDeviceAdd` whose
`EvtInterruptEnable` stays a no-op while the library holds the line).

| Driver point | What to do |
|---|---|
| `DriverEntry` | `MsgIrqInitializeForDriver(NULL, DriverObject)` after `WdfDriverCreate` |
| `EvtDriverUnload` | `MsgIrqUninitialize()`, as in a WDM driver's `DriverUnload` above |
| `EvtDevicePrepareHardware` | read the translated interrupt resource from `ResourcesTranslated`, the PDO from `WdfDeviceWdmGetPhysicalDevice`, then `MsgIrqConnect` |
| `EvtDeviceD0Entry` (passive) | `MsgIrqReArm`, with the causes still masked |
| `EvtDeviceD0Exit` | mask the device's causes. On the final exit (target state `WdfPowerDeviceD3Final`), while the device is still in D0: `MsgIrqDisconnect(Info, 0)`; on `MSGIRQ_STATUS_CONFIG_ACCESS` the connection stays live for `EvtDeviceReleaseHardware` |
| `EvtDeviceReleaseHardware` | host-only clean-up: KMDF calls it after the device has left D0, so it touches no device register. A connection still live here is one whose MSI could not be proven off while the device was in D0; D3 does not clear it, so it is quarantined: `MsgIrqDisconnect(Info, MSGIRQ_DISCONNECT_QUARANTINE)`, with the driver kept loaded. The exceptions - a failed start, and a surprise removal, where the device may not have been powered down - are part of roadmap Q10 |
| INTx fallback | open: roadmap Q10 |

On Vista and later a KMDF driver should use KMDF's own message-interrupt
support instead. A KMDF sample is roadmap Phase 11.

## INTx fallback

The library never connects INTx. When `MsgIrqConnect` returns a status in
the fallback list ([API](api.md), "Which failures permit INTx fallback":
`VERSION`, `INVALID_PARAMETER`, `NOT_INITIALIZED`, `HAL_UNSUPPORTED`,
`NO_MSI_CAP`, `UNSUPPORTED`, `NO_VECTORS`, `NO_MEMORY`), the device is as
the driver handed it over, MSI disabled, and the driver connects its line
the way it did before msi4nt, with the same values it passed in
`LineInterrupt`. A driver that falls back to INTx after a successful
`MsgIrqDisconnect` (a stop and re-start, or a failed re-arm) first clears
the command register's Interrupt Disable bit, which the library's teardown
leaves set (owner, 2026-11-10; [API](api.md), "Rules for clients"). A driver should treat `MSGIRQ_STATUS_HAL_UNSUPPORTED` (a
PIC-mode HAL) as normal, not as an error.

Three cases do not fall back:

- `MSGIRQ_STATUS_IN_USE`: the function is owned, either by another
  connection with MSI enabled (the device will not assert INTx) or by a live
  connection of this driver's own, and the library has changed nothing. Fail
  the start.
- `MSGIRQ_STATUS_CONFIG_ACCESS`, from a connect or a disconnect: the library
  could not confirm the capability's state, so MSI may still be armed. Fail
  the start (or the device).
- Vista and later, when PnP allocated message interrupts: there is no line
  descriptor to connect ([API](api.md), "Vista and later").

## Vista and later

For `pci.sys` to grant message interrupts at all, **the device's own INF**
writes, under the device's hardware key, in
`Interrupt Management\MessageSignaledInterruptProperties`:

- `MSISupported = 1` (`REG_DWORD`) - required;
- `MessageNumberLimit` (`REG_DWORD`) - optional; it caps the number of
  messages allocated, for multi-message MSI and MSI-X alike.

2000 and XP ignore these entries, so one INF serves every version.

## xHCI98: `XhciInterruptMode 4`

xHCI98 (a GPL-2.0-or-later xHCI host controller driver for Windows 98 SE
to 10) takes the library as a new `XhciInterruptMode` value, `4`, which
its automatic mode never picks (owner, 2026-11-10). What it needs to call:

**State of the library for this use.** Connect mode, the hosted build,
the refusal statuses, re-arm, quarantine, teardown (with the absence proof
at removal), the programming order with Interrupt Disable set before the
enable and kept at teardown, the re-arm's repair of a reset capability
(owner, 2026-11-10) and the ISA claim are built and reviewed. The test driver `src/samples/msgtest` is a WDM
function driver built both default and hosted (the hosted one with a host
table and an `IRP_MN_READ_CONFIG` / `IRP_MN_WRITE_CONFIG` routine of its
own, as xHCI98 will have). What it has shown on which system and HAL is
in the [roadmap](../contributing/roadmap.md)'s status column and in
[design record 05](../contributing/design/05-extra-interrupt.md), section 3.

**Two sources of the vector** (owner, 2026-11-10), chosen by xHCI98's
`XhciMsiStrategy`: 0, the default, a free ISA interrupt the library claims
for the controller, whose calls and rules are
[design record 05](../contributing/design/05-extra-interrupt.md), sections
2.5 and 8. Use `ISA_LINE` to select that strategy; 1, the
controller's own line, borrowed, which is what the **Connect** table below
describes. Initialisation, no fallback, power and the calling context
apply to both. With strategy 0 the claim has its own lifetime beside the
connection's (record 05, section 2.4): it is made at the start, **kept
across a query-stop and its cancel** (the query disconnects, the cancel
connects again on the same claim with `MSGIRQ_CONNECT_FLAG_ISA_LINE`,
without claiming again), and released with `MsgIrqIsaRelease` at the stop
itself and at removal, after the disconnect returned `OK`. A release that
returns `MSGIRQ_STATUS_CLAIM_KEPT` (as after a quarantine) leaves the
claim's owner object with the driver until restart: xHCI98 sets
`DriverObject->DriverUnload` to NULL and logs it, exactly as for a
quarantined connection. The claim's second pool (IOAPIC inputs above
23, record 05, section 2.9) is available and off
unless asked for: xHCI98 would pass it through registry values of its
own (`XhciMsiPools`, `XhciMsiInputFirst`, `XhciMsiInputLast`, and
`XhciMsiInputBudget` for `HighBudget`, record 05, section 8), whose
defaults leave it off until a bench reading on real machines has
decided them. With the upper pool xHCI98 passes its `RegistryPath` (the
copy it keeps from `DriverEntry`) and logs `HighBudget`, `HighNew` and
`HighSpent`; it does not offer the upper pool on XP x64 (owner,
2026-11-11), where an edge on a claimed upper input reaches no routine.

**Build.** Its x86 `xhci98.sys` is one image for 98 SE, ME, 2000, XP and
later, built with the Windows 2000 DDK and Visual C++ 6.0; its amd64 image
serves XP x64 and later, built with WDK 7.1 `x64` `WNET`. Both define
`MSI4NT_LOADS_ON_9X` and `MSI4NT_NO_NATIVE` (xHCI98 keeps its own Vista+ message
path) and compile the implementation in one `.c` file of their own. Every
pair of the hosted import set is already on xHCI98's x86 import allowlist
with its Windows 98 evidence; the amd64 allowlist needs the same pairs.

**`MsgIrqInitialize`**, once, with a host table. In xHCI98 it is not
called from `DriverEntry`: it is called at the first start of a
controller at which `Resolve` can answer (the helper below is running),
and a start before that has no mode 4. The table:

- `Allocate`/`Free`: xHCI98's own non-paged pool site, the only object
  file its import gate lets allocate;
- `Resolve`: on x86, a name lookup through the NT-only helper
  `xhcihlpr.sys` (which already imports `MmGetSystemRoutineAddress`); on
  amd64, xHCI98's own `MmGetSystemRoutineAddress` call, at the one site its
  gate allows it. The library asks for `PsGetVersion`,
  `KeSetSystemAffinityThread`, `KeQueryActiveProcessors`, the thread
  routines (`PsCreateSystemThread`, `PsTerminateSystemThread`,
  `ObfReferenceObject`, `ObfDereferenceObject`, `ZwClose`, and on x86
  `KeGetCurrentThread`), `MmGetPhysicalAddress` (without an answer
  only an MSI-X table above 4 GB is refused), and on class 4
  `KeGetCurrentProcessorNumber`; it never asks for
  `KeRevertToUserAffinityThread` (that name is `MSI4NT_CALLER_AFFINITY`'s).
  If the helper is not running, `Resolve`
  answers NULL and every connect returns `MSGIRQ_STATUS_UNSUPPORTED`.

On 98 SE and ME the call returns `OK` with `MSGIRQ_MODE_NONE`; with
`MSI4NT_NO_NATIVE` so does Vista and later. Mode 4 works only on 2000, XP
and XP x64.

**`MsgIrqUninitialize`**, in xHCI98's `DriverUnload`, on every system
(where nothing was mapped, and in a load that never reached
`MsgIrqInitialize`, it does nothing and returns `OK`). By then every
controller has been removed, so every connection has been ended and
every claim released; nothing of xHCI98 calls the library afterwards,
and the table's `HostContext` and the helper may be taken down after it
returns. xHCI98 sets `DriverObject->DriverUnload` to NULL whenever the
library keeps something (a quarantine, a kept claim; below), so a
`DriverUnload` that runs finds the copy holding nothing; an
`MSGIRQ_STATUS_IN_USE` there would be a connection xHCI98 failed to end,
and is logged.

**Connect** (strategy 1, the borrowed line; strategy 0 passes
`MSGIRQ_CONNECT_FLAG_ISA_LINE` after its
claim instead), at `IRP_MN_START_DEVICE` after the lower drivers completed
it, where mode 1 would connect the line, with the controller's interrupter
and `USBCMD.INTE` still off (the causes masked):

| Field | Value |
|---|---|
| `PhysicalDeviceObject` | the controller's PDO |
| `LineInterrupt` | the translated `CmResourceTypeInterrupt` descriptor: `u.Interrupt.Vector`, `.Level`, `.Affinity`, the mode from `Flags`, and its `ShareDisposition` (not only a shared/not-shared flag) |
| `Bus`, `Dev`, `Func` | from `IoGetDeviceProperty` |
| `ConfigAccess` | xHCI98's `IRP_MN_READ_CONFIG` / `IRP_MN_WRITE_CONFIG` routine (`PASSIVE_LEVEL`) |
| `MessageType`, `MessagesWanted` | `MSGIRQ_MESSAGE_ANY` (MSI where the controller has it), 1 |
| `Flags` | `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE` with `MSGIRQ_CONNECT_FLAG_NO_ISA`: choosing strategy 1 is the user's assertion that the controller's IRQ is not shared (owner, 2026-11-10), documented as such, and xHCI98 itself refuses first (Code 10, logged) when it sees another device assigned the same IRQ. The assertion is not a proof: on a pin that is shared after all, other drivers on it fail to start or the line storms ([design record 01](../contributing/design/01-fake-irq.md), section 2, "The pin may be shared"), which is why strategy 1 is never the default. Without a privacy assertion the shared line is ineligible for borrowing |
| `MessageServiceRoutine`, `ServiceContext` | the existing message ISR (message 0 runs the line ISR's body), the controller |
| `SpinLock`, `SynchronizeIrql`, `FloatingSave` | NULL (so a quarantine keeps no lock of xHCI98's alive), 0, `FALSE` |

On `MSGIRQ_STATUS_OK` the ISR runs at `Info->UnifiedIrql` (the line's
DIRQL) on one CPU, the lowest in the line's affinity; xHCI98 keeps
`Info->MessageInfo[0].InterruptObject` as the interrupt object its
`KeSynchronizeExecution` callers use, queues its DPC from the ISR as
before, and then turns its interrupter on.

**No fallback in mode 4** (owner, 2026-11-10). Any status other than
`MSGIRQ_STATUS_OK` fails the start with Code 10, as modes 1 and 3 do: no
line, no polling. The status says why, for the log: `UNSUPPORTED` (98/ME,
Vista and later, or no helper), `HAL_UNSUPPORTED` (a PIC-mode HAL, or a
local APIC in x2APIC mode), `NO_MSI_CAP` (no capability), `NO_VECTORS` (no
line, the line taken, or no ISA interrupt free), `IN_USE` (MSI already
enabled), `CONFIG_ACCESS`, `NO_MEMORY`, and with strategy 0 `CLAIM_KEPT`
and `BRAKED`. A
`CONFIG_ACCESS` that returned `Info` leaves a live connection, which the
removal after the failed start ends (below).

**Stop and cancel.** At `IRP_MN_QUERY_STOP_DEVICE`: halt the interrupter
and `USBCMD.INTE`, then `MsgIrqDisconnect(Info, 0)` at `PASSIVE_LEVEL`. On
`OK` the query succeeds and the connection is gone. On
`MSGIRQ_STATUS_CONFIG_ACCESS` the query **fails** and the connection stays
live (never quarantine here): xHCI98 re-arms it with `MsgIrqReArm`, turns
its interrupter back on only if that succeeds, and otherwise reports the
controller failed (`IoInvalidateDeviceState`). At
`IRP_MN_CANCEL_STOP_DEVICE` after a query that released the connection,
xHCI98 connects again as at start, with the same resources; a refusal
there is not a fallback case either (mode 4): it reports the controller
failed. `IRP_MN_STOP_DEVICE` has nothing left to disconnect; with
strategy 0 it releases the claim, and the next start claims again.

**Removal.** At surprise removal and removal (the final teardown): halt the
interrupter and `USBCMD.INTE`, then
`MsgIrqDisconnect(Info, MSGIRQ_DISCONNECT_ABSENT_OK)` (and, with strategy
0, `MsgIrqIsaRelease` once that returned `OK`; on
`MSGIRQ_STATUS_CLAIM_KEPT` from it the driver stays loaded, as above). The
disconnect returns `OK` when the controller's MSI read back disabled, and
also when the controller is proven absent - unplugged behind a Thunderbolt
or USB4 tunnel, say: its vendor and device ID read `FFFFFFFFh` three times,
10 ms apart, through xHCI98's own configuration routine, every read
succeeding (owner, 2026-11-10). An unplugged controller is therefore
released, not quarantined, and with strategy 0 its claim is released like
any other. On `MSGIRQ_STATUS_CONFIG_ACCESS` retry once with the same
flag; if it still fails the controller is present (or its absence could
not be shown) and its MSI not proven off: clear Bus Master Enable through
the same configuration routine (xHCI98's quiesce path already does this) so
the controller sends nothing meanwhile, then
`MsgIrqDisconnect(Info, MSGIRQ_DISCONNECT_QUARANTINE)`, set
`DriverObject->DriverUnload` to NULL and log it; the controller's vector
stays held until restart. A successful disconnect drains on the target CPU
before the interrupt object goes, so no message reaches a released vector.
The absence proof needs xHCI98's routine to complete a read of the removed
controller with all ones: if `pci.sys` fails `IRP_MN_READ_CONFIG` on a
surprise-removed PDO instead, nothing is proven and the controller is
quarantined as before. On 2000, XP and XP x64 `pci.sys` completes the
read of a function that is gone with all ones while the surprise removal
is being handled, and fails it (`STATUS_NO_SUCH_DEVICE`) at the removal
that follows (measured in QEMU, 2026-11-21; [design record
01](../contributing/design/01-fake-irq.md), section 2): the disconnect
belongs in the surprise-removal handler, as above. xHCI98's routine
must send the IRP even after it has seen the surprise removal, never answer
all ones from a removed flag of its own. xHCI98 halts the interrupter
before the disconnect, so it keeps `ABSENT_OK`;
`MSGIRQ_DISCONNECT_ABSENT_ONLY` is for a client that cannot quiet its
function first ([API](api.md), "Surprise removal").

**The power state** ([design record 04](../contributing/design/04-msi-programming.md),
section 7). xHCI98 passes `MSGIRQ_MESSAGE_ANY`, which takes MSI whenever
the controller has it; the power-state rule concerns only MSI-X, so it
changes nothing for a controller with an MSI capability. On one with
MSI-X alone: a disconnect out of D0 no longer writes the table's entry 0
(it disables MSI-X through configuration space as before), and a connect
or a re-arm out of D0 returns `MSGIRQ_STATUS_CONFIG_ACCESS` before any
write, the re-arm without disarming; xHCI98 connects and re-arms only in
D0, so neither arises. On any controller, a malformed capability list (a
loop, or a pointer into the header) is now `MSGIRQ_STATUS_CONFIG_ACCESS`
at the connect, before any write, where the walk used to stop and use
what it had found: with mode 4 the start fails.

**Teardown leaves Interrupt Disable set.** The disconnect keeps the
command register's Interrupt Disable bit set (owner, 2026-11-10): mode 4
never falls back to the line, so xHCI98 does nothing about it. A later
switch of the same controller to another mode within the boot (a re-start
with mode 1, say) clears the bit before connecting the line.

**Power.** On each return to D0, before the interrupter is turned on
again, `MsgIrqReArm(Info)` at `PASSIVE_LEVEL` from a work item or system
thread (not a completion routine). `pci.sys` restores its cached command
register on the way to D0, which can clear Interrupt Disable, while the
controller's MSI capability may have reset; the re-arm clears MSI Enable,
rewrites the address, the upper address (zero, where the capability is
64-bit) and the data, sets Interrupt Disable and Bus Master Enable, then
sets MSI Enable and reads everything back
([design record 04](../contributing/design/04-msi-programming.md), section
6). A failed re-arm is handled as a failed
start would be: keep the causes masked, disconnect, and report the
controller failed.

**What xHCI98 does not need to do.** The message's target is the
library's business: the LAPIC ID read from the ID register of the CPU the
line is bound to (the lowest in its affinity), never the Windows processor
number, with fixed delivery and physical destination
([design record 01](../contributing/design/01-fake-irq.md), section 4). The
processor count does not matter: the ACPI Uniprocessor HAL (`halaacpi`) is
taken like the Multiprocessor one ([HAL matrix](../msi-info/nt-hal-matrix.md)).
The message vector is the library's business too: on XP the translated vector is the HAL's system vector (`183h` on
`halmacpi`), not the IDT vector (`83h`), and the library programs and
confirms the IDT vector itself ([design record 01](../contributing/design/01-fake-irq.md),
section 2, step 1). xHCI98 passes the translated descriptor unchanged.
`Info->MessageInfo[0].Vector` is the system vector, `MessageData` the IDT
vector, for its log.

**Calling context.** Every call is made at `PASSIVE_LEVEL` from a thread
with no system affinity of xHCI98's own (PnP dispatch, a work item, a
system thread), and xHCI98 serialises the calls on one controller.

**The event history** ([design record 08](../contributing/design/08-event-history.md))
needs nothing from xHCI98: it is on by default, its copy in the registry
is written at the calls xHCI98 already makes, and MSI4NT Monitor shows
it. Its hosted resolver should answer `KeQueryInterruptTime` (without it
the events have no time stamps). For its own report, xHCI98 may call
`MsgIrqReadHistory` at `PASSIVE_LEVEL` (or above, into non-paged memory)
with the last `Sequence` it printed and print each new record as one
line: `Sequence`, the kind's name (`MSGIRQ_EVENT_KIND(Kind)`), "copy"
when `Kind` has `MSGIRQ_EVENT_COPY` else the location as
`bus:dev.func`, and the four arguments in hexadecimal, then `Skipped`
when it is not 0. Its header must count the ring's 2 KB (and 2 KB of
staging) in the image's data, and its import audit one more x86 import,
`ntoskrnl.exe!KeQueryInterruptTime`, in a default (not hosted) build.

## Checklist

- [ ] `MSI4NT_IMPLEMENTATION` in exactly one `.c` file.
- [ ] `MsgIrqInitializeForDriver(Host, DriverObject)` once in
      `DriverEntry` before using the library, in the System process under
      WDMHOST. Pass the `MSGIRQ_HOST` table when the driver supplies
      its own resolver. Use `MsgIrqInitialize(Host)` only for a driver
      that borrows its own line or makes its own claims.
- [ ] `MsgIrqUninitialize` last in `DriverUnload`, and in a `DriverEntry`
      that fails after the initialise; nothing of the driver calls the
      library while it runs or after it.
- [ ] A line marked shared is borrowed only with
      `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE`, from a setting off by default.
- [ ] A connection whose MSI cannot be proven off at the final teardown
      is quarantined (`MSGIRQ_DISCONNECT_QUARANTINE`), and the driver then
      stays loaded; never at a query-stop, which fails instead.
- [ ] No INTx connection held while `MsgIrqConnect` runs. (Attach mode,
      for a miniport whose port driver owns the interrupt, is reserved
      and unsupported in this release; the [API](api.md) holds its
      provisional design.)
- [ ] Causes unmasked only after a successful connect; masked before
      every disconnect and re-arm (the exceptions:
      `MSGIRQ_DISCONNECT_ABSENT_ONLY` at a reported removal, and the
      quarantine after it).
- [ ] An MSI-X connection is connected and re-armed only in D0; out of
      D0 both return `MSGIRQ_STATUS_CONFIG_ACCESS` before any write.
- [ ] `MsgIrqReArm` on every return to D0, at `PASSIVE_LEVEL`, with the
      causes masked until it succeeds.
- [ ] INTx fallback only on a status in the fallback list, never after
      `MSGIRQ_STATUS_IN_USE` or `MSGIRQ_STATUS_CONFIG_ACCESS`, and only with a
      line descriptor.
- [ ] Every teardown releases the active interrupt path: `MsgIrqDisconnect`
      for MSI, `IoDisconnectInterrupt` for an INTx fallback.
- [ ] `MsgIrqDisconnect(Info, 0)` first, also on surprise removal; on
      `MSGIRQ_STATUS_CONFIG_ACCESS` the connection stays live, to be retried
      or, at the final teardown, quarantined.
- [ ] `MSISupported = 1` in the INF for Vista and later.
- [ ] Classic NT build (NT 3.1 to 4.0, roadmap Phase 5 and Phase 14,
      closed): the kit selects it without IRP_MJ_PNP; one image linked as version 3.10 with
      section alignment `200h`, and the driver loads on NT 3.1, 3.5, 3.51
      and 4.0.
