# API (`msi4nt.h`)

The whole contract is one header, `src/include/msi4nt.h`. A driver
includes it wherever it calls the API, and in **exactly one** `.c` file
defines `MSI4NT_IMPLEMENTATION` before the include to compile the code in.
How to add it to an existing driver is in [integration](integration.md).

The API deliberately mirrors Vista's `IO_CONNECT_INTERRUPT_PARAMETERS` and
`IO_INTERRUPT_MESSAGE_INFO`. **The ISR has exactly Vista's
`PKMESSAGE_SERVICE_ROUTINE` shape**, so a client's ISR works unchanged under
msi4nt and under native Windows. The prefixes are `MsgIrq` and `MSGIRQ_`,
so nothing collides with real `Io*`/`Hal*`/`Nt*` names.

The header includes nothing itself: include your kit's headers first.
It uses the kit's types (`PKINTERRUPT`, `KIRQL`, `KAFFINITY`,
`KINTERRUPT_MODE`, `PDEVICE_OBJECT`).

## The image selected by the kit

No build-choice macro is needed. With WDM headers the default is the
WDM image. When the kit defines no `IRP_MJ_PNP`, the header chooses the
classic image for NT 3.1, 3.5, 3.51 and 4.0 by itself. PIC or APIC mode
is chosen at run time. Define `MSI4NT_IMPLEMENTATION` in exactly one
translation unit; this compiles the implementation and does not choose
an image. See [record 15](../contributing/design/15-one-classic-image.md)
and [record 16](../contributing/design/16-default-image-and-helper.md).

## Routine lookup and the helper

