/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * gdtest.h - the "your device" routines of src/samples/guide/msgguide.c
 * for the project's own test machines: QEMU's edu test device (its
 * register description, docs/specs/edu.rst in the QEMU tree; no QEMU code
 * is used). src/samples/guide/build.cmd builds msgguidt.sys with
 * GD_TEST_DEVICE, which includes this file in place of the example's
 * empty routines; src/samples/guide/test/msgguidt.inf (GtMode 0) and msgguids.inf
 * (GtMode 1) install it on the edu device.
 *
 * What it adds: every step is written to the debug port 402h; each unmask
 * (after a connect or a re-arm) raises the edu GT_RAISES times, one at a
 * time, and says how many reached the ISR; the DPC's work reads a
 * register and dwells a little, and counts a run while the device is not
 * mapped or not in D0 as a defect. Once, a few seconds after the first
 * start, a work item raises a burst and at once takes the device to D3
 * (deferred work outstanding), then back to D0, sends a query-stop and a
 * cancel-stop, and then: GtMode 0, raises without pause until the device
 * is removed (removal while interrupts arrive); GtMode 1, sends a
 * query-stop and a stop and leaves the device stopped (a removal after a
 * stop). GtMode 2 is for a device that is not an edu (QEMU's qemu-xhci,
 * MSI-X only: src/samples/guide/test/msgguidx.inf): nothing is raised; the sequence
 * takes the device to D3, sends a query-stop there (the example refuses
 * it), brings it back to D0 and sends a surprise removal of a function
 * that is still there. One device only.
 */

#define GT_RAISES   20

#define EDU_ID          0x00
#define EDU_IRQ_STATUS  0x24
#define EDU_IRQ_RAISE   0x60
#define EDU_IRQ_ACK     0x64

typedef struct _GT_DEV {
    volatile ULONG *Regs;
    volatile LONG Isr;                  /* interrupts the ISR took */
    volatile LONG DpcRuns;              /* the DPC's work */
    volatile LONG Bad;                  /* DPC work with the device unmapped or not in D0 */
    ULONG Mode;                         /* GtMode: 0 raise until removed, 1 stop and stay stopped,
                                           2 not an edu: D3 and query-stop, then a surprise removal */
    BOOLEAN SeqDone;
    PIO_WORKITEM Seq, Raise;            /* IoQueueWorkItem: the device object is held until each returns */
    GD_EXT *Ext;
} GT_DEV;

static GT_DEV GtDev;

static VOID GtPutc(char c)
{
    __asm {
        mov dx, 402h
        mov al, c
        out dx, al
    }
}

static VOID GtLog(const char *s, ULONG v)
{
    static const char h[] = "0123456789ABCDEF";
    int i;

    for (; *s != 0; s++)
        GtPutc(*s);
    GtPutc(' ');
    for (i = 28; i >= 0; i -= 4)
        GtPutc(h[(v >> i) & 15]);
    GtPutc('\n');
}

static VOID GtSleep(LONG Ms)
{
    LARGE_INTEGER t;

    t.QuadPart = -10000 * (LONGLONG)Ms;
    KeDelayExecutionThread(KernelMode, FALSE, &t);
}

static ULONG GtMode(GD_EXT *x)
{
    UNICODE_STRING name;
    HANDLE key;
    ULONG got, buf[(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)) / sizeof(ULONG) + 1];
    PKEY_VALUE_PARTIAL_INFORMATION v = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    ULONG m = 0;

    if (!NT_SUCCESS(IoOpenDeviceRegistryKey(x->Pdo, PLUGPLAY_REGKEY_DRIVER, KEY_READ, &key)))
        return 0;
    RtlInitUnicodeString(&name, L"GtMode");
    if (NT_SUCCESS(ZwQueryValueKey(key, &name, KeyValuePartialInformation, v, sizeof(buf), &got)) &&
        v->Type == REG_DWORD && v->DataLength == sizeof(ULONG))
        m = *(ULONG *)v->Data;
    ZwClose(key);
    return m;
}

static VOID GtPowerDone(PDEVICE_OBJECT Fdo, UCHAR Minor, POWER_STATE State, PVOID Context,
                        PIO_STATUS_BLOCK Io)
{
    UNREFERENCED_PARAMETER(Fdo);
    UNREFERENCED_PARAMETER(Minor);
    UNREFERENCED_PARAMETER(State);
    GtLog("GT: power IRP done, status", (ULONG)Io->Status);
    KeSetEvent((PKEVENT)Context, IO_NO_INCREMENT, FALSE);
}

static VOID GtPower(GD_EXT *x, DEVICE_POWER_STATE D)
{
    KEVENT ev;
    POWER_STATE ps;

    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    ps.DeviceState = D;
    GtLog("GT: request D", (ULONG)D - 1);
    if (NT_SUCCESS(PoRequestPowerIrp(x->Pdo, IRP_MN_SET_POWER, ps, GtPowerDone, &ev, NULL)))
        KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
}

