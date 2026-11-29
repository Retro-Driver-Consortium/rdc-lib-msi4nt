/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msginfod.c - the driver behind msginfo.exe (design record 02, section
 * 5): a small non-PnP driver with no hardware of its own. It makes one
 * device, \\.\MSGINFOD, and answers two calls that only read: the mode
 * msi4nt reports on this system, and a scan of PCI configuration space
 * for every function's MSI and MSI-X capability.
 *
 * msginfo.exe owns its service: it creates it, or opens the one that is
 * there, starts it, asks, and stops it again. The unload routine deletes
 * the device and then calls MsgIrqUninitialize, which gives back the
 * mapping of the local APIC's page that MsgIrqInitialize keeps, so that
 * a driver loaded and unloaded at every run leaves nothing behind. It
 * holds no connection, claim, thread or timer, so that call has nothing
 * to refuse.
 */

#include <ntddk.h>

#define MSI4NT_IMPLEMENTATION
#include "msi4nt.h"

#include "resolve.h"

#include "msgsmpl.h"
#include "msgrule.h"
#include "msgcap.h"

static PDEVICE_OBJECT MiDevice;
static ULONG MiInit;

/* ---- The scan: every function of every bus the HAL knows (at most 256) --- */

typedef struct _MI_SLOT {
    ULONG Bus, Slot;
} MI_SLOT;

static int MiReadSlot(void *Context, unsigned long Offset, void *Buffer, unsigned long Length)
{
    MI_SLOT *s = (MI_SLOT *)Context;

    return HalGetBusDataByOffset(PCIConfiguration, s->Bus, s->Slot, Buffer, Offset, Length) == Length;
}

static VOID MiScan(MSGSMPL_SCAN *s)
{
    ULONG loc, got, id, n = 0;
    PCI_SLOT_NUMBER slot;
    MI_SLOT rd;
    UCHAR type;
    MSGSMPL_FUNCTION *f;

    for (loc = s->Next; loc < 0x10000; loc++) {
        if (n == MSGSMPL_SCAN_FUNCTIONS) {
            s->Next = loc;
            s->Count = n;
            return;
        }
        slot.u.AsULONG = 0;
        slot.u.bits.DeviceNumber = (loc >> 3) & 0x1F;
        slot.u.bits.FunctionNumber = loc & 7;
        rd.Bus = loc >> 8;
        rd.Slot = slot.u.AsULONG;
        got = HalGetBusDataByOffset(PCIConfiguration, rd.Bus, rd.Slot, &id, 0, 4);
        if (got == 0)
            break;                              /* no such bus: the last one is behind */
        if (got != 4 || (id & 0xFFFF) == 0xFFFF) {
            if ((loc & 7) == 0)
                loc |= 7;                       /* no function 0: no device */
            continue;
        }
        f = &s->Function[n++];
        RtlZeroMemory(f, sizeof(*f));
        f->Location = loc;
        f->Id = id;
        (VOID)MiReadSlot(&rd, 8, &f->ClassRev, 4);
        f->MsiWalk = MsgRuleCapFind(MiReadSlot, &rd, MSGRULE_CAP_MSI, &f->MsiCap, &f->MsiControl);
        f->MsixWalk = MsgRuleCapFind(MiReadSlot, &rd, MSGRULE_CAP_MSIX, &f->MsixCap, &f->MsixControl);
        if ((loc & 7) == 0 && (!MiReadSlot(&rd, 0x0E, &type, 1) || !(type & 0x80)))
            loc |= 7;                           /* a single-function device */
    }
    s->Next = 0xFFFFFFFFUL;
    s->Count = n;
}

/* ---- Dispatch ------------------------------------------------------------- */

static NTSTATUS MiComplete(PIRP Irp, NTSTATUS Status, ULONG Done)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Done;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

/* Only a caller that holds the load-driver privilege, enabled, may open
   the device: such a caller can load any driver already. */
static NTSTATUS MiCreateClose(PDEVICE_OBJECT Device, PIRP Irp)
{
    UNREFERENCED_PARAMETER(Device);
    if (IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_CREATE &&
        !MsgCapMayOpen(Irp))
        return MiComplete(Irp, STATUS_ACCESS_DENIED, 0);
    return MiComplete(Irp, STATUS_SUCCESS, 0);
}

