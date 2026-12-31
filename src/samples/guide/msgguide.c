/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msgguide.c - the smallest complete msi4nt client: a WDM function driver
 * for one PCI function, as docs/using/developer-guide.md walks through it.
 *
 * Everything that is about the device itself is in the routines marked
 * "your device"; a real driver puts its own code there. The rest is what
 * every msi4nt client does: initialise, take a vector (a claimed ISA
 * interrupt, or the device's own line when the user says it is not
 * shared), connect, re-arm after each return to D0, and disconnect and
 * release at every stop and removal - and keep its ISR and DPC away from
 * the device whenever the device cannot answer.
 *
 * src/samples/guide/build.cmd compiles it for x86 and amd64 and checks
 * that the guide's quotes of it are its text. It is a teaching example:
 * there is no INF, and it is not meant to be installed as it is.
 */

/* guide-begin include */
#include <ntddk.h>

#define MSI4NT_IMPLEMENTATION     /* in exactly one .c file of the driver */
#include "msi4nt.h"
/* guide-end include */

#include "resolve.h"

#define GD_TAG 0x6447734DUL             /* 'dGsM': a number, since GCC warns of four characters */

typedef struct _GD_EXT {
    PDEVICE_OBJECT Self, Lower, Pdo;
    ULONG Bus, Dev, Func;               /* the function's PCI location */
    MSGIRQ_LINE_RESOURCE Line;          /* its own line, from the start's resources */
    BOOLEAN OwnLine;                    /* the user's setting: borrow the line (its IRQ is not shared) */
    BOOLEAN Claimed;                    /* an ISA claim is held */
    BOOLEAN Released;                   /* a query-stop ended the connection */
    BOOLEAN Reconnect;                  /* a cancelled stop waits for D0 to connect again */
    BOOLEAN Failed;                     /* delivery lost: reported to the PnP manager */
    BOOLEAN Mapped;                     /* the registers are mapped (GdDeviceStart until GdDeviceStop) */
    BOOLEAN Powered;                    /* the device is in D0 */
    volatile BOOLEAN Open;              /* the ISR and the DPC may touch the device */
    PMSGIRQ_MESSAGE_INFO Info;          /* the connection, while there is one */
    PVOID Device;                       /* your device's own state (its registers) */
    PIO_WORKITEM D0Work;
    PIRP D0Irp;                         /* the D0 IRP, held until the re-arm is done */
#if defined(MSI4NT_X86)
    SF_REMOVE_LOCK RemoveLock;
#else
    IO_REMOVE_LOCK RemoveLock;          /* power IRPs and the re-arm still in flight */
#endif
    KEVENT Lock;                        /* one msi4nt call, one state change at a time */
    KDPC Dpc;
} GD_EXT;

static PDRIVER_OBJECT GdDriver;

/* The client serialises its msi4nt calls and its state changes on one
   function: PnP, power and the re-arm work item take this lock
   (PASSIVE_LEVEL). */
static VOID GdLock(GD_EXT *x)
{
    KeWaitForSingleObject(&x->Lock, Executive, KernelMode, FALSE, NULL);
}

static VOID GdUnlock(GD_EXT *x)
{
    KeSetEvent(&x->Lock, IO_NO_INCREMENT, FALSE);
}

/* Delivery is gone: IRP_MN_QUERY_PNP_DEVICE_STATE says so from now on. */
static VOID GdFail(GD_EXT *x)
{
    x->Failed = TRUE;
    IoInvalidateDeviceState(x->Pdo);
}

/* ---- Your device -------------------------------------------------------- */

#if defined(GD_TEST_DEVICE)
#include "gdtest.h"                     /* the project's own test build of this example */
#else
/* At the start, after the bus driver: map the device's registers from the
   translated resources, with every interrupt cause masked. */
static NTSTATUS GdDeviceStart(GD_EXT *x, PCM_RESOURCE_LIST Translated)
{
    UNREFERENCED_PARAMETER(x);
    UNREFERENCED_PARAMETER(Translated);
    return STATUS_SUCCESS;
}

/* At stop and removal, once nothing can touch the device: unmap them. */
static VOID GdDeviceStop(GD_EXT *x)
{
    UNREFERENCED_PARAMETER(x);
}