static VOID GtPnp(GD_EXT *x, UCHAR Minor, const char *What)
{
    KEVENT ev;
    IO_STATUS_BLOCK io;
    PDEVICE_OBJECT top = IoGetAttachedDeviceReference(x->Self);
    PIRP irp = MsgIrqpAllocatePnpIrp(top, Minor, &ev);

    if (irp != NULL) {
        MsgIrqpFinishPnpIrp(irp, IoCallDriver(top, irp), &ev, &io);
        GtLog(What, (ULONG)io.Status);
    }
    ObDereferenceObject(top);
}

/* GtMode 0: one raise after another, each under the driver's lock (so
   never across a teardown), until the device is gone; the device object
   is referenced so that its extension outlives the removal. */
static VOID GtRaiser(PDEVICE_OBJECT Fdo, PVOID Context)
{
    GD_EXT *x = (GD_EXT *)Context;
    GT_DEV *g = &GtDev;
    ULONG n = 0;

    UNREFERENCED_PARAMETER(Fdo);
    for (;;) {
        GdLock(x);
        if (!x->Mapped || !x->Open || g->Ext != x) {
            GdUnlock(x);
            break;
        }
        g->Regs[EDU_IRQ_RAISE / 4] = 1;
        n++;
        GdUnlock(x);
        GtSleep(1);
    }
    GtLog("GT: raiser: stopped by the teardown after raises", n);
    GtLog("GT: raiser: DPC work runs", (ULONG)g->DpcRuns);
    GtLog("GT: raiser: DPC work with the device unmapped or not in D0 (must be 0)", (ULONG)g->Bad);
    IoFreeWorkItem(g->Raise);
}

static VOID GtSequence(PDEVICE_OBJECT Fdo, PVOID Context)
{
    GD_EXT *x = (GD_EXT *)Context;
    GT_DEV *g = &GtDev;
    ULONG n;

    UNREFERENCED_PARAMETER(Fdo);
    GtSleep(3000);                      /* the start is long done */
    if (g->Mode == 2) {
        if (g->Ext == x) {
            GtLog("GT: sequence (GtMode 2): D3, then a query-stop", 0);
            GtPower(x, PowerDeviceD3);
            GtPnp(x, IRP_MN_QUERY_STOP_DEVICE, "GT: query-stop in D3 sent, status (refused: C0000001)");
            GtPower(x, PowerDeviceD0);
            GtSleep(2000);
        }
        if (g->Ext == x) {
            GtLog("GT: sequence (GtMode 2): a surprise removal of a function that is there", 0);
            GtPnp(x, IRP_MN_SURPRISE_REMOVAL, "GT: surprise removal sent, status");
        }
        GtLog("GT: sequence done", 0);
        IoFreeWorkItem(g->Seq);
        IoReleaseRemoveLock(&x->RemoveLock, &GtDev);
        return;
    }
    /* each step only while this start of the device lasts (the test is run
       with nothing else stopping the device meanwhile) */
    if (g->Ext == x) {
        GtLog("GT: sequence: a burst, then at once D3 (deferred work outstanding)", 0);
        GdLock(x);
        for (n = 0; n < 8 && x->Open; n++)
            g->Regs[EDU_IRQ_RAISE / 4] = 1;
        GdUnlock(x);
        GtPower(x, PowerDeviceD3);
        GtLog("GT: in D3: DPC work with the device unmapped or not in D0 (must be 0)", (ULONG)g->Bad);
        GtSleep(500);
        GtPower(x, PowerDeviceD0);
        GtSleep(2000);                  /* the re-arm runs from a work item */
    }
    if (g->Ext == x) {
        GtLog("GT: sequence: query-stop and cancel-stop", 0);
        GtPnp(x, IRP_MN_QUERY_STOP_DEVICE, "GT: query-stop sent, status");
        GtPnp(x, IRP_MN_CANCEL_STOP_DEVICE, "GT: cancel-stop sent, status");
    }
    if (g->Ext == x && g->Mode == 1) {
        GtLog("GT: sequence: query-stop and stop; the device stays stopped", 0);
        GtPnp(x, IRP_MN_QUERY_STOP_DEVICE, "GT: query-stop sent, status");
        GtPnp(x, IRP_MN_STOP_DEVICE, "GT: stop sent, status");
    } else if (g->Ext == x) {
        g->Raise = IoAllocateWorkItem(x->Self);
        if (g->Raise != NULL) {
            GtLog("GT: sequence: raising until the device is removed", 0);
            IoQueueWorkItem(g->Raise, GtRaiser, DelayedWorkQueue, x);
        }
    }
    GtLog("GT: sequence done; DPC work with the device unmapped or not in D0 (must be 0)", (ULONG)g->Bad);
    IoFreeWorkItem(g->Seq);
    IoReleaseRemoveLock(&x->RemoveLock, &GtDev);       /* removal may go on */
}

