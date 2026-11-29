/* SPDX-License-Identifier: MPL-2.0 */
/*
 * bind.c - the binding probe m4nbind.sys (design record 01, section 7.1,
 * "What a run must show"; section 7.4), built by test/build/run.cmd nt4
 * with Visual C++ 6.0, linked for subsystem version 4.00 as probe.c's
 * images are. It asks whether the replacement proposed for
 * KeSetSystemAffinityThread and KeQueryActiveProcessors in the legacy
 * build works, without that replacement being built into the library:
 *
 *   its DriverEntry creates the device \Device\<name> with the link
 *   \DosDevices\<name> (as probe.c's control does), creates a system
 *   thread and waits for it; the thread reads *KeNumberProcessors through
 *   the import slot, as the legacy build would, and for each bit n from 0
 *   to that count (the last one past it) calls
 *   ZwSetInformationThread(NtCurrentThread(), ThreadAffinityMask, &m,
 *   sizeof(KAFFINITY)) with m the single bit n, and records the status;
 *   after a success it reads, at DISPATCH_LEVEL, KeGetCurrentProcessorNumber()
 *   and the local APIC's ID register, and when the number is not n, makes
 *   one wait of the shortest relative interval on an event nobody sets
 *   and reads again, up to BIND_WAITS waits; with more than one processor
 *   it then binds to bit 0 again ("again:"), a move to a lower processor
 *   after the refused bit; then the thread ends, the entry waits for the
 *   thread object itself and returns success;
 *
 *   the readings are a text the device returns to IOCTL_M4NBIND_READ
 *   (m4nload <name> <path> read prints it), so no debugger is needed.
 *
 * With BIND_ACTIVE (m4nbinq.sys, built with the Windows 2000 DDK, for 2000
 * and XP only) the thread also reads KeQueryActiveProcessors() and counts
 * its bits, so that the two readings of the processor count can be set
 * side by side on one system. The local APIC is taken at FEE00000h, its
 * default physical address (the emulator's, on every machine run).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifdef __cplusplus
extern "C" {
#endif
#include <ntddk.h>
#ifdef __cplusplus
}
#endif

#if !defined(PROBE_NAME)
#error "bind.c: PROBE_NAME is the image's name"
#endif

#define PROBE_WIDE2(x) L##x
#define PROBE_WIDE(x) PROBE_WIDE2(x)

/* CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS),
 * the same number m4nload.c sends */
#define IOCTL_M4NBIND_READ 0x00222000UL
#define BIND_WAITS 16
#define BIND_TEXT 2048

static WCHAR BindDeviceText[] = L"\\Device\\" PROBE_WIDE(PROBE_NAME);
static WCHAR BindLinkText[] = L"\\DosDevices\\" PROBE_WIDE(PROBE_NAME);
static UNICODE_STRING BindDevice = {
    sizeof(BindDeviceText) - sizeof(WCHAR), sizeof(BindDeviceText), BindDeviceText
};
static UNICODE_STRING BindLink = {
    sizeof(BindLinkText) - sizeof(WCHAR), sizeof(BindLinkText), BindLinkText
};

static char BindText[BIND_TEXT];
static ULONG BindLen;
static KEVENT BindDone;
static KEVENT BindNever;
static PVOID BindThreadObject;

static VOID Put(const char *s)
{
    while (*s != 0 && BindLen < BIND_TEXT - 1) {
        BindText[BindLen++] = *s++;
    }
}

static VOID PutDec(ULONG v)
{
    char b[12];
    int i = 11;

    b[i] = 0;
    do {
        b[--i] = (char)('0' + v % 10);
        v /= 10;
    } while (v != 0);
    Put(&b[i]);
}

static VOID PutHex(ULONG v)
{
    char b[9];
    int i;

    for (i = 7; i >= 0; i--) {
        b[i] = "0123456789abcdef"[v & 0xF];
        v >>= 4;
    }
    b[8] = 0;
    Put(b);
}

static ULONG Bits(ULONG v)
{
    ULONG n = 0;

    while (v != 0) {
        n += v & 1;
        v >>= 1;
    }
    return n;
}

/* Where the thread runs, read at DISPATCH_LEVEL so that it cannot move
 * between the two reads: the processor's number and its local APIC ID. */
static VOID Where(volatile ULONG *Apic, ULONG *Cpu, ULONG *Id)
{
    KIRQL old;

    KeRaiseIrql(DISPATCH_LEVEL, &old);
    *Cpu = (ULONG)KeGetCurrentProcessorNumber();
    *Id = (Apic != NULL) ? (Apic[0x20 / sizeof(ULONG)] >> 24) & 0xFF : 0xFFFFFFFFUL;
    KeLowerIrql(old);
}

/* One binding: the thread's affinity set to the single bit n, the status
 * written, and after a success where the thread is found, after how many
 * waits of the shortest relative interval (at most BIND_WAITS). */