The default x86 image imports only names exported by 98 FE, 98 SE and
ME. On NT it obtains `MmGetSystemRoutineAddress` from MSI4HLPR.SYS,
unless the client supplies `MSGIRQ_HOST.Resolve`. The helper is x86,
native on 2000 and later; source, build script and NT-only INF fragment
are in `src/helper`. See the
[shipping steps](../../README.md#shipping-msi4hlprsys).

The protocol constants and structures are declared in `msi4nt.h`:

| Item | Contract |
|---|---|
| `MSI4HLPR_DEVICE_NAME` | `L"\\Device\\Msi4Hlpr"` |
| `MSI4HLPR_IOCTL_QUERY` | internal device control, `METHOD_BUFFERED` |
| `MSI4HLPR_QUERY` | `Size`, `Magic`, `Version`, `Reserved` |
| `MSI4HLPR_REPLY` | `Size`, `Magic`, `Version`, `Reserved`, `FindRoutine` |
| `MSI4HLPR_MAGIC` | protocol signature, used in query and reply |
| `MSI4HLPR_VERSION` | 1 |

Initialize the query with its structure size, the protocol magic and
version, and zero `Reserved`. The reply supplies `FindRoutine`, NT's
routine lookup. `MsgIrqpHelperReplyOk` validates the returned length,
structure size, magic, version and non-NULL lookup pointer
before the library uses it. A mismatched protocol or an absent lookup
is refused, never treated as a callable address.

Zero-initialize `MSGIRQ_HOST` and set `Size` to `sizeof(MSGIRQ_HOST)`.
If your WDM driver already knows the platform, set the optional
trailing `ULONG Platform` to `MSGIRQ_PLATFORM_NT` (0x544E346D, "m4NT"
in little-endian byte order) or `MSGIRQ_PLATFORM_VMM` (0x4D56346D,
"m4VM"). Leave it at `MSGIRQ_PLATFORM_UNKNOWN` (0) if unsure. The
library accepts the original table size and reads `Platform` only when
`Size` covers all four bytes. Every value other than the two exact
magic values follows the same detection path as the original table.
The magic values reduce the chance that leftover stack bytes from
recompiled callers are mistaken for a platform answer.

With an explicit NT answer the library checks WDM 1.10 and skips
`ProductOptions`. With an unknown answer, x86 requires the NT kernel
code selector before asking the WDM level and confirms NT with
`ProductOptions` after WDM 1.10 passes. The default amd64 image assumes
NT when the answer is unknown. The classic image has its own NT detection.

The VMM path returns class 0 before asking a WDM level, even with the
WDM 1.20 supplement. WDM 1.10 still gates MSI on NT. With that level
available on NT but without a lookup, the image
loads in `MSGIRQ_MODE_NONE`, MSI is unsupported, and state and history
record `InitReason` 8 (`MSGIRQP_HAL_NO_LOOKUP`), "no routine lookup".
The client can use its line interrupt.

To use your own helper, as rdc-usb-windows's `rdcuxhci.sys` does, zero a
`MSGIRQ_HOST` and set `Size`, `HostContext` and `Resolve`. Pass the table
as `Host` to `MsgIrqInitializeForDriver(Host, DriverObject)` to enable
automatic ISA claims. Use `MsgIrqInitialize(Host)` if your driver only
borrows its own line or makes its own claims. The resolver supplies the
requested routine by name or returns NULL when unavailable. Preserve its
calling convention and lifetime for the library's use. `Allocate` and
`Free` can remain NULL in the default image. Other host callbacks remain
available for allocation and configuration access.

The tested WDMHOST.SYS build supplies the protocol on the same device
name. A host that lacks the endpoint can load the helper as a hosted
image. The classic image needs no helper. The amd64 default imports
`MmGetSystemRoutineAddress` directly and also needs no helper.

## Advanced

Define these identically before each include. These are tuning options
and exceptional overrides, not steps needed to choose the normal image:

| Macro | Default | Effect |
|---|---|---|
| `MSI4NT_CLASSIC_NT` | detected when `IRP_MJ_PNP` is absent | override for a classic driver built with a later kit; x86 only, one classic image for NT 3.1 to 4.0, no helper ([record 15](../contributing/design/15-one-classic-image.md)) |
| `MSI4NT_NT4_DDK` | detected when `_BASETSD_H_` is absent in the classic image; override kept | with `MSI4NT_CLASSIC_NT`, x86 only: the build is compiled against the NT 4.0 DDK's headers, which have no `basetsd.h`; the header declares `ULONG_PTR` and `PULONG_PTR` for itself. It changes what the header declares, never what the image imports or does (error if used without `MSI4NT_CLASSIC_NT`, or on amd64, or with a `basetsd.h` present) |
| `MSI4NT_NO_NATIVE` | undefined | a WDM build that never forwards to the native API (for a driver that is 2000/XP-only) |
| `MSI4NT_NO_PIC_MODE` | undefined | leaves the PIC-mode path out of an x86 WDM build and of the classic build ([design record 14](../contributing/design/14-one-wdm-image.md), [design record 15](../contributing/design/15-one-classic-image.md)) |
| `MSI4NT_PIC_ENABLE` | undefined | classic only (`MSI4NT_CLASSIC_NT`), never with any WDM build ([design record 13](../contributing/design/13-hosted-pic-mode.md), section 3.1 (a): the WDM path only reads the local APIC and writes its EOI): a local APIC that is enabled in its base register but software-disabled is enabled by the library at `MsgIrqInitialize`, in virtual-wire mode (record 11, section 13; owner, 2026-11-22, as an option). **It is left on**, in that state, until the restart, also after the last connection (owner, 2026-11-22: "Leave it on (Recommended)", to the question "MSI4NT's optional 'enable a software-disabled local APIC' switch: when the last connection goes, should it switch the local APIC back off?"; the option read: "As built: another copy of the library may still use it; documented as left in virtual-wire state."). Untested on a firmware that leaves the local APIC so; read in QEMU only with a test hook that disables it first |
| `MSI4NT_NO_PUBLISH` | undefined | compiles out the published state ([design record 07](../contributing/design/07-published-state.md)) and the history's copy in the registry; applies to the classic build and class 4 on NT 3.1 to 4.0 too |
| `MSI4NT_NO_HISTORY` | undefined | compiles out the event history ([design record 08](../contributing/design/08-event-history.md)): no ring, no `History` value; `MsgIrqReadHistory` returns `MSGIRQ_STATUS_UNSUPPORTED` |
| `MSI4NT_HISTORY_EVENTS` | 64 | the history's ring, in 32-byte records: a power of two from 16 to 256 (checked at compile time) |
| `MSI4NT_POOL_TAG` | `'qIsM'` | pool tag for the library's allocations in a default build (the classic build allocates untagged: `MSI4NT_POOL_TAG` has no effect there) |
| `MSI4NT_TRACE(args)` | nothing | diagnostics hook, for example `DbgPrint args` or the driver's WPP macro |
| `MSI4NT_CALLER_AFFINITY` | undefined | the processor-bound work (the LAPIC-ID read, the IDT confirmation, the drain) is done on the **caller's** thread, bound with `KeSetSystemAffinityThread` and then returned with `KeRevertToUserAffinityThread`, as every build did until 2026-11-17, and no thread is created; `IoConnectInterrupt` and `IoDisconnectInterrupt` are called on that thread too. Without the macro the library does that work, and makes those two calls, on a thread of its own, leaves the caller's affinity alone and emits no reference to `KeRevertToUserAffinityThread` ([design record 01](../contributing/design/01-fake-irq.md), section 11.7). The build has a stricter calling-context rule ("Rules for clients"): no system-affinity override on the thread that calls `MsgIrqConnect`, `MsgIrqReArm` or `MsgIrqDisconnect`, or `MsgIrqIsaClaim` when it makes its listen connect and disconnect. Observed on the systems run: a bound thread was no longer bound after `IoConnectInterrupt` or `IoDisconnectInterrupt` on it. The limitation: in this build those calls can discard a caller's system-affinity override, and the build does not keep it. Not with `MSI4NT_CLASSIC_NT`: the compiler refuses the two together (`#error`), because the classic build is for NT 3.1 to 4.0, whose kernels export neither routine, so such an image could not load there ([design record 01](../contributing/design/01-fake-irq.md), section 7.5) |

## Deprecated names

All these names are still accepted:

| Name | Meaning |
|---|---|
| `MSI4NT_HOSTED`, `MSI4NT_LOADS_ON_9X` | the default behaviour with the driver's `Resolve`; the earlier hosted implementation and `imports-hosted.txt` import set of [record 03](../contributing/design/03-hosted-builds.md) are kept for compatibility |
| `MSI4NT_LEGACY_NT` | alias of `MSI4NT_CLASSIC_NT` |
| `MSI4NT_NT35`, `MSI4NT_NT31`, `MSI4NT_PIC_MODE` | ignored where formerly accepted; the classic image and its run-time choices replace them |

Without a host platform answer, the compatibility hosted path
asks the driver's `Resolve` for `ZwOpenKey` and `ZwClose` to confirm
`ProductOptions` after WDM 1.10 passes. On x86 the selector is checked
first.

**The PIC-mode path** (in the classic build by default unless
`MSI4NT_NO_PIC_MODE`; in an x86 WDM build on class 4 with one
processor; [design record 11](../contributing/design/11-pic-mode.md)): on
a Standard PC HAL (`hal.dll`) with one processor and a local APIC the
firmware left enabled, a line of vector `30h` + n and IRQL 27 - n is
connected and the message carries its vector; the library writes the
local APIC's EOI register. Read in QEMU on NT 3.5, NT 3.51, NT 3.1 and
NT 4.0 with the classic build, with every message delivered. The WDM
sample also passed on NT 3.51 Standard PC under WDMHOST.
[Route results](../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides)

**NT 3.51's lost message is fixed** (owner, 2026-11-22:
"Update docs; build recovery (Recommended)"; record 11, sections 14 and
15): the line's interrupt object is connected edge-triggered
(`Latched`), and NT 3.51's soaks pass (QEMU readings, 2026-11-22: six of
six since the fix, 11,430,000 and 10,100,000 messages in the two
ten-minute ones). **One condition remains, on NT 3.51 and on NT 4.0's
`hal.dll`:** if the driver itself connected the same line
level-sensitive earlier in the same boot (its own INTx fallback, say),
that HAL keeps its level handling of the line until the restart, and a
message that arrives while the HAL is busy at or above the line's IRQL is
dropped by it. The library's recovery ends such a message: its own thread
looks at each PIC-mode connection about every 10 ms, and a message found
still in service at two looks with no entry of the routine between them
is ended by calling the routine and then writing the EOI. The message is
delivered late, not lost, and the device keeps interrupting (QEMU
readings, 2026-11-22: after `msgping`'s INTx fallback, 1 to 4 such
messages in each run of 22,000, every message delivered, the largest
latency 29 ms, every disconnect `OK`). Connect through msi4nt before ever
connecting the line yourself, or restart in between, and no message
waits. On this path the routine may therefore also be entered from the
library's thread, through `KeSynchronizeExecution` at the connection's
synchronize IRQL with its lock held, as the kernel would enter it; and
while a PIC-mode connection exists that thread wakes about every 10 ms.
**Earlier decisions, as taken** (the statements they led to stood until
the fix): NT 3.51 kept with the limit stated plainly (owner, 2026-11-22:
"Keep, state it plainly"; [design record 02](../contributing/design/02-sample-drivers.md),
section 6.6); and before it (owner, 2026-11-22: "Allow it, document the
loss", to the question "MSI4NT on NT 3.51 (PIC-mode path): about one
message in several thousand is lost (the NT 3.51 HAL seems to drop a
message arriving while it is busy; NT 3.5 and 3.1 don't). The teardown
catches it and quarantines. What should the first release do on NT
3.51?"; the option read: "Connect works on 3.51; the loss and quarantine
are documented limits.").

## Structures

```c
#define MSI4NT_VERSION             1      /* header version, bumped on every release */

#define MSGIRQ_CONNECT_MESSAGE_BASED 3      /* same value as Vista's CONNECT_MESSAGE_BASED;
                                               the only Version: INTx is not part of the API */

#define MSGIRQ_MESSAGE_ANY           0      /* MSI if the device has it, else MSI-X (design record 04) */
#define MSGIRQ_MESSAGE_MSI           1
#define MSGIRQ_MESSAGE_MSIX          2

#define MSGIRQ_CAP_MSI               0x01    /* MSGIRQ_CAPABILITIES.Flags */
#define MSGIRQ_CAP_MSIX              0x02
#define MSGIRQ_CAP_64BIT             0x04    /* the MSI capability has the upper address */
#define MSGIRQ_CAP_PER_VECTOR_MASK   0x08    /* MSI per-vector masking (MSI-X always has it) */

typedef struct _MSGIRQ_CAPABILITIES {
    ULONG MsiMessages;                           /* Multiple Message Capable, as a count; 0 = no MSI */
    ULONG MsixMessages;                          /* MSI-X table size; 0 = no MSI-X */
    ULONG Flags;                                 /* MSGIRQ_CAP_* */
} MSGIRQ_CAPABILITIES;

/* The device's own INTx line, as the client would connect it */
typedef struct _MSGIRQ_LINE_RESOURCE {
    ULONG           Vector;                      /* translated vector; 0 = none supplied */
    KIRQL           Irql;
    KAFFINITY       Affinity;
    KINTERRUPT_MODE Mode;                        /* as the client would pass to IoConnectInterrupt */
    UCHAR           ShareDisposition;            /* the descriptor's CmResourceShare* value; classic NT:
                                                    CmResourceShareDeviceExclusive only when the driver
                                                    knows the line is its own (roadmap Q11) */
} MSGIRQ_LINE_RESOURCE;

/* MsgIrqDisconnect Flags value 0x1 is withdrawn (an earlier draft's NO_HARDWARE) and never reused. */
#define MSGIRQ_DISCONNECT_QUARANTINE  0x2       /* MsgIrqDisconnect Flags: the function is present (or not proven
                                                    absent) and its MSI could not be proven off; keep the vector held
                                                    for the rest of the boot, stop calling the client's ISR, write
                                                    nothing (design record 01, section 2) */
#define MSGIRQ_DISCONNECT_ABSENT_OK   0x4       /* MsgIrqDisconnect Flags: the client permits the absence proof.
                                                    Where the vendor ID reads FFFFh, the library reads the
                                                    function's vendor and device ID three times, 10 ms apart,
                                                    through the connection's configuration route; when every read
                                                    succeeds and returns FFFFFFFFh the function counts as removed
                                                    and its MSI as off, and the connection is drained and released
                                                    as after a confirmed disable. Not with QUARANTINE (design
                                                    record 01, section 2) */

#define MSGIRQ_CONNECT_FLAG_ATTACH    0x1       /* MessageBased.Flags: reserved; unsupported in this release
                                                    (a connect with it returns MSGIRQ_STATUS_UNSUPPORTED).
                                                    The provisional design: the client's interrupt is a port
                                                    driver's (SCSIport, Storport, NDIS miniport); prepare the
                                                    device only, connect nothing, leave MSI disabled until
                                                    MsgIrqArm; MessageServiceRoutine, SpinLock and
                                                    SynchronizeIrql must be 0 */
#define MSGIRQ_CONNECT_FLAG_ISA_LINE    0x4    /* ISA only; ignores LineInterrupt */
#define MSGIRQ_CONNECT_FLAG_NO_ISA      0x8    /* never claim or use an ISA IRQ */
#define MSGIRQ_CONNECT_FLAG_PIN_PRIVATE 0x2     /* MessageBased.Flags: the client asserts that no other device is
                                                    wired to the line's pin, so a line whose disposition is not
                                                    CmResourceShareDeviceExclusive may be borrowed (design record 01,
                                                    section 2, "The pin may be shared") */

typedef BOOLEAN (__stdcall *MSGIRQ_MESSAGE_SERVICE_ROUTINE)(PKINTERRUPT Interrupt, PVOID Context, ULONG MessageID);
typedef BOOLEAN (__stdcall *MSGIRQ_LINE_SERVICE_ROUTINE)   (PKINTERRUPT Interrupt, PVOID Context);
/* __stdcall is spelled out: it is what the DDK's /Gz build makes Vista's
   KMESSAGE_SERVICE_ROUTINE, so the routine can be handed to the native API
   unchanged, and a client compiled without /Gz still gets the right ABI */

typedef struct _MSGIRQ_CONNECT_PARAMS {
    ULONG Version;                               /* MSGIRQ_CONNECT_MESSAGE_BASED */
    struct {
        PDEVICE_OBJECT PhysicalDeviceObject;     /* WDM: required on Vista+; NULL for classic NT */
        MSGIRQ_LINE_RESOURCE LineInterrupt;      /* own-line route; ignored for ISA-only and on Vista+ */
        ULONG    Bus, Dev, Func;                 /* PCI location */
        const MSGIRQ_CONFIG_ACCESS *ConfigAccess; /* the client's configuration routines; NULL = the default
                                                    route; required in a hosted build (design record 03) */
        ULONG    MessageType;                    /* MSGIRQ_MESSAGE_ANY / _MSI / _MSIX */
        ULONG    MessagesWanted;                 /* 1..N; the fake-IRQ path grants 1 */
        ULONG    Flags;                          /* MSGIRQ_CONNECT_FLAG_* */
        MSGIRQ_MESSAGE_SERVICE_ROUTINE MessageServiceRoutine;
        PVOID    ServiceContext;
        MSGIRQ_LINE_SERVICE_ROUTINE    FallBackServiceRoutine;  /* carried, unused: fallback is the client's */
        BOOLEAN  FloatingSave;                   /* must be FALSE before Vista; TRUE there is MSGIRQ_STATUS_INVALID_PARAMETER */
        PKSPIN_LOCK SpinLock;                    /* optional, client-initialised, lives until disconnect: the lock
                                                    the ISR runs under (IoConnectInterrupt(Ex) semantics); NULL =
                                                    the kernel's own lock, one per message */
        KIRQL    SynchronizeIrql;                /* IRQL the ISR runs at; 0, or any value below the highest IRQL
                                                    among the connection's messages, is raised to that highest IRQL
                                                    (as IoConnectInterruptEx does); a higher value is honoured */
    } MessageBased;
} MSGIRQ_CONNECT_PARAMS;

typedef struct _MSGIRQ_MESSAGE_INFO_ENTRY {
    ULONG Vector; KAFFINITY Affinity; KIRQL Irql;  /* Vector: the system vector the interrupt object holds;
                                                    before Vista MessageData carries the IDT vector, its low byte */
    ULONG MessageAddress, MessageData;           /* 32-bit: the xAPIC address, on x86 and amd64 alike */
    PKINTERRUPT InterruptObject;                 /* for KeSynchronizeExecution */
} MSGIRQ_MESSAGE_INFO_ENTRY;

typedef struct _MSGIRQ_MESSAGE_INFO {
    KIRQL UnifiedIrql;                           /* the IRQL every ISR of this connection runs at, on both paths */
    ULONG MessageCount;
    MSGIRQ_MESSAGE_INFO_ENTRY MessageInfo[1];
} MSGIRQ_MESSAGE_INFO;
```

The header's own text is authoritative where the two differ.

**Attach mode is reserved; unsupported in this release** (owner,
2026-11-16). `MSGIRQ_CONNECT_FLAG_ATTACH`, `MsgIrqArm` and `MsgIrqDisarm`
keep their value, their names and their signatures, and
`MSGIRQ_STATUS_UNSUPPORTED` is their documented behaviour: a connect
that passes the flag and meets a connect's ordinary conditions returns
it (a connect that fails one of those conditions returns that failure's
status, as without the flag), makes no connection and changes nothing in
the device's interrupt configuration; either call on any `Info` returns
it and changes nothing. Everything else this document says about attach mode
(the prepare, arm and disarm lifecycle in the table and the rules below)
is a **provisional design, outside the supported contract**: it is kept
so that the reserved names have a stated purpose, it may change, with
the calls and the parameter block, before attach mode is built (roadmap
Phase 13 and Q12), and a client must not build on it.
`MsgIrqTranslateLine`, which serves classic clients as well, is not built
either and returns `MSGIRQ_STATUS_UNSUPPORTED` in the present header.
The classic build
(`MSI4NT_CLASSIC_NT`) compiles and links under the Windows 2000 DDK and
under the NT 4.0 DDK, and the samples' classic driver was run on NT 4.0
SP1 in QEMU (roadmap Phase 5, closed; below).

**Systems.** The contract is for Windows 2000 and XP (x86), XP x64 and
Server 2003 x64 on an APIC-mode HAL, with Vista and later through Windows' own calls
(not yet tested). NT 4.0 is in the range (roadmap Phase 5: the attempt worked and is kept;
owner, 2026-11-22: "Yes, /own passing counts"), through the classic build,
read in QEMU only: on NT 4.0 SP1 the samples' classic driver passes
`msgping /own` on `halapic.dll` and `halmps.dll`. Those runs used the
prior route policy. A classic driver may assert a known private line with
`MSGIRQ_CONNECT_FLAG_PIN_PRIVATE`. The default can use ISA when the line
is shared. NT 3.1, NT 3.5 and NT 3.51 are supported on the PIC-mode
path of their Standard PC HAL, read in QEMU only, every message
delivered, NT 3.51 with its one remaining condition (the PIC-mode path
above and [integration](integration.md))
(owner, 2026-11-22: "Supported, QEMU-read (Recommended)").
These systems are stated as read in QEMU ([results](../RESULTS.md));
no readings on a real board are planned before the first release.

An x86 WDM build (default or hosted) without
`MSI4NT_CALLER_AFFINITY` serves NT 3.1 to 4.0 under a WDM layer that
answers the 2000-style names (rdc-winwdm's `WDMHOST.SYS` with its record
0045). WDM 1.10 or later, `PsGetVersion` major 3 or 4, and resolved
`KeSetSystemAffinityThread`, `KeQueryActiveProcessors` and
`KeGetCurrentProcessorNumber` select class 4; the arrival look guards
every binding at connect. These names plus the version are the NT-family
test; ME cannot pass it. 2000 and later never ask for the class-4 names
on this branch. The classic build remains independent of any WDM layer.
The APIC-mode HAL uses the fake-IRQ path. Unless `MSI4NT_NO_PIC_MODE`,
the same image serves Standard PC on class 4 with one processor
(`KeQueryActiveProcessors() == 1h`) and the library's HAL/local-APIC
reads ([design record 13](../contributing/design/13-hosted-pic-mode.md)).
`MSI4NT_PIC_ENABLE` is classic-only; the private pin rule stands, and
no import is added. A PIC-mode HAL is refused
`MSGIRQ_STATUS_HAL_UNSUPPORTED` if the path is absent or its checks fail.
MSI only when the driver asks through msi4nt's connect; no registry switch.

The WDMHOST requirement, initialization in the System process at start,
and local APIC limits are in [integration](integration.md), "Build changes".
No release of rdc-winwdm with record 0045 is cut yet. QEMU tests
passed on NT 3.1 and 3.51 Standard PC and NT 4.0 SP1 under
WDMHOST. [Route results](../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides)

The hosted variant is retained only for a binary also loading on
95/98/ME (record 14, Q27 (b), decided 2026-11-27 over the maintainers'
recommendation to retire it).

`MSGIRQ_HOST` and `MSGIRQ_CONFIG_ACCESS`, the client's table and its
per-device configuration routines, are defined in
[design record 03](../contributing/design/03-hosted-builds.md), section 3.

**Binary layout.** On x86 the structures are laid out with natural 32-bit
alignment, set with `#pragma pack(push, 4)` around their declarations and
restored after, whatever the client's own packing, and the layout is the same on every x86 build. On amd64 they use the
compiler's natural alignment (8-byte pointers and `KAFFINITY`). The header checks each offset and size at
compile time for the architecture it is built for. In `MSGIRQ_HOST`,
`Platform` starts at the original table size (20 bytes on x86 and 40 on
amd64). The full table is 24 bytes on x86 and 48 on amd64.

## Functions

Every function returns an `MSGIRQ_STATUS_*` except `MsgIrqGetMode`. All but
`MsgIrqArm`, `MsgIrqDisarm` and `MsgIrqReadHistory` are called at `PASSIVE_LEVEL`:
configuration-space access through the PDO sends
an IRP and waits, and the processor-bound work waits for the library's
thread (in a `MSI4NT_CALLER_AFFINITY` build it changes the calling
thread's affinity).
Power-IRP completion routines run at `DISPATCH_LEVEL`, so a WDM client
re-arms from a passive continuation ([integration](integration.md), "WDM
drivers"), not from the completion routine itself.

| Function | Purpose |
|---|---|
| `MsgIrqInitialize(Host)` | `Host` is the client's `MSGIRQ_HOST` table, or NULL in a default build. Decide the path once, from `DriverEntry`: native (Vista and later), fake IRQ (an APIC-mode HAL before Vista), or none. On the fake-IRQ path it creates the library's thread (which is why it is called from `DriverEntry`: Windows 2000 wants the creation in the system process); when the thread cannot be created it still returns `OK`, the mode is none and a connect returns `MSGIRQ_STATUS_NO_THREAD` |
| `MsgIrqInitializeForDriver(Host, DriverObject)` | initialize from `DriverEntry` and supply the client driver object used to report automatic ISA claims. A repeat call at `PASSIVE_LEVEL` can supply or replace the driver object for this route and keeps the copy's existing host settings. `MsgIrqInitialize(Host)` remains available for clients that borrow a line or make their own claims. After uninitializing, a fresh `MsgIrqInitialize(Host)` starts without an automatic claim owner |
| `MsgIrqUninitialize(void)` | ends the copy: gives back what `MsgIrqInitialize` kept (on the fake-IRQ path it ends the library's thread and waits for it, then unmaps the local APIC page; **required before the image goes**, since the thread runs the image's code) and returns the copy to "not initialised", so that `MsgIrqInitialize` may be called again. Legal only when the copy holds nothing: with a live connection (either path, either mode, including one a failed disconnect left live), an ISA claim held or kept, or a connection quarantined since the image was loaded, it returns `MSGIRQ_STATUS_IN_USE` and changes nothing. A copy that is not initialised (never started, a start that failed, ended already) and a copy that mapped nothing (a PIC-mode HAL refused at initialization - no local APIC, or one that does not answer or is software-disabled; Vista and later, Windows 98/ME) are a success: it is idempotent and needs no test of the mode. `PASSIVE_LEVEL` (`MSGIRQ_STATUS_INVALID_PARAMETER` above it, nothing changed). The caller guarantees that no other call of this copy is in progress or can start ("Rules for clients", below; [design record 01](../contributing/design/01-fake-irq.md), section 10) |
| `MsgIrqGetMode(void)` | `MSGIRQ_MODE_NATIVE`, `MSGIRQ_MODE_FAKE_IRQ` or `MSGIRQ_MODE_NONE` (also before `MsgIrqInitialize` and after `MsgIrqUninitialize`) |
| `MsgIrqQuery(&Params, &Caps)` | reads only `Params.MessageBased.PhysicalDeviceObject`, `Bus`, `Dev`, `Func` and `ConfigAccess`, the same device identity and configuration route a connect would use (so the WDM default route has its PDO, and a hosted build its routines); fills `MSGIRQ_CAPABILITIES`: the MSI message count and the MSI-X table size separately, and `MSGIRQ_CAP_*` flags. A function whose capability list is malformed (it loops, or a pointer points into the header) gives `MSGIRQ_STATUS_CONFIG_ACCESS`, here and at a connect, before any write ([design record 04](../contributing/design/04-msi-programming.md), section 1) |
| `MsgIrqConnect(&Params, &Info)` | connect, program and enable; allocates and returns `Info`. With `MSGIRQ_CONNECT_FLAG_ATTACH` (reserved; unsupported in this release: `MSGIRQ_STATUS_UNSUPPORTED`. The provisional design:) **prepare** only, at `PASSIVE_LEVEL` where the miniport may touch configuration space: program address, data and Bus Master Enable against the vector the port driver will service, leave MSI disabled, connect nothing ([design record 01](../contributing/design/01-fake-irq.md), section 2a); `InterruptObject` is NULL and `UnifiedIrql` 0; `MSGIRQ_STATUS_UNSUPPORTED` on Vista and later |
| `MsgIrqArm(Info)` | **reserved; unsupported in this release**: returns `MSGIRQ_STATUS_UNSUPPORTED`. The provisional design, outside the supported contract: attach mode only, any IRQL up to DIRQL, causes masked: set MSI or MSI-X Enable, then Interrupt Disable where the device has it, each read back, once the port driver has connected the line. The client unmasks only after it returns `OK`. On `MSGIRQ_STATUS_CONFIG_ACCESS` the connection counts as armed (Enable may have taken) and the client calls `MsgIrqDisarm` with causes still masked. `MSGIRQ_STATUS_UNSUPPORTED` on a connect-mode `Info` |
| `MsgIrqDisarm(Info)` | **reserved; unsupported in this release**: returns `MSGIRQ_STATUS_UNSUPPORTED`. The provisional design, outside the supported contract: attach mode only, any IRQL, causes masked: clear Interrupt Disable, clear Enable, read both back; INTx is live again and the connection is prepared. `MSGIRQ_STATUS_CONFIG_ACCESS` if they do not read clear: the connection stays armed and the client retries with its causes masked; if it keeps failing there is no supported teardown yet (roadmap Q12), which is one reason attach mode is not yet supported ([design record 01](../contributing/design/01-fake-irq.md), section 2a). Called before the port driver disconnects the line and before the device leaves D0 |
| `MsgIrqTranslateLine(Bus, BusInterruptLevel, BusInterruptVector, &LineInterrupt)` | for a miniport that has only the bus-relative interrupt from its port driver: fills `LineInterrupt` through `HalGetInterruptVector` (translated vector, IRQL, affinity); mode `LevelSensitive`, share disposition `Shared`. Legacy and attach-mode clients only (roadmap Q12) |
| `MsgIrqDisconnect(Info, Flags)` | disable, drain, disconnect, free `Info`. The disable keeps Interrupt Disable set where the function has it (owner, 2026-11-10), clears MSI and MSI-X Enable, and reads Message Control back, which flushes the function's posted writes. On the fake-IRQ path it returns `MSGIRQ_STATUS_OK`, having consumed `Info`, when the Enable bit read back clear and the drain was acknowledged from the connection's processor (which only a fault can prevent: `MSGIRQ_STATUS_CONFIG_ACCESS` then, the connection live), or, with `MSGIRQ_DISCONNECT_ABSENT_OK`, when its vendor ID read `FFFFh` and the function is then proven absent (its vendor and device ID read `FFFFFFFFh` three times, 10 ms apart, every read succeeding). A function that answered with its vendor ID is present: a disable of it that fails is never followed by the proof. To another device in its place nothing is written; the result is `OK` when that device has neither MSI nor MSI-X enabled, `CONFIG_ACCESS` otherwise. The client passes the flag only at a removal Windows reported (surprise removal, remove), never at a stop or power transition. Otherwise - a device write or read-back failed (that of the mechanism the connection does not use among them), a single vendor ID read `FFFFh` (which a failed transaction also returns) without the flag, or the absence proof did not hold - it returns `MSGIRQ_STATUS_CONFIG_ACCESS` and changes nothing: the connection stays live and `Info` valid, and the client retries or, at its final teardown, quarantines it; it must not connect INTx. The flag changes nothing for a function that answers: its disable is the ordinary one, with the client's interrupt causes masked first as at every disconnect, which on a function without Interrupt Disable is what keeps its INTx silent afterwards. With `MSGIRQ_DISCONNECT_QUARANTINE` (a present function whose MSI could not be proven off) the device is not touched, the trampoline stops calling the client's ISR, the vector stays held for the rest of the boot, `Info` is consumed and the result is `OK`; the client keeps its image loaded ([design record 01](../contributing/design/01-fake-irq.md), section 2). With `MSGIRQ_DISCONNECT_ABSENT_ONLY` (a reported removal whose causes could not be masked) the function is only read: proven absent, the result is `OK` as with `ABSENT_OK`; otherwise nothing is written, the result is `MSGIRQ_STATUS_CONFIG_ACCESS` and `Info` stays valid ("Surprise removal", below). Any two flags together are `MSGIRQ_STATUS_INVALID_PARAMETER`, as is the withdrawn `0x1`. On the native path (Vista and later) `IoDisconnectInterruptEx` returns nothing and Windows owns the capability, so the result is `OK`, except that `ABSENT_ONLY` is refused there with `MSGIRQ_STATUS_UNSUPPORTED`, `Info` still valid |
| `MsgIrqReArm(Info)` | after the device returns to D0, with the device's causes still masked: rewrite the capability registers and the command register against the cached vector and the LAPIC ID read again; idempotent. On `OK`, `Info` is current: `Vector`, `Irql` and `MessageData` are those of the connect, never changed by a re-arm, and `MessageAddress` is the address just written (the LAPIC ID read again). For MSI, from whatever state D3 left: MSI Enable cleared; the address; the upper address, zero, where the capability is 64-bit; the data; the mask bits; Interrupt Disable (where the function has it) and Bus Master Enable; then MSI Enable; then all of them read back, so a command register the bus driver restored from its cache (Interrupt Disable clear) and a capability that reset are both repaired ([design record 04](../contributing/design/04-msi-programming.md), sections 2 and 6). When the arm fails (`MSGIRQ_STATUS_CONFIG_ACCESS`) the library tries to disable MSI again, the connection stays and MSI is unarmed or in an unknown state: retry or disconnect, and do not unmask. An MSI-X table that has moved with the function's BAR is mapped again first. The exception is another device, or none, in the function's place (its IDs, or a capability at the known places, are not those of the connect), or an MSI-X function found out of D0, its power state unreadable, its memory decoding off, or its moved table not to be mapped: that `CONFIG_ACCESS` comes before anything is written, nothing is disabled either, and the function is as it was, possibly still armed: keep the causes masked, and re-arm once it is in D0 or disconnect ([design record 04](../contributing/design/04-msi-programming.md), section 7). (`MSGIRQ_STATUS_BRAKED`, on a claimed route, is returned before anything is written: MSI stays as it was until the client's teardown.) Since 2026-11-22 (owner, 2026-11-22: "Accept as built (Recommended)", to the question "MSI4NT finding 4: re-arm after sleep does not re-check that the interrupt still routes to our connection (no known HAL changes it). Built as a proposal: before re-arming, re-translate the claimed line and, on x86, re-read the interrupt gate; if the route no longer holds, nothing is armed and re-arm fails (HAL_UNSUPPORTED), the version number unchanged."; the option read: "Both checks on x86, the line re-translation only on amd64; fails safe; costs one bound request per re-arm."), before anything is written the route is checked again, as at connect: a claimed ISA line is translated again, and on x86 the vector's IDT gate is read again on the target processor ([design record 01](../contributing/design/01-fake-irq.md), section 6). In PIC mode the local APIC is checked again as well: one that firmware left off or changed counts as a route that no longer holds (with `MSI4NT_PIC_ENABLE` one that is off is enabled first). When the route no longer holds, nothing is armed, the function is disabled as after a failed arm, the connection stays the client's, and the call returns `MSGIRQ_STATUS_HAL_UNSUPPORTED` (`MSGIRQ_STATUS_CONFIG_ACCESS` when the disable is not confirmed): keep the causes masked and disconnect. When the gate could not be read on that processor the call returns `MSGIRQ_STATUS_NO_THREAD` with nothing written, as when the LAPIC ID could not be read. On amd64 no gate is read, at connect or here. In attach mode it is valid only on a *prepared* connection (`MSGIRQ_STATUS_INVALID_PARAMETER` on an armed one), restores it with both enables clear, and the client arms again afterwards; it never changes the vector, so a port driver that reconnected with a different line means release and prepare again |

| `MsgIrqReadHistory(After, Events, MaxEvents, &History)` | any IRQL (`Events` and `History` non-paged above `APC_LEVEL`): copies the copy's recorded events whose `Sequence` follows `After` (0: all the ring holds), oldest first, at most `MaxEvents`, and fills `MSGIRQ_HISTORY`; `Events` NULL with `MaxEvents` 0 polls `Newest`. Works before `MsgIrqInitialize` and in every build that has the history ("The event history", below) |

There is no `QueueDpc`: deferred work is the client's own `KDPC`, as under
native Vista, where `IoConnectInterruptEx` queues no DPC for the driver
either. There is no machine-wide `Diag`: each copy of the library knows only
its own connections.

## The signature

Every image that compiles the implementation in carries one short ASCII
string, `MSI4NT_SIGNATURE`: `msi4nt <MSI4NT_VERSION> (c) 2026 Yeo Kheng
Meng`, so that the library's use and its version can be read from a
shipped binary. It is defined once per image (in the one file that
defines `MSI4NT_IMPLEMENTATION`), sits in read-only data, is never read
or printed at run time, costs no import, and the linker is told to keep
it; there is no macro to leave it out. It is part of the library's
notice: a driver keeps it, as it keeps the licence notice. `MSI4NT_VERSION`
is bumped in the header with every release, and the string follows it.

## The header's version and date

The header says which version it is and when it was last edited, in its
top comment (its "Version" and "Last edited" lines) and in macros that
a driver can test with `#if` or print:

| Macro | Meaning |
|---|---|
| `MSI4NT_VERSION_MAJOR`, `MSI4NT_VERSION_MINOR`, `MSI4NT_VERSION_PATCH` | the three numbers of the version |
| `MSI4NT_VERSION` | the integer the signature embeds: the major number (defined as `MSI4NT_VERSION_MAJOR`) |
| `MSI4NT_VERSION_STRING` | `"major.minor.patch"`, for example `"1.1.2"` |
| `MSI4NT_VERSION_NUM` | `major * 10000 + minor * 100 + patch`, for `#if` comparisons |
| `MSI4NT_DATE` | the day the header was last edited, `"yyyy-mm-dd"` (ISO 8601) |

Every change to the header updates the date and bumps the version, and
`test/host/check-header.ps1` holds the comment lines and the macros equal.
None of them adds code or an import; the signature is unchanged.

## What a client can set

Every choice a client can reasonably want to make is a parameter of a
call or a macro of the build, with a default and, where it is a number, a
range the call checks (`MSGIRQ_STATUS_INVALID_PARAMETER` outside it).
None is a constant a client would have to edit the header to change.

| Choice | Where | Default | Range, or what is checked |
|---|---|---|---|
| MSI or MSI-X | `MessageType` | `MSGIRQ_MESSAGE_ANY`: MSI when the device has it | the three values |
| How many messages | `MessagesWanted` | - (1 or more) | not 0; the fake-IRQ path grants one |
| The lock and IRQL the ISR runs under | `SpinLock`, `SynchronizeIrql` | the kernel's own lock, the line's IRQL | an IRQL below the line's is raised to it |
| Configuration access | `ConfigAccess` | the build's default route | required in a hosted build |
| Where the vector comes from | `LineInterrupt` and `MessageBased.Flags` | acceptable own line, then ISA | see "Pre-Vista interrupt route" below |
| Borrowing a line whose resource says shared | `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE` | shared lines go to ISA | the client's assertion, from a setting of its own that is off by default |
| Attach mode (reserved; unsupported in this release) | `MSGIRQ_CONNECT_FLAG_ATTACH` | off | `MSGIRQ_STATUS_UNSUPPORTED` when set |
| The native path on Vista and later | `MSI4NT_NO_NATIVE` | forward | build macro |
| Pool, kernel routines | `MSI4NT_LOADS_ON_9X` and `MSGIRQ_HOST`; `MSI4NT_POOL_TAG` | the kernel's, tag `'qIsM'` | build macros |
| Diagnostics | `MSI4NT_TRACE` | none | build macro |
| What happens when MSI cannot be proven off | `MsgIrqDisconnect`'s `Flags` | 0: the connection stays live | `MSGIRQ_DISCONNECT_QUARANTINE` at the final teardown |

### Pre-Vista interrupt route

1. Try the own line when it is device-exclusive or the driver supplies
   `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE` (0x2). For an absent or unacceptable
   line, or an own-line `NO_VECTORS` or `HAL_UNSUPPORTED` refusal that
   leaves no live connection, continue to ISA.
2. Use the driver's existing claim for this PCI function. Otherwise,
   automatically scan ISA IRQs 10, 11, 5, 7, 6, 3 and 4 and listen
   for quiet. Connect checks configuration access and the requested
   capability before starting an automatic claim, then waits for the
   claim to finish, including up to seven 500 ms quiet listens. Initialize
   with `MsgIrqInitializeForDriver` to supply the owner for an automatic
   claim. `MsgIrqInitialize` supplies no driver object.
3. With no usable IRQ or a refused HAL, the driver can connect INTx
   on a status in the fallback list. Follow the teardown rules if
   connect returned a live `Info`.

On `MSGIRQ_STATUS_CLAIM_KEPT`, fail the start, set
`DriverObject->DriverUnload` to NULL, and do not fall back to INTx.
On `MSGIRQ_STATUS_BRAKED`, disconnect any live connection on the claim
and release the claim before continuing without MSI.

`MSGIRQ_CONNECT_FLAG_ISA_LINE` (0x4) skips the own line and ignores
`LineInterrupt`. `MSGIRQ_CONNECT_FLAG_NO_ISA` (0x8) skips ISA, including
a claim the driver already holds. `NO_ISA` alone permits only a
device-exclusive own line. Combine `PIN_PRIVATE` with `NO_ISA` to try
only the asserted line. Combining `ISA_LINE` with
`PIN_PRIVATE`, `NO_ISA` or the reserved `ATTACH` flag returns
`MSGIRQ_STATUS_INVALID_PARAMETER`. On the native path, `ISA_LINE`
is unsupported.

For a preferred IRQ or ordered list, call `MsgIrqIsaClaim` first with
`MSGIRQ_ISA_FLAG_OVERRIDE` and set `CandidateCount` and `Candidates`.
The client calls `MsgIrqIsaRelease` for claims it made. The library
releases an automatic claim at safe disconnect or after a failed
connect that leaves no live `Info`. A claim held by a live or
quarantined connection stays reserved. A withdrawal that fails
leaves the claim kept for the boot. `MsgIrqIsaQuery` applies to both
automatic and explicit claim connections.

An `OK` disconnect consumes `Info` even if withdrawing an automatic
claim fails. After a connection known to have used an automatic ISA
claim, call `MsgIrqIsaRelease` with valid parameters for the same PCI
function. The connected route is visible in the snapshot (`Source` 2
and the corresponding `Irq`) or in `msgping`'s route line. In that case,
`INVALID_PARAMETER` confirms withdrawal. The same status is returned
for a function that never held a claim, including an own-line run
without a separate claim.
`CLAIM_KEPT` means the driver must keep its image loaded.
Unloading requires `MsgIrqUninitialize` to return `OK`.

### Explicit claim options

The options in `MSGIRQ_ISA_PARAMS` are available in every build
([design record 05](../contributing/design/05-extra-interrupt.md),
section 2.11):

| Choice | Field | Default (0) | Range |
|---|---|---|---|
| Which IRQs are tried, in what order | `CandidateCount`, `Candidates[16]` | the library's order: 10, 11, 5, 7, 6, 3, 4 (and ascending from `HighFirst` for the upper inputs) | at most 16, each an ISA IRQ (15 or below, not one of 0, 1, 2, 8, 9, 12-15) or, with `MSGIRQ_POOL_HIGH`, an input from 24 to 255; never 16-23; none twice; each in a pool the call chose. A list that is not empty is the whole list across both pools |
| IRQs the client rules out, whatever the order | `Exclude` (bit *n* for IRQ *n*) | none | bits 0-15 only |
| A forced IRQ (the user's own choice) | `Flags`: `MSGIRQ_ISA_FLAG_OVERRIDE`, with the candidates | off | lifts only the exclusion by a device's possible configuration |
| Exclusive only, or joinable and joining | `Flags`: `MSGIRQ_ISA_FLAG_SHARE` | exclusive only | - |
| With `MSGIRQ_ISA_FLAG_SHARE`: an IRQ of its own first, or the driver's fullest joinable claim with room first ([record 05](../contributing/design/05-extra-interrupt.md), section 2.12) | `Flags`: `MSGIRQ_ISA_FLAG_JOIN_FIRST` (`0x4`) | an IRQ of its own first | only with `MSGIRQ_ISA_FLAG_SHARE` (alone: `INVALID_PARAMETER`) |
| The most functions on one claim | `MaxMembers` | 2 | 2 to 16 |
| The listen on each candidate | `QuietMilliseconds` | 500 | 25 to 5000 |
| The stray-entry brake's threshold | `BrakeEntries` | 1000 | 16 to 1000000, or `MSGIRQ_ISA_BRAKE_OFF` |
| Which pools the claim may take its interrupt from | `Pools` | `MSGIRQ_POOL_ISA`: the ISA IRQs only | `MSGIRQ_POOL_ISA` (1), `MSGIRQ_POOL_HIGH` (2: IOAPIC inputs above 23 only) or both (3: the ISA IRQs first) |
| The upper inputs considered | `HighFirst`, `HighLast` | 24 to 255 | 24 <= first <= last <= 255, or both 0; only with `MSGIRQ_POOL_HIGH` |
| Which IOAPICs' upper inputs | `HighIoApics` (bit *n* for the *n*-th I/O APIC entry of the MADT) | all | bits for entries the MADT has (checked at the claim); only with `MSGIRQ_POOL_HIGH` |
| Upper inputs the client rules out | `HighExcludeCount`, `HighExclude[4]` (`First`, `Last`) | none | at most four ranges, each within 24-255 and not inverted; only with `MSGIRQ_POOL_HIGH` |
| How many different upper inputs the driver may have translated in one boot | `HighBudget` | 16 | 1 to 32; only with `MSGIRQ_POOL_HIGH` |
| Where the driver's charges are kept | `RegistryPath` (`const UNICODE_STRING *`) | none | required with `MSGIRQ_POOL_HIGH`, NULL without it: the path `DriverEntry` received (a copy the client keeps), read during the call only; its last component, the service name, must be 1 to 255 characters |

**The second pool** (record 05, section 2.9; off
unless the client sets `Pools`): the IOAPIC inputs above 23 that no
device of the system is declared to use, on any IOAPIC the firmware's
MADT lists. What a client needs to know of it:

- A claim there is **always exclusive** (never joinable, never joined,
  whatever `MSGIRQ_ISA_FLAG_SHARE` says) and its connection is latched.
  `Result.Irq` holds the input, so a value above 23 says which pool gave
  it; the connect, the brake, the release, the kept state and the
  quarantine are the ISA claim's.
- With both pools the order is fixed: an ISA IRQ of the function's own,
  then an upper input of its own, then (with the share flag) the join
  of an ISA claim.
- A forced input is `MSGIRQ_ISA_FLAG_OVERRIDE` with a candidate of 24 or
  above. A candidate outside the pools, the range, the IOAPIC choice or
  the exclusions of the same call is `MSGIRQ_STATUS_INVALID_PARAMETER`,
  never quietly honoured or dropped; so is a range, an IOAPIC choice or
  an exclusion in a call that did not choose the upper pool.
- `MSGIRQ_POOL_HIGH` alone on a machine that has no such input in the
  call's scope ends with `MSGIRQ_STATUS_NO_INPUTS` (14); it is never
  turned into an ISA claim.
- `MSGIRQ_ISA_RESULT` says which pools were scanned (`PoolsScanned`),
  the range and the IOAPICs used (`HighFirst`, `HighLast`,
  `HighIoApics`, `HighIoApicCount`), the highest input the HAL gave a
  vector for in this call (`HighEnd`), the last input translated and its
  detail (`HighLastInput`, `HighDetail`), and a reason per input
  (`HighReason[256]`, the ISA pool's reasons plus `MSGIRQ_ISA_BUDGET`,
  16), and the budget as used with what the call and the driver have
  been charged (`HighBudget`, `HighNew`, `HighSpent`, below).
- **A driver has at most `HighBudget` different upper inputs
  translated in one boot** (16 unless it sets 1 to 32), and the library
  uses no translation whose vector and IRQL do not agree, in either
  pool, at the claim or at a connect: on the HALs of record 05 a translation
  gives an input a vector for the rest of the boot, and translating some
  75 inputs damaged the IRQLs the HAL returned afterwards (record 05,
  section 2.9, "A translation allocates"). The charges are the
  driver's for the boot, not its image's: they are kept, written ahead
  of each new translation, in a volatile key of the driver's own,
  `\Registry\Machine\HARDWARE\msi4nt\<service>`, value `HighInputs`, so
  that neither an unload and a reload nor an uninstall and a reinstall
  of the driver in the same boot gives them back; beside the published
  state (below, "The published state"), the key is the one thing the
  library writes in the registry, and a driver reads and writes no
  other driver's. The result's `HighBudget`, `HighNew` (the
  inputs this call newly charged) and `HighSpent` (the driver's charges
  for the boot after it) are for the client's log; they are charges and
  can exceed the vectors the HAL actually gave. A client passes its
  `RegistryPath` and logs them; the rest explains the reason
  `MSGIRQ_ISA_BUDGET` (16), `MSGIRQ_STATUS_UNSUPPORTED` with
  `HighDetail` a status (the record could not be opened, read or
  written), and `MSGIRQ_STATUS_HAL_UNSUPPORTED` from a claim, or from a
  connect with `MSGIRQ_CONNECT_FLAG_ISA_LINE`, on an APIC-mode HAL: the
  HAL's answer for the claim's interrupt is no longer the one the claim
  was made with, or its vector and IRQL do not agree. The client then
  releases the claim; nothing was written to its device.
- **Structure versions.** `MSGIRQ_ISA_PARAMS` and `MSGIRQ_ISA_RESULT`
  grew at their ends for this pool, and each is judged by its own
  `Size`, which must be exactly the earlier size
  (`MSGIRQ_ISA_PARAMS_V1_SIZE`, `MSGIRQ_ISA_RESULT_V1_SIZE`) or the
  present size or more; **any size between is
  `MSGIRQ_STATUS_INVALID_PARAMETER`**, with the result untouched, and is
  never read as the earlier layout, so a request for the upper pool is
  never turned into an ISA claim by a size. Options of the earlier size
  are an earlier client's: the new fields are taken as zero, so the
  claim is for the ISA IRQs only. A result of the earlier size receives
  the fields it had before and nothing past them, whatever the options
  asked for (a claim on an upper input still puts the input in `Irq`).
  A client sets `Size` to `sizeof` the structure it filled in. A client compiled against the
  earlier header runs unchanged, and one recompiled against this one
  and leaving the new fields zero behaves as before. **A client zeroes
  the whole `MSGIRQ_ISA_PARAMS` before it fills it in**: a field it
  never set would otherwise be read as a pool, a range or an
  exclusion once the client is recompiled with `Size` the present
  size.
- What the pool cannot prove, and what bounds the damage, is record 05,
  section 2.9, "What is not proven": an input fed by something no
  device declares, a device the firmware hides from this Windows but
  leaves enabled, and a PCI interrupt the firmware routes to an input
  above 23 (record 05, section 3.5: a device
  plugged into a slot routed so, or given its driver, after the claim is not
  started, problem code 12, until the restart, when it gets the input
  and the claim goes elsewhere). It is for machines whose inputs a bench reading has looked
  at (record 05, section 8).
- **On XP x64 an edge on a claimed upper input reaches no routine**:
  the listen and the brake do not act there, so a firing input is not
  rejected and a stray source is neither counted nor stopped; the cause
  is not known (record 05, sections 2.9 and 3.5). The
  library does not refuse the pool there; whether to offer it on XP x64
  is the client's decision.

**Deliberately fixed**, with the reason for each in record 05, section
2.11: the order of the sources within one claim (an ISA IRQ of the
function's own, then, if that pool is chosen, an upper input of its own,
then a join); that a claim on an upper input is exclusive; that a driver's
budget of upper translations has a bound (32), lasts the boot and is
charged across its loads and installs; that no translation whose vector
and IRQL do not agree is used, and that a claim's line is translated
again at every connect; one flag
for "may be joined" and "may join"; the IRQs
never claimed and the picker's exclusions (the SCI, an override, a level
bit, a configured IRQ, a routed PIRQ); that the listen is made; the
brake's lower bound and that a trip is final; the form of the claim's
report to the system, which every version of the header keeps the same
([implementation invariants](../contributing/implementation-invariants.md));
the system-thread requirement of the claim and the release; the target
processor (the lowest of the line's affinity); and one message per
function before Vista. Also fixed, as record 01 explains: the exclusive
connect of a borrowed line, the drain before a disconnect, and that the
library never connects INTx and never re-arms by itself.

## The published state

On NT 3.1 to 4.0 (class 4 under any eligible WDM layer, or the classic
build) and on 2000 and later, unless `MSI4NT_NO_PUBLISH`, the library
writes, with no code in the client, what each of its
five calls did to a function: `MsgIrqConnect`, `MsgIrqDisconnect`,
`MsgIrqReArm`, `MsgIrqIsaClaim` and `MsgIrqIsaRelease` each leave one
200-byte `Snapshot` (version 1) under
`HKLM\HARDWARE\msi4nt-state\<copy>\<bus>_<dev>_<func>`, a volatile key
gone at the restart, for a driver writer to read with MSI4NT Monitor or
`reg query` ([design record 07](../contributing/design/07-published-state.md)
has the layout and what each call changes). It is diagnostic and
best-effort: nothing in the library reads it back, a failed write never
changes a call's result, and the counts of the client's routine calls
(`Calls`, `NotMine`) are as of the last call, not live. When the
copy's table of 32 functions is full of live ones, a further function's
snapshots are still written but marked incomplete (`Flags` bit 0); once
that has happened, or an entry has been reused for another function,
every entry the copy takes is marked so too, since it may belong to a
function whose history was lost: a reader shows them as such. A client
compiled with a header predating publication publishes nothing,
and a reader shows no published state for it. **Cost**: one increment
per interrupt in the trampoline and a second when the client's routine
returns `FALSE` (plain stores at the line's IRQL, no lock, no call), a
table of 32 entries (about 6.9 KB) in the copy's global block, and at
each of the five calls, at `PASSIVE_LEVEL` and under a lock of its own,
three volatile keys created or opened and one value written. A hosted
build resolves the registry routines and publishes nothing without
them ([record 03](../contributing/design/03-hosted-builds.md), section
2). The earlier exclusion of class 4 and the classic build is superseded
by the owner's decision of 2026-11-27. Before 2000, registry and thread
handles omit `OBJ_KERNEL_HANDLE`; each is opened and closed within the
same library call. Publication on NT 3.1, 3.5, 3.51 and 4.0 still needs
guest readings under rdc-winwdm and with the classic build alone. System 0
(98/ME or a refused WDM layer) publishes nothing.

## The event history

Each copy of the library (one image's) also keeps, with no code in the
client, the recent events in order, in a ring of
`MSI4NT_HISTORY_EVENTS` 32-byte records in its own global block that it
fills at any IRQL ([design record 08](../contributing/design/08-event-history.md)
is the owner: the kinds and their arguments are its section 3): the
copy's start and its end, each claim with the reason for every IRQ not taken, each
connect with its vector, IRQL and the agreement checks it passed, each
refusal with its status and detail, disconnects, quarantines, re-arms,
a claim kept for the boot, the brake tripping, the client's routine
answering "not mine" and entries the library answered without calling
it. A client reads it with `MsgIrqReadHistory`:

```c
typedef struct _MSGIRQ_EVENT {
    ULONG Sequence;                     /* 1, 2, ...; a fold takes a new one; 0: none */
    ULONG TimeLow, TimeHigh;            /* in MSGIRQ_HISTORY.TimeUnit (NT: 100 ns of interrupt time) */
    USHORT Kind;                        /* MSGIRQ_EVENT_* in bits 0-7 (MSGIRQ_EVENT_KIND());
                                           MSGIRQ_EVENT_COPY: the copy's own event, no function */
    USHORT Location;                    /* bus << 8 | dev << 3 | func */
    ULONG Arg[4];                       /* as the kind says (record 08, section 3) */
} MSGIRQ_EVENT;                         /* 32 bytes, x86 and amd64 */

typedef struct _MSGIRQ_HISTORY {
    ULONG Size;                         /* sizeof(MSGIRQ_HISTORY), set by the caller */
    ULONG Capacity, Newest, Count;      /* the ring's records; the newest Sequence; records copied */
    ULONG Skipped;                      /* records after After the ring overwrote (at most) */
    ULONG TimeUnit;                     /* MSGIRQ_TIME_NONE, MSGIRQ_TIME_CYCLES, else ns per unit */
    ULONG Overwritten, Written;         /* the ring's totals since the copy started */
} MSGIRQ_HISTORY;                       /* 32 bytes */
```

A caller that passes the last `Sequence` it copied as `After` next time
misses nothing the ring still holds, as long as it reads at least once
every 2^29 events (record 08, section 2: sequence numbers are compared
modulo 2^32). Re-arms and refusals that repeat
the newest record are folded into it (`Arg0` bits 16-31 count the
repeats). On NT 3.1 to 4.0 and 2000 and later, in a build that publishes,
the same
history is copied into the volatile key of the published state, as one
`History` value of the copy's key (`HKLM\HARDWARE\msi4nt-state\<copy>`),
at the copy's calm points: `MsgIrqInitialize`, `MsgIrqUninitialize`
(the copy's last), the five calls above, the
two queries, `MsgIrqReadHistory` and any call refused at
`PASSIVE_LEVEL`; those last never wait for the lock the copy-out takes,
so it is best effort. Events noted at interrupt time reach the registry
at the next calm point that copies out (a write that fails is tried
again at the following one), and nothing of it survives a restart.
**Cost**: two 2 KB buffers in the copy's global block at the default
(the ring; the registry copy's staging, only in a build that
publishes), a raise to `HIGH_LEVEL` and one 32-byte copy per event, and
at a calm point with new events two volatile keys opened and one value
written. The x86 default build imports `KeQueryInterruptTime`; a hosted
x86 build resolves it (optional: no time stamps without it); the classic
build has no time stamps. **A client changes nothing**: the history is
on by default and needs no call.

## Status codes

| Value | Code | Meaning |
|---|---|---|
| 0 | `MSGIRQ_STATUS_OK` | success |
| 1 | `MSGIRQ_STATUS_VERSION` | `Params.Version` is not one this header knows; no other field was read |
| 2 | `MSGIRQ_STATUS_NO_MSI_CAP` | the device has no capability of the requested type, or its MSI-X table cannot be mapped (no memory BAR, past the BAR's reach, or at an address this Windows cannot map: on x86 without PAE above 4 GB, otherwise above what its page tables hold), or on Vista+ PnP allocated no message interrupts |
| 3 | `MSGIRQ_STATUS_HAL_UNSUPPORTED` | Windows 2000 or XP is running a PIC-mode HAL, the HAL mode could not be determined, the local APIC is in x2APIC mode, or the line's vector fails the active HAL route's checks. An eligible Standard PC HAL on NT 3.1 to 4.0 can take the PIC-mode path. Since 2026-11-22 (decided by the owner that day; [design record 01](../contributing/design/01-fake-irq.md), sections 1 and 6, holds the answers): also a line whose vector and IRQL do not agree, a client's own line as a claimed one ([design record 01](../contributing/design/01-fake-irq.md), section 1), and from `MsgIrqReArm` a route that no longer holds (section 6), in PIC mode also a local APIC that is off or has changed |
| 4 | `MSGIRQ_STATUS_NO_VECTORS` | no vector could be connected on the routes allowed by the flags |
| 5 | `MSGIRQ_STATUS_UNSUPPORTED` | the call has no meaning here: no PDO on Vista+, Windows 98/ME, NT 3.1 to 4.0 under a WDM layer that fails the standard-name checks, Vista+ in a build without the native path, or a routine a hosted build could not resolve ([design record 03](../contributing/design/03-hosted-builds.md), section 4) |
| 6 | `MSGIRQ_STATUS_IN_USE` | the function is owned: another connection has its MSI or MSI-X enabled (so the device will not assert INTx), or this driver's copy holds any live connection on it, in either mode and whatever the Enable bit says. The library has changed nothing and the client must not fall back: this is a configuration error. From `MsgIrqUninitialize`: the copy still holds a connection or a claim, or has quarantined one, and stays initialised |
| 7 | `MSGIRQ_STATUS_NOT_INITIALIZED` | the library copy is uninitialized |
| 8 | `MSGIRQ_STATUS_NO_MEMORY` | non-paged pool for `Info`, or a mapping (`MmMapIoSpace`), could not be obtained; for an ISA claim also ACPI tables at an address this Windows cannot map (see `NO_MSI_CAP`), when there is no usable RSDT |
| 9 | `MSGIRQ_STATUS_INVALID_PARAMETER` | a null routine or `Info`, `MessagesWanted` of 0, an unknown `MessageType`, a PCI location out of range, a flag combination the call does not take, or (hosted build) a missing `MSGIRQ_HOST`, required routine or `ConfigAccess` |
| 10 | `MSGIRQ_STATUS_CONFIG_ACCESS` | configuration space could not be read or written for the function; also a disconnect whose drain was not acknowledged from the connection's processor (record 01, section 11.4): the connection stays live |
| 15 | `MSGIRQ_STATUS_NO_THREAD` | the library's thread for the processor-bound work could not be created by `MsgIrqInitialize`: the fake-IRQ path is unavailable for this start of the copy, and every otherwise valid connect and claim returns this before anything is read or written. Never a fallback to the caller's thread. It is also the status of a connect whose request did not reach its processor: in the classic build, and on class 4 (an x86 WDM build under a WDM layer passing the standard-name checks), the thread binds itself and checks that it arrived, and when it is not on the target processor after its bounded wait the LAPIC-ID read is not made and the connect fails with this status before any device write ([design record 01](../contributing/design/01-fake-irq.md), section 7.5; [design record 12](../contributing/design/12-hosted-older-nt.md), section 3.2; in every other build the kernel's routine guarantees the arrival). The client may fall back to INTx as for the other statuses of this kind, or try again. `#ifdef MSGIRQ_STATUS_NO_THREAD` identifies a header with this contract (a `MSI4NT_CALLER_AFFINITY` build defines it and never returns it) |

Once released, a value is never renumbered or reused. Value 11 is reserved
and never returned. Values 12, 13 and 14
are `MSGIRQ_STATUS_CLAIM_KEPT`, `MSGIRQ_STATUS_BRAKED` and
`MSGIRQ_STATUS_NO_INPUTS` for the claimed route
([design record 05](../contributing/design/05-extra-interrupt.md),
section 2.1). Value 15 is `MSGIRQ_STATUS_NO_THREAD` (2026-11-17).

## Rules for clients

- **Initialize once before any other library call.** Call
  `MsgIrqInitializeForDriver(Host, DriverObject)` to enable automatic ISA
  claims. Use `MsgIrqInitialize(Host)` if the driver only borrows its own
  line or makes its own claims. Initialize from the driver's start in the
  System process under WDMHOST, or from `DriverEntry` for a driver that
  targets native Windows only. Pass the client's `MSGIRQ_HOST` table in a
  hosted build. Other builds may pass NULL for `Host`.
- **Require `MsgIrqUninitialize` to return `OK` before the image goes**:
  last in `DriverUnload`, after every connection has been ended by a
  disconnect that returned `OK` and every claim released, and in a
  `DriverEntry` that fails after initialization succeeded (Windows
  calls no `DriverUnload` for it). On an APIC-mode HAL before Vista, and
  on the PIC-mode path, it ends the library's thread, waits for it, and
  unmaps the local APIC page the copy mapped at its start. **That thread
  runs code of the
  client's image: an image that goes without the call crashes the
  system.** Wherever the copy's start mapped the page and started the
  thread, a PIC-mode HAL whose vectors the build then refuses at the
  connect included, it gives them back the same way; only a copy whose
  start refused (no local APIC, or one disabled or not answering) has
  nothing to give back. It succeeds either way, so the client calls it
  without asking the mode. `MSGIRQ_STATUS_IN_USE` means the copy still holds
  something and nothing was changed: a connection or a claim the client
  has not ended (end it and call again), or one the library keeps for
  the boot (a quarantine, a kept claim), in which case the client has set
  its `DriverUnload` to NULL already, the image stays, and the copy stays
  initialised with it. **The client guarantees that no other call of the
  library is running or can start** while it runs and after it has
  returned `OK`, until the next initialization. `DriverUnload` and a
  failing `DriverEntry` give that for the dispatch routines, and the
  client stops its own threads, work items, timers and DPCs that call
  the library first, as it must before its image goes. The library does
  not enforce it ([design record 01](../contributing/design/01-fake-irq.md),
  section 10). After `OK` the copy is as before its first start and may
  be initialized again.
- **Calling context.** `MsgIrqConnect`, `MsgIrqReArm`,
  `MsgIrqDisconnect` and `MsgIrqUninitialize` run at `PASSIVE_LEVEL`
  and block, and `PASSIVE_LEVEL` is not the whole rule
  ([design record 01](../contributing/design/01-fake-irq.md), section
  11.1). They are made in a thread context where waiting is allowed
  (`DriverEntry`, `DriverUnload`, a PnP or power dispatch at
  `PASSIVE_LEVEL`, a system worker, a thread of the client's own), not
  an arbitrary one; never from within another call of the same copy (a
  routine of the client's that the library called, a kernel APC of the
  client's on the calling thread: the library's lock is not recursive);
  and holding no lock of the client's that raises the IRQL, or that its
  interrupt routine, its configuration access, a callback or a
  concurrent teardown of the device also takes.
  **The calling thread's affinity** (owner, 2026-11-17). In the default
  build the library does its processor-bound work, and has the kernel
  connect and disconnect its interrupt object, on a thread of its own,
  at every place where the fake-IRQ path makes those two kernel calls
  (the exclusive connect, the disconnect of a release and of a connect
  refused at the IDT confirmation, the connect and the disconnect of
  the claim's listen).
  *What a client of the default build may rely on*, on the fake-IRQ
  path and keeping the rules of the calling context above: these
  library operations preserve the calling thread's existing affinity
  override. A caller may be bound to a processor, and is bound to it
  still when the call returns.
  *What a client may not assume*: that Windows' own calls
  (`IoConnectInterrupt`, `IoDisconnectInterrupt`, made by the client
  itself) preserve a thread's affinity; that a thread that is not
  bound returns from a call on the processor it entered on; that the
  client's own callbacks (the routines of the client's that the
  library calls) preserve it; or that the native path on Vista and
  later, or a `MSI4NT_CALLER_AFFINITY` build, inherits the guarantee.
  **In a
  `MSI4NT_CALLER_AFFINITY` build** the library binds the calling thread
  to one CPU and then reverts it to its user affinity, and makes the
  kernel's connect and disconnect on the calling thread as well: there
  `MsgIrqConnect`, `MsgIrqReArm` and `MsgIrqDisconnect`, **and
  `MsgIrqIsaClaim` when it makes its listen connect and disconnect**,
  are made on a thread on which no system-affinity override is in
  force, from the client or from anyone before it, and none is relied
  on afterwards; `DriverEntry`, a PnP dispatch and a work item are the
  usual such contexts, and being one of them does not by itself prove
  it. *The observation*
  ([design record 01](../contributing/design/01-fake-irq.md), section
  11.10; Windows 2000, XP and XP x64 in an emulator, two processors):
  a thread bound to a processor with `KeSetSystemAffinityThread` was
  no longer bound after `IoConnectInterrupt` or
  `IoDisconnectInterrupt` on it. *The limitation*: in this build each
  of those four calls can discard a caller's system-affinity override,
  the claim through its listen alone, and the library does not keep or
  restore it (owner, 2026-11-17: a documented limitation of the
  option).
  The attach-mode exceptions are `MsgIrqArm` and `MsgIrqDisarm`, below. A
  miniport's crash-dump or hibernation instance calls none of these: it
  runs above `PASSIVE_LEVEL` and leaves the device as the port driver
  configures it for that path (roadmap Q12).
- The ISR runs at `Info->UnifiedIrql` and must not block; real work is
  deferred through the client's own DPC. `UnifiedIrql` is the highest IRQL
  among the connection's messages, or the client's `SynchronizeIrql` when
  that is higher; on the fake-IRQ path, with one message, it is the line's
  DIRQL unless the client raised it. A client sharing its `SpinLock` with
  another interrupt object of its own gives both the same `SynchronizeIrql`,
  so that the lock is always taken at one IRQL.
- **One connection per PCI function.** A second connect on a function that
  already has MSI or MSI-X enabled, or on which this driver's copy of the
  library holds any live connection (connect mode or attach mode, armed or
  not), returns `MSGIRQ_STATUS_IN_USE`. A
  client wanting several MSI-X messages asks for them in one connection.
- **Design for one message.** Before Vista the fake-IRQ path grants one
  message whatever `MessagesWanted` says; with MSI-X that is table entry 0,
  the rest masked. A multi-queue device routes every queue to entry 0 and
  demultiplexes in its ISR, as on INTx. A client that services
  `MessageCount` messages generically needs no change when more are
  granted (Vista and later).
- **Attach mode** (`MSGIRQ_CONNECT_FLAG_ATTACH`; reserved, unsupported in
  this release: this rule and every attach-mode clause of the rules
  around it are the provisional design, outside the supported contract)
  is for a client that does
  not own its interrupt object: a miniport whose port driver connected the
  line. The library prepares the device at passive level, the client arms
  it (`MsgIrqArm`) once the port driver has connected, disarms
  (`MsgIrqDisarm`) before the port driver disconnects or the device leaves
  D0, and releases with `MsgIrqDisconnect`. The message arrives through the
  port driver's ISR and the miniport's callback. The client passes no
  `MessageServiceRoutine`, `SpinLock` or `SynchronizeIrql`, gets a NULL
  `InterruptObject` and a zero `UnifiedIrql`, and synchronises through its
  port driver. The pin must be private in fact: attach mode accepts only
  `CmResourceShareDeviceExclusive` (or a proof roadmap Q11 may admit),
  since on a shared level-sensitive vector a coalesced foreign interrupt
  would end the dispatch chain before the port driver's ISR
  ([design record 01](../contributing/design/01-fake-irq.md), section 2a).
- `MessageType` chooses the mechanism and `MessagesWanted` the count.
  `MSGIRQ_MESSAGE_ANY` takes MSI when the device has it, else MSI-X: one
  message needs nothing outside configuration space
  ([design record 04](../contributing/design/04-msi-programming.md)).
- **`MessageCount` is authoritative.** On the fake-IRQ path a connect grants
  up to `MessagesWanted`, reports the number in `MessageCount`, and fails
  only when it can grant none; in practice the grant is one message per
  device ([design record 01](../contributing/design/01-fake-irq.md)). On
  Vista and later the count is whatever PnP allocated, which can exceed
  `MessagesWanted` (below). Either way the client services the
  `MessageCount` messages it got.
- **Only a private pin is borrowed.** On 2000/XP a PCI line is normally
  marked shared. Pass `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE` only when the
  driver can assert that the line is private. Otherwise connect tries
  ISA for a shared line, as described in "Pre-Vista interrupt route".
- **Synchronising with the ISR.** Each message entry carries
  `InterruptObject`: on the fake-IRQ path the `KINTERRUPT` of the borrowed
  line or claimed IRQ, on Vista and later the native one. The client passes it to
  `KeSynchronizeExecution` to run code under the ISR's spin lock and IRQL.
  With several messages (Vista and later) that excludes only **that**
  message's ISR unless the client supplied a common `SpinLock`, in which
  case every message's ISR and every `KeSynchronizeExecution` on any entry
  take the same lock at `SynchronizeIrql`. A client that shares device
  state between messages, or with another interrupt object of its own,
  supplies the lock. The fake-IRQ path honours both fields the same way:
  the library passes the client's `SpinLock` (or NULL) and the larger of
  `SynchronizeIrql` and the line's IRQL to `IoConnectInterrupt`, so one lock
  can cover this connection and another interrupt the driver owns. The lock
  is the client's: initialised before the connect and kept, with the ISR's
  context and everything the ISR touches, until the disconnect that
  consumes `Info` has returned - except after a quarantine, which keeps the
  interrupt object connected with that lock for the rest of the boot, so a
  client that passed a `SpinLock` and quarantines never frees the lock's
  storage (it lives in a block the client then never releases); passing
  NULL avoids the obligation, since the kernel's own lock lives in the
  interrupt object. `InterruptObject` is valid from the call
  that returned `Info` - a successful connect, or a failed one that
  returned a live connection with `MSGIRQ_STATUS_CONFIG_ACCESS` - until the
  client starts the disconnect that consumes `Info`; the client stops using
  it before that call, as it would before `IoDisconnectInterrupt`. A
  disconnect that returns `MSGIRQ_STATUS_CONFIG_ACCESS` ends nothing, so
  the ISR can still run and all of these stay valid.
- **The client serialises `MsgIrqConnect`, `MsgIrqArm`, `MsgIrqDisarm`,
  `MsgIrqReArm` and `MsgIrqDisconnect`** on one connection with each other;
  the library serialises only its own connects and disconnects against each
  other. The ISR and `KeSynchronizeExecution` may run concurrently with a
  re-arm, but the device's causes are masked while it runs. Attach-mode
  states: released, prepared (after connect or disarm), armed; disconnect
  is valid from either of the last two and consumes `Info`.
- **Device interrupt sources are quiet when the connection changes.** The
  client enables its device's interrupt causes only after a connect
  succeeds, masks them before `MsgIrqDisconnect`, and keeps them masked until
  its INTx fallback, if any, is connected. The exceptions are a
  disconnect with `MSGIRQ_DISCONNECT_ABSENT_ONLY` at a reported removal,
  which writes nothing unless the function is proven gone (below, "Surprise
  removal"), and the `MSGIRQ_DISCONNECT_QUARANTINE` that may follow it,
  which writes nothing to the function either and stops the calls to the
  client's ISR before it returns. In attach mode the readiness
  point is a successful `MsgIrqArm`, not the prepare: causes stay masked
  from before the prepare through Arm, and are masked again before every
  `MsgIrqDisarm` and `MsgIrqReArm`.
- **For the own-line route the client supplies its line** in `LineInterrupt`: the vector, IRQL,
  affinity and mode it would connect INTx with. A WDM client copies them
  from the translated `CmResourceTypeInterrupt` descriptor it receives with
  `IRP_MN_START_DEVICE` (`u.Interrupt.Vector`, `.Level`, `.Affinity`, and
  `Flags` for the mode); a classic NT client takes them from its own
  `HalGetInterruptVector` call. Leave it zero when there is no line. A
  line is unnecessary for the claim route.
- **In connect mode the client must not hold an INTx connection** on the
  line while it asks for MSI: it connects INTx only as the fallback after a
  failed connect, and never has MSI and INTx enabled at once. In attach
  mode the port driver's line connection is the prerequisite for `MsgIrqArm`
  and must last for the whole armed lifetime (prepare may precede it and
  release may follow it); what is never true in either mode is MSI and INTx
  *enabled* at once, which the arm and disarm writes guarantee.
- **Which failures permit INTx fallback.** The library does every check,
  allocation and mapping before its first write to the device, so these
  statuses establish that this copy of the library has not written the
  device, so it is as the client handed it over, MSI disabled, and the
  client connects INTx: `VERSION`,
  `INVALID_PARAMETER`, `NOT_INITIALIZED`, `HAL_UNSUPPORTED`, `NO_MSI_CAP`,
  `UNSUPPORTED`, `NO_VECTORS`, `NO_MEMORY` and `NO_THREAD`. Two statuses do not:
  `IN_USE`, where the function is owned (another connection has its MSI
  enabled, so INTx would never fire, or this driver's own copy already holds
  a live connection on it), and `CONFIG_ACCESS`, where the library cannot say what state
  the capability is in (a read failed before any write, or a roll-back
  write failed after one). After either the client fails its start. On
  Vista and later a failed native connect has no INTx to fall back to when
  PnP allocated message interrupts (below).
- **Surprise removal.** On a surprise removal the client calls
  `MsgIrqDisconnect(Info, MSGIRQ_DISCONNECT_ABSENT_OK)` first: it succeeds
  when MSI disables, and when the function is proven absent (owner,
  2026-11-10). A surprise removal alone does not prove absence, since
  Windows also sends one for a device still present, and neither does a
  single read of `FFFFh`; the proof is the library's own repeated reads.
  On `MSGIRQ_STATUS_CONFIG_ACCESS` the function is present, or not proven
  absent, and its MSI not proven off: the client clears its Bus Master
  Enable and quarantines the connection (`MSGIRQ_DISCONNECT_QUARANTINE`),
  still in the surprise-removal handler ([integration](integration.md)).
  The absence proof needs a configuration route that completes a read of
  a removed function with all ones; a route that fails the read instead
  (an IRP the bus driver refuses for a removed PDO, say) proves nothing,
  and such a function is quarantined. On 2000, XP and XP x64 the WDM
  default route completes such a read with all ones while the surprise
  removal is being handled, and fails it at the removal that follows
  (measured in QEMU, 2026-11-21; [design record
  01](../contributing/design/01-fake-irq.md), section 2): the disconnect
  belongs in the surprise-removal handler. A client's `ConfigAccess` read must
  therefore always reach the bus: one that answers all ones by itself for
  a device it believes removed would turn its belief into the proof.
  A client that cannot mask its causes at that point (its removal path
  cannot reach the device's registers, or the function has no Interrupt
  Disable bit and clearing its Enable would hand a pending cause to a
  shared INTx line) passes `MSGIRQ_DISCONNECT_ABSENT_ONLY` instead (owner,
  2026-11-13): proven absent, the connection is released as with
  `ABSENT_OK`; otherwise the call writes nothing to the function and
  returns `MSGIRQ_STATUS_CONFIG_ACCESS` with the connection live, and the
  client retries or, at its final teardown, quarantines (which writes
  nothing either) and keeps its image loaded. Not with `ABSENT_OK` or
  `QUARANTINE`; on a native connection (Vista and later) it is refused
  with `MSGIRQ_STATUS_UNSUPPORTED`, `Info` still valid
  ([design record 01](../contributing/design/01-fake-irq.md), section 2).
- **The function is in D0 for a connect and a re-arm of MSI-X.** The
  library touches the MSI-X table only with Memory Space Enable set and
  the PCI power management capability's PowerState at D0, read at each
  arm, re-arm and disarm (a function without the capability counts as
  D0). Out of D0, or with that state unreadable, a connect or a re-arm of
  an MSI-X connection returns `MSGIRQ_STATUS_CONFIG_ACCESS` before any
  write (a re-arm is then not disarmed: the function is as it was, so the
  client keeps its causes masked and re-arms after D0), and a disconnect
  still disables MSI-X through configuration space but leaves out the
  table's tidiness write (which it otherwise makes whenever Memory Space
  Enable is set). A client that turns Memory Space Enable off before a
  disconnect out of D0 may keep doing so; the table no longer needs it.
  The client does not change the function's
  power state while one of these calls runs
  ([design record 04](../contributing/design/04-msi-programming.md),
  section 7).
- **A disconnect that returns `CONFIG_ACCESS` keeps the connection,
  whatever the reason.** Since 2026-11-17 there is a second reason
  beside an unconfirmed disable: the disable was confirmed, but the
  drain was not acknowledged from the connection's processor
  ([design record 01](../contributing/design/01-fake-irq.md), section
  11.4; not in a `MSI4NT_CALLER_AFFINITY` build). Nothing is
  disconnected or freed then, `Info` stays valid, a claim stays held,
  and `MsgIrqUninitialize` returns `IN_USE` until a disconnect
  succeeds; a connect that fails after its first write can return a
  live `Info` for the same reason. The client's remedy is the same in
  both cases, below.
- **A failure that may leave MSI enabled keeps the connection.** A
  disconnect that cannot confirm the disable returns
  `MSGIRQ_STATUS_CONFIG_ACCESS` and leaves the connection live, and so does
  a connect that fails after its first device write without confirming the
  disable - that connect returns `Info` with the status. The client keeps
  its causes masked, never connects INTx, and ends the connection with
  `MsgIrqDisconnect`: again later (with `MSGIRQ_DISCONNECT_ABSENT_OK` at
  removal), and at its final teardown with `MSGIRQ_DISCONNECT_QUARANTINE`
  when the function is present (D3 or a cleared Bus Master Enable silences
  it only for now, not under a later owner)
  ([design record 01](../contributing/design/01-fake-irq.md), section 2).
- **Interrupt Disable stays set after a disconnect** (owner, 2026-11-10).
  The library sets the command register's Interrupt Disable bit before it
  enables MSI and does not clear it at teardown, so a released function
  that implements the bit asserts no INTx (one without it relies on the
  client's masked causes, as at every disconnect). A client that connects INTx after a successful
  disconnect (a re-start with a fallback, say) clears the bit itself first,
  with its causes masked, through its own configuration access. A connect
  that fails before its first device write leaves the bit as it was.
- Clients supply `Bus/Dev/Func`. WDM clients get them from
  `IoGetDeviceProperty(DevicePropertyBusNumber / DevicePropertyAddress)`
  (address: device in the high word, function in the low word); classic NT
  clients from their own PCI scan. The library reaches configuration space
  through the client's `ConfigAccess` when given, else by the build's
  default route ([design record 01](../contributing/design/01-fake-irq.md),
  section 5).
- **A client that wants no fallback** refuses on every status other than
  `MSGIRQ_STATUS_OK`. The statuses are distinct, so it can still report
  why: `HAL_UNSUPPORTED` and `UNSUPPORTED` are the system, `NO_MSI_CAP` the
  device, `NO_VECTORS` the line, and the rest as in the table above.

- **Connect and re-arm only in D0, with the function's decoding on.** An
  MSI-X table is device memory, reachable only then; a function with Memory
  Space Enable clear is refused for MSI-X
  ([design record 04](../contributing/design/04-msi-programming.md),
  section 3).
- **Call `MsgIrqReArm` after the device returns to D0.** It is cheap and
  idempotent, and it is the only re-arm: the library never re-arms by
  itself.
- A fix to the library reaches a driver only when that driver is rebuilt
  with the new header.

## Vista and later: native forwarding

There is nothing to install on Vista and later, which deliver MSI natively.
A build with `MSI4NT_NO_NATIVE` reports `MSGIRQ_MODE_NONE` on Vista and
later and returns `MSGIRQ_STATUS_UNSUPPORTED` from every connect there: it
never takes the fake-IRQ path on a system that owns MSI itself
([design record 03](../contributing/design/03-hosted-builds.md), section 4).
In a WDM build without `MSI4NT_NO_NATIVE`:

- `MsgIrqInitialize` uses `IoIsWdmVersionAvailable(6, 0)` to identify the
  native path after `PsGetVersion` reports major 5 or higher. It reports
  `MSGIRQ_MODE_NATIVE` when it resolves both `IoConnectInterruptEx` and
  `IoDisconnectInterruptEx` at run time through the image's resolver.
- `MsgIrqConnect` calls `IoConnectInterruptEx` with `Version =
  CONNECT_MESSAGE_BASED` (the same on Vista and 7), the client's
  `PhysicalDeviceObject`, routine and context, `FloatingSave`, the
  client's `SpinLock` and `SynchronizeIrql`, and **no** fallback routine,
  so Windows never connects a line interrupt on the client's behalf: INTx
  fallback stays the client's. No PDO returns `MSGIRQ_STATUS_UNSUPPORTED`.
- **Type and count on Vista+.** The PnP manager allocates message
  interrupts before `IRP_MN_START_DEVICE`, from the device's capability and
  its INF (`MSISupported`, optional `MessageNumberLimit`); the native connect
  only connects what was allocated, and has no count parameter. So on Vista+
  neither `MessagesWanted` nor `MessageType` is enforced at connect time.
  The allocation is shaped beforehand: by the INF's optional
  `MessageNumberLimit`, or by the client editing its interrupt requirements
  in `IRP_MN_FILTER_RESOURCE_REQUIREMENTS`. `MessageCount` reports what was
  granted - possibly more than `MessagesWanted`. If no message interrupts
  were allocated the connect returns `MSGIRQ_STATUS_NO_MSI_CAP` and the
  client uses INTx.
- **Result and lifetime.** The library allocates the `MSGIRQ_MESSAGE_INFO`
  it returns from non-paged pool and fills each entry from the native
  `IO_INTERRUPT_MESSAGE_INFO_ENTRY`: `Vector`, `Irql`, `MessageData`, the low
  32 bits of `MessageAddress`, `TargetProcessorSet` as the `Affinity`, and
  the native `InterruptObject` unchanged; `UnifiedIrql` and `MessageCount`
  are copied from the native `IO_INTERRUPT_MESSAGE_INFO`. Hidden behind the public structure
  it keeps the native connection context and the `Version` it connected
  with, which `IoDisconnectInterruptEx` needs. `MsgIrqDisconnect`
  disconnects with them, frees the allocation and returns
  `MSGIRQ_STATUS_OK`: the native call has no result, and the capability is
  Windows's to disable.
- **Failure and fallback on Vista+.** The translated resources a client
  receives are either message descriptors (`CM_RESOURCE_INTERRUPT_MESSAGE`
  in `Flags`) or one line descriptor, never both. When they are message
  descriptors and the native connect fails, there is no line to connect:
  the client fails `IRP_MN_START_DEVICE`, or shapes its requirements in
  `IRP_MN_FILTER_RESOURCE_REQUIREMENTS` beforehand so that a line is
  assigned. Only a client that received a line descriptor (no `MSISupported`
  in its INF, or none allocated) falls back to INTx with it.
- `MsgIrqReArm` succeeds and does nothing (Windows restores MSI itself).
- The device needs `MSISupported = 1` in its own INF for `pci.sys` to grant
  message interrupts at all ([integration](integration.md), "Vista and
  later").

## For a driver that carries its own copy of the header

The kernel-version floor of the default and hosted builds
([design record 03](../contributing/design/03-hosted-builds.md),
section 4, step 2) sets what a hosted resolver is asked:

- **The resolver is asked for `PsGetVersion`** after WDM 1.10 passes.
  With no version or a major below 5, an x86 WDM build without
  `MSI4NT_CALLER_AFFINITY` asks for `KeSetSystemAffinityThread`,
  `KeQueryActiveProcessors` and `KeGetCurrentProcessorNumber`.
  Major 3 or 4 with all three names selects class 4, guarded by the
  arrival look; any layer passing the checks can serve it ([design
  record 12](../contributing/design/12-hosted-older-nt.md), section 3.1).
  A fixed-list resolver must answer these names and `PsGetVersion`.
  2000 and later never ask for the class-4 names on that branch;
  `PsGetVersion` and `KeGetCurrentProcessorNumber` are never imported.
  WDMHOST needs binding `KeSetSystemAffinityThread` and an answer for
  `KeGetCurrentProcessorNumber` (rdc-winwdm record 0045, sections 3.1,
  3.2 and 3.7); no release with it is cut yet. An older host missing the
  processor-number name is refused (`MSGIRQ_STATUS_UNSUPPORTED`). On one
  processor an older host answering it can be served: a no-op binding is
  correct there.

The change of 2026-11-17 (the library's thread;
[design record 01](../contributing/design/01-fake-irq.md), section 11)
has two things that break silently when a vendored copy is updated
without them:

- **The resolver of a hosted build answers new names.** On the fake-IRQ
  path `Resolve` is asked for `KeSetSystemAffinityThread`,
  `KeQueryActiveProcessors`, `PsCreateSystemThread`,
  `PsTerminateSystemThread`, `ObfReferenceObject`,
  `ObfDereferenceObject`, `ZwClose` and (x86) `KeGetCurrentThread`, and
  no longer for `KeRevertToUserAffinityThread`. One it does not answer
  turns the path off: `MSGIRQ_MODE_NONE`, `MSGIRQ_STATUS_UNSUPPORTED`
  from every connect. A hosted build imports nothing new.
- **The resolver also supplies the claim's names.** On the fake-IRQ
  path it supplies `IoReportResourceForDetection` or, on older NT,
  `IoReportResourceUsage`, plus `IoCreateDevice`, `IoDeleteDevice`,
  `HalGetInterruptVector`, `HalGetBusDataByOffset`, `ZwOpenKey`,
  `ZwEnumerateKey`, `ZwQueryValueKey`, `ZwClose`, `IoGetCurrentProcess`
  and the address of the `PsInitialSystemProcess` variable. On NT 3.1 to
  4.0 it is also asked for `ZwEnumerateValueKey`; without it a claim works,
  but can leave resource-conflict errors in the System log. A
  `MSI4NT_CALLER_AFFINITY` build also asks for `ExQueueWorkItem`. The
  upper IOAPIC pool needs `ZwCreateKey` and `ZwSetValueKey`. Missing
  names can disable claims while a private line remains usable.
  See [design record 05, section 2.6](../contributing/design/05-extra-interrupt.md#26-builds-imports-and-calling-context).
- **`MsgIrqUninitialize` on every way out of the image**, a
  `DriverEntry` that fails after `MsgIrqInitialize` included. A missing
  call crashes the system at unload.

A default build's imports grew ([integration](integration.md),
"Imports"). `MSI4NT_VERSION` stays 1 (owner, 2026-11-17; no version
has been released).

## Decided

Decided by the owner (2026-11-01):

- Every function returns a status; `MSGIRQ_STATUS_OK` is 0 and every error
  nonzero.
- An optional `PhysicalDeviceObject`, used on Vista and later.
- No `QueueDpc`.
- An explicit `MessageType` plus `MessagesWanted`.
- One connection per PCI function.
- On the fake-IRQ path a connect grants up to `MessagesWanted` and reports
  `MessageCount`; on Vista and later `MessageCount` is what PnP allocated,
  which may exceed `MessagesWanted`. Each message entry carries an
  `InterruptObject`.
- The connect parameters carry the device's translated INTx line.

Decided by the owner (2026-11-10):

- A function proven absent counts as proof that its MSI is off: with
  `MSGIRQ_DISCONNECT_ABSENT_OK` the disconnect releases it; only a present
  function whose MSI cannot be proven off is quarantined.
- The programming order is MSI or MSI-X Enable cleared; the address and the
  zero upper address; the data; Interrupt Disable and Bus Master Enable;
  then Enable. The teardown keeps Interrupt Disable set, clears Enable and
  reads back to flush posted writes.
- The message goes to the LAPIC ID read from the bound CPU's ID register,
  fixed delivery, physical destination, one CPU of the line's affinity.

Decided by the owner (2026-11-17):

- The processor-bound work is done on a thread the library owns; the
  caller's thread affinity is not touched, and the default build does
  not refer to `KeRevertToUserAffinityThread`. The caller-thread method
  stays as an option of the build. A thread that cannot be created is a
  status, never a fallback to the caller's thread
  ([design record 01](../contributing/design/01-fake-irq.md), section
  11; built 2026-11-17).
- The thread is created in `MsgIrqInitialize`, so `MsgIrqUninitialize`
  is required before the image goes and after a `DriverEntry` that
  fails once `MsgIrqInitialize` has succeeded; `MsgIrqInitialize`
  returns `OK` when the thread cannot be created; the option's macro is
  `MSI4NT_CALLER_AFFINITY`; `MSI4NT_VERSION` stays 1.
- Later the same day: in the default build the library's thread also
  makes the kernel's connect-interrupt and disconnect-interrupt calls,
  at every site, so that a compliant default fake-IRQ client may rely
  on these library operations preserving its thread's existing
  affinity override. The option's build keeps making them on the
  caller's thread; that it can discard a caller's system-affinity
  override (also in `MsgIrqIsaClaim`'s listen connect and disconnect)
  is a documented limitation of the option. What a client may rely on
  and what it may not is under "Rules for clients", "The calling
  thread's affinity".