static NTSTATUS GdDeviceStart(GD_EXT *x, PCM_RESOURCE_LIST Translated)
{
    GT_DEV *g = &GtDev;
    ULONG i;

    if (InterlockedCompareExchangePointer((PVOID *)&g->Ext, x, NULL) != NULL && g->Ext != x) {
        GtLog("GT: start: one edu device only", 0);     /* the state is not per device */
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    x->Device = g;
    for (i = 0; Translated != NULL && i < Translated->List[0].PartialResourceList.Count; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR d = &Translated->List[0].PartialResourceList.PartialDescriptors[i];
        if (d->Type == CmResourceTypeMemory && g->Regs == NULL)
            g->Regs = (volatile ULONG *)MmMapIoSpace(d->u.Memory.Start, 0x100, MmNonCached);
    }
    if (g->Regs == NULL) {
        GtLog("GT: start: no edu registers", 0);
        g->Ext = NULL;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    g->Mode = GtMode(x);
    GtLog("GT: start: register 0 (edu id 010000ED)", g->Regs[EDU_ID / 4]);
    GtLog("GT: start: location (bus << 16 | dev << 8 | func)", (x->Bus << 16) | (x->Dev << 8) | x->Func);
    GtLog("GT: start: GtMode", g->Mode);
    return STATUS_SUCCESS;
}

static VOID GdDeviceStop(GD_EXT *x)
{
    GT_DEV *g = &GtDev;

    if (g->Ext != x)
        return;                         /* not the edu this state belongs to */
    GtLog("GT: stop: registers unmapped; interrupts taken", (ULONG)g->Isr);
    GtLog("GT: stop: DPC work with the device unmapped or not in D0 (must be 0)", (ULONG)g->Bad);
    if (g->Regs != NULL)
        MmUnmapIoSpace((PVOID)g->Regs, 0x100);
    g->Regs = NULL;
    g->Ext = NULL;                      /* a later start may take it again */
}

static VOID GdMaskCauses(GD_EXT *x)
{
    UNREFERENCED_PARAMETER(x);          /* the edu raises only when told to */
}

static VOID GdUnmaskCauses(GD_EXT *x)
{
    GT_DEV *g = &GtDev;
    LONG before;
    ULONG n, got = 0, w;

    if (g->Regs == NULL || g->Ext != x)
        return;
    if (x->Info != NULL)
        GtLog("GT: unmask: vector, message data", (x->Info->MessageInfo[0].Vector << 16) |
              (x->Info->MessageInfo[0].MessageData & 0xFFFF));
    for (n = 0; n < GT_RAISES && g->Mode != 2; n++) {
        before = g->Isr;
        g->Regs[EDU_IRQ_RAISE / 4] = 1;
        for (w = 0; w < 10000 && g->Isr == before; w++)
            KeStallExecutionProcessor(10);
        if (g->Isr != before)
            got++;
    }
    GtLog("GT: unmask: raises delivered to the ISR (of 20)", got);
    if (!g->SeqDone && NT_SUCCESS(IoAcquireRemoveLock(&x->RemoveLock, g))) {
        g->SeqDone = TRUE;              /* removal waits for the sequence */
        g->Seq = IoAllocateWorkItem(x->Self);
        if (g->Seq != NULL)
            IoQueueWorkItem(g->Seq, GtSequence, DelayedWorkQueue, x);
        else
            IoReleaseRemoveLock(&x->RemoveLock, g);
    }
}

static BOOLEAN GdTakeInterrupt(GD_EXT *x)
{
    GT_DEV *g = &GtDev;
    ULONG st;

    UNREFERENCED_PARAMETER(x);
    if (g->Regs == NULL || g->Mode == 2)
        return FALSE;                   /* not an edu: its registers are not these */
    st = g->Regs[EDU_IRQ_STATUS / 4];
    if (st == 0)
        return FALSE;
    g->Regs[EDU_IRQ_ACK / 4] = st;
    InterlockedIncrement((PLONG)&g->Isr);
    return TRUE;
}

static VOID GdDeviceWork(GD_EXT *x)
{
    GT_DEV *g = &GtDev;
    volatile ULONG id;

    InterlockedIncrement((PLONG)&g->DpcRuns);
    if (!x->Mapped || !x->Powered || g->Regs == NULL) {
        InterlockedIncrement((PLONG)&g->Bad);
        return;
    }
    id = g->Regs[EDU_ID / 4];           /* the device's registers, as real work would */
    if (g->Mode == 2)
        return;
    KeStallExecutionProcessor(200);     /* a DPC that is still running when the teardown starts */
    (VOID)id;
}
