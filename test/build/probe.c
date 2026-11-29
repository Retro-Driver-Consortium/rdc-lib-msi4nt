/* SPDX-License-Identifier: MPL-2.0 */
/*
 * probe.c - the NT 4.0 load probe and its control (design record 01,
 * section 7, step 2), built by test/build/run.cmd nt4 with the NT 4.0 DDK
 * and Visual C++ 6.0, linked for subsystem version 4.00. One source, two
 * kinds of image:
 *
 *   the control (no PROBE_LIBRARY): its DriverEntry writes one line that
 *   names the image to the debug output, creates the device object
 *   \Device\<name> with the link \DosDevices\<name>, so that the outcome
 *   can be read without a debugger, and returns success; its unload
 *   routine deletes both. It imports only names the NT 4.0 DDK carries
 *   (test/build/imports-probe-control.txt);
 *
 *   a probe (PROBE_LIBRARY): the same image with the library's classic
 *   build (MSI4NT_CLASSIC_NT) compiled in and every public routine
 *   referenced. Its entry does exactly what the control's does and calls
 *   nothing of the library's: what it shows is whether the image is
 *   loaded and its entry runs, nothing of how a routine behaves.
 *
 *   a name probe (PROBE_NAME_AFFINITY or PROBE_NAME_ACTIVE, without
 *   PROBE_LIBRARY): the control with one reference more, of its own and
 *   not the library's, to KeSetSystemAffinityThread or to
 *   KeQueryActiveProcessors, the two routines NT 4.0's kernel was found
 *   not to export (design record 01, section 7.3). Neither is called.
 *   Since the classic build imports neither any more (section 7.5), these
 *   two images are what keeps that finding readable from the tree: each
 *   is expected not to start on NT 4.0, for its one name.
 *
 * PROBE_NAME is the image's name (the debug line and the device's), so
 * that each variant of the probe can be told apart from the others in a
 * guest.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

/* The DDKs' ntddk.h does not declare the kernel's routines extern "C", so
 * the C++ build (run.cmd nt4 builds each image as C and as C++) includes
 * it inside such a block, as configs.c does. */
#ifdef __cplusplus
extern "C" {
#endif
#include <ntddk.h>
#if defined(PROBE_NAME_AFFINITY) || defined(PROBE_NAME_ACTIVE)
#if defined(PROBE_LIBRARY) || (defined(PROBE_NAME_AFFINITY) && defined(PROBE_NAME_ACTIVE))
#error "probe.c: a name probe has one name and no library"
#endif
/* The NT 4.0 DDK's headers declare neither; written from Microsoft's
 * documentation of the two routines. */
#if defined(PROBE_NAME_AFFINITY)
VOID NTAPI KeSetSystemAffinityThread(KAFFINITY Affinity);
#else
KAFFINITY NTAPI KeQueryActiveProcessors(VOID);
#endif
#endif
#ifdef __cplusplus
}
#endif

/* A name probe's one reference: kept in the image, never called. */
#if defined(PROBE_NAME_AFFINITY)
typedef VOID (NTAPI *PROBE_ONE)(KAFFINITY);
PROBE_ONE ProbeName = KeSetSystemAffinityThread;
#elif defined(PROBE_NAME_ACTIVE)
typedef KAFFINITY (NTAPI *PROBE_ONE)(VOID);
PROBE_ONE ProbeName = KeQueryActiveProcessors;
#endif

#if defined(PROBE_LIBRARY)
#define MSI4NT_IMPLEMENTATION
#include "msi4nt.h"

/* Every public routine of the classic build, referenced and never called. */
typedef ULONG (*PROBE_ANY)();
PROBE_ANY ProbeRefs[] = {
    (PROBE_ANY)MsgIrqInitialize,
    (PROBE_ANY)MsgIrqUninitialize,
    (PROBE_ANY)MsgIrqGetMode,
    (PROBE_ANY)MsgIrqQuery,
    (PROBE_ANY)MsgIrqConnect,
    (PROBE_ANY)MsgIrqArm,
    (PROBE_ANY)MsgIrqDisarm,
    (PROBE_ANY)MsgIrqTranslateLine,
    (PROBE_ANY)MsgIrqDisconnect,
    (PROBE_ANY)MsgIrqReArm,
    (PROBE_ANY)MsgIrqReadHistory
};
#endif

#if !defined(PROBE_NAME)
#error "probe.c: PROBE_NAME is the image's name"
#endif

#define PROBE_WIDE2(x) L##x
#define PROBE_WIDE(x) PROBE_WIDE2(x)

static WCHAR ProbeDeviceText[] = L"\\Device\\" PROBE_WIDE(PROBE_NAME);
static WCHAR ProbeLinkText[] = L"\\DosDevices\\" PROBE_WIDE(PROBE_NAME);
static UNICODE_STRING ProbeDevice = {
    sizeof(ProbeDeviceText) - sizeof(WCHAR), sizeof(ProbeDeviceText), ProbeDeviceText
};
static UNICODE_STRING ProbeLink = {
    sizeof(ProbeLinkText) - sizeof(WCHAR), sizeof(ProbeLinkText), ProbeLinkText
};

static VOID ProbeUnload(PDRIVER_OBJECT DriverObject)
{
    (VOID)IoDeleteSymbolicLink(&ProbeLink);
    if (DriverObject->DeviceObject != NULL) {
        IoDeleteDevice(DriverObject->DeviceObject);
    }
    DbgPrint("%s: unloaded\n", PROBE_NAME);
}

/* Opening the device needs a create and a close that succeed. */
static NTSTATUS ProbeOpenClose(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

#ifdef __cplusplus
extern "C"
#endif
NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    PDEVICE_OBJECT device;
    NTSTATUS status;

    UNREFERENCED_PARAMETER(RegistryPath);
    DbgPrint("%s: entry\n", PROBE_NAME);
    status = IoCreateDevice(DriverObject, 0, &ProbeDevice, FILE_DEVICE_UNKNOWN, 0, FALSE,
                            &device);
    if (!NT_SUCCESS(status)) {
        DbgPrint("%s: no device %08lx\n", PROBE_NAME, status);
        return status;
    }
    status = IoCreateSymbolicLink(&ProbeLink, &ProbeDevice);
    if (!NT_SUCCESS(status)) {
        DbgPrint("%s: no link %08lx\n", PROBE_NAME, status);
        IoDeleteDevice(device);
        return status;
    }
    DriverObject->MajorFunction[IRP_MJ_CREATE] = ProbeOpenClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = ProbeOpenClose;
    DriverObject->DriverUnload = ProbeUnload;
    return STATUS_SUCCESS;
}
