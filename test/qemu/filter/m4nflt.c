/* SPDX-License-Identifier: MPL-2.0 */
/*
 * m4nflt.c - TEST SCAFFOLDING, in no release: a lower filter driver for the
 * edu test device of test/qemu, under the samples' driver (msgsmpl.sys) or
 * the test driver (msgtest.sys). It exists to make Windows send the
 * lifecycle requests a guest does not produce by itself, and to record
 * what was sent (docs/contributing/build-and-test.md, "The test filter").
 * It is installed only by the rig's own INFs (test/qemu/guest/M4NF*.INF),
 * only in a throwaway guest, and it is no part of msi4nt, of its samples
 * or of anything a user is given.
 *
 * It sits between the function driver and the bus driver, so every
 * request it sees has been seen by the function driver first. It passes
 * everything down unchanged, except what its program m4nfltc.exe has
 * asked for through the control device \\.\M4NFLT (m4nflt.h):
 *
 *   - armed, it completes the next IRP_MN_QUERY_STOP_DEVICE,
 *     IRP_MN_QUERY_REMOVE_DEVICE or IRP_MN_QUERY_POWER (system or device)
 *     with STATUS_UNSUCCESSFUL, once for each time it was armed: the
 *     veto is the filter's, what Windows sends after it is Windows';
 *   - it reports PnP device state bits once (IoInvalidateDeviceState,
 *     then its answer to IRP_MN_QUERY_PNP_DEVICE_STATE): "failed",
 *     "resource requirements changed", or both, which by Microsoft's
 *     documentation of the two bits together has the device stopped and
 *     started;
 *   - it keeps, for the function driver above it, what the program has
 *     armed for the next resource requirements: the memory range to
 *     "anywhere below where it is now", or the interrupt to one given
 *     number, so that the start after a stop comes with other resources
 *     than the start before. The filter itself passes
 *     IRP_MN_FILTER_RESOURCE_REQUIREMENTS down as it came, as a filter
 *     must, and changes neither the list nor the status. The list is
 *     changed by the function driver, in the test build of it that the
 *     filter's rows install (m4nreq.h), on the request's way back up
 *     and only when the drivers below did not fail it; that build asks
 *     the filter what is armed and has its steps written into the
 *     filter's log, in lines that name it;
 *   - it asks for a device power state itself (PoRequestPowerIrp), and
 *     holds the next device set-power below D0 for a given time or until
 *     the device's removal reaches it, whichever is first;
 *   - it holds the next device set-power to D0 instead, and when the
 *     remove reaches it first it passes the remove down, returns, and
 *     completes the held request itself two seconds later, as a lower
 *     driver that completes a request late; it logs whether the function
 *     driver was still attached above it then (m4nflt.h, M4NFLT_HOLD_D0_LATE);
 *   - it asks for D0 and, as that request passes it on its way back up,
 *     for D3 at once ("chain"): a set-power out of D0 that is waiting
 *     when the function driver lets the next power request start.
 *
 *   - for the removal rows, where the device sits behind a PCI Express
 *     port of the emulated machine, it switches that port's slot off
 *     ("cut"): power off with the power indicator off, on which the
 *     emulator completes its hot-unplug and the device is gone, or with
 *     the indicator left on, on which the emulator keeps the device
 *     without power and it reads all ones. That is a write to the port's
 *     Slot Control, through the HAL, and the only write the filter makes
 *     to any configuration space. On the i440FX machine, which has no
 *     such port, "cut eject" has the emulator's ACPI PCI hot-plug
 *     controller eject the device's slot on the root bus instead: two
 *     writes to that controller's I/O ports (m4nflt.h).
 *
 * It touches nothing of the device itself: no register, no configuration
 * space.
 * It keeps a log of the requests it was sent, in memory, which the
 * program reads; a line that begins with "!" is one of the requests the
 * rows compare, a line that begins with "." any other request.
 *
 * The control device is made in DriverEntry and never deleted, so the
 * driver stays loaded until the guest is restarted; a guest that had the
 * filter installed is not a clean guest again (the device's LowerFilters
 * value stays), and is thrown away.
 *
 * Written from Microsoft's driver documentation of the requests named
 * above; the edu device is QEMU's (docs/specs/edu.rst in its tree).
 */

#include <ntddk.h>
#include <stdarg.h>
#include <stdio.h>
#include "m4nflt.h"

typedef struct _FL_EXT {
    PDEVICE_OBJECT Self;
    PDEVICE_OBJECT Pdo;
    PDEVICE_OBJECT Lower;
    IO_REMOVE_LOCK RemoveLock;
    BOOLEAN HaveMem, HaveIrq;
    PHYSICAL_ADDRESS Mem;           /* the raw memory range of the last start */
    ULONG MemLength;
    ULONG Irq;                      /* the raw interrupt of the last start */
    PIRP Held;                      /* the device set-power being held */
    PIO_WORKITEM HoldItem;
    ULONG HoldMs;
    BOOLEAN HeldLate;               /* the held one is a D0 (M4NFLT_HOLD_D0_LATE) */
    BOOLEAN LateRemove;             /* the remove went down before it: the work item completes it,
                                       and then detaches and deletes this device */
    BOOLEAN Chain;                  /* the next D0 on its way back up is followed by a D3 */
    BOOLEAN Removing;               /* a removal has begun: nothing is held from here */
    KEVENT HoldRelease, HoldDone;
} FL_EXT;

static PDEVICE_OBJECT FlControl;
static KSPIN_LOCK FlLock;
static FL_EXT *FlDev;               /* the filtered device the commands go to: the newest */
static ULONG FlArm[M4NFLT_ARM_COUNT];
static ULONG FlHoldMs, FlHoldKind, FlReport, FlMove, FlMoveIrq;
static char FlLogText[M4NFLT_LOG_SIZE];
static ULONG FlLogUsed, FlLogLost;