/* Every interrupt cause of the device off (its interrupt enable register). */
static VOID GdMaskCauses(GD_EXT *x)
{
    UNREFERENCED_PARAMETER(x);
}

/* The causes on again: only once msi4nt has connected or re-armed. */
static VOID GdUnmaskCauses(GD_EXT *x)
{
    UNREFERENCED_PARAMETER(x);
}

/* In the ISR: read and acknowledge the device's interrupt status; TRUE
   when the device had something, FALSE when it had nothing. */
static BOOLEAN GdTakeInterrupt(GD_EXT *x)
{
    UNREFERENCED_PARAMETER(x);
    return FALSE;
}

/* In the DPC: the work the interrupt asked for. */
static VOID GdDeviceWork(GD_EXT *x)
{
    UNREFERENCED_PARAMETER(x);
}
#endif

/* guide-begin hw */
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
/* guide-end hw */

/* ---- Configuration space, for the Bus Master Enable bit ----------------- */

static NTSTATUS GdConfig(GD_EXT *x, BOOLEAN Read, ULONG Offset, PVOID Buffer, ULONG Length)
{
    IO_STATUS_BLOCK io;

    MsgIrqpPnpConfigRequest(x->Pdo, Read, Offset, Buffer, Length, &io);
    if (NT_SUCCESS(io.Status) && io.Information != Length)
        return STATUS_UNSUCCESSFUL;         /* a short transfer is a failure */
    return io.Status;
}

/* Bus Master Enable off, so that the function sends nothing more. */
static VOID GdStopBusMaster(GD_EXT *x)
{
    USHORT cmd;

    if (NT_SUCCESS(GdConfig(x, TRUE, 4, &cmd, 2))) {
        cmd &= (USHORT)~4;
        (VOID)GdConfig(x, FALSE, 4, &cmd, 2);
    }
}

/* guide-begin quiet */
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
/* guide-end quiet */

/* ---- The ISR, the DPC and the gate between them and the device --------- */

/* guide-begin isr */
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
/* guide-end isr */

/* guide-begin gate */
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
/* guide-end gate */

/* ---- Connecting ---------------------------------------------------------- */

/* guide-begin params */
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
/* guide-end params */

/* guide-begin claim */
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
/* guide-end claim */

/* guide-begin disconnect */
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
/* guide-end disconnect */

/* guide-begin fallback */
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
/* guide-end fallback */

/* guide-begin connect */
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
/* guide-end connect */

/* ---- Power ---------------------------------------------------------------- */

/* guide-begin rearm */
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
/* guide-end rearm */

/* The driver is its device's power policy owner: each system set-power
   IRP, once the lower drivers have it, becomes a device set-power (D0 for
   the working state, else D3). */
static VOID NTAPI GdDevDone(PDEVICE_OBJECT Fdo, UCHAR Minor, POWER_STATE State, PVOID Context,
                            PIO_STATUS_BLOCK Io)
{
    PIRP s = (PIRP)Context;
    GD_EXT *x = (GD_EXT *)s->Tail.Overlay.DriverContext[0];

    UNREFERENCED_PARAMETER(Fdo);
    UNREFERENCED_PARAMETER(Minor);
    if (State.DeviceState == PowerDeviceD0 && !NT_SUCCESS(Io->Status) && x->Info != NULL)
        GdFail(x);                          /* the device did not come back to D0 */
    PoStartNextPowerIrp(s);
    IoCompleteRequest(s, IO_NO_INCREMENT);
    IoReleaseRemoveLock(&x->RemoveLock, s);
}

static NTSTATUS NTAPI GdSysDone(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Context)
{
    GD_EXT *x = (GD_EXT *)Context;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    POWER_STATE ps;

    UNREFERENCED_PARAMETER(Fdo);
    if (!NT_SUCCESS(Irp->IoStatus.Status)) {
        PoStartNextPowerIrp(Irp);
        IoReleaseRemoveLock(&x->RemoveLock, Irp);
        return STATUS_SUCCESS;
    }
    ps.DeviceState = sp->Parameters.Power.State.SystemState == PowerSystemWorking ? PowerDeviceD0
                                                                                  : PowerDeviceD3;
    Irp->Tail.Overlay.DriverContext[0] = x;     /* for GdDevDone */
    if (!NT_SUCCESS(PoRequestPowerIrp(x->Pdo, IRP_MN_SET_POWER, ps, GdDevDone, Irp, NULL))) {
        if (ps.DeviceState == PowerDeviceD0 && x->Info != NULL)
            GdFail(x);                      /* no D0, so no re-arm */
        PoStartNextPowerIrp(Irp);
        IoReleaseRemoveLock(&x->RemoveLock, Irp);
        return STATUS_SUCCESS;
    }
    return STATUS_MORE_PROCESSING_REQUIRED;     /* GdDevDone completes it */
}