static VOID Bind(volatile ULONG *Apic, ULONG N, const char *Before, const char *After)
{
    LARGE_INTEGER shortest;
    KAFFINITY m = ((KAFFINITY)1) << N;
    NTSTATUS st;
    ULONG cpu;
    ULONG id;
    ULONG w;

    st = ZwSetInformationThread(NtCurrentThread(), ThreadAffinityMask, &m, sizeof(KAFFINITY));
    Put(Before);
    Put("bit ");
    PutDec(N);
    Put(After);
    Put(": status ");
    PutHex((ULONG)st);
    if (!NT_SUCCESS(st)) {
        Put("\r\n");
        return;
    }
    shortest.QuadPart = -1;
    for (w = 0;; w++) {
        Where(Apic, &cpu, &id);
        if (cpu == N || w == BIND_WAITS) {
            break;
        }
        (VOID)KeWaitForSingleObject(&BindNever, Executive, KernelMode, FALSE, &shortest);
    }
    Put(cpu == N ? ", on processor " : ", NOT on it: processor ");
    PutDec(cpu);
    Put(" after ");
    PutDec(w);
    Put(" waits, local APIC id ");
    PutDec(id);
    Put("\r\n");
}

static VOID BindRoutine(PVOID Context)
{
    PHYSICAL_ADDRESS pa;
    volatile ULONG *apic;
    ULONG count;
    ULONG n;

    UNREFERENCED_PARAMETER(Context);
    BindThreadObject = KeGetCurrentThread();
    ObReferenceObject(BindThreadObject);
    /* the legacy build's reading: one byte at the address the loader
     * stored in the import slot (record 01, section 7.1, "The mask") */
    count = (ULONG)(UCHAR)*KeNumberProcessors;
    Put("KeNumberProcessors ");
    PutDec(count);
    Put("\r\n");
#if defined(BIND_ACTIVE)
    {
        KAFFINITY a = KeQueryActiveProcessors();

        Put("KeQueryActiveProcessors ");
        PutHex((ULONG)a);
        Put(", bits ");
        PutDec(Bits((ULONG)a));
        Put((Bits((ULONG)a) == count) ? ", equal to KeNumberProcessors\r\n"
                                      : ", NOT equal to KeNumberProcessors\r\n");
    }
#endif
    pa.LowPart = 0xFEE00000UL;
    pa.HighPart = 0;
    apic = (volatile ULONG *)MmMapIoSpace(pa, 0x1000, MmNonCached);
    if (apic == NULL) {
        Put("local APIC page not mapped\r\n");
    }
    for (n = 0; n <= count && n < 32; n++) {
        Bind(apic, n, "", n < count ? "" : " (past the count)");
    }
    /* back to processor 0 from the last one reached, so that a move to a
     * lower processor is seen too, after the refused bit */
    if (count > 1) {
        Bind(apic, 0, "again: ", "");
    }
    if (apic != NULL) {
        MmUnmapIoSpace((PVOID)apic, 0x1000);
    }
    Put("end\r\n");
    (VOID)KeSetEvent(&BindDone, 0, FALSE);
    (VOID)PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID BindUnload(PDRIVER_OBJECT DriverObject)
{
    (VOID)IoDeleteSymbolicLink(&BindLink);
    if (DriverObject->DeviceObject != NULL) {
        IoDeleteDevice(DriverObject->DeviceObject);
    }
}

static NTSTATUS BindOpenClose(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

/* IOCTL_M4NBIND_READ: the readings' text, as much as the buffer takes */
static NTSTATUS BindControl(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
    ULONG n = 0;
    ULONG i;

    UNREFERENCED_PARAMETER(DeviceObject);
    if (s->Parameters.DeviceIoControl.IoControlCode == IOCTL_M4NBIND_READ) {
        n = BindLen;
        if (n > s->Parameters.DeviceIoControl.OutputBufferLength) {
            n = s->Parameters.DeviceIoControl.OutputBufferLength;
        }
        for (i = 0; i < n; i++) {
            ((char *)Irp->AssociatedIrp.SystemBuffer)[i] = BindText[i];
        }
        st = STATUS_SUCCESS;
    }
    Irp->IoStatus.Status = st;
    Irp->IoStatus.Information = n;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return st;
}

#ifdef __cplusplus
extern "C"
#endif
NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    PDEVICE_OBJECT device;
    HANDLE h;
    NTSTATUS status;

    UNREFERENCED_PARAMETER(RegistryPath);
    status = IoCreateDevice(DriverObject, 0, &BindDevice, FILE_DEVICE_UNKNOWN, 0, FALSE,
                            &device);
    if (!NT_SUCCESS(status)) {
        return status;
    }
    status = IoCreateSymbolicLink(&BindLink, &BindDevice);
    if (!NT_SUCCESS(status)) {
        IoDeleteDevice(device);
        return status;
    }
    DriverObject->MajorFunction[IRP_MJ_CREATE] = BindOpenClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = BindOpenClose;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = BindControl;
    DriverObject->DriverUnload = BindUnload;
    KeInitializeEvent(&BindDone, NotificationEvent, FALSE);
    KeInitializeEvent(&BindNever, NotificationEvent, FALSE);
    status = PsCreateSystemThread(&h, THREAD_ALL_ACCESS, NULL, NULL, NULL,
                                  (PKSTART_ROUTINE)BindRoutine, NULL);
    if (!NT_SUCCESS(status)) {
        Put("PsCreateSystemThread ");
        PutHex((ULONG)status);
        Put("\r\n");
        return STATUS_SUCCESS;
    }
    (VOID)KeWaitForSingleObject(&BindDone, Executive, KernelMode, FALSE, NULL);
    /* the thread object itself, so that nothing of the thread runs in the
     * image once the entry has returned */
    (VOID)KeWaitForSingleObject(BindThreadObject, Executive, KernelMode, FALSE, NULL);
    ObDereferenceObject(BindThreadObject);
    (VOID)ZwClose(h);
    return STATUS_SUCCESS;
}