static VOID FlLog(char Mark, const char *Format, ...)
{
    char line[200];
    va_list ap;
    int n;
    KIRQL irql;

    line[0] = Mark;
    va_start(ap, Format);
    n = _vsnprintf(line + 1, sizeof(line) - 3, Format, ap);
    va_end(ap);
    if (n < 0)
        n = sizeof(line) - 3;
    line[++n] = '\n';
    n++;
    KeAcquireSpinLock(&FlLock, &irql);
    if (FlLogUsed + (ULONG)n <= sizeof(FlLogText)) {
        RtlCopyMemory(FlLogText + FlLogUsed, line, n);
        FlLogUsed += n;
    } else {
        FlLogLost++;
    }
    KeReleaseSpinLock(&FlLock, irql);
}

/* Takes one of what was armed; FALSE when nothing was. */
static BOOLEAN FlTake(ULONG What)
{
    KIRQL irql;
    BOOLEAN take;

    KeAcquireSpinLock(&FlLock, &irql);
    take = (BOOLEAN)(FlArm[What] != 0);
    if (take)
        FlArm[What]--;
    KeReleaseSpinLock(&FlLock, irql);
    return take;
}

static NTSTATUS FlComplete(PIRP Irp, NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static NTSTATUS FlDone(PDEVICE_OBJECT Device, PIRP Irp, PVOID Context)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Irp);
    KeSetEvent((PKEVENT)Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS FlForwardWait(FL_EXT *x, PIRP Irp)
{
    KEVENT ev;

    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, FlDone, &ev, TRUE, TRUE, TRUE);
    if (IoCallDriver(x->Lower, Irp) == STATUS_PENDING)
        KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
    return Irp->IoStatus.Status;
}

static NTSTATUS FlSkip(FL_EXT *x, PIRP Irp)
{
    NTSTATUS st;

    IoSkipCurrentIrpStackLocation(Irp);
    st = IoCallDriver(x->Lower, Irp);
    IoReleaseRemoveLock(&x->RemoveLock, Irp);
    return st;
}

/* The resources of a start, as the request carries them: the raw memory
   range and interrupt, and the translated vector and level. */
static VOID FlStarted(FL_EXT *x, PIO_STACK_LOCATION sp)
{
    PCM_RESOURCE_LIST raw = sp->Parameters.StartDevice.AllocatedResources;
    PCM_RESOURCE_LIST tr = sp->Parameters.StartDevice.AllocatedResourcesTranslated;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR d;
    ULONG n, irq = 0, vector = 0, level = 0;

    x->HaveMem = x->HaveIrq = FALSE;
    if (raw != NULL && raw->Count != 0) {
        for (n = 0; n < raw->List[0].PartialResourceList.Count; n++) {
            d = &raw->List[0].PartialResourceList.PartialDescriptors[n];
            if (d->Type == CmResourceTypeMemory && !x->HaveMem) {
                x->Mem = d->u.Memory.Start;
                x->MemLength = d->u.Memory.Length;
                x->HaveMem = TRUE;
            } else if (d->Type == CmResourceTypeInterrupt && !x->HaveIrq) {
                irq = x->Irq = d->u.Interrupt.Vector;
                x->HaveIrq = TRUE;
            }
        }
    }
    if (tr != NULL && tr->Count != 0) {
        for (n = 0; n < tr->List[0].PartialResourceList.Count; n++) {
            d = &tr->List[0].PartialResourceList.PartialDescriptors[n];
            if (d->Type == CmResourceTypeInterrupt) {
                vector = d->u.Interrupt.Vector;
                level = d->u.Interrupt.Level;
                break;
            }
        }
    }
    if (x->HaveMem && x->HaveIrq)
        FlLog('!', "pnp start: succeeded below; memory %08lx length %lx, interrupt %lu (vector %lxh, IRQL %lu)",
              x->Mem.LowPart, x->MemLength, irq, vector, level);
    else
        FlLog('!', "pnp start: succeeded below; memory %s, interrupt %s", x->HaveMem ? "given" : "none",
              x->HaveIrq ? "given" : "none");
}

/* The held set-power on its way back up: it was marked pending here. */
static NTSTATUS FlHeldDone(PDEVICE_OBJECT Device, PIRP Irp, PVOID Context)
{
    UNREFERENCED_PARAMETER(Device);
    PoStartNextPowerIrp(Irp);
    IoReleaseRemoveLock(&((FL_EXT *)Context)->RemoveLock, Irp);
    return STATUS_SUCCESS;
}

