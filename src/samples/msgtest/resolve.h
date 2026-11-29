/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/* Cache NT-only services at PASSIVE_LEVEL, never in the test legs. */
#define SF_CPU
#define SF_WORK
#define SF_BUS
#define SF_VERSION
#define SF_EXCHANGE
#include "../common/svcfallback.h"

typedef KAFFINITY (NTAPI *MT_KeQueryActiveProcessors)(VOID);
static MT_KeQueryActiveProcessors MtKeQueryActiveProcessors;
#undef KeQueryActiveProcessors
#define KeQueryActiveProcessors MtKeQueryActiveProcessors
typedef VOID (NTAPI *MT_KeSetSystemAffinityThread)(KAFFINITY Affinity);
static MT_KeSetSystemAffinityThread MtKeSetSystemAffinityThread;
#undef KeSetSystemAffinityThread
#define KeSetSystemAffinityThread MtKeSetSystemAffinityThread
typedef VOID (NTAPI *MT_KeRevertToUserAffinityThread)(VOID);
static MT_KeRevertToUserAffinityThread MtKeRevertToUserAffinityThread;
#undef KeRevertToUserAffinityThread
#define KeRevertToUserAffinityThread MtKeRevertToUserAffinityThread
typedef ULONG (NTAPI *MT_HalGetBusDataByOffset)(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length);
static MT_HalGetBusDataByOffset MtHalGetBusDataByOffset;
#undef HalGetBusDataByOffset
#define HalGetBusDataByOffset MtHalGetBusDataByOffset
typedef PIO_WORKITEM (NTAPI *MT_IoAllocateWorkItem)(PDEVICE_OBJECT Device);
static MT_IoAllocateWorkItem MtIoAllocateWorkItem;
#undef IoAllocateWorkItem
#define IoAllocateWorkItem MtIoAllocateWorkItem
typedef VOID (NTAPI *MT_IoFreeWorkItem)(PIO_WORKITEM Item);
static MT_IoFreeWorkItem MtIoFreeWorkItem;
#undef IoFreeWorkItem
#define IoFreeWorkItem MtIoFreeWorkItem
typedef VOID (NTAPI *MT_IoQueueWorkItem)(PIO_WORKITEM Item, PIO_WORKITEM_ROUTINE Routine, WORK_QUEUE_TYPE Queue, PVOID Context);
static MT_IoQueueWorkItem MtIoQueueWorkItem;
#undef IoQueueWorkItem
#define IoQueueWorkItem MtIoQueueWorkItem
#if defined(MSGTEST_BENCH)
typedef LONG (FASTCALL *MT_EXCHANGE_ADD)(PLONG Addend, LONG Value);
static MT_EXCHANGE_ADD MtExchangeAdd;
#undef InterlockedExchangeAdd
#define InterlockedExchangeAdd MtExchangeAdd
typedef BOOLEAN (NTAPI *MT_VERSION)(PULONG Major, PULONG Minor, PULONG Build, PUNICODE_STRING Text);
static MT_VERSION MtVersion;
#define PsGetVersion MtVersion
#endif
static BOOLEAN MtServices(VOID)
{
    MtKeQueryActiveProcessors = (MT_KeQueryActiveProcessors)MsgIrqpResolve(L"KeQueryActiveProcessors");
    MtKeSetSystemAffinityThread = (MT_KeSetSystemAffinityThread)MsgIrqpResolve(L"KeSetSystemAffinityThread");
    MtKeRevertToUserAffinityThread = (MT_KeRevertToUserAffinityThread)MsgIrqpResolve(L"KeRevertToUserAffinityThread");
    MtHalGetBusDataByOffset = (MT_HalGetBusDataByOffset)MsgIrqpResolve(L"HalGetBusDataByOffset");
    MtIoAllocateWorkItem = (MT_IoAllocateWorkItem)MsgIrqpResolve(L"IoAllocateWorkItem");
    MtIoFreeWorkItem = (MT_IoFreeWorkItem)MsgIrqpResolve(L"IoFreeWorkItem");
    MtIoQueueWorkItem = (MT_IoQueueWorkItem)MsgIrqpResolve(L"IoQueueWorkItem");
#if defined(MSGTEST_BENCH)
    MtExchangeAdd = (MT_EXCHANGE_ADD)MsgIrqpResolve(L"InterlockedExchangeAdd");
    MtVersion = (MT_VERSION)MsgIrqpResolve(L"PsGetVersion");
    if (MtExchangeAdd == NULL) MtExchangeAdd = SfExchangeAdd;
    if (MtVersion == NULL) MtVersion = SfVersion;
#endif
    if (MtIoAllocateWorkItem == NULL || MtIoFreeWorkItem == NULL || MtIoQueueWorkItem == NULL) {
        MtIoAllocateWorkItem = SfWorkAllocate;
        MtIoFreeWorkItem = SfWorkFree;
        MtIoQueueWorkItem = SfWorkQueue;
    }
    if (MtKeQueryActiveProcessors == NULL) MtKeQueryActiveProcessors = SfActive;
    if (MtHalGetBusDataByOffset == NULL) MtHalGetBusDataByOffset = SfBus;
    if (MtKeSetSystemAffinityThread == NULL || MtKeRevertToUserAffinityThread == NULL) {
        MtKeSetSystemAffinityThread = SfBind;
        MtKeRevertToUserAffinityThread = SfRevert;
    }
    return TRUE;
}
static BOOLEAN MtServicesReady;
