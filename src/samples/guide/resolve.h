/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/* Resolve NT-only sample services at PASSIVE_LEVEL before any device work. */
#if defined(MSI4NT_X86)
#define SF_REMOVE
#define SF_CPU
#define SF_WORK
#include "../common/svcfallback.h"

typedef VOID (NTAPI *SN_IoInitializeRemoveLockEx)(PIO_REMOVE_LOCK Lock, ULONG Tag, ULONG Minutes, ULONG HighWater, ULONG Size);
static SN_IoInitializeRemoveLockEx SnIoInitializeRemoveLockEx;
#undef IoInitializeRemoveLockEx
#define IoInitializeRemoveLockEx SnWrapIoInitializeRemoveLockEx
typedef NTSTATUS (NTAPI *SN_IoAcquireRemoveLockEx)(PIO_REMOVE_LOCK Lock, PVOID Tag, PCSTR File, ULONG Line, ULONG Size);
static SN_IoAcquireRemoveLockEx SnIoAcquireRemoveLockEx;
#undef IoAcquireRemoveLockEx
#define IoAcquireRemoveLockEx SnWrapIoAcquireRemoveLockEx
typedef VOID (NTAPI *SN_IoReleaseRemoveLockEx)(PIO_REMOVE_LOCK Lock, PVOID Tag, ULONG Size);
static SN_IoReleaseRemoveLockEx SnIoReleaseRemoveLockEx;
#undef IoReleaseRemoveLockEx
#define IoReleaseRemoveLockEx SnWrapIoReleaseRemoveLockEx
typedef VOID (NTAPI *SN_IoReleaseRemoveLockAndWaitEx)(PIO_REMOVE_LOCK Lock, PVOID Tag, ULONG Size);
static SN_IoReleaseRemoveLockAndWaitEx SnIoReleaseRemoveLockAndWaitEx;
#undef IoReleaseRemoveLockAndWaitEx
#define IoReleaseRemoveLockAndWaitEx SnWrapIoReleaseRemoveLockAndWaitEx
typedef PIO_WORKITEM (NTAPI *SN_IoAllocateWorkItem)(PDEVICE_OBJECT Device);
static SN_IoAllocateWorkItem SnIoAllocateWorkItem;
#undef IoAllocateWorkItem
#define IoAllocateWorkItem SnIoAllocateWorkItem
typedef VOID (NTAPI *SN_IoFreeWorkItem)(PIO_WORKITEM Item);
static SN_IoFreeWorkItem SnIoFreeWorkItem;
#undef IoFreeWorkItem
#define IoFreeWorkItem SnIoFreeWorkItem
typedef VOID (NTAPI *SN_IoQueueWorkItem)(PIO_WORKITEM Item, PIO_WORKITEM_ROUTINE Routine, WORK_QUEUE_TYPE Queue, PVOID Context);
static SN_IoQueueWorkItem SnIoQueueWorkItem;
#undef IoQueueWorkItem
#define IoQueueWorkItem SnIoQueueWorkItem
static PVOID SnRoutine(PUNICODE_STRING Name)
{
    return MsgIrqpResolve(Name->Buffer);
}
#define MmGetSystemRoutineAddress SnRoutine
typedef KAFFINITY (NTAPI *SN_KeQueryActiveProcessors)(VOID);
static SN_KeQueryActiveProcessors SnKeQueryActiveProcessors;
#undef KeQueryActiveProcessors
#define KeQueryActiveProcessors SnKeQueryActiveProcessors
typedef VOID (NTAPI *SN_KeSetSystemAffinityThread)(KAFFINITY Affinity);
static SN_KeSetSystemAffinityThread SnPKeSetSystemAffinityThread;
typedef VOID (NTAPI *SN_KeRevertToUserAffinityThread)(VOID);
static SN_KeRevertToUserAffinityThread SnPKeRevertToUserAffinityThread;
static VOID NTAPI SnKeSetSystemAffinityThread(KAFFINITY Affinity)
{
    if (SnPKeSetSystemAffinityThread != NULL && SnPKeRevertToUserAffinityThread != NULL)
        SnPKeSetSystemAffinityThread(Affinity);
}
#undef KeSetSystemAffinityThread
#define KeSetSystemAffinityThread SnKeSetSystemAffinityThread