static NTSTATUS MiControl(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    PVOID buf = Irp->AssociatedIrp.SystemBuffer;
    ULONG inLen = sp->Parameters.DeviceIoControl.InputBufferLength;
    ULONG outLen = sp->Parameters.DeviceIoControl.OutputBufferLength;
    MSGSMPL_INFO *i;
    MSGSMPL_SCAN *s;

    UNREFERENCED_PARAMETER(Device);
    switch (sp->Parameters.DeviceIoControl.IoControlCode) {
    case IOCTL_MSGSMPL_INFO:
        if (outLen < sizeof(MSGSMPL_INFO))
            return MiComplete(Irp, STATUS_BUFFER_TOO_SMALL, 0);
        i = (MSGSMPL_INFO *)buf;
        RtlZeroMemory(i, sizeof(*i));
        i->Size = sizeof(*i);
        i->LibraryVersion = MSI4NT_VERSION;
        i->InitStatus = MiInit;
        i->Mode = MsgIrqGetMode();
        i->Location = 0xFFFFFFFFUL;             /* no device of its own */
        i->QueryStatus = MSGSMPL_STATUS_NOT_CALLED;
        i->Processors = (ULONG)KeQueryActiveProcessors();
        return MiComplete(Irp, STATUS_SUCCESS, sizeof(*i));
    case IOCTL_MSGSMPL_SCAN:
        if (inLen < sizeof(MSGSMPL_SCAN) || outLen < sizeof(MSGSMPL_SCAN))
            return MiComplete(Irp, STATUS_BUFFER_TOO_SMALL, 0);
        s = (MSGSMPL_SCAN *)buf;
        s->Size = sizeof(*s);
        MiScan(s);
        return MiComplete(Irp, STATUS_SUCCESS, sizeof(*s));
    }
    return MiComplete(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

static NTSTATUS MiOther(PDEVICE_OBJECT Device, PIRP Irp)
{
    UNREFERENCED_PARAMETER(Device);
    return MiComplete(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

/* Called when the service is stopped and no handle to the device is open
   any more, so no request is in the driver: the name and the device go,
   and then, last, the library's own call (docs/using/api.md, "Rules for
   clients"). The driver never connected or claimed anything, so the call
   has nothing to refuse. */
static VOID MiUnload(PDRIVER_OBJECT Driver)
{
    UNICODE_STRING link;

    UNREFERENCED_PARAMETER(Driver);
    RtlInitUnicodeString(&link, L"\\DosDevices\\MSGINFOD");
    IoDeleteSymbolicLink(&link);
    IoDeleteDevice(MiDevice);
    (VOID)MsgIrqUninitialize();
}

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path)
{
    UNICODE_STRING name, link;
    NTSTATUS st;
    ULONG n;

    UNREFERENCED_PARAMETER(Path);
    /* the device first: after the library is initialised nothing here
       fails, so no failed load leaves the library's mapping behind */
    RtlInitUnicodeString(&name, L"\\Device\\MsgInfoD");
    RtlInitUnicodeString(&link, L"\\DosDevices\\MSGINFOD");
    st = IoCreateDevice(Driver, 0, &name, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE,
                        &MiDevice);
    if (!NT_SUCCESS(st))
        return st;
    st = IoCreateSymbolicLink(&link, &name);
    if (!NT_SUCCESS(st)) {
        IoDeleteDevice(MiDevice);
        return st;
    }
    MiInit = MsgIrqInitialize(NULL);            /* a refusal is what msginfo reports */
#if defined(MSI4NT_X86)
    if (!SnServices()) {
        IoDeleteSymbolicLink(&link);
        IoDeleteDevice(MiDevice);
        (VOID)MsgIrqUninitialize();
        return STATUS_NOT_SUPPORTED;
    }
#endif
    for (n = 0; n <= IRP_MJ_MAXIMUM_FUNCTION; n++)
        Driver->MajorFunction[n] = MiOther;
    Driver->MajorFunction[IRP_MJ_CREATE] = MiCreateClose;
    Driver->MajorFunction[IRP_MJ_CLOSE] = MiCreateClose;
    Driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = MiControl;
    Driver->DriverUnload = MiUnload;
    MiDevice->Flags |= DO_BUFFERED_IO;
    return STATUS_SUCCESS;
}