/* guide-begin power */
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
/* guide-end power */

/* ---- Plug and Play -------------------------------------------------------- */

static NTSTATUS NTAPI GdDone(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Context)
{
    UNREFERENCED_PARAMETER(Fdo);
    UNREFERENCED_PARAMETER(Irp);
    KeSetEvent((PKEVENT)Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS GdForwardAndWait(GD_EXT *x, PIRP Irp)
{
    KEVENT ev;
    NTSTATUS st;

    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, GdDone, &ev, TRUE, TRUE, TRUE);
    st = IoCallDriver(x->Lower, Irp);
    if (st == STATUS_PENDING) {
        KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
        st = Irp->IoStatus.Status;
    }
    return st;
}

/* The user's setting, in the device's driver key: 1 = the device's IRQ is
   not shared with any other device, so its own line may be borrowed.
   Off by default. */
static BOOLEAN GdOwnLineSetting(GD_EXT *x)
{
    UNICODE_STRING name;
    HANDLE key;
    ULONG got, buf[(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)) / sizeof(ULONG) + 1];
    PKEY_VALUE_PARTIAL_INFORMATION v = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    BOOLEAN on = FALSE;

    if (!NT_SUCCESS(IoOpenDeviceRegistryKey(x->Pdo, PLUGPLAY_REGKEY_DRIVER, KEY_READ, &key)))
        return FALSE;
    RtlInitUnicodeString(&name, L"MsiOwnLine");
    if (NT_SUCCESS(ZwQueryValueKey(key, &name, KeyValuePartialInformation, v, sizeof(buf), &got)) &&
        v->Type == REG_DWORD && v->DataLength == sizeof(ULONG))
        on = (BOOLEAN)(*(ULONG *)v->Data == 1);
    ZwClose(key);
    return on;
}

/* guide-begin start */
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
/* guide-end start */

/* guide-begin pnp */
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
/* guide-end pnp */

static NTSTATUS NTAPI GdPass(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    GD_EXT *x = (GD_EXT *)Fdo->DeviceExtension;

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(x->Lower, Irp);
}

static NTSTATUS NTAPI GdAddDevice(PDRIVER_OBJECT Driver, PDEVICE_OBJECT Pdo)
{
    PDEVICE_OBJECT fdo;
    GD_EXT *x;
    NTSTATUS st;

#if defined(MSI4NT_X86)
    if (!SnServices())
        return STATUS_NOT_SUPPORTED;
#endif
    st = IoCreateDevice(Driver, sizeof(GD_EXT), NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &fdo);
    if (!NT_SUCCESS(st))
        return st;
    x = (GD_EXT *)fdo->DeviceExtension;
    RtlZeroMemory(x, sizeof(*x));
    x->Self = fdo;
    x->Pdo = Pdo;
    x->D0Work = IoAllocateWorkItem(fdo);
    x->Lower = IoAttachDeviceToDeviceStack(fdo, Pdo);
    if (x->D0Work == NULL || x->Lower == NULL) {
        if (x->D0Work != NULL)
            IoFreeWorkItem(x->D0Work);
        if (x->Lower != NULL)
            IoDetachDevice(x->Lower);
        IoDeleteDevice(fdo);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    KeInitializeDpc(&x->Dpc, GdDpc, x);
    IoInitializeRemoveLock(&x->RemoveLock, GD_TAG, 0, 0);
    KeInitializeEvent(&x->Lock, SynchronizationEvent, TRUE);
    fdo->Flags |= DO_POWER_PAGABLE;
    fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

/* guide-begin entry */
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
/* guide-end entry */