static VOID NTAPI SnKeRevertToUserAffinityThread(VOID)
{
    if (SnPKeSetSystemAffinityThread != NULL && SnPKeRevertToUserAffinityThread != NULL)
        SnPKeRevertToUserAffinityThread();
}
#undef KeRevertToUserAffinityThread
#define KeRevertToUserAffinityThread SnKeRevertToUserAffinityThread
static VOID NTAPI SnWrapIoInitializeRemoveLockEx(PSF_REMOVE_LOCK Lock, ULONG Tag, ULONG Minutes, ULONG HighWater, ULONG Size)
{
    (VOID)Size;
    if (SnIoInitializeRemoveLockEx != NULL)
        SnIoInitializeRemoveLockEx(&Lock->Native, Tag, Minutes, HighWater, sizeof(Lock->Native));
    else
        SfRemoveInit(Lock);
}
static NTSTATUS NTAPI SnWrapIoAcquireRemoveLockEx(PSF_REMOVE_LOCK Lock, PVOID Tag, PCSTR File, ULONG Line, ULONG Size)
{
    (VOID)Size;
    if (SnIoAcquireRemoveLockEx != NULL)
        return SnIoAcquireRemoveLockEx(&Lock->Native, Tag, File, Line, sizeof(Lock->Native));
    return SfRemoveAcquire(Lock);
}
static VOID NTAPI SnWrapIoReleaseRemoveLockEx(PSF_REMOVE_LOCK Lock, PVOID Tag, ULONG Size)
{
    (VOID)Size;
    if (SnIoReleaseRemoveLockEx != NULL)
        SnIoReleaseRemoveLockEx(&Lock->Native, Tag, sizeof(Lock->Native));
    else
        SfRemoveRelease(Lock);
}
static VOID NTAPI SnWrapIoReleaseRemoveLockAndWaitEx(PSF_REMOVE_LOCK Lock, PVOID Tag, ULONG Size)
{
    (VOID)Size;
    if (SnIoReleaseRemoveLockAndWaitEx != NULL)
        SnIoReleaseRemoveLockAndWaitEx(&Lock->Native, Tag, sizeof(Lock->Native));
    else
        SfRemoveWait(Lock);
}
static BOOLEAN SnServices(VOID)
{
    SnIoInitializeRemoveLockEx = (SN_IoInitializeRemoveLockEx)MsgIrqpResolve(L"IoInitializeRemoveLockEx");
    SnIoAcquireRemoveLockEx = (SN_IoAcquireRemoveLockEx)MsgIrqpResolve(L"IoAcquireRemoveLockEx");
    SnIoReleaseRemoveLockEx = (SN_IoReleaseRemoveLockEx)MsgIrqpResolve(L"IoReleaseRemoveLockEx");
    SnIoReleaseRemoveLockAndWaitEx = (SN_IoReleaseRemoveLockAndWaitEx)MsgIrqpResolve(L"IoReleaseRemoveLockAndWaitEx");
    SnIoAllocateWorkItem = (SN_IoAllocateWorkItem)MsgIrqpResolve(L"IoAllocateWorkItem");
    SnIoFreeWorkItem = (SN_IoFreeWorkItem)MsgIrqpResolve(L"IoFreeWorkItem");
    SnIoQueueWorkItem = (SN_IoQueueWorkItem)MsgIrqpResolve(L"IoQueueWorkItem");
    SnKeQueryActiveProcessors = (SN_KeQueryActiveProcessors)MsgIrqpResolve(L"KeQueryActiveProcessors");
    SnPKeSetSystemAffinityThread = (SN_KeSetSystemAffinityThread)MsgIrqpResolve(L"KeSetSystemAffinityThread");
    SnPKeRevertToUserAffinityThread = (SN_KeRevertToUserAffinityThread)MsgIrqpResolve(L"KeRevertToUserAffinityThread");
    if (SnIoInitializeRemoveLockEx == NULL || SnIoAcquireRemoveLockEx == NULL || SnIoReleaseRemoveLockEx == NULL || SnIoReleaseRemoveLockAndWaitEx == NULL) {
        SnIoInitializeRemoveLockEx = NULL;
        SnIoAcquireRemoveLockEx = NULL;
        SnIoReleaseRemoveLockEx = NULL;
        SnIoReleaseRemoveLockAndWaitEx = NULL;
    }
    if (SnIoAllocateWorkItem == NULL || SnIoFreeWorkItem == NULL || SnIoQueueWorkItem == NULL) {
        SnIoAllocateWorkItem = SfWorkAllocate;
        SnIoFreeWorkItem = SfWorkFree;
        SnIoQueueWorkItem = SfWorkQueue;
    }
    if (SnKeQueryActiveProcessors == NULL) SnKeQueryActiveProcessors = SfActive;
    return TRUE;
}
#endif