/* The held set-power let go: by its time, or by the removal. */
static VOID FlHoldWork(PDEVICE_OBJECT Device, PVOID Context)
{
    FL_EXT *x = (FL_EXT *)Context;
    LARGE_INTEGER due;
    PIRP irp;
    KIRQL irql;
    BOOLEAN late;
    NTSTATUS st;

    UNREFERENCED_PARAMETER(Device);
    due.QuadPart = -(LONGLONG)x->HoldMs * 10000;
    st = KeWaitForSingleObject(&x->HoldRelease, Executive, KernelMode, FALSE, &due);
    /* the hold ends under the lock it was published under: a removal
       that comes now either saw it, and waits for HoldDone, or sees none */
    KeAcquireSpinLock(&FlLock, &irql);
    irp = x->Held;
    late = x->LateRemove;
    if (!late)
        x->Held = NULL;
    KeReleaseSpinLock(&FlLock, irql);
    if (late) {
        /* M4NFLT_HOLD_D0_LATE, and the remove has gone down and come back:
           the request is completed here, late, and never passed down. The
           remove handler left the device to this routine. */
        due.QuadPart = -(LONGLONG)M4NFLT_LATE_MS * 10000;
        KeDelayExecutionThread(KernelMode, FALSE, &due);
        FlLog('!', "power set device D0: completed by the filter %lu ms after the remove went down; the "
              "function driver above is %s", (ULONG)M4NFLT_LATE_MS,
              x->Self->AttachedDevice != NULL ? "still attached: it waited for this request"
                                              : "NO LONGER ATTACHED: its completion routine is given a device it let go");
        PoStartNextPowerIrp(irp);
        irp->IoStatus.Status = STATUS_SUCCESS;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        IoDetachDevice(x->Lower);
        IoFreeWorkItem(x->HoldItem);        /* this routine's own item: nothing reads it after this */
        IoDeleteDevice(x->Self);
        return;
    }
    FlLog('!', "power set device: let go %s, passed down",
          st == STATUS_TIMEOUT ? "after its time" : "because the removal arrived");
    IoCopyCurrentIrpStackLocationToNext(irp);
    IoSetCompletionRoutine(irp, FlHeldDone, x, TRUE, TRUE, TRUE);
    (VOID)PoCallDriver(x->Lower, irp);
    KeSetEvent(&x->HoldDone, IO_NO_INCREMENT, FALSE);
}

/* A removal: from here no set-power is held any more, and one that is
   held goes down before the removal does. The decision and the signal
   are made under the lock a hold is published under, so the removal
   cannot miss a hold and its signal cannot be cleared after it was
   given. TRUE when a set-power was held. */
static BOOLEAN FlLetGo(FL_EXT *x)
{
    KIRQL irql;
    BOOLEAN held;

    KeAcquireSpinLock(&FlLock, &irql);
    x->Removing = TRUE;
    held = (BOOLEAN)(x->Held != NULL);
    if (held)
        KeSetEvent(&x->HoldRelease, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&FlLock, irql);
    if (held)
        KeWaitForSingleObject(&x->HoldDone, Executive, KernelMode, FALSE, NULL);
    return held;
}

/* A power request passed down, on its way back up: the next one may
   start, and the request's hold on the remove lock ends here. */
static VOID FlAsked(PDEVICE_OBJECT Device, UCHAR Minor, POWER_STATE State, PVOID Context,
                    PIO_STATUS_BLOCK Io);

static NTSTATUS FlPowerDone(PDEVICE_OBJECT Device, PIRP Irp, PVOID Context)
{
    FL_EXT *x = (FL_EXT *)Context;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    POWER_STATE ps;
    BOOLEAN chain = FALSE;
    KIRQL irql;

    UNREFERENCED_PARAMETER(Device);
    if (Irp->PendingReturned)
        IoMarkIrpPending(Irp);
    if (sp->MinorFunction == IRP_MN_SET_POWER && sp->Parameters.Power.Type == DevicePowerState &&
        sp->Parameters.Power.State.DeviceState == PowerDeviceD0 && NT_SUCCESS(Irp->IoStatus.Status)) {
        KeAcquireSpinLock(&FlLock, &irql);
        chain = x->Chain;
        x->Chain = FALSE;
        KeReleaseSpinLock(&FlLock, irql);
    }
    if (chain) {
        /* "chain": the D3 is asked for here, below the function driver and
           before it sees its D0 completed, so it is waiting when that
           driver lets the next power request start */
        FlLog('!', "power set device D0: on its way back up through the filter, which asks for D3 at once "
              "(PoRequestPowerIrp)");
        ps.DeviceState = PowerDeviceD3;
        (VOID)PoRequestPowerIrp(x->Pdo, IRP_MN_SET_POWER, ps, FlAsked, NULL, NULL);
    }
    PoStartNextPowerIrp(Irp);
    IoReleaseRemoveLock(&x->RemoveLock, Irp);
    return STATUS_SUCCESS;
}

static const char *FlPnpName(UCHAR Minor)
{
    switch (Minor) {
    case IRP_MN_START_DEVICE: return "start";
    case IRP_MN_QUERY_REMOVE_DEVICE: return "query-remove";
    case IRP_MN_REMOVE_DEVICE: return "remove";
    case IRP_MN_CANCEL_REMOVE_DEVICE: return "cancel-remove";
    case IRP_MN_STOP_DEVICE: return "stop";
    case IRP_MN_QUERY_STOP_DEVICE: return "query-stop";
    case IRP_MN_CANCEL_STOP_DEVICE: return "cancel-stop";
    case IRP_MN_SURPRISE_REMOVAL: return "surprise-removal";
    }
    return NULL;
}

