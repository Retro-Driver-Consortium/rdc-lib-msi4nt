# 15 - One classic image: NT 3.1 to 4.0 in a single build

**ISA route (owner, 2026-11-28).** Classic includes the ISA claim
API and the same automatic fallback as the WDM builds. The classic
reader resolves claim routines in the kernel and HAL without new
static imports. An eligible PIC-mode HAL can serve an ISA claim.
See [record 05](05-extra-interrupt.md) for the route and lifetime.

Design record for the classic image, chosen by the kit without a macro,
which becomes
ONE image for Windows NT 3.1, 3.5, 3.51 and 4.0, PIC or APIC mode chosen
at run time, in place of the three legacy builds it replaces: NT 4.0's
(which asked `PsGetVersion` and bound its thread with
`ZwSetInformationThread`), NT 3.5 and 3.51's (`MSI4NT_NT35`), and NT 3.1's
(`MSI4NT_NT31` with `MSI4NT_PIC_MODE`). Owner decisions of 2026-11-27,
recorded here as decisions of the owner, 2026-11-27: Q27 is decided (the
hosted variant is kept for an image that also loads on 95/98/ME);
`MSI4NT_HOSTED` is renamed `MSI4NT_LOADS_ON_9X` and `MSI4NT_LEGACY_NT` is
renamed `MSI4NT_CLASSIC_NT`, the old names kept as deprecated aliases;
and "the default should support everything": one classic image, so
`MSI4NT_NT35`, `MSI4NT_NT31` and `MSI4NT_PIC_MODE` are no longer build
choices.

Status: **built** (2026-11-27); the header code is written, the import
lists of section 9 are exact (built and read from the image), and the
guest readings are owed. Roadmap Phase 16.

## 1. The decision

Before this record a non-WDM NT 3.x/4.0 driver chose among three legacy
builds: `MSI4NT_CLASSIC_NT` for NT 4.0, `MSI4NT_NT35` for NT 3.5 and
3.51, and `MSI4NT_NT31` with `MSI4NT_PIC_MODE` for NT 3.1, the PIC-mode
path of [design record 11](11-pic-mode.md) opt-in with `MSI4NT_PIC_MODE`
in every one of them. The owner's decision of 2026-11-27, "the default
should support everything", replaces them with ONE classic-NT image for
NT 3.1, 3.5, 3.51 and 4.0, PIC or APIC mode chosen at run time.
`MSI4NT_NT35`, `MSI4NT_NT31` and `MSI4NT_PIC_MODE` are no longer build
choices: they are accepted and ignored where they compiled before, so an
old build line still builds the classic image unchanged.

## 2. Detection and compatibility names

The kit chooses the classic image automatically when its headers define
no `IRP_MJ_PNP`, as with the NT 3.1, 3.5, 3.51 and 4.0 kits.
`MSI4NT_CLASSIC_NT` stays as an advanced override for a classic driver
built with a later kit. `MSI4NT_NT4_DDK` is detected when
`_BASETSD_H_` is absent in the classic image; its override is kept.

`MSI4NT_LEGACY_NT` is a deprecated alias for the classic override.
`MSI4NT_NT35`, `MSI4NT_NT31` and `MSI4NT_PIC_MODE` are accepted
and ignored where they compiled before. The deprecated
`MSI4NT_HOSTED` and `MSI4NT_LOADS_ON_9X` names keep the old hosted
import set with the driver's resolver; they are no longer normal build
choices. [Record 16](16-default-image-and-helper.md) owns the default
WDM image and helper.

## 3. The import facts, and the classic import set

Facts, read from the export tables of each version's own `NTOSKRNL.EXE`
and `HAL.DLL` (copies of the CD files: NT 3.1 build 511, NT 3.5, NT 3.51,
NT 4.0; plus NT 3.5's and 3.51's `NTKRNLMP.EXE`, `HALMPS.DLL`,
`HALAPIC.DLL`):

