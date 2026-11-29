/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/* NT 2000 and later only. No user-visible link or user-mode protocol. */
#include <ntddk.h>
#include "msi4nt.h"

static NTSTATUS HelperDispatch(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
    ULONG_PTR bytes = 0;
    MSI4HLPR_REPLY *reply;

    UNREFERENCED_PARAMETER(Device);
    if (stack->MajorFunction == IRP_MJ_CREATE ||
        stack->MajorFunction == IRP_MJ_CLOSE) {
        status = STATUS_SUCCESS;
    } else if (stack->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL &&
               stack->Parameters.DeviceIoControl.IoControlCode == MSI4HLPR_IOCTL_QUERY) {
        MSI4HLPR_QUERY *query = (MSI4HLPR_QUERY *)Irp->AssociatedIrp.SystemBuffer;

        if (Irp->RequestorMode != KernelMode || query == NULL ||
            stack->Parameters.DeviceIoControl.InputBufferLength != sizeof(*query) ||
            stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*reply)) {
            status = STATUS_INVALID_PARAMETER;
        } else if (query->Size != sizeof(*query) || query->Reserved != 0) {
            status = STATUS_INVALID_PARAMETER;
        } else if (query->Magic != MSI4HLPR_MAGIC || query->Version != MSI4HLPR_VERSION) {
            status = STATUS_REVISION_MISMATCH;
        } else {
            reply = (MSI4HLPR_REPLY *)Irp->AssociatedIrp.SystemBuffer;
            RtlZeroMemory(reply, sizeof(*reply));
            reply->Size = sizeof(*reply);
            reply->Magic = MSI4HLPR_MAGIC;
            reply->Version = MSI4HLPR_VERSION;
            reply->FindRoutine = (PVOID)MmGetSystemRoutineAddress;
            bytes = sizeof(*reply);
            status = STATUS_SUCCESS;
        }
    }
    Irp->IoStatus.Status = status;
    Irp->IoStatus.Information = bytes;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}

/* Clients retain only the system routine address after the query. The
   device reference protects each query; no helper code is retained. */
static VOID HelperUnload(PDRIVER_OBJECT Driver)
{
    IoDeleteDevice(Driver->DeviceObject);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path)
{
    UNICODE_STRING name;
    PDEVICE_OBJECT device;
    NTSTATUS status;
    ULONG i;

    UNREFERENCED_PARAMETER(Path);
    RtlInitUnicodeString(&name, MSI4HLPR_DEVICE_NAME);
    status = IoCreateDevice(Driver, 0, &name, FILE_DEVICE_UNKNOWN,
                            FILE_DEVICE_SECURE_OPEN, FALSE, &device);
    if (!NT_SUCCESS(status))
        return status;
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
        Driver->MajorFunction[i] = HelperDispatch;
    Driver->DriverUnload = HelperUnload;
    device->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}