static NTSTATUS FlPnp(FL_EXT *x, PIRP Irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    UCHAR minor = sp->MinorFunction;
    ULONG report;
    PIRP late = NULL;
    KIRQL irql;
    NTSTATUS st;

    st = IoAcquireRemoveLock(&x->RemoveLock, Irp);
    if (!NT_SUCCESS(st))
        return FlComplete(Irp, st);
    switch (minor) {
    case IRP_MN_START_DEVICE:
        st = FlForwardWait(x, Irp);
        if (NT_SUCCESS(st))
            FlStarted(x, sp);
        else
            FlLog('!', "pnp start: failed below, status %08lx", st);
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        IoReleaseRemoveLock(&x->RemoveLock, Irp);
        return st;
    case IRP_MN_QUERY_STOP_DEVICE:
    case IRP_MN_QUERY_REMOVE_DEVICE:
        if (FlTake(minor == IRP_MN_QUERY_STOP_DEVICE ? M4NFLT_ARM_QUERY_STOP : M4NFLT_ARM_QUERY_REMOVE)) {
            FlLog('!', "pnp %s: FAILED BY THE FILTER, as armed (STATUS_UNSUCCESSFUL)", FlPnpName(minor));
            (VOID)FlComplete(Irp, STATUS_UNSUCCESSFUL);
            IoReleaseRemoveLock(&x->RemoveLock, Irp);
            return STATUS_UNSUCCESSFUL;
        }
        FlLog('!', "pnp %s: passed down", FlPnpName(minor));
        return FlSkip(x, Irp);
    case IRP_MN_CANCEL_STOP_DEVICE:
    case IRP_MN_CANCEL_REMOVE_DEVICE:
    case IRP_MN_STOP_DEVICE:
        FlLog('!', "pnp %s: passed down", FlPnpName(minor));
        return FlSkip(x, Irp);
    case IRP_MN_SURPRISE_REMOVAL:
        FlLog('!', "pnp surprise-removal: passed down");
        (VOID)FlLetGo(x);
        return FlSkip(x, Irp);
    case IRP_MN_REMOVE_DEVICE:
        /* the line is written when it is known which it is: before the
           held request's own line when one is held */
        KeAcquireSpinLock(&FlLock, &irql);
        report = (ULONG)(x->Held != NULL);
        if (report && x->HeldLate) {
            /* M4NFLT_HOLD_D0_LATE: decided under the lock the hold was
               published under; the work item reads LateRemove under it */
            late = x->Held;
            x->LateRemove = TRUE;
            x->Removing = TRUE;
            if (FlDev == x)
                FlDev = NULL;
        }
        KeReleaseSpinLock(&FlLock, irql);
        if (late != NULL) {
            FlLog('!', "pnp remove: a device set-power to D0 is held here; the remove is passed down first, "
                  "and the held request completed after it");
            /* the held request no longer counts against the device: the
               work item completes it, and the device is its to delete */
            IoReleaseRemoveLock(&x->RemoveLock, late);
            IoReleaseRemoveLockAndWait(&x->RemoveLock, Irp);
            IoSkipCurrentIrpStackLocation(Irp);
            st = IoCallDriver(x->Lower, Irp);
            KeSetEvent(&x->HoldRelease, IO_NO_INCREMENT, FALSE);    /* nothing of x after this */
            return st;
        }
        FlLog('!', "pnp remove%s", report ? ": a device set-power is held here" : ": passed down");
        (VOID)FlLetGo(x);
        KeAcquireSpinLock(&FlLock, &irql);
        if (FlDev == x)
            FlDev = NULL;
        KeReleaseSpinLock(&FlLock, irql);
        IoReleaseRemoveLockAndWait(&x->RemoveLock, Irp);
        IoSkipCurrentIrpStackLocation(Irp);
        st = IoCallDriver(x->Lower, Irp);
        IoDetachDevice(x->Lower);
        IoFreeWorkItem(x->HoldItem);
        IoDeleteDevice(x->Self);
        return st;
    case IRP_MN_QUERY_PNP_DEVICE_STATE:
        KeAcquireSpinLock(&FlLock, &irql);
        report = FlReport;
        FlReport = 0;
        KeReleaseSpinLock(&FlLock, irql);
        if (report != 0) {
            /* this driver's bits, set before the request goes on down */
            if (!NT_SUCCESS(Irp->IoStatus.Status))
                Irp->IoStatus.Information = 0;
            if (report & M4NFLT_REPORT_FAILED)
                Irp->IoStatus.Information |= PNP_DEVICE_FAILED;
            if (report & M4NFLT_REPORT_CHANGED)
                Irp->IoStatus.Information |= PNP_DEVICE_RESOURCE_REQUIREMENTS_CHANGED;
            Irp->IoStatus.Status = STATUS_SUCCESS;
            FlLog('!', "pnp query-pnp-device-state: answered by the filter:%s%s",
                  (report & M4NFLT_REPORT_FAILED) ? " failed" : "",
                  (report & M4NFLT_REPORT_CHANGED) ? " resource-requirements-changed" : "");
        } else {
            FlLog('.', "pnp query-pnp-device-state");
        }
        return FlSkip(x, Irp);
    case IRP_MN_FILTER_RESOURCE_REQUIREMENTS:
        /* a filter passes this one down as it came and does not complete
           it: what the program armed for it is the function driver's to
           ask for and to act on (FlAsk) */
        FlLog('.', "pnp filter-resource-requirements: passed down unchanged");
        return FlSkip(x, Irp);
    }
    FlLog('.', "pnp minor %02x", minor);
    return FlSkip(x, Irp);
}

