# 03 - Hosted builds, amd64, and the boundary a host driver needs

**Update, owner, 2026-11-27:** [Record 16](16-default-image-and-helper.md)
supersedes the build choices below. The default x86 WDM image imports
only names 98 FE, 98 SE and ME export and uses MSI4HLPR.SYS or the
driver's Resolve on NT. The kit selects the classic image when
IRP_MJ_PNP is absent; no build-choice macro is needed. The old
MSI4NT_HOSTED and MSI4NT_LOADS_ON_9X names remain accepted with the
earlier hosted import set and the driver's resolver. Guest readings
are owed; the earlier decisions below are history.

**2026-11-28:** The compatibility hosted library still uses the client's
configuration callbacks. The WDM samples and the default library use
driver-owned PnP requests as described in [record 16, section 3](16-default-image-and-helper.md#3-the-default-images-imports).

Design record for what a client driver supplies when it cannot let the
library import, allocate or reach configuration space on its own, and for
the amd64 build (roadmap Phases 1 and 2). It was written for xHCI98's
`XhciInterruptMode 4` (owner, 2026-11-10), and nothing in it is specific to
that driver. Status: built (the hosted build and the amd64 build of the
header and of the test driver); the amd64 build runs on XP x64 SP2 in
QEMU ([05](05-extra-interrupt.md), section 3.2). Record 12's class 4
(NT 3.1 to 4.0 under a WDM layer answering the standard names, section 4, item 2) is
built in the header (version 1.0.0), its host tests and the
configuration builds pass, and it is not yet read on a system (roadmap
Phase 15). Record 13 ([13](13-hosted-pic-mode.md)) adds the PIC-mode
path to the x86 WDM build there, taken on class 4 with one processor
and the library's own HAL and local-APIC checks.

**Status, 2026-11-27:** [Record 14](14-one-wdm-image.md) supersedes this record's build split: every x86 WDM build without `MSI4NT_CALLER_AFFINITY` can take class 4, with the PIC-mode path compiled in unless `MSI4NT_NO_PIC_MODE`. The earlier decisions below remain history; guest readings are still owed in Phase 15. [Record 15](15-one-classic-image.md) turns the legacy build this record refers to into one classic image for NT 3.1 to 4.0.

## 1. Why a host table

The default build calls the kernel directly: it allocates `Info` from
non-paged pool, reaches configuration space by its own route
([01](01-fake-irq.md), section 5) and imports what it uses. Some clients
cannot allow any of that:

- **An image that also loads where these routines do not exist.** A WDM
  driver whose one x86 binary also loads on Windows 98 or ME may import only
  what those systems export. An unresolved import such as
  `MmGetSystemRoutineAddress` stops the driver loading.
- **A driver with its own allocation and configuration-access sites.** A
  driver that allocates pool at one named site, or reaches configuration
  space only through its own `IRP_MN_READ_CONFIG` / `IRP_MN_WRITE_CONFIG`
  code, needs the library to call those instead.

The **hosted build** (`MSI4NT_LOADS_ON_9X`) originally served both needs.
[Record 14](14-one-wdm-image.md), Q27 (b), retains it only for an image
that must also load on 95/98/ME, decided 2026-11-27 over the
maintainers' recommendation to retire it; the default build can take the
client's allocation and configuration routines too. In it the library
statically imports only the routines in section 2, and takes everything else
from the client.

## 2. The hosted import set

A hosted build imports exactly these, on x86 from the modules named (on
amd64 the IRQL routines are inline and import nothing):

| Routine | Module (x86) | Used for |
|---|---|---|
| `IoConnectInterrupt`, `IoDisconnectInterrupt` | `ntoskrnl.exe` | the borrowed line |
| `MmMapIoSpace`, `MmUnmapIoSpace` | `ntoskrnl.exe` | the LAPIC page, an MSI-X table |
| `KeInitializeEvent`, `KeSetEvent`, `KeWaitForSingleObject` | `ntoskrnl.exe` | the library's own serialisation of connect and disconnect |
| `IoIsWdmVersionAvailable` | `ntoskrnl.exe` | path selection (section 4) |
| `KeSynchronizeExecution` | `ntoskrnl.exe` | the quarantine's hand-over ([01](01-fake-irq.md), section 2) |
| `KfRaiseIrql`, `KfLowerIrql`, `KeGetCurrentIrql` | `hal.dll` | the IRQL checks, and holding one CPU while its IDT gate is read ([01](01-fake-irq.md), section 2, step 1) |

Every one of these is exported by Windows 98 SE's NTKERN as well as by
2000 and later; a client with a load-time import audit checks the pairs
against its own list. LAPIC and MSI-X table reads and writes go
through the header's 32-bit accessor (record 04, section 3: an inline
`mov` on x86, a `volatile` doubleword on amd64), not `READ_REGISTER_*`
imports.

