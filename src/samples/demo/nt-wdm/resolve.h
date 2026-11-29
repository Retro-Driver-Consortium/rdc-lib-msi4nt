/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/* Resolve NT-only sample services at PASSIVE_LEVEL before any device work. */
#if defined(MSI4NT_X86)
#define SF_CPU
#define SF_WORK
#define SF_VERSION
#define SF_TIME
#include "../../common/svcfallback.h"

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
typedef KAFFINITY (NTAPI *SN_KeQueryActiveProcessors)(VOID);
static SN_KeQueryActiveProcessors SnKeQueryActiveProcessors;
#undef KeQueryActiveProcessors
#define KeQueryActiveProcessors SnKeQueryActiveProcessors
typedef BOOLEAN (NTAPI *SN_PsGetVersion)(PULONG Major, PULONG Minor, PULONG Build, PUNICODE_STRING Text);
static SN_PsGetVersion SnPsGetVersion;
#undef PsGetVersion
#define PsGetVersion SnPsGetVersion
typedef VOID (NTAPI *SN_ExSystemTimeToLocalTime)(PLARGE_INTEGER System, PLARGE_INTEGER Local);
static SN_ExSystemTimeToLocalTime SnExSystemTimeToLocalTime;
#undef ExSystemTimeToLocalTime
#define ExSystemTimeToLocalTime SnExSystemTimeToLocalTime
static PVOID SnRoutine(PUNICODE_STRING Name)
{
    return MsgIrqpResolve(Name->Buffer);
}
#define MmGetSystemRoutineAddress SnRoutine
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
static BOOLEAN SnServices(VOID)
{
    SnIoAllocateWorkItem = (SN_IoAllocateWorkItem)MsgIrqpResolve(L"IoAllocateWorkItem");
    SnIoFreeWorkItem = (SN_IoFreeWorkItem)MsgIrqpResolve(L"IoFreeWorkItem");
    SnIoQueueWorkItem = (SN_IoQueueWorkItem)MsgIrqpResolve(L"IoQueueWorkItem");
    SnKeQueryActiveProcessors = (SN_KeQueryActiveProcessors)MsgIrqpResolve(L"KeQueryActiveProcessors");
    SnPsGetVersion = (SN_PsGetVersion)MsgIrqpResolve(L"PsGetVersion");
    SnExSystemTimeToLocalTime = (SN_ExSystemTimeToLocalTime)MsgIrqpResolve(L"ExSystemTimeToLocalTime");
    SnPKeSetSystemAffinityThread = (SN_KeSetSystemAffinityThread)MsgIrqpResolve(L"KeSetSystemAffinityThread");
    SnPKeRevertToUserAffinityThread = (SN_KeRevertToUserAffinityThread)MsgIrqpResolve(L"KeRevertToUserAffinityThread");
    if (SnIoAllocateWorkItem == NULL || SnIoFreeWorkItem == NULL || SnIoQueueWorkItem == NULL) {
        SnIoAllocateWorkItem = SfWorkAllocate;
        SnIoFreeWorkItem = SfWorkFree;
        SnIoQueueWorkItem = SfWorkQueue;
    }
    if (SnKeQueryActiveProcessors == NULL) SnKeQueryActiveProcessors = SfActive;
    if (SnExSystemTimeToLocalTime == NULL) SnExSystemTimeToLocalTime = SfLocalTime;
    if (SnPsGetVersion == NULL) SnPsGetVersion = SfVersion;
    return TRUE;
}
#endif