static NTSTATUS FlPower(FL_EXT *x, PIRP Irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    BOOLEAN sys = (BOOLEAN)(sp->Parameters.Power.Type == SystemPowerState);
    ULONG state = (ULONG)sp->Parameters.Power.State.DeviceState;
    const char *what = sp->MinorFunction == IRP_MN_QUERY_POWER ? "query" : "set";
    ULONG hold = 0;
    KIRQL irql;
    NTSTATUS st;

    st = IoAcquireRemoveLock(&x->RemoveLock, Irp);
    if (!NT_SUCCESS(st)) {
        PoStartNextPowerIrp(Irp);
        return FlComplete(Irp, st);
    }
    if (sp->MinorFunction != IRP_MN_QUERY_POWER && sp->MinorFunction != IRP_MN_SET_POWER) {
        FlLog('.', "power minor %02x", sp->MinorFunction);
    } else if (sp->MinorFunction == IRP_MN_QUERY_POWER &&
               FlTake(sys ? M4NFLT_ARM_QUERY_SYSTEM : M4NFLT_ARM_QUERY_DEVICE)) {
        FlLog('!', "power query %s%lu: FAILED BY THE FILTER, as armed (STATUS_UNSUCCESSFUL)",
              sys ? "system S" : "device D", state - 1);
        PoStartNextPowerIrp(Irp);
        (VOID)FlComplete(Irp, STATUS_UNSUCCESSFUL);
        IoReleaseRemoveLock(&x->RemoveLock, Irp);
        return STATUS_UNSUCCESSFUL;
    } else {
        if (sp->MinorFunction == IRP_MN_SET_POWER && !sys) {
            /* the hold is published in one step under the lock: its
               events first, then the request; not once a removal has
               begun, and not while another is held; a set-power below D0
               or one to D0, as the hold was armed */
            KeAcquireSpinLock(&FlLock, &irql);
            if (x->Held == NULL && !x->Removing && FlHoldMs != 0 &&
                (state == (ULONG)PowerDeviceD0) == (FlHoldKind == M4NFLT_HOLD_D0_LATE)) {
                hold = FlHoldMs;
                FlHoldMs = 0;
                KeClearEvent(&x->HoldRelease);
                KeClearEvent(&x->HoldDone);
                x->HoldMs = hold;
                x->HeldLate = (BOOLEAN)(FlHoldKind == M4NFLT_HOLD_D0_LATE);
                IoMarkIrpPending(Irp);
                x->Held = Irp;
            }
            KeReleaseSpinLock(&FlLock, irql);
        }
        if (hold != 0) {
            FlLog('!', "power set device D%lu: HELD BY THE FILTER, as armed, for up to %lu ms", state - 1, hold);
            IoQueueWorkItem(x->HoldItem, FlHoldWork, DelayedWorkQueue, x);
            return STATUS_PENDING;
        }
        /* the system states are numbered from PowerSystemWorking = 1 (S0),
           the device states from PowerDeviceD0 = 1 */
        FlLog('!', "power %s %s%lu: passed down", what, sys ? "system S" : "device D", state - 1);
    }
    /* PoStartNextPowerIrp and the release of the remove lock are the
       completion routine's: not before the drivers below have completed
       the request */
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, FlPowerDone, x, TRUE, TRUE, TRUE);
    return PoCallDriver(x->Lower, Irp);
}

/* May run after the device it was asked for is gone: it touches nothing
   of a device. */
static VOID FlAsked(PDEVICE_OBJECT Device, UCHAR Minor, POWER_STATE State, PVOID Context,
                    PIO_STATUS_BLOCK Io)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Minor);
    UNREFERENCED_PARAMETER(Context);
    FlLog('!', "power: the set-power to D%lu the filter asked for was completed, status %08lx",
          (ULONG)State.DeviceState - 1, Io->Status);
}

/* Configuration space of another function than the device's own (the
   port's), through the HAL: the device's own stack is not the route to a
   bridge above it. */
static ULONG FlCfg(BOOLEAN Write, ULONG Bus, ULONG Dev, ULONG Func, ULONG Offset, PVOID Buffer, ULONG Length)
{
    PCI_SLOT_NUMBER slot;

    slot.u.AsULONG = 0;
    slot.u.bits.DeviceNumber = Dev;
    slot.u.bits.FunctionNumber = Func;
    return Write ? HalSetBusDataByOffset(PCIConfiguration, Bus, slot.u.AsULONG, Buffer, Offset, Length)
                 : HalGetBusDataByOffset(PCIConfiguration, Bus, slot.u.AsULONG, Buffer, Offset, Length);
}

/* "cut": the slot of the PCI Express port the device sits behind is
   switched off, as a hot-plug controller's driver does before a removal
   (PCI Express Base Specification, Slot Control: Power Controller Control
   and Power Indicator Control). The port is the bridge whose secondary bus
   is the device's bus; it must have a slot whose power controller is
   present. With the Power Indicator off as well the emulator completes
   its own hot-unplug of the device (QEMU's PCI Express slot); with it left
   on, the emulator keeps the device and takes its power away. Nothing of
   the device itself is written, and Windows is not told: what it learns,
   it learns from the bus. PASSIVE_LEVEL. */