- exported by all four: `KeRaiseIrql`, `KeLowerIrql` (HAL, stdcall),
  `ExAllocatePool`, `ObDereferenceObject`, `ObReferenceObjectByPointer`,
  `PsThreadType` (data), `MmIsAddressValid`, `HalGetBusData`,
  `IoCompleteRequest`, `KeNumberProcessors`, `NtSetInformationThread`,
  `ZwCreateKey`, `ZwSetValueKey`, `KeQuerySystemTime`;
- not on NT 3.1: `ExAllocatePoolWithTag`, `KfRaiseIrql`, `KfLowerIrql`,
  `ObfDereferenceObject`, `HalGetBusDataByOffset`,
  `HalSetBusDataByOffset`, `ZwSetInformationThread`,
  `HalAssignSlotResources`, `IofCompleteRequest`;
- not on NT 3.1, 3.5 or 3.51: `PsGetVersion`, `ObfReferenceObject`
  (NT 4.0 only).

The classic image therefore imports by name only names all four export:

- `KeRaiseIrql` / `KeLowerIrql` in place of `KfRaiseIrql` / `KfLowerIrql`;
- `ExAllocatePool` in place of `ExAllocatePoolWithTag` (`MSI4NT_POOL_TAG`
  has no effect in the classic build);
- `ObReferenceObjectByPointer(thread, 0, *PsThreadType, KernelMode)` and
  `ObDereferenceObject` for the thread's reference, in place of
  `ObfReferenceObject` / `ObfDereferenceObject`. The NT 3.1 build's kept
  creation handle is gone: every build now closes the handle at once, so
  no client has to call `MsgIrqInitialize` and `MsgIrqUninitialize` in
  the same process for that reason;
- `MmIsAddressValid` (a new import, the reader's page test of section 4);
- `NtSetInformationThread` for the thread's binding (all four export it;
  NT 3.1's kernel lacks the `Zw` form, so the classic build imports the
  `Nt` form and calls it only on its own system thread, only with more
  than one processor - section 5).

The sample's own one image keeps the names all four export that its glue
needs: `IoCompleteRequest` (in place of `IofCompleteRequest`), its own
64-bit helpers and its own exchange, always. The full target lists are
section 9.

## 4. Three names resolved at run time

Three names are never imported, but resolved at run time by the library's
own reader of the loaded kernel's and HAL's export tables (PE format),
run in `MsgIrqInitialize` at `PASSIVE_LEVEL`:

- kernel: `PsGetVersion`;
- HAL: `HalGetBusDataByOffset`, `HalSetBusDataByOffset`.

The binding name, `NtSetInformationThread`, is imported instead (section
3): all four kernels export it, and it is called only on the library's
own system thread and only with more than one processor (section 5).

The image base is found by stepping down page by page from an address
inside the module - the import slot of `ObDereferenceObject` for the
kernel, of `KeLowerIrql` for the HAL, each in its module's first code
section - at most 4096 pages, each page read only when
`MmIsAddressValid` says it is resident; the scan ends at the first page
that is not resident or that starts with `MZ`, and a page starting with
`MZ` is the module's base. The export directory, the name, ordinal and
function arrays and the name strings are read only inside
non-discardable sections of the image (a discardable section may have
been freed; a pageable one is faulted in at `PASSIVE_LEVEL`); forwarders
are refused. A kernel base not found, or any check failing, means the
name is not found, never a crash.

The internal routine, usable by code in the same translation unit (the
samples):

```c
static PVOID MsgIrqpClassicFind(ULONG Module, const char *Name);
/* Module: MSGIRQP_MOD_KERNEL 0, MSGIRQP_MOD_HAL 1 */
```

It is valid after `MsgIrqInitialize`, or by itself at `PASSIVE_LEVEL`.
The pure, host-testable core, under `MSI4NT_CLASSIC_NT` or
`MSI4NT_HOST_TEST`:

