# Developer guide

How to give your own Windows NT driver its device's MSI or MSI-X through
msi4nt. The example is a complete WDM function driver,
[`src/samples/guide/msgguide.c`](../../src/samples/guide/msgguide.c),
which `src/samples/guide/build.cmd` compiles for x86 and amd64; every
block of code below is quoted from it, and the build fails if a quote
and the file part ways. The whole contract is the [API](api.md); this
guide gives each rule in a line and links the place that owns it.

Start with the [README's three steps](../../README.md#using-msi4nt)
and [Shipping MSI4HLPR.SYS](../../README.md#shipping-msi4hlprsys).
The kit chooses the image without a build-choice macro: WDM by default,
classic when IRP_MJ_PNP is absent. On NT the default x86 WDM image
uses the helper or your MSGIRQ_HOST.Resolve; without lookup it loads
but MSI is unsupported, InitReason 8, "no routine lookup". Classic and
amd64 need no helper. [Record 16](../contributing/design/16-default-image-and-helper.md)
lists the guest results and remaining checks.

## 1. What your driver gets

- **One message.** Before Vista a connection has one message: the MSI
  vector, or MSI-X table entry 0 with the others masked. A device with
  several queues routes them all to that one and sorts them out in its
  ISR, as it would on INTx.
- **An ISR of Vista's shape**, `BOOLEAN __stdcall Isr(PKINTERRUPT
  Interrupt, PVOID Context, ULONG MessageID)`, the same routine Vista's
  `IoConnectInterruptEx` takes. It runs at `Info->UnifiedIrql` on one
  processor.
- **An interrupt object** for `KeSynchronizeExecution`, in
  `Info->MessageInfo[0].InterruptObject`, as with `IoConnectInterrupt`.
- **The HAL does the EOI.** msi4nt connects your ISR to a vector the HAL
  already owns, so nothing else changes in the system: no IDT entry, no
  local APIC register and no I/O APIC entry is written by msi4nt. On the
  PIC-mode path (NT 3.1 to 4.0's Standard PC HAL, the classic build;
  [design record 11](../contributing/design/11-pic-mode.md)) msi4nt
  writes the local APIC's EOI from its trampoline instead.

Where it works:

| Windows | Machine | What msi4nt does |
|---|---|---|
| 2000, XP (x86), with helper or own Resolve | an APIC-mode HAL ("ACPI Multiprocessor PC", "ACPI Uniprocessor PC", an MPS HAL) | connects MSI on a vector it borrows or claims (section 4) |
| XP x64, Server 2003 x64 | the x64 HAL | the same, in the amd64 build (one image serves both) |
| 2000, XP | a PIC-mode HAL ("Standard PC", "ACPI PC") | refuses: `HAL_UNSUPPORTED` |
| any | a local APIC in x2APIC mode | refuses: `HAL_UNSUPPORTED` |
| Vista and later | any | forwards to Windows' own `IoConnectInterruptEx` (not in a `MSI4NT_NO_NATIVE` build); not tested yet |
| 98, 98 SE, ME, with or without winwdm | - | the default image loads and refuses MSI. The driver uses its line interrupt. On stock 98 SE and ME in QEMU on 2026-11-28, the sample started, reported mode `none` and delivered 1,000 of 1,000 over INTx for `RESULT FALLBACK PASS`. [Guest readings](../RESULTS.md#windows-98-se-and-me-intx-fallback) |
| NT 3.1, 3.5, 3.51, 4.0 (native, no WDM layer) | an MPS HAL (`halapic.dll`, `halmps.dll` on NT 4.0); their Standard PC HAL (`hal.dll`) | the classic image chosen by the kit without a macro: ONE image, PIC or APIC mode chosen at run time ([design record 15](../contributing/design/15-one-classic-image.md)), **in the range**, read in QEMU only. On NT 4.0 SP1 the samples' classic driver passes `msgping /own` and `msgsoak` on both MPS HALs (the attempt of roadmap Phase 5 worked and is kept; owner, 2026-11-22: "Yes, /own passing counts"), and `msgping /own` on the Standard PC HAL through the PIC-mode path; on NT 3.1, 3.5 and 3.51 `msgping /own` passes on Standard PC (owner, 2026-11-22: "Supported, QEMU-read (Recommended)"; NT 3.51's earlier loss fixed: "Update docs; build recovery (Recommended)"). In the earlier runs, plain `msgping` fell back to INTx because NT 4.0 reported the line as shared. The current route tries ISA for a shared line. [Results](../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides) records delivery and same-boot reclaim on classic NT 3.1, 3.51 and 4.0. The classic NT 3.5 ISA route remains unread. A driver that knows its line is private can assert it with `MSGIRQ_CONNECT_FLAG_PIN_PRIVATE`. One condition remains on NT 3.51: if the driver itself connected the line level-triggered (its own INTx) earlier in the same boot, the HAL can drop a message, which msi4nt then finds and delivers late; connect through msi4nt before ever connecting the line yourself, or restart in between ([integration](integration.md), "Classic NT drivers") |
| NT 3.1 to 4.0 under a WDM layer answering the 2000-style names (rdc-winwdm's `WDMHOST.SYS`, record 0045) | APIC-mode HAL, or Standard PC with one processor and the library's HAL/local-APIC checks | the default x86 WDM image with a host-provided or hosted MSI4HLPR endpoint. QEMU runs passed on NT 3.1, 3.51 and 4.0. [Guest readings](../contributing/design/16-default-image-and-helper.md#10-guest-readings) |
| NT 3.1, 3.5, 3.51 (native classic build) | any other HAL | not supported (NT 3.1 has no APIC-mode HAL; no MPS HAL of NT 3.5x started a system in QEMU; the MPS route is untested there) |

What has been run on which system, HAL and machine so far is in the
[README](../../README.md), "What has been tested". On 2026-11-28 in
QEMU, the WDM test driver passed all nine `IsaAuto` checks on IRQ 3 on
XP SP3 x86 (`halmacpi.dll`, one CPU, MSI4HLPR running) and XP x64 SP2
(one CPU). [Route results](../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides)

What it cannot do: deliver MSI on a PIC-mode HAL of 2000 or XP (the PIC-mode path serves only the Standard PC HAL of NT 3.1 to 4.0, classic or WDM - [design record 14](../contributing/design/14-one-wdm-image.md)), give more than one
message before Vista, connect INTx for you (falling back is your
driver's job), or serve a miniport whose port driver owns the interrupt
(attach mode is reserved and unsupported in this release).

## 2. Add the header

msi4nt is one file, [`src/include/msi4nt.h`](../../src/include/msi4nt.h),
under the Mozilla Public License 2.0 (`LICENSE`). Copy it into your
driver's source tree (or use a git submodule). The licence is a file-level
copyleft: your driver, which includes the header, can be under any licence,
but the header file keeps its notice. When you distribute a built driver,
make the header's source (with any change you made to it) available to the
recipients and tell them how to obtain it (MPL-2.0 section 3.2(a)), for
example by a line in the driver's readme pointing to the msi4nt source;
changes you keep private need not be shared. Each driver carries its own
copy; ship the x86 lookup helper on NT unless you supply Resolve.
A WDM driver that already knows its platform can zero-initialize a
`MSGIRQ_HOST` table and supply the answer in `Platform` so msi4nt can decide
whether to ask the WDM level. The example below leaves detection to the
library.
[Host table setup](integration.md#a-drivers-own-lookup-and-services)

In exactly one `.c` file:

<!-- sample: src/samples/guide/msgguide.c include -->
```c
#include <ntddk.h>

#define MSI4NT_IMPLEMENTATION     /* in exactly one .c file of the driver */
#include "msi4nt.h"
```

Every other file that calls msi4nt includes the header without
`MSI4NT_IMPLEMENTATION`. Configuration macros go before every include,
the same in every file, or in `C_DEFINES`:

| Macro | What it does |
|---|---|
| `MSI4NT_IMPLEMENTATION` | compiles the code into this file (one file per driver) |
| `MSI4NT_NO_NATIVE` | no forwarding on Vista and later: there every connect returns `UNSUPPORTED` |
| `MSI4NT_NO_PUBLISH` | no published state in the registry (section 7) |
| `MSI4NT_NO_HISTORY`, `MSI4NT_HISTORY_EVENTS` | no event history, or its size (section 7) |
| `MSI4NT_POOL_TAG`, `MSI4NT_TRACE(args)` | the pool tag (`'qIsM'`), and a hook for your own trace macro |

The full list is in the [API](api.md), "Advanced".

**Tool chains.** The example is built with these. x86: Visual C++ 6.0 with the Windows 2000 DDK (`ntddk.h`
first, or `wdm.h` in a hosted build). amd64: WDK 7.1 in its `x64`
`WNET` environment. `src/samples/guide/build.cmd` shows the compiler and
linker flags of both. For Open Watcom and MinGW-w64 see
[Other compilers](#other-compilers).

**Imports.** The default x86 image adds only names 98 FE, 98 SE and ME
export. NT lookup comes from the helper or Resolve, and the Vista calls
are looked up at run time. The
exact list per build is in [integration](integration.md), "Imports":
add it to your import audit if you keep one. On x86 the library's code
makes **no compiler helper calls** (no `_allmul`, `_aulldiv` and the
like, no `memset` from a structure copy, no `__chkstk`, no CRT, no
floating point), so it adds no import your audit has to explain.

**The signature.** Every image that compiles the library in carries the
text `msi4nt 1 (c) 2026 Yeo Kheng Meng` ([API](api.md), "The
signature"). Leave it there, with the licence notice.

### Other compilers

Open Watcom 2 and MinGW-w64 (GCC) build the header too, with their own
DDK headers. The [README](../../README.md#compilers) says what was
tested, and `test/compilers/check-compilers.py` has the complete compiler
and linker lines. Mark every routine Windows calls `NTAPI`: these
compilers do not make `__stdcall` the default, and GCC only warns about a
wrong one.

**The resource list with GCC.** `CM_RESOURCE_LIST` declares its arrays
with one element. GCC takes that as the real length when the loop goes
through `List[0]`, ends the loop after the first descriptor, and the
driver does not find its other resources:

```c
for (i = 0; i < res->List[0].PartialResourceList.Count; i++)
    d = &res->List[0].PartialResourceList.PartialDescriptors[i];    /* wrong with GCC */
```

Go through a pointer to the inner list. This is correct with every compiler:

```c
PCM_PARTIAL_RESOURCE_LIST list = &res->List[0].PartialResourceList;

for (i = 0; i < list->Count; i++)
    d = &list->PartialDescriptors[i];
```

For code you cannot change, `-fno-aggressive-loop-optimizations` keeps
the first form working. `-O1` and `-fstrict-flex-arrays=0` do not. Both
the pointer and the switch were tested with GCC 13.

| MinGW-w64 option or file | Why |
|---|---|
| `-D_WIN32_WINNT=0x0500 -DNTDDI_WINVISTA=0x06000000` | a driver for 2000 and XP; without the second, `wdm.h` does not compile for them |
| `-march=i486` (x86) | no newer instructions; the header needs a 486 |
| `-ffreestanding -fno-builtin -fno-strict-aliasing` | no C library, and the casts kernel code makes |
| your own `memset` and `memcpy` (`test/compilers/gccmem.c`), `-lgcc` | `RtlZeroMemory` and 64-bit division call them |
| no `-mrtd` | MinGW-w64's import libraries do not fit it |

| Open Watcom option or file | Why |
|---|---|
| `-bt=nt -zl -s -zp8 -ei -dPOOL_TAGGING=1` | no C library start-up, no stack checks, the DDK's structure layout |
| `clib3s.lib` at the link | 64-bit arithmetic and `memset` |
| an import library of your own for a classic NT driver | the kit's lacks `KeRaiseIrql`, `KeLowerIrql`, `ObDereferenceObject`, `IoCompleteRequest` and `KeNumberProcessors` |
| not `KeGetCurrentProcessorNumber` or `*KeNumberProcessors` from its headers | both read a wrong address in the kernel; `MSGIRQP_KE_CPU()` in `msi4nt.h` shows the correct read |

## 3. The smallest driver, step by step

### Initialise once, and end it at unload

<!-- sample: src/samples/guide/msgguide.c entry -->
```c
/* Reached only with every device gone and nothing kept: the copy holds
   nothing, and nothing of this driver can call the library any more. */
static VOID NTAPI GdUnload(PDRIVER_OBJECT Driver)
{
    UNREFERENCED_PARAMETER(Driver);
    (VOID)MsgIrqUninitialize();             /* last: gives back what MsgIrqInitialize kept */
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING name;
    ULONG i;

    UNREFERENCED_PARAMETER(RegistryPath);
    GdDriver = Driver;
    (VOID)MsgIrqInitialize(NULL);           /* once, before any other call */
    RtlInitUnicodeString(&name, L"KeFlushQueuedDpcs");
    GdFlushQueuedDpcs = (GD_FLUSH_DPCS)MmGetSystemRoutineAddress(&name);    /* NULL on 2000 */
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
        Driver->MajorFunction[i] = GdPass;
    Driver->MajorFunction[IRP_MJ_PNP] = GdPnp;
    Driver->MajorFunction[IRP_MJ_POWER] = GdPower;
    Driver->DriverExtension->AddDevice = GdAddDevice;
    Driver->DriverUnload = GdUnload;        /* set to NULL when the library keeps something */
    return STATUS_SUCCESS;
}
```

`MsgIrqInitialize` decides once which path this system takes. Check
`MsgIrqGetMode()` when you need to know: `MSGIRQ_MODE_FAKE_IRQ` (2000 and
XP on an APIC-mode HAL), `MSGIRQ_MODE_NATIVE` (Vista and later) or
`MSGIRQ_MODE_NONE`.

`MsgIrqUninitialize` is its counterpart, called last in `DriverUnload`.
On 2000 and XP with an APIC-mode HAL the initialise maps the processor's
local APIC page and keeps it; this call unmaps it, so a driver that is
unloaded and loaded again leaves nothing behind. The same holds
wherever the initialise found an enabled local APIC, on a PIC-mode HAL
too, and also ends the library's thread and waits for it; only where the
initialise refused at its start is there nothing to give back. It
returns `MSGIRQ_STATUS_OK` either way, so call it without asking the
mode. Two rules come with it ([API](api.md), "Rules for
clients"):

- **Only when the library holds nothing.** With a connection not yet
  disconnected, a claim not yet released, or anything quarantined or
  kept for the boot, it returns `MSGIRQ_STATUS_IN_USE` and changes
  nothing. In this example that cannot happen in `GdUnload`: Windows
  calls it after the last device object is deleted, the removal path
  ("Stop and removal", below) has ended the connection and released the
  claim by then, and where msi4nt had to keep something the example set
  `DriverUnload` to NULL, so the routine is never called and the image
  stays.
- **Nothing else of yours may be inside the library, or enter it,
  while it runs.** msi4nt does not check this. In `DriverUnload` no
  dispatch routine runs any more; a driver with a thread, a timer or a
  work item of its own that calls msi4nt stops it first. A `DriverEntry`
  that fails after `MsgIrqInitialize` calls `MsgIrqUninitialize` before
  it returns, since Windows calls no `DriverUnload` for it (this
  example's `DriverEntry` cannot fail).

### Describe the function

<!-- sample: src/samples/guide/msgguide.c params -->
```c
static VOID GdParams(GD_EXT *x, MSGIRQ_CONNECT_PARAMS *p)
{
    RtlZeroMemory(p, sizeof(*p));
    p->Version = MSGIRQ_CONNECT_MESSAGE_BASED;
    p->MessageBased.PhysicalDeviceObject = x->Pdo;
    p->MessageBased.Bus = x->Bus;
    p->MessageBased.Dev = x->Dev;
    p->MessageBased.Func = x->Func;
    p->MessageBased.MessageType = MSGIRQ_MESSAGE_ANY;   /* MSI, else MSI-X */
    p->MessageBased.MessagesWanted = 1;
    p->MessageBased.MessageServiceRoutine = GdIsr;
    p->MessageBased.ServiceContext = x;
}
```

`Bus`, `Dev` and `Func` come from `IoGetDeviceProperty`; the example
reads them in its start routine (below). `MessageType` chooses MSI or
MSI-X; `MSGIRQ_MESSAGE_ANY` takes MSI where the device has it.

### The ISR and the DPC

<!-- sample: src/samples/guide/msgguide.c isr -->
```c
static BOOLEAN __stdcall GdIsr(PKINTERRUPT Interrupt, PVOID Context, ULONG MessageID)
{
    GD_EXT *x = (GD_EXT *)Context;

    UNREFERENCED_PARAMETER(Interrupt);
    UNREFERENCED_PARAMETER(MessageID);      /* before Vista always 0: one message */
    if (!x->Open)
        return FALSE;                       /* the device may not answer now */
    if (!GdTakeInterrupt(x))
        return FALSE;                       /* not this device's: say so */
    KeInsertQueueDpc(&x->Dpc, NULL, NULL);  /* the real work at DISPATCH_LEVEL */
    return TRUE;
}

static VOID NTAPI GdDpc(PKDPC Dpc, PVOID Context, PVOID A1, PVOID A2)
{
    GD_EXT *x = (GD_EXT *)Context;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(A1);
    UNREFERENCED_PARAMETER(A2);
    if (x->Open)                            /* GdClose waits for this to return */
        GdDeviceWork(x);
}
```

The ISR's contract:

- it runs at the device's IRQL, raised; it never blocks, and real work
  goes to your own DPC (msi4nt queues none, as Vista does not);
- it returns `TRUE` only when the device had something. With a claimed
  interrupt this matters: the brake (section 6) counts the `FALSE`
  answers;
- `__stdcall` is spelled out, whatever your build's default convention;
- it and the DPC touch the device only while the gate is open (next).

### The gate between the ISR, the DPC and the device

The device can stop answering while the connection is still there: it
goes to D3, it is stopped, it is removed. The ISR can run on another
processor, and a DPC it queued can still be waiting or running, at that
moment. So the example keeps one flag, `Open`, that the ISR and the DPC
check first, and changes it only like this:

<!-- sample: src/samples/guide/msgguide.c gate -->
```c
typedef VOID (NTAPI *GD_FLUSH_DPCS)(VOID);
static GD_FLUSH_DPCS GdFlushQueuedDpcs;     /* KeFlushQueuedDpcs: XP and later */
#if !defined(_AMD64_)
/* The Windows 2000 DDK's headers do not declare these two; its ntoskrnl.lib has them. */
VOID NTAPI KeSetSystemAffinityThread(KAFFINITY Affinity);
VOID NTAPI KeRevertToUserAffinityThread(VOID);
#endif

/* Every DPC queued before the call has returned when it returns
   (PASSIVE_LEVEL). Windows 2000 has no KeFlushQueuedDpcs: the thread
   then runs on each processor in turn, which it can do only once that
   processor has left DISPATCH_LEVEL and so finished its DPCs. */
static VOID GdFlushDpcs(VOID)
{
    KAFFINITY active, bit;

    if (GdFlushQueuedDpcs != NULL) {
        GdFlushQueuedDpcs();
        return;
    }
    active = KeQueryActiveProcessors();
    for (bit = 1; bit != 0; bit <<= 1)
        if (active & bit)
            KeSetSystemAffinityThread(bit);
    KeRevertToUserAffinityThread();         /* no system affinity left for msi4nt */
}

static BOOLEAN NTAPI GdOpenGate(PVOID Context)
{
    ((GD_EXT *)Context)->Open = TRUE;
    return TRUE;
}

static BOOLEAN NTAPI GdShutGate(PVOID Context)
{
    ((GD_EXT *)Context)->Open = FALSE;
    return TRUE;
}

/* After a connect or a re-arm succeeded, before the causes are unmasked;
   only while the device is mapped and in D0. */
static VOID GdOpen(GD_EXT *x)
{
    if (x->Info != NULL && x->Mapped && x->Powered)
        (VOID)KeSynchronizeExecution(x->Info->MessageInfo[0].InterruptObject, GdOpenGate, x);
}

/* Before the device leaves D0, before a disconnect, and before the
   registers are unmapped, with the causes masked: no ISR is inside the
   gate when it shuts (it is shut under each message ISR's lock), the DPC is
   taken off the queue, and one that was running has returned. */
static VOID GdClose(GD_EXT *x)
{
    ULONG i;

    /* every message's ISR (Vista and later may grant more than one): once
       each has been excluded once, none is inside and none gets in */
    for (i = 0; x->Info != NULL && i < x->Info->MessageCount; i++)
        (VOID)KeSynchronizeExecution(x->Info->MessageInfo[i].InterruptObject, GdShutGate, x);
    x->Open = FALSE;
    KeRemoveQueueDpc(&x->Dpc);
    GdFlushDpcs();
}
```

- **Open** it after a connect or a re-arm succeeded, then unmask.
- **Close** it with the causes masked, before the device leaves D0,
  before every disconnect and before the registers are unmapped.
  `KeSynchronizeExecution` shuts it under each message ISR's own lock
  (Vista and later may grant more than one), so no ISR is inside; then the DPC is taken off the queue, and one that was
  running is waited for. A DPC that counts its own runs cannot tell the
  driver it has returned: its last instructions may still be running
  when the count reaches zero. `KeFlushQueuedDpcs` (XP and later) waits
  for that; Windows 2000 has none, so the thread visits each processor
  in turn, which it can do only once that processor has finished its
  DPCs.
- The registers themselves are touched only while they are mapped and
  the device is in D0, and only under the driver's lock:

<!-- sample: src/samples/guide/msgguide.c hw -->
```c
/* The registers are touched only while they are mapped and the device is
   in D0; every caller holds Lock. */
static VOID GdMask(GD_EXT *x)
{
    if (x->Mapped && x->Powered)
        GdMaskCauses(x);
}

static VOID GdUnmask(GD_EXT *x)
{
    if (x->Mapped && x->Powered)
        GdUnmaskCauses(x);
}

static VOID GdUnmap(GD_EXT *x)
{
    if (x->Mapped)
        GdDeviceStop(x);
    x->Mapped = FALSE;
}
```

### Start: claim or borrow, then connect

<!-- sample: src/samples/guide/msgguide.c start -->
```c
static NTSTATUS GdStart(GD_EXT *x, PIRP Irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    PCM_RESOURCE_LIST res = sp->Parameters.StartDevice.AllocatedResourcesTranslated;
    PCM_PARTIAL_RESOURCE_LIST list;
    ULONG i, len, addr;
    ULONG st;

    x->Powered = TRUE;                      /* a started device is in D0 */
    if (x->Info != NULL) {                  /* a start on a started device */
        GdMask(x);
        if (MsgIrqReArm(x->Info) == MSGIRQ_STATUS_OK) {
            GdOpen(x);
            GdUnmask(x);
            return STATUS_SUCCESS;
        }
        GdDisconnect(x, 0);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }

    /* the PCI location */
    if (!NT_SUCCESS(IoGetDeviceProperty(x->Pdo, DevicePropertyBusNumber, sizeof(ULONG), &x->Bus, &len)) ||
        !NT_SUCCESS(IoGetDeviceProperty(x->Pdo, DevicePropertyAddress, sizeof(ULONG), &addr, &len)))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    x->Dev = addr >> 16;
    x->Func = addr & 0xFFFF;

    /* the device's own line, from the translated resources */
    RtlZeroMemory(&x->Line, sizeof(x->Line));
    list = res != NULL ? &res->List[0].PartialResourceList : NULL;      /* a pointer: GCC needs it */
    for (i = 0; list != NULL && i < list->Count; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR d = &list->PartialDescriptors[i];
        if (d->Type == CmResourceTypeInterrupt) {
            x->Line.Vector = d->u.Interrupt.Vector;
            x->Line.Irql = (KIRQL)d->u.Interrupt.Level;
            x->Line.Affinity = d->u.Interrupt.Affinity;
            x->Line.Mode = (d->Flags & CM_RESOURCE_INTERRUPT_LATCHED) ? Latched : LevelSensitive;
            x->Line.ShareDisposition = d->ShareDisposition;
        }
    }
    x->OwnLine = (BOOLEAN)(GdOwnLineSetting(x) && x->Line.Vector != 0);

    if (!NT_SUCCESS(GdDeviceStart(x, res)))     /* your device: its registers */
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    x->Mapped = TRUE;

    st = GdConnect(x);
    if (st == MSGIRQ_STATUS_OK) {
        x->Failed = FALSE;
        return STATUS_SUCCESS;
    }
    if (GdMayFallBack(st)) {
        /* your driver: connect its line with IoConnectInterrupt and the
           same values as x->Line, or poll. This example has no fallback. */
    }
    GdUnmap(x);                             /* GdConnect closed the gate */
    return STATUS_DEVICE_CONFIGURATION_ERROR;           /* log st */
}
```

<!-- sample: src/samples/guide/msgguide.c connect -->
```c
/* At IRP_MN_START_DEVICE, after the lower drivers, and at a cancelled
   stop. Returns the msi4nt status; on anything but OK nothing is
   connected and the claim is given back. */
static ULONG GdConnect(GD_EXT *x)
{
    MSGIRQ_CONNECT_PARAMS p;
    ULONG st;

    GdMask(x);                              /* quiet while the connection changes */
    GdParams(x, &p);
    if (MsgIrqGetMode() == MSGIRQ_MODE_FAKE_IRQ) {      /* before Vista */
        if (x->OwnLine) {
            p.MessageBased.LineInterrupt = x->Line;
            p.MessageBased.Flags = MSGIRQ_CONNECT_FLAG_PIN_PRIVATE | MSGIRQ_CONNECT_FLAG_NO_ISA;
        } else {
            st = GdClaim(x);
            if (st != MSGIRQ_STATUS_OK)
                return st;
            p.MessageBased.Flags = MSGIRQ_CONNECT_FLAG_ISA_LINE;
        }
    }
    st = MsgIrqConnect(&p, &x->Info);
    if (x->OwnLine && x->Info == NULL &&
        (st == MSGIRQ_STATUS_NO_VECTORS || st == MSGIRQ_STATUS_HAL_UNSUPPORTED) &&
        MsgIrqGetMode() == MSGIRQ_MODE_FAKE_IRQ) {
        st = GdClaim(x);
        if (st == MSGIRQ_STATUS_OK) {
            p.MessageBased.Flags = MSGIRQ_CONNECT_FLAG_ISA_LINE;
            st = MsgIrqConnect(&p, &x->Info);
        }
    }
    if (st == MSGIRQ_STATUS_OK) {
        GdOpen(x);                          /* the gate first, then the causes */
        GdUnmask(x);
        return st;
    }
    GdDisconnect(x, 0);                     /* a CONFIG_ACCESS Info, and the claim */
    return st;
}
```

- The example makes an explicit claim so that a cancelled stop can use
  the same IRQ. With `MsiOwnLine` it tries the own line first and makes
  that claim after a safe refusal. A driver that can release the IRQ
  at each disconnect can instead use the library's automatic route.
- `GdDeviceStart` is where your driver maps its registers, from the
  translated resources, with every cause masked; `GdDeviceStop` unmaps
  them after the disconnect at stop and removal.
- The device's interrupt causes are **masked** while the connection is
  made, and unmasked only after `MSGIRQ_STATUS_OK`.
- A start on a device that is already started keeps its connection and
  re-arms it.
- When `MsgIrqConnect` fails but hands back `Info` (only with
  `CONFIG_ACCESS`), the connection is live and MSI may be on: end it
  before anything else (`GdDisconnect`, below).
- After a refusal the driver may connect its line instead, but only on
  the statuses of section 5 that allow it:

<!-- sample: src/samples/guide/msgguide.c fallback -->
```c
/* Statuses after which the device is as the driver handed it over and
   MSI is off: the driver may use its line (INTx) or poll instead. */
static BOOLEAN GdMayFallBack(ULONG st)
{
    switch (st) {
    case MSGIRQ_STATUS_VERSION:
    case MSGIRQ_STATUS_INVALID_PARAMETER:
    case MSGIRQ_STATUS_NOT_INITIALIZED:
    case MSGIRQ_STATUS_HAL_UNSUPPORTED:
    case MSGIRQ_STATUS_NO_MSI_CAP:
    case MSGIRQ_STATUS_UNSUPPORTED:
    case MSGIRQ_STATUS_NO_VECTORS:
    case MSGIRQ_STATUS_NO_MEMORY:
    case MSGIRQ_STATUS_NO_INPUTS:
    case MSGIRQ_STATUS_NO_THREAD:
        return TRUE;
    default:                                /* IN_USE, CONFIG_ACCESS, CLAIM_KEPT, BRAKED */
        return FALSE;
    }
}
```

### An explicit claim (used by the example)

<!-- sample: src/samples/guide/msgguide.c claim -->
```c
/* A free ISA interrupt for the function, unless it already has one. */
static ULONG GdClaim(GD_EXT *x)
{
    MSGIRQ_CONNECT_PARAMS p;
    MSGIRQ_ISA_PARAMS o;
    MSGIRQ_ISA_RESULT r;
    ULONG st;

    if (x->Claimed)
        return MSGIRQ_STATUS_OK;            /* kept across a query-stop */
    GdParams(x, &p);
    RtlZeroMemory(&o, sizeof(o));           /* every field 0: the defaults */
    o.Size = sizeof(o);
    o.DriverObject = GdDriver;
    RtlZeroMemory(&r, sizeof(r));
    r.Size = sizeof(r);
    st = MsgIrqIsaClaim(&p, &o, &r);        /* PASSIVE_LEVEL */
    if (st == MSGIRQ_STATUS_OK)
        x->Claimed = TRUE;
    else if (st == MSGIRQ_STATUS_CLAIM_KEPT)
        GdDriver->DriverUnload = NULL;      /* the library keeps it: stay loaded */
    /* log r.Irq and r.Reason[0..15]: why each IRQ was or was not taken */
    return st;
}

static VOID GdRelease(GD_EXT *x)
{
    MSGIRQ_CONNECT_PARAMS p;

    if (!x->Claimed)
        return;
    GdParams(x, &p);
    if (MsgIrqIsaRelease(&p) == MSGIRQ_STATUS_CLAIM_KEPT)
        GdDriver->DriverUnload = NULL;      /* kept for the boot: stay loaded */
    x->Claimed = FALSE;
}
```

`MsgIrqIsaClaim` and `MsgIrqIsaRelease` run at `PASSIVE_LEVEL`.
The example keeps its explicit claim across a query-stop and its
cancel, then releases it at stop or removal, after disconnect. An
ordinary driver can initialize with `MsgIrqInitializeForDriver` and
let connect and disconnect manage the claim.

### Return to D0: re-arm

<!-- sample: src/samples/guide/msgguide.c rearm -->
```c
/* The return to D0, from a work item (PASSIVE_LEVEL), the D0 IRP held. */
static VOID NTAPI GdD0Work(PDEVICE_OBJECT Fdo, PVOID Context)
{
    GD_EXT *x = (GD_EXT *)Context;
    PIRP irp = x->D0Irp;

    UNREFERENCED_PARAMETER(Fdo);
    GdLock(x);
    x->Powered = TRUE;
    if (x->Reconnect) {                     /* a stop was cancelled while in D3 */
        x->Reconnect = FALSE;
        if (GdConnect(x) != MSGIRQ_STATUS_OK)
            GdFail(x);
    } else if (x->Info != NULL) {
        GdMask(x);
        if (MsgIrqReArm(x->Info) == MSGIRQ_STATUS_OK) {
            GdOpen(x);
            GdUnmask(x);
        } else {
            /* BRAKED: the claimed IRQ fired on its own until the library
               stopped calling GdIsr. Anything else: MSI is not armed.
               Either way the connection ends here, without MSI. */
            GdDisconnect(x, 0);
            GdFail(x);                      /* or poll, until the next start */
        }
    }
    GdUnlock(x);
    x->D0Irp = NULL;
    PoStartNextPowerIrp(irp);               /* the D0 IRP completes only now */
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    IoReleaseRemoveLock(&x->RemoveLock, irp);
}

static NTSTATUS NTAPI GdD0Done(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Context)
{
    GD_EXT *x = (GD_EXT *)Context;

    UNREFERENCED_PARAMETER(Fdo);
    if (!NT_SUCCESS(Irp->IoStatus.Status)) {
        PoStartNextPowerIrp(Irp);
        IoReleaseRemoveLock(&x->RemoveLock, Irp);
        return STATUS_SUCCESS;
    }
    x->D0Irp = Irp;                         /* power IRPs come one at a time */
    IoQueueWorkItem(x->D0Work, GdD0Work, DelayedWorkQueue, x);  /* not here: DISPATCH_LEVEL */
    return STATUS_MORE_PROCESSING_REQUIRED; /* GdD0Work completes it */
}
```

Windows may reset the device's MSI capability while it is in D3, and
`pci.sys` restores its own copy of the command register. After every
return to D0, with the causes still masked, call `MsgIrqReArm` from a
work item (it must run at `PASSIVE_LEVEL`; a power IRP's completion
routine can run at `DISPATCH_LEVEL`), and hold the D0 IRP until the
re-arm is done, so that no next power IRP overtakes it. msi4nt never
re-arms by itself. A re-arm that fails, `BRAKED` included, ends the
connection, and the device is reported failed: the example remembers it
and answers `IRP_MN_QUERY_PNP_DEVICE_STATE` with `PNP_DEVICE_FAILED`.

Leaving D0 is the other half: the causes masked, the gate closed and
the DPC run down **before** the IRP goes to the bus driver, and the gate
opened again only after the re-arm on the way back:

<!-- sample: src/samples/guide/msgguide.c power -->
```c
/* DO_POWER_PAGABLE is set, so power IRPs come at PASSIVE_LEVEL. */
static NTSTATUS NTAPI GdPower(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    GD_EXT *x = (GD_EXT *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS st;

    /* held until the IRP, and any re-arm it starts, is done */
    st = IoAcquireRemoveLock(&x->RemoveLock, Irp);
    if (!NT_SUCCESS(st)) {
        PoStartNextPowerIrp(Irp);
        Irp->IoStatus.Status = st;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return st;
    }
    if (sp->MinorFunction == IRP_MN_SET_POWER && sp->Parameters.Power.Type == SystemPowerState) {
        IoMarkIrpPending(Irp);
        IoCopyCurrentIrpStackLocationToNext(Irp);
        IoSetCompletionRoutine(Irp, GdSysDone, x, TRUE, TRUE, TRUE);
        (VOID)PoCallDriver(x->Lower, Irp);
        return STATUS_PENDING;
    }
    if (sp->MinorFunction == IRP_MN_SET_POWER && sp->Parameters.Power.Type == DevicePowerState) {
        if (sp->Parameters.Power.State.DeviceState == PowerDeviceD0) {
            IoMarkIrpPending(Irp);
            IoCopyCurrentIrpStackLocationToNext(Irp);
            IoSetCompletionRoutine(Irp, GdD0Done, x, TRUE, TRUE, TRUE);
            (VOID)PoCallDriver(x->Lower, Irp);
            return STATUS_PENDING;
        }
        /* leaving D0: quiet, the gate shut and the DPC run down before the
           device loses power; GdD0Work opens it again after the re-arm */
        GdLock(x);
        GdMask(x);
        GdClose(x);
        x->Powered = FALSE;
        GdUnlock(x);
    }
    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    st = PoCallDriver(x->Lower, Irp);
    IoReleaseRemoveLock(&x->RemoveLock, Irp);
    return st;
}
```

### Stop and removal

The final teardown (`GdEnd`: stop, surprise removal, remove) is
deliberately conservative. It shuts the gate first, so that no ISR or
DPC touches the device while the driver looks at it. Then it reads the
function's ID three times, 10 ms apart, through the bus driver, and
acts on what it learns:

| The function | Power | Its messages | What `GdEnd` does |
|---|---|---|---|
| gone (all ones three times), or unknown (a read failed or was short, or the answers differ), at a removal | any | MSI or MSI-X | not touched: `MsgIrqDisconnect(Info, MSGIRQ_DISCONNECT_ABSENT_ONLY)`, which only reads; proven gone, the connection is released; otherwise nothing is written and the connection is quarantined |
| gone or unknown, at a stop | any | any | quarantine (a stop is no removal) |
| there | D0, registers mapped | MSI or MSI-X | causes masked through the registers; `MsgIrqDisconnect`; if it cannot confirm MSI off, quarantine |
| there | not D0 | MSI or MSI-X | causes masked already (when it left D0); `MsgIrqDisconnect`, which then touches configuration space only: msi4nt reads the function's power state and leaves an MSI-X table, device memory, alone outside D0; if it cannot confirm MSI off, quarantine |
| there | D0, registers not mapped | any | cannot happen while a connection is live (the registers are mapped before the connect and unmapped after the disconnect); quarantine if it ever did |
| (no live connection) | any | - | nothing but the claim's release and the unmap |

Quarantine (`GdQuarantine`) touches no device register or memory: Bus
Master Enable off through configuration space, then
`MSGIRQ_DISCONNECT_QUARANTINE`, which keeps the vector held until the
restart; the driver stays loaded. In doubt, the example quarantines.

<!-- sample: src/samples/guide/msgguide.c quiet -->
```c
#define GD_PRESENT  0
#define GD_ABSENT   1
#define GD_UNKNOWN  2

/* Is the function there? Its vendor and device ID, read three times
   10 ms apart through the bus driver, every read in full. PRESENT: no
   read gave all ones. ABSENT: every read gave all ones (the same test
   msi4nt's absence proof makes). UNKNOWN: a read failed or was short (a
   bus driver may refuse to read a removed function), or the answers
   differ. */
static ULONG GdProbe(GD_EXT *x)
{
    LARGE_INTEGER t;
    ULONG id, n, ones = 0;

    t.QuadPart = -100000;                   /* 10 ms */
    for (n = 0; n < 3; n++) {
        if (n > 0)
            KeDelayExecutionThread(KernelMode, FALSE, &t);
        if (!NT_SUCCESS(GdConfig(x, TRUE, 0, &id, 4)))
            return GD_UNKNOWN;
        if (id == 0xFFFFFFFFUL)
            ones++;
    }
    return ones == 3 ? GD_ABSENT : ones == 0 ? GD_PRESENT : GD_UNKNOWN;
}

/* A function that is there, before its ordinary disconnect; TRUE only
   when it is quiet. In D0: its causes masked through its registers. Out
   of D0 they were masked when it left D0, and msi4nt's disconnect then
   touches configuration space only (it reads the function's power state
   and leaves an MSI-X table, which is device memory, alone outside D0). */
static BOOLEAN GdQuiet(GD_EXT *x)
{
    if (!x->Powered)
        return TRUE;
    if (!x->Mapped)
        return FALSE;
    GdMaskCauses(x);
    return TRUE;
}
```

<!-- sample: src/samples/guide/msgguide.c disconnect -->
```c
/* MSI could not be proven off: silence the function and let the library
   hold its vector until the restart, touching nothing of the device. */
static VOID GdQuarantine(GD_EXT *x)
{
    GdClose(x);
    GdStopBusMaster(x);
    (VOID)MsgIrqDisconnect(x->Info, MSGIRQ_DISCONNECT_QUARANTINE);
    GdDriver->DriverUnload = NULL;          /* stay loaded */
    x->Info = NULL;
}

/* End the connection (a failed start or re-arm, in D0; a query-stop's
   ending is in GdPnp). The caller has masked the causes. */
static VOID GdDisconnect(GD_EXT *x, ULONG Flags)
{
    ULONG st;

    GdClose(x);                             /* no ISR or DPC at the device from here */
    if (x->Info != NULL) {
        st = MsgIrqDisconnect(x->Info, Flags);
        if (st == MSGIRQ_STATUS_CONFIG_ACCESS)
            st = MsgIrqDisconnect(x->Info, Flags);      /* once more */
        if (st != MSGIRQ_STATUS_OK)
            GdQuarantine(x);
        x->Info = NULL;
    }
    GdRelease(x);                           /* after the disconnect, never before */
}

/* The final teardown (stop, surprise removal, remove), D0 or not. The
   gate first: no ISR or DPC touches the device while it is probed. A
   function that is there is made quiet and disconnected. Any other - one
   that looks gone, or nothing known - is not touched: at a removal
   Windows reported, ABSENT_ONLY releases it if msi4nt proves it gone and
   otherwise writes nothing; then, and at a stop, the connection is
   quarantined. */
static VOID GdEnd(GD_EXT *x, ULONG Flags)
{
    if (x->Info != NULL) {
        GdClose(x);
        if (GdProbe(x) == GD_PRESENT && GdQuiet(x)) {
            /* the ordinary disconnect, below */
        } else if ((Flags & MSGIRQ_DISCONNECT_ABSENT_OK) &&
                   MsgIrqDisconnect(x->Info, MSGIRQ_DISCONNECT_ABSENT_ONLY) == MSGIRQ_STATUS_OK) {
            x->Info = NULL;                 /* proven gone: released, nothing written */
        } else {
            GdQuarantine(x);                /* in doubt: hold the vector, touch nothing */
        }
    }
    GdDisconnect(x, Flags);                 /* the claim goes too */
}
```

<!-- sample: src/samples/guide/msgguide.c pnp -->
```c
static NTSTATUS NTAPI GdPnp(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    GD_EXT *x = (GD_EXT *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS st;

    switch (sp->MinorFunction) {
    case IRP_MN_START_DEVICE:
        st = GdForwardAndWait(x, Irp);
        if (NT_SUCCESS(st)) {
            GdLock(x);
            st = GdStart(x, Irp);
            GdUnlock(x);
        }
        Irp->IoStatus.Status = st;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return st;
    case IRP_MN_QUERY_STOP_DEVICE:
        /* the connection ends; the claim is kept for the cancel */
        GdLock(x);
        x->Released = FALSE;
        if (x->Info != NULL && !x->Powered) {
            /* out of D0: a disconnect msi4nt could not confirm would have
               to be followed by a re-arm, which needs D0; refuse the stop,
               keep everything (GdD0Work re-arms at D0) */
            GdUnlock(x);
            Irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return STATUS_UNSUCCESSFUL;
        }
        GdMask(x);
        GdClose(x);
        if (x->Info != NULL && MsgIrqDisconnect(x->Info, 0) != MSGIRQ_STATUS_OK) {
            /* MSI not proven off: keep the connection, refuse the stop */
            if (MsgIrqReArm(x->Info) == MSGIRQ_STATUS_OK) {
                GdOpen(x);
                GdUnmask(x);
            } else {
                GdFail(x);
            }
            GdUnlock(x);
            Irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return STATUS_UNSUCCESSFUL;
        }
        x->Info = NULL;
        x->Released = TRUE;
        GdUnlock(x);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;
    case IRP_MN_CANCEL_STOP_DEVICE:
        (VOID)GdForwardAndWait(x, Irp);
        GdLock(x);
        if (!x->Powered) {                  /* in D3: GdD0Work connects or re-arms */
            x->Reconnect = x->Released;
        } else if (x->Released) {           /* as at start, on the same claim */
            if (GdConnect(x) != MSGIRQ_STATUS_OK)
                GdFail(x);
        } else if (x->Info != NULL) {       /* the query kept the connection */
            GdMask(x);
            if (MsgIrqReArm(x->Info) == MSGIRQ_STATUS_OK) {
                GdOpen(x);
                GdUnmask(x);
            } else {
                GdFail(x);
            }
        }
        x->Released = FALSE;
        GdUnlock(x);
        Irp->IoStatus.Status = STATUS_SUCCESS;          /* a cancel always succeeds */
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_SUCCESS;
    case IRP_MN_QUERY_PNP_DEVICE_STATE:
        st = GdForwardAndWait(x, Irp);
        if (x->Failed) {
            if (!NT_SUCCESS(st)) {          /* no lower driver answered */
                st = STATUS_SUCCESS;
                Irp->IoStatus.Information = 0;
            }
            Irp->IoStatus.Information |= PNP_DEVICE_FAILED;
        }
        Irp->IoStatus.Status = st;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return st;
    case IRP_MN_STOP_DEVICE:
    case IRP_MN_SURPRISE_REMOVAL:
        /* the resources go: nothing touches the device after this (GdEnd) */
        GdLock(x);
        GdEnd(x, sp->MinorFunction == IRP_MN_SURPRISE_REMOVAL ? MSGIRQ_DISCONNECT_ABSENT_OK : 0);
        GdUnmap(x);
        x->Released = x->Reconnect = FALSE;
        GdUnlock(x);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;
    case IRP_MN_REMOVE_DEVICE:
        /* every power IRP and re-arm still in flight finishes first */
        (VOID)IoAcquireRemoveLock(&x->RemoveLock, Irp);
        IoReleaseRemoveLockAndWait(&x->RemoveLock, Irp);
        GdLock(x);
        GdEnd(x, MSGIRQ_DISCONNECT_ABSENT_OK);  /* no live Info survives remove */
        GdUnmap(x);
        GdUnlock(x);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        IoSkipCurrentIrpStackLocation(Irp);
        st = IoCallDriver(x->Lower, Irp);
        IoFreeWorkItem(x->D0Work);
        IoDetachDevice(x->Lower);
        IoDeleteDevice(Fdo);
        return st;
    default:
        break;
    }
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(x->Lower, Irp);
}
```

- **Quiet first, then close the gate.** The causes are masked (or, out
  of D0, the memory decoding is off) and the gate closed (`GdDisconnect`
  does it first) before every disconnect.
- **A stop or a surprise removal releases the resources**: the
  registers are unmapped there, and a remove that follows touches no
  register (`GdMask` and `GdUnmap` know the device is unmapped).
- **Query-stop** ends the connection but keeps the claim. Out of D0 it
  is refused: the connection stays and is re-armed at the return to D0.
  When msi4nt cannot prove MSI off (`CONFIG_ACCESS`), the connection
  stays too: the driver re-arms it and fails the query. Never quarantine
  here.
- **Cancel-stop** connects again on the same claim, or re-arms the
  connection a refused query kept; when the device is in D3 meanwhile,
  that waits for the return to D0 (`Reconnect`, `GdD0Work`). It always
  succeeds; a device whose delivery does not come back is reported
  failed.
- **Surprise removal and remove.** A surprise removal also comes for a
  function that is still there, and a bus driver may refuse to read a
  removed one, so the driver shuts its gate, reads the function's ID,
  and follows the teardown table above. A function that is there is made
  quiet (its causes masked: a function without Interrupt Disable could
  otherwise assert its line when MSI goes off), then disconnected with
  `MSGIRQ_DISCONNECT_ABSENT_OK`. Any other is disconnected with
  `MSGIRQ_DISCONNECT_ABSENT_ONLY`, which only reads: a function msi4nt
  proves gone is released, and one that answers after all is left as it
  is (nothing written, `CONFIG_ACCESS`) and quarantined. (`ABSENT_OK`
  would disable an answering function as a present one, which is safe
  only once the driver has masked it.) Pass either flag only at a
  removal Windows reported.
- **Quarantine.** When MSI still cannot be proven off at the final
  teardown, the driver clears Bus Master Enable and disconnects with
  `MSGIRQ_DISCONNECT_QUARANTINE`: msi4nt keeps the vector for the rest
  of the boot and stops calling the ISR. The driver then stays loaded
  (`DriverUnload` NULL), because the interrupt object still points into
  its image. The same goes for a claim msi4nt keeps (`CLAIM_KEPT`). Its
  copy of msi4nt stays initialised with it: `MsgIrqUninitialize` would
  return `MSGIRQ_STATUS_IN_USE`, and is not reached.
- No live `Info` survives `IRP_MN_REMOVE_DEVICE`, and nothing of the
  device is freed while its DPC or its work item may still run: the gate
  runs the DPC down, and a remove lock covers every power IRP and re-arm
  in flight.

### Every path at a glance

What the example does on each path, and why the API allows it:

| Path | The device | Before the msi4nt call | msi4nt call | The rule it keeps |
|---|---|---|---|---|
| Start | D0, decoding on | registers mapped, causes masked | `MsgIrqIsaClaim`, `MsgIrqConnect` | connect only in D0 with decoding on; causes masked whenever the connection changes |
| A second start | D0 | causes masked | `MsgIrqReArm` | re-arm only in D0 |
| Leaving D0 (D1-D3) | still D0 | causes masked, gate shut, DPC run down | none | nothing touches the device once it can lose power |
| Back in D0 | D0 | causes masked, D0 IRP held, a work item | `MsgIrqReArm`, then the gate opens | re-arm at `PASSIVE_LEVEL` after every return to D0; msi4nt never re-arms itself |
| Query-stop, D0 | D0 | causes masked, gate shut | `MsgIrqDisconnect(Info, 0)`; on `CONFIG_ACCESS` `MsgIrqReArm` and the query fails | a disconnect that cannot confirm keeps the connection; never quarantine at a stop |
| Query-stop, out of D0 | D1-D3 | - | none: refused | a disconnect that cannot confirm MSI off is followed by a re-arm, which needs D0 |
| Cancel-stop | D0 (out of D0: at the return) | causes masked | `MsgIrqConnect` on the same claim, or `MsgIrqReArm` | as at start |
| Stop, surprise removal, remove | D0 or not | gate shut first, then as the teardown table above says | `MsgIrqDisconnect` (`ABSENT_OK` at a removal) for a function that is there and quiet; at a removal, `ABSENT_ONLY` for any other; else `MSGIRQ_DISCONNECT_QUARANTINE`; then `MsgIrqIsaRelease` | causes masked at every disconnect of a present function; nothing written to one not made quiet; no device memory out of D0 (msi4nt checks the power state); quarantine whenever in doubt; no live `Info` after remove |
| Unload | gone: every device object is deleted | nothing of the driver can call msi4nt any more | `MsgIrqUninitialize`, last | the copy is ended only when it holds nothing; never reached when something is kept for the boot (`DriverUnload` NULL) |

## 4. Where the vector comes from

Before Vista msi4nt points the device's MSI at a vector the HAL can
dispatch. An acceptable own line comes first. A shared, missing or
safely refused line leads to ISA. For an automatic claim, pass the driver
object in `MsgIrqInitializeForDriver`.

| Source | How | When |
|---|---|---|
| The device's own line | Pass the translated `CmResourceTypeInterrupt` in `LineInterrupt` | First when device-exclusive or asserted private with `PIN_PRIVATE`. Add `NO_ISA` to skip ISA after refusal |
| A claimed ISA interrupt | Let connect use the existing claim or make one. Use `ISA_LINE` to skip the own line | Usual route for a shared line. The automatic scan tries 10, 11, 5, 7, 6, 3 and 4 and listens for activity. To choose candidates, call `MsgIrqIsaClaim` with `MSGIRQ_ISA_FLAG_OVERRIDE` |
| An I/O APIC input above 23 | Explicit claim with `MSGIRQ_POOL_HIGH` and the driver's `RegistryPath` | See [design record 05](../contributing/design/05-extra-interrupt.md), section 2.9 |

`NO_ISA` alone permits only a device-exclusive own line. Combining
`ISA_LINE` with `NO_ISA` or `PIN_PRIVATE` is invalid. The library
withdraws automatic claims after safe teardown or a failed connect
without a live connection. The driver releases its explicit claim.
See [integration](integration.md#choosing-the-interrupt-route).

What the claim's options are (candidates, exclusions, the listen, the
brake's threshold, sharing): [API](api.md), "What a client can set".

## 5. Status codes

| Value | Status | What it means | Fall back to INTx or polling? |
|---|---|---|---|
| 0 | `OK` | connected (or claimed, re-armed, disconnected) | - |
| 1 | `VERSION` | `Params.Version` is not `MSGIRQ_CONNECT_MESSAGE_BASED` | yes |
| 2 | `NO_MSI_CAP` | the device has no MSI or MSI-X of the kind asked for | yes |
| 3 | `HAL_UNSUPPORTED` | a PIC-mode HAL on Windows 2000 or XP, x2APIC, or a vector msi4nt cannot use. Normal on such a machine, not an error | yes |
| 4 | `NO_VECTORS` | none of the allowed routes has a usable vector | yes |
| 5 | `UNSUPPORTED` | not on this system: 98/ME, Vista and later in a `MSI4NT_NO_NATIVE` build, or a routine a hosted build could not find | yes |
| 6 | `IN_USE` | the function's MSI is already on, or this driver already holds it (from `MsgIrqUninitialize`: the library still holds a connection or a claim, or keeps one for the boot; nothing was changed) | **no**: fail the start |
| 7 | `NOT_INITIALIZED` | the library copy is uninitialized | yes |
| 8 | `NO_MEMORY` | no non-paged pool, or no mapping | yes |
| 9 | `INVALID_PARAMETER` | a parameter, flag or calling context the call does not take | yes |
| 10 | `CONFIG_ACCESS` | configuration space could not be read or written, or the function's capability list is malformed (it loops, or points into the header: then before any write): MSI may be on | **no**: fail the start; end a live `Info` |
| 12 | `CLAIM_KEPT` | the function's claim is kept for the rest of the boot | **no**: fail the start, stay loaded |
| 13 | `BRAKED` | the claimed interrupt fired on its own until msi4nt stopped calling the ISR | **no**: disconnect, release, go on without MSI until the next start |
| 14 | `NO_INPUTS` | only I/O APIC inputs above 23 were asked for and there are none | yes |

"Yes" means the device is as your driver handed it over, with MSI off.
After a *successful* disconnect msi4nt leaves the command register's
Interrupt Disable bit **set**: a driver that then connects its line
clears it first. Value 11 is not used.
Every status with its exact conditions: [API](api.md), "Status codes".

## 6. Rules that bite

- **Serialise your calls.** msi4nt serialises only its own connects and
  disconnects. `MsgIrqConnect`, `MsgIrqReArm` and `MsgIrqDisconnect` on
  one function must not overlap: the example takes one lock around each.
- **`PASSIVE_LEVEL`, no system affinity of your own.** Every call but
  `MsgIrqReadHistory` runs at `PASSIVE_LEVEL` from a thread whose
  affinity you have not set: msi4nt binds the thread to one processor
  and back.
- **Masked whenever the connection changes**: before a connect, a
  re-arm and a disconnect; unmasked only after one succeeds.
- **One connection per PCI function.** A second one is `IN_USE`.
- **Never MSI and INTx at once.** Hold no INTx connection while you ask
  for MSI; connect the line only after a status that allows it.
- **Only a private line is borrowed.** Pass `PIN_PRIVATE` only from a
  setting that is off by default and documented as "this device's IRQ
  is not shared with any other device". On a line that is shared after
  all, the other devices on it stop working or the line storms.
- **The brake.** On a claimed interrupt, msi4nt counts the entries your
  ISR answers `FALSE`; after 1000 in a row (by default) it stops calling
  the ISR for good. Your driver sees it as `BRAKED` from `MsgIrqReArm`,
  or as its own watchdog noticing silence and `MsgIrqIsaQuery` saying
  `Braked`: then mask, disconnect, release, and go on without MSI until
  the next start. A genuine message is lost until then too.
- **Sharing a claim.** A claim is exclusive unless the driver sets
  `MSGIRQ_ISA_FLAG_SHARE`; a shared claim has at most 2 functions by
  default (up to 16), all of one driver. It takes an IRQ of its own while
  one is free and joins only then; with `MSGIRQ_ISA_FLAG_JOIN_FIRST` as
  well it joins your driver's fullest claim with room first and takes a
  fresh IRQ only when none has room, which leaves the spare IRQs to other
  drivers. Without `MSGIRQ_ISA_FLAG_SHARE` every function gets an IRQ of
  its own or nothing.
- **The upper pool's budget.** A driver may have at most 16 different
  I/O APIC inputs above 23 translated per boot (1 to 32), counted across
  its unloads and reinstalls; leave the pool off on XP x64, where an
  edge on such an input reaches no routine.
- **Removal.** `ABSENT_OK` and `ABSENT_ONLY` only at a removal Windows
  reported; `ABSENT_OK` only for a function made quiet. Your
  configuration routine (in a hosted build) must really ask the bus:
  one that answers all ones for a device it believes removed would make
  msi4nt release a device that may still send.
- **Power.** Close the gate and run the DPC down before the device
  leaves D0; re-arm after every return to D0, from a work item, and only
  then open the gate.
- **After a stop, no register.** A remove that follows a stop or a
  surprise removal must not mask or unmap again.
- **Stay loaded** after a quarantine or a kept claim.
- **Vista and later** grant the messages your INF allows
  (`MSISupported` = 1 under `Interrupt Management\
  MessageSignaledInterruptProperties`), possibly more than one: service
  every message `MessageCount` reports ([integration](integration.md),
  "Vista and later").

The complete list, with the reasons: [API](api.md), "Rules for clients".

## 7. Diagnosing

- **The published state.** On NT 3.1 to 4.0 (class 4 under any eligible
  WDM layer, or the legacy build) and on 2000 and later, each copy of msi4nt
  writes, with no code of yours, what each call did to each function
  into the volatile registry key `HKLM\HARDWARE\msi4nt-state\<copy>\
  <bus>_<dev>_<func>`, gone at the restart ([API](api.md), "The
  published state"). `MSI4NT_NO_PUBLISH` opts out. This supersedes the
  older class-4 and legacy exclusions (owner, 2026-11-27); publication
  guest readings on NT 3.1, 3.5, 3.51 and 4.0 remain owed under
  rdc-winwdm and with the legacy build alone.
- **The event history.** Each copy also keeps its last events in order
  (64 by default): every claim with the reason each IRQ was or was not
  taken, every connect with its vector and IRQL, every refusal with its
  status, re-arms, the brake, "not mine" answers. Your driver can read
  it with `MsgIrqReadHistory`, and it is copied into the registry as
  one value, `History`, of the copy's own key,
  `HKLM\HARDWARE\msi4nt-state\<copy>` ([API](api.md), "The event history").
- **MSI4NT Monitor** (`M4NMON.EXE`, [getting started](getting-started.md))
  shows the published state and the history of every driver's copy,
  with no demo driver needed.
- **`MSI4NT_TRACE(args)`**, defined as `DbgPrint args`, prints the
  library's own steps.
- **For a report**, send `M4NMON /save <file>`'s text, what your driver
  logged (the status of each call, and the claim's `Result.Irq` and
  `Reason[]`), the HAL (Device Manager > Computer), the device and the
  board.

## 8. Other builds

The default x86 WDM build is one driver binary for 2000, XP and NT 3.x/4.0
under a WDM layer answering the 2000-style names (rdc-winwdm's
`WDMHOST.SYS` with its record 0045; [design record 14](../contributing/design/14-one-wdm-image.md));
use the [integration](integration.md) recipe for the required host,
initialization from start in the System process, PIC flags and APIC limits.
The example above initializes in `DriverEntry` for its native targets;
a driver also targeting WDMHOST moves that call to its first start.
In QEMU, the WDM sample passed on NT 3.1 and 3.51 Standard PC
and NT 4.0 SP1 under WDMHOST.
[Route results](../RESULTS.md#automatic-isa-claim-and-msgping-route-overrides)

Class 4 needs WDM 1.10, `PsGetVersion` major 3 or 4 and resolved
`KeSetSystemAffinityThread`,
`KeQueryActiveProcessors` and `KeGetCurrentProcessorNumber`, with an
arrival look at each binding. Any WDM layer passing these checks can
serve it. WDMHOST needs record 0045, sections 3.1, 3.2 and 3.7 (no
release with it yet); an older host missing the processor-number name
is refused. A no-op binding on one processor is correct. The PIC path
also needs `KeQueryActiveProcessors() == 1h` and the library's own
HAL/local-APIC checks. MSI only when the driver asks through msi4nt's
connect; no registry switch. Native non-WDM drivers keep the classic
build, `MSI4NT_CLASSIC_NT`: one image for NT 3.1 to 4.0 ([design record
15](../contributing/design/15-one-classic-image.md)), and work without
any WDM layer.

- **A hosted build** (`MSI4NT_LOADS_ON_9X`), for one x86 image that also
  loads on 95/98/ME (record 14, Q27 (b), decided 2026-11-27): [integration](integration.md), "Hosted builds".
- **amd64** (XP x64 and Server 2003 x64): the same header and calls, built
  with WDK 7.1.
- **Vista and later**: [API](api.md), "Vista and later: native
  forwarding".
- **Classic NT drivers and KMDF drivers**: [integration](integration.md).

## 9. Where to read more

| Question | Document |
|---|---|
| Every structure, function, status and rule | [API](api.md) |
| Other driver models, imports by build, xHCI98 | [integration](integration.md) |
| The demo and its window | [MSI4NT Monitor](msi4nt-monitor.md) |
| How delivery works | [design record 01](../contributing/design/01-fake-irq.md) |
| The claimed interrupt | [design record 05](../contributing/design/05-extra-interrupt.md) |
| The published state, the history | [design records 07 and 08](../contributing/design/README.md) |
| Which HAL is which | [NT HAL matrix](../msi-info/nt-hal-matrix.md) |