static NTSTATUS FlCut(FL_EXT *x, ULONG Mode)
{
    ULONG bus = 0, len, b, dv, f, id, n;
    UCHAR hdr, sec, cap, next, capid;
    USHORT status, ctl, newctl, sltsta, after;
    ULONG sltcap;

    if (!NT_SUCCESS(IoGetDeviceProperty(x->Pdo, DevicePropertyBusNumber, sizeof(bus), &bus, &len)) || bus == 0) {
        FlLog('!', "cut: the device is on bus %lu: no port above it", bus);
        return STATUS_NOT_FOUND;
    }
    for (b = 0; b < bus; b++) {
        for (dv = 0; dv < 32; dv++) {
            for (f = 0; f < 8; f++) {
                id = 0xFFFFFFFFUL;
                if (FlCfg(FALSE, b, dv, f, 0, &id, 4) != 4 || (id & 0xFFFF) == 0xFFFF)
                    continue;
                hdr = sec = 0;
                (VOID)FlCfg(FALSE, b, dv, f, 0x0E, &hdr, 1);
                (VOID)FlCfg(FALSE, b, dv, f, 0x19, &sec, 1);
                if ((hdr & 0x7F) != 1 || sec != bus)
                    continue;
                status = 0;
                (VOID)FlCfg(FALSE, b, dv, f, 0x06, &status, 2);
                cap = 0;
                if (status & 0x10)
                    (VOID)FlCfg(FALSE, b, dv, f, 0x34, &cap, 1);
                for (n = 0; n < 48 && cap >= 0x40; n++) {
                    capid = next = 0;
                    (VOID)FlCfg(FALSE, b, dv, f, cap, &capid, 1);
                    (VOID)FlCfg(FALSE, b, dv, f, cap + 1u, &next, 1);
                    if (capid == 0x10)
                        break;
                    cap = (UCHAR)(next & 0xFC);
                }
                if (cap < 0x40 || n == 48) {
                    FlLog('!', "cut: the port %lu:%lu.%lu above the device has no PCI Express capability", b, dv, f);
                    return STATUS_NOT_FOUND;
                }
                sltcap = 0;
                (VOID)FlCfg(FALSE, b, dv, f, cap + 0x14u, &sltcap, 4);
                if ((sltcap & 0x2) == 0) {
                    FlLog('!', "cut: the port %lu:%lu.%lu has no slot power controller (slot capabilities %08lx)",
                          b, dv, f, sltcap);
                    return STATUS_NOT_SUPPORTED;
                }
                ctl = sltsta = after = 0;
                (VOID)FlCfg(FALSE, b, dv, f, cap + 0x18u, &ctl, 2);
                (VOID)FlCfg(FALSE, b, dv, f, cap + 0x1Au, &sltsta, 2);
                /* the slot's state before the write: Presence Detect
                   State (bit 6) and Attention Button Pressed (bit 0),
                   which a device_del of the emulator's sets */
                FlLog('!', "cut: before it, the slot reads presence %s, attention button %s",
                      (sltsta & 0x40) ? "detected" : "not detected", (sltsta & 0x1) ? "pressed" : "not pressed");
                newctl = (USHORT)((ctl & ~0x0300) | 0x0400 | (Mode == M4NFLT_CUT_GONE ? 0x0300 : 0x0100));
                FlLog('!', "cut: the port above the device switches its slot off, power indicator %s",
                      Mode == M4NFLT_CUT_GONE ? "off" : "on");
                FlLog('.', "cut: port %lu:%lu.%lu, slot control %04x -> %04x, slot status %04x", b, dv, f, ctl,
                      newctl, sltsta);
                (VOID)FlCfg(TRUE, b, dv, f, cap + 0x18u, &newctl, 2);
                (VOID)FlCfg(FALSE, b, dv, f, cap + 0x1Au, &after, 2);
                FlLog('!', "cut: after it, the slot reads presence %s", (after & 0x40) ? "detected" : "not detected");
                return STATUS_SUCCESS;
            }
        }
    }
    FlLog('!', "cut: no bridge has the device's bus %lu as its secondary bus", bus);
    return STATUS_NOT_FOUND;
}

/* "cut eject": on the i440FX machine, the emulator's ACPI PCI hot-plug
   controller ejects the device's slot (m4nflt.h). Only for a device on the
   root bus. One write to select the root bus, one to eject the slot. */
static NTSTATUS FlEject(FL_EXT *x)
{
    ULONG bus = 0, addr = 0, len, dev;

    if (!NT_SUCCESS(IoGetDeviceProperty(x->Pdo, DevicePropertyBusNumber, sizeof(bus), &bus, &len)) ||
        !NT_SUCCESS(IoGetDeviceProperty(x->Pdo, DevicePropertyAddress, sizeof(addr), &addr, &len)) || bus != 0) {
        FlLog('!', "cut eject: the device is not on the root bus (bus %lu)", bus);
        return STATUS_NOT_SUPPORTED;
    }
    dev = addr >> 16;
    FlLog('!', "cut eject: the emulator's hot-plug controller is told to eject slot %lu of the root bus", dev);
    WRITE_PORT_ULONG((PULONG)(ULONG_PTR)M4NFLT_PCIHP_SELECT, 0);
    WRITE_PORT_ULONG((PULONG)(ULONG_PTR)M4NFLT_PCIHP_EJECT, 1UL << dev);
    return STATUS_SUCCESS;
}

/* A command of the program, at the control device. */
static NTSTATUS FlCommand(const M4NFLT_CMD *c)
{
    FL_EXT *x;
    POWER_STATE ps;
    KIRQL irql;
    BOOLEAN act;
    NTSTATUS st = STATUS_SUCCESS;

    KeAcquireSpinLock(&FlLock, &irql);
    x = FlDev;
    switch (c->Op) {
    case M4NFLT_OP_ARM:
        if (c->A >= M4NFLT_ARM_COUNT)
            st = STATUS_INVALID_PARAMETER;
        else
            FlArm[c->A] = c->B;
        break;
    case M4NFLT_OP_HOLD:
        if (c->A > M4NFLT_HOLD_MAX_MS || c->B > M4NFLT_HOLD_D0_LATE) {
            st = STATUS_INVALID_PARAMETER;      /* a system worker waits that long */
        } else {
            FlHoldMs = c->A;
            FlHoldKind = c->B;
        }
        break;
    case M4NFLT_OP_MOVE:
        if (c->A > M4NFLT_MOVE_IRQ) {
            st = STATUS_INVALID_PARAMETER;
        } else {
            FlMove = c->A;
            FlMoveIrq = c->B;
        }
        break;
    case M4NFLT_OP_REPORT:
        if (x == NULL || c->A == 0 || c->A > M4NFLT_REPORT_BOTH)
            st = x == NULL ? STATUS_NO_SUCH_DEVICE : STATUS_INVALID_PARAMETER;
        else
            FlReport = c->A;
        break;
    case M4NFLT_OP_POWER:
        if (x == NULL || c->A > 3)
            st = x == NULL ? STATUS_NO_SUCH_DEVICE : STATUS_INVALID_PARAMETER;
        break;
    case M4NFLT_OP_CHAIN:
        if (x == NULL)
            st = STATUS_NO_SUCH_DEVICE;
        else
            x->Chain = TRUE;
        break;
    case M4NFLT_OP_CUT:
        if (x == NULL || (c->A != M4NFLT_CUT_GONE && c->A != M4NFLT_CUT_DARK && c->A != M4NFLT_CUT_EJECT))
            st = x == NULL ? STATUS_NO_SUCH_DEVICE : STATUS_INVALID_PARAMETER;
        break;
    default:
        st = STATUS_INVALID_PARAMETER;
    }
    /* the three that act on the device: it must not go while they do */
    act = (BOOLEAN)(NT_SUCCESS(st) &&
                    (c->Op == M4NFLT_OP_REPORT || c->Op == M4NFLT_OP_POWER || c->Op == M4NFLT_OP_CUT ||
                     c->Op == M4NFLT_OP_CHAIN));
    if (act)
        st = IoAcquireRemoveLock(&x->RemoveLock, (PVOID)c);
    KeReleaseSpinLock(&FlLock, irql);
    if (!NT_SUCCESS(st) || !act)
        return st;
    if (c->Op == M4NFLT_OP_REPORT) {
        FlLog('!', "the filter asks Windows to query the device state (IoInvalidateDeviceState)");
        IoInvalidateDeviceState(x->Pdo);
    } else if (c->Op == M4NFLT_OP_CUT) {
        st = (c->A == M4NFLT_CUT_EJECT) ? FlEject(x) : FlCut(x, c->A);
    } else {
        /* "chain" begins with a D0 */
        ps.DeviceState = c->Op == M4NFLT_OP_CHAIN ? PowerDeviceD0 : (DEVICE_POWER_STATE)(c->A + 1);
        FlLog('!', "the filter asks for a device set-power to D%lu (PoRequestPowerIrp); no system "
              "power request is behind it", (ULONG)ps.DeviceState - 1);
        st = PoRequestPowerIrp(x->Pdo, IRP_MN_SET_POWER, ps, FlAsked, NULL, NULL);
        if (st == STATUS_PENDING)
            st = STATUS_SUCCESS;
    }
    IoReleaseRemoveLock(&x->RemoveLock, (PVOID)c);
    return st;
}