```c
ULONG_PTR MsgIrqpPeFind(ULONG_PTR Inside, MSGIRQP_PAGE_VALID Valid);
ULONG MsgIrqpPeExport(const UCHAR *Base, const char *Name);
ULONG MsgIrqpClassicSystem(BOOLEAN HaveVersion, ULONG Major);
ULONG MsgIrqpClassicRoute(BOOLEAN HaveGet, BOOLEAN HaveSet, ULONG Processors);
/* MSGIRQP_ROUTE_NONE 0, MSGIRQP_ROUTE_HAL 1, MSGIRQP_ROUTE_PORTS 2 */
BOOLEAN MsgIrqpClassicPicAllowed(BOOLEAN HaveVersion, ULONG Major);
```

## 5. The run-time choices

Pure, host-tested:

- **system**: `PsGetVersion` found -> major 6 or more is class 6, else
  class 5; not found, or the kernel base not found -> class 5 (NT before
  Vista), the PIC path allowed. Before this record the 4.0 build asked
  `PsGetVersion` and the NT 3.5x build assumed 5.
- **configuration**: both HAL ByOffset routines found -> the HAL's route
  (as the 4.0 build); else one processor (`KeNumberProcessors == 1`) ->
  mechanism 1 through ports `CF8h`/`CFCh` at `HIGH_LEVEL` (as the NT 3.1
  build); else no route, the access fails and the connect is refused
  cleanly.
- **binding**: the imported `NtSetInformationThread`, called on the
  library's own system thread (previous mode kernel), only with more than
  one processor; with one processor, processor 0 and nothing bound. A
  request for any other processor is not reached.