Everything else comes from the client:

- **Pool**: `Host->Allocate` and `Host->Free` (section 3). The library
  allocates nothing any other way.
- **Configuration space**: the per-device `MSGIRQ_CONFIG_ACCESS` routines
  (section 3). The hosted build compiles out the default routes, so it
  imports neither `HalGetBusData`/`HalSetBusData` nor the IRP-building
  routines.
- **Every other kernel routine**: `Host->Resolve`, asked by name in
  `MsgIrqInitialize`. Every NT system that answers WDM 1.10 is asked
  for `PsGetVersion` (section 4, step 2). The fake-IRQ path asks for
  `KeSetSystemAffinityThread`, `KeQueryActiveProcessors` and the
  routines of the library's thread, `PsCreateSystemThread`,
  `PsTerminateSystemThread`, `ObfReferenceObject`,
  `ObfDereferenceObject`, `ZwClose` and on x86 `KeGetCurrentThread`
  ([01](01-fake-irq.md), section 11.8; called through pointers of the
  kit's own conventions, the `Obf` pair fast-call on x86), also for
  `MmGetPhysicalAddress` ([04](04-msi-programming.md), section 3; when it
  is not answered, only addresses above 4 GB are refused), and, only in
  a `MSI4NT_CALLER_AFFINITY` build, for `KeSetSystemAffinityThread` and
  `KeRevertToUserAffinityThread` alone; the
  native path, when compiled in, for `IoConnectInterruptEx` and
  `IoDisconnectInterruptEx`. On class 4 (section 4, item 2) the
  resolver also answers `KeGetCurrentProcessorNumber` for the arrival
  look at `DISPATCH_LEVEL`. The class-4 gate requires this name,
  `KeSetSystemAffinityThread` and `KeQueryActiveProcessors` to resolve,
  asked only when the version is absent or below major 5, after WDM
  1.10 passes. The import set above is unchanged; neither the processor
  number nor `PsGetVersion` is imported. A name the
  resolver cannot answer makes the
  path that needs it unavailable (section 4); it is never called through a
  NULL pointer. The older build asked for the claim routines only with
  its ISA build switch. Since the owner's 2026-11-28 decision, the
  hosted build resolves them for the ISA fallback of connect, with
  the import set kept. A missing claim routine can leave the claim
  route unavailable while a private line still works. See
  [design record 05](05-extra-interrupt.md), sections 2.1 and 2.6. The published state of [design
  record 07](07-published-state.md) asks for `ZwCreateKey`,
  `ZwSetValueKey` and `ZwClose`, and on x86 `KeQuerySystemTime` (amd64
  reads the time without a call), all optional: on x86, without any of
  the four nothing is published. Since the owner's decision of
  2026-11-27 this includes class 4 on NT 3.1 to 4.0, under any WDM layer
  passing the checks, as well as the legacy build (which imports these
  names); `MSI4NT_NO_PUBLISH` opts out. Before 2000, registry and thread
  handles omit `OBJ_KERNEL_HANDLE`; every handle is opened and closed
  within the same library call. The earlier NT 3.1 build held its thread
  creation handle until `MsgIrqUninitialize`, which had to run in the
  process that initialized the library. The classic image closes it
  during initialization ([record 15](15-one-classic-image.md)). The event
  history of [design record 08](08-event-history.md) asks, on x86, for
  `KeQueryInterruptTime` (amd64 reads it without a call), optional:
  without it the events carry no time stamps. On NT 3.1 to 4.0 an ISA
  claim asks for `ZwEnumerateValueKey`, optional: without it a claim can
  leave resource-conflict errors in the System log
  ([05](05-extra-interrupt.md), section 2.2). They are not part of the
  import set.

## 3. The client's table

```c
typedef PVOID (__stdcall *MSGIRQ_RESOLVE_ROUTINE)(PVOID HostContext, PCWSTR Name);
typedef PVOID (__stdcall *MSGIRQ_ALLOCATE_ROUTINE)(PVOID HostContext, ULONG Bytes);
typedef VOID  (__stdcall *MSGIRQ_FREE_ROUTINE)(PVOID HostContext, PVOID Block);

typedef struct _MSGIRQ_HOST {
    ULONG Size;                         /* sizeof(MSGIRQ_HOST) */
    PVOID HostContext;                  /* passed back to every routine */
    MSGIRQ_RESOLVE_ROUTINE  Resolve;    /* hosted: required; else optional */
    MSGIRQ_ALLOCATE_ROUTINE Allocate;   /* hosted: required; else optional */
    MSGIRQ_FREE_ROUTINE     Free;       /* with Allocate */
    ULONG Platform;                     /* optional MSGIRQ_PLATFORM_* magic */
} MSGIRQ_HOST;

typedef ULONG (__stdcall *MSGIRQ_CONFIG_ROUTINE)(PVOID ConfigContext, ULONG Offset,
                                               PVOID Buffer, ULONG Length);

typedef struct _MSGIRQ_CONFIG_ACCESS {
    MSGIRQ_CONFIG_ROUTINE Read;         /* returns the bytes transferred */
    MSGIRQ_CONFIG_ROUTINE Write;
    PVOID ConfigContext;
} MSGIRQ_CONFIG_ACCESS;
```

- `MsgIrqInitialize(const MSGIRQ_HOST *Host)` and
  `MsgIrqInitializeForDriver(Host, DriverObject)` copy the table. `Host`
  may be NULL in a default build. A supplied `Size` must cover the original
  table through `Free`. A missing table or required routine in a compatibility
  hosted build fails initialisation with `MSGIRQ_STATUS_INVALID_PARAMETER`
  and leaves the mode `MSGIRQ_MODE_NONE`.
- **`Platform`** is read only when `Size` covers the full field.
  Only the exact NT and VMM magic values supply an answer. All other
  values use the same detection as the original table. Zero-initialize
  the table before assigning its fields.
  [Record 16](16-default-image-and-helper.md#4-the-helper-its-protocol-and-the-nt-test)
  describes the platform check before WDM version or routine lookup.
- **`Resolve`** returns the routine's address or NULL. It is called only
  during initialisation through either entry point, at `PASSIVE_LEVEL`.
  A default build that is given one uses it instead of
  `MmGetSystemRoutineAddress`.
- **`Allocate`** returns non-paged memory aligned for any structure, or
  NULL; `Free` releases a block `Allocate` returned. Both are called at
  `PASSIVE_LEVEL` only, from the connect and the disconnect. A NULL from
  `Allocate` is `MSGIRQ_STATUS_NO_MEMORY`, before any device write.
- **`MSGIRQ_CONFIG_ACCESS`** is per device: a pointer to one goes in
  `MSGIRQ_CONNECT_PARAMS.MessageBased.ConfigAccess`, which `MsgIrqQuery`
  reads from the same parameter block. NULL selects the default route of a default
  build and is `MSGIRQ_STATUS_INVALID_PARAMETER` in a hosted one. The
  structure is copied at connect, so it need not outlive the call; the
  routines and their context must last until the disconnect that consumes
  `Info`. Offsets are into the function's own configuration space, 0 to
  255 (the library reads nothing above it); a transfer is 1, 2 or 4 bytes,
  naturally aligned. A return other than `Length` is a failed access
  (`MSGIRQ_STATUS_CONFIG_ACCESS`).
- **IRQL of the configuration routines.** Connect, query, re-arm and
  disconnect call them at `PASSIVE_LEVEL` only. Attach mode's `MsgIrqArm`
  and `MsgIrqDisarm` call them at the caller's IRQL, which may be DIRQL, so
  a client that uses attach mode supplies routines that work there (roadmap
  Q12); an IRP-based route does not.
- With a `ConfigAccess` the library never derives anything from `Bus`,
  `Dev` and `Func` but the identity it records for the one-connection rule;
  they must still be the function's real location.

## 4. Path selection in each build

`MsgIrqInitialize` decides in this order; the first match wins.

1. **Stock Windows 98, 98 SE and Me** provide WDM 1.00, 1.00 and 1.05
   respectively, so `IoIsWdmVersionAvailable(1, 0x10)` is FALSE.
   A WDM image built hosted for those systems loads, initialises in
   `MSGIRQ_MODE_NONE` and refuses every connect with
   `MSGIRQ_STATUS_UNSUPPORTED`. [Microsoft's WDM version table](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-ioiswdmversionavailable)
2. **NT 3.1 to 4.0 under a WDM layer**: WDM 1.10 alone is
   not taken for 2000. A layer that adds WDM to an older NT kernel can
   answer `IoIsWdmVersionAvailable(1, 0x10)` there, and those systems are
   the legacy build's (`README.md`, "Is it for me?"). So the kernel's
   own version is asked as well: `PsGetVersion`, asked of the resolver
   (`Resolve` in a hosted build; in a default one the client's `Resolve`
   when given, else `MmGetSystemRoutineAddress`) and never imported:
   NT 3.5's and 3.51's kernels export none and the NT 3.1 DDK's library
   has none ([HAL matrix](../../msi-info/nt-hal-matrix.md), "NT 3.x and 4.0"), and an
   import would take the hosted image out of the set of section 2. The
   result is one of these ([12](12-hosted-older-nt.md), section 3.1):

   - **4, NT 3.1 to 4.0 under a WDM layer answering the standard names**:
     WDM 1.10, `PsGetVersion` major 3 or 4, the three names
     `KeSetSystemAffinityThread`, `KeQueryActiveProcessors` and
     `KeGetCurrentProcessorNumber` resolved, and an x86 WDM build
     without `MSI4NT_CALLER_AFFINITY`. Any layer passing these checks
     can serve it (owner, 2026-11-27; [12](12-hosted-older-nt.md),
     section 3.1). The WDM 1.10 test gates MSI support at run time.
     WDMHOST reports 1.10. Stock 98, 98 SE and Me return class 0 before
     any resolver call.
     The bound work takes the legacy arrival look at `DISPATCH_LEVEL`,
     through the resolved processor-number routine, with at most 16
     waits. An unreached LAPIC-ID read fails the connect with
     `MSGIRQ_STATUS_NO_THREAD` before any device write; an unreached
     IDT confirmation disconnects the object and returns
     `MSGIRQ_STATUS_HAL_UNSUPPORTED`; an unreached drain is not counted.
     This guards against an old host's no-op affinity routine on two
     processors; on one processor a no-op is correct. WDMHOST needs
     record 0045, sections 3.1, 3.2 and 3.7; no release with it is cut
     yet. An older host missing the processor-number name is refused.
     The earlier class-4 publication exclusion is superseded (owner,
     2026-11-27): snapshots and history are published on NT 3.1 to 4.0
     unless `MSI4NT_NO_PUBLISH`, with the optional routines of section 2.
     Guest publication readings remain owed.
     The APIC-mode HAL rules stay. The PIC path ([13](13-hosted-pic-mode.md))
     is compiled in unless `MSI4NT_NO_PIC_MODE`, taken only on class 4
     with `KeQueryActiveProcessors() == 1h` plus the library's own HAL
     and local-APIC checks. The ISA claim is unavailable when its
     routines do not resolve; the device's own line is served.
   - **0, refused as 98 and ME are**: `MSGIRQ_MODE_NONE`, every connect
     `MSGIRQ_STATUS_UNSUPPORTED`, nothing published. A missing version
     or required name, a major below 3, amd64 or
     `MSI4NT_CALLER_AFFINITY` cannot take class 4. The legacy build
     stays independent of any WDM layer. MSI only when the driver asks
     through msi4nt's connect; no registry switch.
   - **5 or 6**, when `PsGetVersion` answers major 5 or more: item 3
     (6) or item 4 (5).

   The pure rule is `MsgIrqpSystemClass` (host tests in
   `test/host/test_core.c`, `TestSystemClass`); `test/build/run.cmd`
   holds that every default and hosted image asks for `PsGetVersion`
   and none imports it or
   `KeGetCurrentProcessorNumber`. Class 4 is built (version 1.0.0) with
   its host tests and the configuration builds passing; it has not been
   read on a system (roadmap Phase 15, the guest readings).
3. **Vista and later** (`IoIsWdmVersionAvailable(6, 0)`): native
   forwarding when it is compiled in and both routines resolve; otherwise
   `MSGIRQ_MODE_NONE`. A build with `MSI4NT_NO_NATIVE` therefore never takes
   the fake-IRQ path on Vista and later, whose HALs and PnP manager own MSI
   themselves, and a client that has its own Vista+ message path keeps it
   and calls the library only on the systems below.
4. **2000, XP and 2003 on an APIC-mode HAL**, with the affinity routine
   and the thread's routines resolved and the library's thread created:
   `MSGIRQ_MODE_FAKE_IRQ` ([01](01-fake-irq.md), sections 1 and 11). A
   thread that could not be created leaves `MSGIRQ_MODE_NONE` with
   `MSGIRQ_STATUS_NO_THREAD` from a connect.
5. Anything else: `MSGIRQ_MODE_NONE`.

`MsgIrqInitialize` returns `MSGIRQ_STATUS_OK` whenever it has decided,
including for `MSGIRQ_MODE_NONE`; a connect in that mode returns the status
that names the reason: `MSGIRQ_STATUS_HAL_UNSUPPORTED` (a PIC-mode HAL, or
one the probe cannot classify), or `MSGIRQ_STATUS_UNSUPPORTED` (Windows 98
or ME, NT 3.1 to 4.0 under a WDM layer that fails the standard-name checks, a Vista+ system with no native path, or a routine the resolver did
not supply). Both are distinct from every device failure, so a client that
wants no fallback refuses on any status other than `MSGIRQ_STATUS_OK` and
still knows why.

## 5. amd64

**XP x64 and Server 2003 x64 (NT 5.2.3790) are in scope** (owner,
2026-11-10), because a driver with an x64 build for them wants the same
mode there. They are built after 2000 and XP x86, with the WDK 7.1 `x64`
`WNET` environment, the oldest kit that targets x64.

**Scope note, 2026-11-16.** The stated range is now Windows 2000 and XP
(x86) and XP x64. Server 2003 x64 is not in it: the amd64 build is meant
to serve it as the same binary. Since 2026-11-22 one run of it is
recorded: Server 2003 Standard x64 SP1 in QEMU, with the rows XP x64
has ([build and test](../build-and-test.md), "Windows Server 2003
x64"); the owner then added it to the range, as XP x64 (owner,
2026-11-22).

What changes on amd64:

- **The HAL is always APIC-mode.** No x64 HAL drives the 8259 PIC as its
  interrupt controller; the probe ([01](01-fake-irq.md), section 1) still
  runs and decides.
- **No inline assembly.** CPUID and the `IA32_APIC_BASE` read use the
  compiler's intrinsics (`__cpuid`, `__readmsr`); every x64 processor has
  both, so the CPUID gate of the x86 build is not needed.
- **The message address stays 32-bit and xAPIC.** NT 5.2 does not run the
  LAPIC in x2APIC mode, so the ID register and the 8-bit destination field
  of [MSI background](../../msi-info/background.md) apply unchanged, and
  the upper address register is written 0.
- **`KAFFINITY` is 64 bits and pointers 8 bytes.** The structures use the
  compiler's natural alignment on amd64; `#pragma pack(push, 4)` is x86-only.
- **Interrupt and IRQL rules are the same**: `IoConnectInterrupt` with
  `FloatingSave = FALSE`, the same affinity pair, the same drain.
- **Vista x64 and later** forward to the native call as on x86. An x64
  image may import `MmGetSystemRoutineAddress` statically, since every x64
  Windows has it; a hosted x64 build still takes it through `Resolve`.

## 6. What a host driver does

For the `MSI4NT_LOADS_ON_9X` compatibility build, the
[integration](../../using/integration.md) guide's "Hosted builds" section
gives the steps. Use `MSI4NT_NO_NATIVE` when the driver has its own Vista+
path. Supply a host table whose `Resolve` asks a routine the driver can
already reach on NT,
such as through a helper that imports `MmGetSystemRoutineAddress`, and
whose `Allocate` and `Free` use the driver's own pool site. Call
`MsgIrqInitializeForDriver(Host, DriverObject)` to enable automatic ISA
claims. `MsgIrqInitialize(Host)` suffices for a driver that only borrows
its own line or makes its own claims. Pass a `ConfigAccess` built on the
driver's own configuration routine with every connect and query. At its
unload the driver calls `MsgIrqUninitialize`
([01](01-fake-irq.md), section 10), which needs nothing of the table
(`MmUnmapIoSpace` is in the hosted import set) and after which no
routine of the table is called again, so the host may then take down
what `HostContext` points at.

## 7. The imports of every build, and no compiler helpers

Every build's import list is in the [integration](../../using/integration.md)
guide, "Imports": the hosted set of section 2, the default build's
(that set, the configuration and pool routines, the routine lookup and
the published state's registry routines) and the legacy build's. They are
the library's contract with an import audit, so they are checked, not
only written: `test\build\run.cmd` builds the library alone in every
configuration and fails when an image imports anything outside its
build's list (`test/build/imports-default.txt`, `imports-hosted.txt`,
`imports-legacy.txt`).

The header makes no call into the compiler's own runtime, which a
kernel image would import from `ntoskrnl.exe` and which a client's
import audit rightly refuses (an image that must also load on Windows
98 SE may import only a fixed list): no 64-bit multiply, divide, remainder or
variable shift on x86 (`_allmul` and its kin), no local large enough
for `__chkstk`, no structure copy or initialiser the compiler turns
into `memcpy` or `memset`. A relative timeout is computed in 32 bits
from a bounded value and widened (the ISA listen, record 05: at most
5000 ms, so at most 50 000 000 100-ns units, asserted at compile time),
or from a constant, which the compiler folds. (The one such call, the
listen's `-(LONGLONG)QuietMs * 10000`, was found by xHCI98's import
gate on 2026-11-12 and removed; the import check above now catches the
next one.)