static NTSTATUS FlControlIrp(PIRP Irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    ULONG in = sp->Parameters.DeviceIoControl.InputBufferLength;
    ULONG out = sp->Parameters.DeviceIoControl.OutputBufferLength;
    PVOID buf = Irp->AssociatedIrp.SystemBuffer;
    M4NFLT_CMD cmd;
    ULONG flags, n;
    KIRQL irql;
    NTSTATUS st = STATUS_SUCCESS;

    Irp->IoStatus.Information = 0;
    if (sp->MajorFunction != IRP_MJ_DEVICE_CONTROL)
        return FlComplete(Irp, STATUS_SUCCESS);     /* create, cleanup, close */
    switch (sp->Parameters.DeviceIoControl.IoControlCode) {
    case IOCTL_M4NFLT_CMD:
        if (in != sizeof(cmd)) {
            st = STATUS_INVALID_PARAMETER;
            break;
        }
        cmd = *(M4NFLT_CMD *)buf;
        st = FlCommand(&cmd);
        break;
    case IOCTL_M4NFLT_LOG:
        if (in != sizeof(ULONG) || out < M4NFLT_LOG_SIZE + 64) {
            st = STATUS_INVALID_PARAMETER;
            break;
        }
        flags = *(ULONG *)buf;
        KeAcquireSpinLock(&FlLock, &irql);
        n = FlLogUsed;
        RtlCopyMemory(buf, FlLogText, n);
        if (FlLogLost != 0)
            n += sprintf((char *)buf + n, "!log: %lu line(s) lost, the log was full\n", FlLogLost);
        if (!(flags & M4NFLT_LOG_KEEP))
            FlLogUsed = FlLogLost = 0;
        KeReleaseSpinLock(&FlLock, irql);
        Irp->IoStatus.Information = n;
        break;
    default:
        st = STATUS_INVALID_DEVICE_REQUEST;
    }
    return FlComplete(Irp, st);
}

/* A function driver's test build (m4nreq.h), at the control device: it
   takes what was armed for the resource requirements, or has a line
   written into the log. Kernel callers only. */