- **processor number**: one processor -> 0; else
  `KeGetCurrentProcessorNumber()` (the 4.0 build's).
- **PIC-mode path**: compiled into the classic build by default
  (`MSI4NT_NO_PIC_MODE` leaves it out), allowed when the kernel's major
  is 4 or less (`PsGetVersion` not found counts as 3), refused on 2000
  and later as before (Phase 6's drop stands); its own admission rules of
  [record 11](11-pic-mode.md) are unchanged. On an APIC-mode HAL the
  fake-IRQ path is taken as before.

## 6. What the one image cannot do

Nothing on NT 3.1 to 4.0 needs a second classic build, and it is said
plainly what the image cannot do:

- an NT 3.1 system with more than one processor (OEM HALs, outside the
  matrix) gets no binding and no configuration route: refused;
- if the reader fails on NT 3.5 to 4.0 the image falls back to the NT 3.1
  behaviour: one processor served, more refused;
- a classic image loaded on Vista or later: `PsGetVersion` found, class
  6, refused, as before.

## 7. MSI4NT_PIC_ENABLE

`MSI4NT_PIC_ENABLE` stays, classic only, opt-in: it writes the local
APIC's enable bit, a write outside the device that the default must not
make (an implementation invariant), for firmware that leaves the local
APIC software-disabled on a Standard PC machine. The classic image cannot
decide that for its user. It is refused together with
`MSI4NT_NO_PIC_MODE`, which itself is accepted with the classic build and
leaves the PIC-mode path out.

## 8. The link

One image, marked subsystem/OS/image version 3.10, section alignment
`200h` (NT 3.1 refuses 4.00 and `20h`); compiled with the NT 4.0 DDK
headers (`MSI4NT_NT4_DDK`) or the 2000 DDK headers; linked with the NT
4.0 (or 2000) DDK libraries, and held exactly to `test/build/imports-classic.txt`.
The classic build is x86 only: `MSI4NT_CLASSIC_NT` is refused on amd64.

## 9. The import lists

`imports-classic.txt` (the exact list, built and read from the image;
publication on; 26 names):

```
HAL.dll!KeGetCurrentIrql
HAL.dll!KeLowerIrql
HAL.dll!KeRaiseIrql
ntoskrnl.exe!ExAllocatePool
ntoskrnl.exe!ExFreePool
ntoskrnl.exe!IoConnectInterrupt
ntoskrnl.exe!IoDisconnectInterrupt
ntoskrnl.exe!KeGetCurrentThread
ntoskrnl.exe!KeInitializeEvent
ntoskrnl.exe!KeNumberProcessors
ntoskrnl.exe!KeQuerySystemTime
ntoskrnl.exe!KeSetEvent
ntoskrnl.exe!KeSynchronizeExecution
ntoskrnl.exe!KeWaitForSingleObject
ntoskrnl.exe!MmIsAddressValid
ntoskrnl.exe!MmMapIoSpace
ntoskrnl.exe!MmUnmapIoSpace
ntoskrnl.exe!NtSetInformationThread
ntoskrnl.exe!ObDereferenceObject
ntoskrnl.exe!ObReferenceObjectByPointer
ntoskrnl.exe!PsCreateSystemThread
ntoskrnl.exe!PsTerminateSystemThread
ntoskrnl.exe!PsThreadType
ntoskrnl.exe!ZwClose
ntoskrnl.exe!ZwCreateKey
ntoskrnl.exe!ZwSetValueKey
```

`imports-classic-nopub.txt` is the same without `KeQuerySystemTime`,
`ZwCreateKey` and `ZwSetValueKey`.

## 10. Tests

- `test/host`: the pure core of sections 4 and 5 (`MsgIrqpPeFind`,
  `MsgIrqpPeExport`, `MsgIrqpClassicSystem`, `MsgIrqpClassicRoute`,
  `MsgIrqpClassicPicAllowed`): a walker over synthetic PE images (found;
  not found; a forwarder; a discardable section; a base not resident; a
  bad signature), and the run-time choices of section 5.
- `test/build/run.cmd`: classic configs held exactly to
  `imports-classic*.txt`, as C and as C++; the old names
  (`MSI4NT_LEGACY_NT`, `MSI4NT_HOSTED`) build and import the same as the
  new; `MSI4NT_PIC_MODE`/`MSI4NT_NT35`/`MSI4NT_NT31` with classic are
  accepted (the same list); `MSI4NT_NO_PIC_MODE` with classic is
  accepted; `MSI4NT_PIC_ENABLE` is classic-only and refused with
  `MSI4NT_NO_PIC_MODE`; `MSI4NT_CLASSIC_NT` is refused on amd64; the
  `nt4` build makes the classic image with the NT 4.0 DDK too.
  `imports-legacy*.txt` are retired (replaced).
- `test/build/check-exports.py <list> <dir-or-files...>`: proves every
  `module!name` of a list is exported by the given kernel and HAL files
  (PE export tables read as data), run against the four versions' own
  files (paths outside the tree, never committed).
- Samples: `src/samples/platform/msgsmpl.c` classic: one image for NT
  3.1 to 4.0 (the run-time choices through `MsgIrqpClassicFind`;
  `IoCompleteRequest`; its own 64-bit helpers and exchange, always),
  built once by `src/samples/platform/nt-legacy/build.cmd` as
  `out\samples\classic\msgsmpl.sys` (3.10, align `200h`) with
  `msgping.exe`/`msgsoak.exe` for NT 3.1 (3.10) and the 4.00 ones.
- Guest rows: the classic `msgsmpl.sys`, the same binary (one SHA-256) on
  NT 3.1, 3.5, 3.51 Standard PC and NT 4.0
  `hal.dll`/`halapic.dll`/`halmps.dll` with two processors, `msgping
  /own`.

## 11. The default image and helper

The investigation stopped the route to a default image with no helper:
98/ME lack a documented, safe way to find NT's routine lookup from their
shared imports. The owner's final decision of 2026-11-27 accepts
MSI4HLPR.SYS (or the driver's own Resolve), so the default image now
loads on 98/ME and refuses MSI there, and serves NT with the lookup.
[Record 16](16-default-image-and-helper.md) holds that decision, the
protocol, the investigation's limits and the guest coverage.
The classic reader, imports and run-time choices above are unchanged.
