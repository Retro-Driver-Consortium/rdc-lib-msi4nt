/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/* Sample-only substitutes for optional NT services. No kernel layouts are
   reproduced here. Each service family is selected as a whole at init. */
#ifdef SF_REMOVE
/* The initial reference keeps the event unsignaled until removal. State
   and count share one lock, so an acquire cannot race past removal. */
typedef struct _SF_REMOVE_LOCK {
    IO_REMOVE_LOCK Native;
    KSPIN_LOCK Guard;
    LONG Count;
    BOOLEAN Removing;
    KEVENT Idle;
} SF_REMOVE_LOCK, *PSF_REMOVE_LOCK;
static VOID SfRemoveInit(PSF_REMOVE_LOCK Lock)
{
    KeInitializeSpinLock(&Lock->Guard);
    Lock->Count = 1;
    Lock->Removing = FALSE;
    KeInitializeEvent(&Lock->Idle, NotificationEvent, FALSE);
}
static NTSTATUS SfRemoveAcquire(PSF_REMOVE_LOCK Lock)
{
    KIRQL irql;
    NTSTATUS st = STATUS_DELETE_PENDING;
    KeAcquireSpinLock(&Lock->Guard, &irql);
    if (!Lock->Removing) {
        Lock->Count++;
        st = STATUS_SUCCESS;
    }
    KeReleaseSpinLock(&Lock->Guard, irql);
    return st;
}
static VOID SfRemoveRelease(PSF_REMOVE_LOCK Lock)
{
    KIRQL irql;
    KeAcquireSpinLock(&Lock->Guard, &irql);
    if (--Lock->Count == 0)
        KeSetEvent(&Lock->Idle, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&Lock->Guard, irql);
}
static VOID SfRemoveWait(PSF_REMOVE_LOCK Lock)
{
    KIRQL irql;
    KeAcquireSpinLock(&Lock->Guard, &irql);
    Lock->Removing = TRUE;
    Lock->Count -= 2; /* this request and the initial reference */
    if (Lock->Count == 0)
        KeSetEvent(&Lock->Idle, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&Lock->Guard, irql);
    KeWaitForSingleObject(&Lock->Idle, Executive, KernelMode, FALSE, NULL);
    /* The last releaser signals while holding Guard. Join its final access
       before the waiter may delete the device extension containing Lock. */
    KeAcquireSpinLock(&Lock->Guard, &irql);
    KeReleaseSpinLock(&Lock->Guard, irql);
}
#undef SF_REMOVE
#endif
#ifdef SF_WORK
/* Match Io work-item lifetime: each queue holds a device reference until
   AFTER the callback returns. The callback may free or requeue the item,
   so the thunk copies everything before calling it and never reads it again. */
typedef struct _SF_WORK_ITEM {
    WORK_QUEUE_ITEM Work;
    PDEVICE_OBJECT Device;
    PIO_WORKITEM_ROUTINE Routine;
    PVOID Context;
} SF_WORK_ITEM;
static PIO_WORKITEM NTAPI SfWorkAllocate(PDEVICE_OBJECT Device)
{
    SF_WORK_ITEM *w = (SF_WORK_ITEM *)ExAllocatePoolWithTag(NonPagedPool, sizeof(*w), 0x7746536DUL);   /* 'wFSm' */
    if (w != NULL)
        w->Device = Device;
    return (PIO_WORKITEM)w;
}
static VOID NTAPI SfWorkFree(PIO_WORKITEM Item)
{
    ExFreePool(Item);
}
static VOID NTAPI SfWorkRun(PVOID Context)
{
    SF_WORK_ITEM *w = (SF_WORK_ITEM *)Context;
    PDEVICE_OBJECT device = w->Device;
    PIO_WORKITEM_ROUTINE routine = w->Routine;
    PVOID context = w->Context;
    routine(device, context);
    ObDereferenceObject(device);
}
static VOID NTAPI SfWorkQueue(PIO_WORKITEM Item, PIO_WORKITEM_ROUTINE Routine,
                             WORK_QUEUE_TYPE Queue, PVOID Context)
{
    SF_WORK_ITEM *w = (SF_WORK_ITEM *)Item;
    w->Routine = Routine;
    w->Context = Context;
    ObReferenceObject(w->Device);
    ExInitializeWorkItem(&w->Work, SfWorkRun, w);
    ExQueueWorkItem(&w->Work, Queue);
}
#undef SF_WORK
#endif
#ifdef SF_CPU
static KAFFINITY NTAPI SfActive(VOID) { return 1; }
static VOID NTAPI SfBind(KAFFINITY Affinity) { (VOID)Affinity; }
static VOID NTAPI SfRevert(VOID) { }
#undef SF_CPU
#endif
#ifdef SF_PRIVILEGE
static BOOLEAN NTAPI SfPrivilege(LUID Privilege, KPROCESSOR_MODE Mode)
{
    (VOID)Privilege;
    (VOID)Mode;
    return TRUE; /* 9x has no privilege model; no lookup on NT is also optional. */
}
#undef SF_PRIVILEGE
#endif
#ifdef SF_BUS
static ULONG NTAPI SfBus(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot,
                        PVOID Buffer, ULONG Offset, ULONG Length)
{
    (VOID)Type; (VOID)Bus; (VOID)Slot; (VOID)Buffer; (VOID)Offset; (VOID)Length;
    return 0; /* No HAL reader: diagnostic scan unavailable, never invent data. */
}
#undef SF_BUS
#endif
#ifdef SF_VERSION
static BOOLEAN NTAPI SfVersion(PULONG Major, PULONG Minor, PULONG Build, PUNICODE_STRING Text)
{
    if (Major != NULL) *Major = 0;
    if (Minor != NULL) *Minor = 0;
    if (Build != NULL) *Build = 0;
    if (Text != NULL) Text->Length = 0;
    return FALSE; /* Unknown version skips NT-specific diagnostic probes. */
}
#undef SF_VERSION
#endif
#ifdef SF_TIME
static VOID NTAPI SfLocalTime(PLARGE_INTEGER System, PLARGE_INTEGER Local)
{
    *Local = *System; /* Without timezone conversion the log uses UTC. */
}
#undef SF_TIME
#endif
#ifdef SF_EXCHANGE
static LONG FASTCALL SfExchangeAdd(PLONG Addend, LONG Value)
{
    LONG old, seen;
    old = InterlockedCompareExchange(Addend, 0, 0);
    do {
        seen = old;
        old = InterlockedCompareExchange(Addend, (LONG)((ULONG)seen + (ULONG)Value), seen);
    } while (old != seen);
    return seen;
}
#undef SF_EXCHANGE
#endif