static NTSTATUS FlAsk(PIRP Irp)
{
    static const char pre[] = "pnp filter-resource-requirements: ";
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    M4NFLT_ASK *a = (M4NFLT_ASK *)sp->Parameters.DeviceIoControl.Type3InputBuffer;
    FL_EXT *x;
    KIRQL irql;
    char who[sizeof(((M4NFLT_ASK *)0)->Who)];

    Irp->IoStatus.Information = 0;
    if (Irp->RequestorMode != KernelMode || a == NULL ||
        sp->Parameters.DeviceIoControl.IoControlCode != IOCTL_M4NFLT_ASK ||
        sp->Parameters.DeviceIoControl.InputBufferLength != sizeof(*a))
        return FlComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);
    if (a->Op == M4NFLT_ASK_TAKE) {
        KeAcquireSpinLock(&FlLock, &irql);
        x = FlDev;
        a->Mode = FlMove;
        a->Irq = FlMoveIrq;
        FlMove = M4NFLT_MOVE_OFF;
        a->HaveMem = a->HaveIrq = a->MemLow = a->MemHigh = a->MemLength = a->PresentIrq = 0;
        if (x != NULL) {
            a->HaveMem = x->HaveMem;
            a->HaveIrq = x->HaveIrq;
            a->MemLow = x->Mem.LowPart;
            a->MemHigh = (ULONG)x->Mem.HighPart;
            a->MemLength = x->MemLength;
            a->PresentIrq = x->Irq;
        }
        KeReleaseSpinLock(&FlLock, irql);
        return FlComplete(Irp, STATUS_SUCCESS);
    }
    if (a->Op != M4NFLT_ASK_NOTE)
        return FlComplete(Irp, STATUS_INVALID_PARAMETER);
    RtlCopyMemory(who, a->Who, sizeof(who));
    who[sizeof(who) - 1] = 0;
    switch (a->Note) {
    case M4NFLT_NOTE_OFFER:
        FlLog('!', "%sthe list offers interrupt %lu to %lu%s", pre, a->A, a->B, a->C ? " (preferred)" : "");
        break;
    case M4NFLT_NOTE_NO_OTHER:
        FlLog('!', "%sthe list names no other interrupt than the present one: unchanged", pre);
        break;
    case M4NFLT_NOTE_NO_LIST:
        FlLog('!', "%sno list to change (the function driver %s, test build)", pre, who);
        break;
    case M4NFLT_NOTE_NO_MEMORY:
        FlLog('!', "%sno memory for a copy (the function driver %s, test build)", pre, who);
        break;
    case M4NFLT_NOTE_NO_RANGE:
        FlLog('!', "%sno memory range of a start to move away from", pre);
        break;
    case M4NFLT_NOTE_FAILED:
        FlLog('!', "%sfailed below with status %08lx: not changed, and the failure returned as it is by the "
              "function driver (%s, test build)", pre, a->A, who);
        break;
    case M4NFLT_NOTE_NOTHING:
        FlLog('!', "%snothing in the list to change: unchanged", pre);
        break;
    case M4NFLT_NOTE_MEM:
        FlLog('!', "%schanged by the function driver above the filter (%s, test build): memory only below "
              "%08lx (%lu descriptor(s))", pre, who, a->A, a->B);
        break;
    case M4NFLT_NOTE_IRQ:
        FlLog('!', "%schanged by the function driver above the filter (%s, test build): interrupt %lu only "
              "(%lu descriptor(s))", pre, who, a->A, a->B);
        break;
    default:
        return FlComplete(Irp, STATUS_INVALID_PARAMETER);
    }
    return FlComplete(Irp, STATUS_SUCCESS);
}

static NTSTATUS FlDispatch(PDEVICE_OBJECT Device, PIRP Irp)
{
    FL_EXT *x = (FL_EXT *)Device->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS st;

    if (Device == FlControl) {
        if (sp->MajorFunction == IRP_MJ_CREATE || sp->MajorFunction == IRP_MJ_CLEANUP ||
            sp->MajorFunction == IRP_MJ_CLOSE || sp->MajorFunction == IRP_MJ_DEVICE_CONTROL)
            return FlControlIrp(Irp);
        if (sp->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL)
            return FlAsk(Irp);
        if (sp->MajorFunction == IRP_MJ_POWER)
            PoStartNextPowerIrp(Irp);
        return FlComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);
    }
    if (sp->MajorFunction == IRP_MJ_PNP)
        return FlPnp(x, Irp);
    if (sp->MajorFunction == IRP_MJ_POWER)
        return FlPower(x, Irp);
    st = IoAcquireRemoveLock(&x->RemoveLock, Irp);
    if (!NT_SUCCESS(st))
        return FlComplete(Irp, st);
    return FlSkip(x, Irp);
}

static NTSTATUS FlAdd(PDRIVER_OBJECT Driver, PDEVICE_OBJECT Pdo)
{
    PDEVICE_OBJECT self;
    FL_EXT *x;
    KIRQL irql;
    NTSTATUS st;

    st = IoCreateDevice(Driver, sizeof(FL_EXT), NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &self);
    if (!NT_SUCCESS(st))
        return st;
    x = (FL_EXT *)self->DeviceExtension;
    RtlZeroMemory(x, sizeof(*x));
    x->Self = self;
    x->Pdo = Pdo;
    IoInitializeRemoveLock(&x->RemoveLock, 'tlFM', 0, 0);
    KeInitializeEvent(&x->HoldRelease, NotificationEvent, FALSE);
    KeInitializeEvent(&x->HoldDone, NotificationEvent, FALSE);
    x->HoldItem = IoAllocateWorkItem(self);
    if (x->HoldItem == NULL) {
        IoDeleteDevice(self);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    x->Lower = IoAttachDeviceToDeviceStack(self, Pdo);
    if (x->Lower == NULL) {
        IoFreeWorkItem(x->HoldItem);
        IoDeleteDevice(self);
        return STATUS_NO_SUCH_DEVICE;
    }
    self->Flags |= x->Lower->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO | DO_POWER_PAGABLE | DO_POWER_INRUSH);
    self->Flags &= ~DO_DEVICE_INITIALIZING;
    KeAcquireSpinLock(&FlLock, &irql);
    FlDev = x;
    KeReleaseSpinLock(&FlLock, irql);
    FlLog('!', "the filter is added to a device");
    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path)
{
    UNICODE_STRING name, link;
    NTSTATUS st;
    ULONG n;

    UNREFERENCED_PARAMETER(Path);
    KeInitializeSpinLock(&FlLock);
    RtlInitUnicodeString(&name, M4NFLT_NT_NAME);
    RtlInitUnicodeString(&link, L"\\DosDevices\\M4NFLT");
    st = IoCreateDevice(Driver, 0, &name, FILE_DEVICE_UNKNOWN, 0, FALSE, &FlControl);
    if (!NT_SUCCESS(st))
        return st;
    st = IoCreateSymbolicLink(&link, &name);
    if (!NT_SUCCESS(st)) {
        IoDeleteDevice(FlControl);
        return st;
    }
    FlControl->Flags |= DO_BUFFERED_IO;
    FlControl->Flags &= ~DO_DEVICE_INITIALIZING;
    for (n = 0; n <= IRP_MJ_MAXIMUM_FUNCTION; n++)
        Driver->MajorFunction[n] = FlDispatch;
    Driver->DriverExtension->AddDevice = FlAdd;
    return STATUS_SUCCESS;
}
