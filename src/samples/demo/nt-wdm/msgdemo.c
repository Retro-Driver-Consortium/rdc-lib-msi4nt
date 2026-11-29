/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msgdemo.c - MSI4NT Monitor's driver for Windows 2000 and XP
 * (docs/using/msi4nt-monitor.md): a WDM function driver for one USB 3 xHCI
 * controller the user gives it by hand. It connects the controller's
 * interrupter 0 through msi4nt as MSI or MSI-X, makes the controller
 * interrupt on request (a No Op command) and on a port change, counts what
 * arrives, and answers M4NMON.EXE (common/msimon.h). It does nothing else:
 * while it is installed the controller's USB ports do not work.
 *
 * Modelled on the test driver (../../msgtest/msgtest.c) and the
 * integration guide's "WDM drivers" table: the default build, with
 * MSI4NT_NO_NATIVE (the fake-IRQ path). A failed start
 * still succeeds IRP_MN_START_DEVICE, with the controller halted and
 * reset, so that the program can show why. The device's line is borrowed
 * only when the driver key's PinPrivate is 1: the documented "the
 * device's IRQ must not be shared" setting, off by default.
 *
 * A controller the firmware gives no interrupt line (laptops of 2012 with
 * a built-in xHCI): on XP the driver's IRP_MN_FILTER_RESOURCE_REQUIREMENTS
 * adds a copy of the configuration without its interrupt after the one
 * given, so that the device can start with no line (as the bench driver
 * and xHCI98 do); a start with no line takes msi4nt's ISA route
 * of design record 05, section 2: MsgIrqIsaClaim from the ISA pool, a
 * connection with MSGIRQ_CONNECT_FLAG_ISA_LINE, MsgIrqIsaRelease at every
 * teardown. On Windows 2000 the list is passed on unchanged (a 2000 ACPI
 * HAL asked to route an interrupt the firmware has none for can stop the
 * machine; record 05). For a test the driver key's NoLineTest = 1 makes
 * the XP list the copy alone, so that a machine with a line starts
 * without it.
 */

#include <ntddk.h>

#define MSI4NT_NO_NATIVE
#define MSI4NT_IMPLEMENTATION
#include "msi4nt.h"
#include "resolve.h"
#define MSIMON_STATE_HELPERS
#include "../common/msimon.h"
#include "../common/msxhci.h"
/* the xHCI code is compiled into this file, as the library is */
#include "../common/msxhci.c"

#if defined(MSGIRQP_PUBLISH)
/* the monitor's copy of the snapshot (msimon.h) is the library's (record 07) */
MSI4NT_C_ASSERT(md_snap_size, sizeof(MSIMON_NT_SNAPSHOT) == sizeof(MSGIRQP_PUB_SNAP));
MSI4NT_C_ASSERT(md_snap_init, FIELD_OFFSET(MSIMON_NT_SNAPSHOT, InitReason) == FIELD_OFFSET(MSGIRQP_PUB_SNAP, InitReason));
MSI4NT_C_ASSERT(md_snap_calls, FIELD_OFFSET(MSIMON_NT_SNAPSHOT, Calls) == FIELD_OFFSET(MSGIRQP_PUB_SNAP, Calls));
MSI4NT_C_ASSERT(md_snap_name, FIELD_OFFSET(MSIMON_NT_SNAPSHOT, DriverName) == FIELD_OFFSET(MSGIRQP_PUB_SNAP, DriverName));
MSI4NT_C_ASSERT(md_snap_reason, FIELD_OFFSET(MSIMON_NT_SNAPSHOT, IsaReason) == FIELD_OFFSET(MSGIRQP_PUB_SNAP, IsaReason));
MSI4NT_C_ASSERT(md_snap_flags, FIELD_OFFSET(MSIMON_NT_SNAPSHOT, Flags) == FIELD_OFFSET(MSGIRQP_PUB_SNAP, Flags));
MSI4NT_C_ASSERT(md_snap_incomplete, MSIMON_NT_INCOMPLETE == MSGIRQP_PUB_INCOMPLETE);
#endif

#define MD_TAG 'omdM'

typedef struct MD_EXT {
    PDEVICE_OBJECT Self, Pdo, Lower;
    ULONG Index;                        /* the N of \\.\MSIMONn */
    BOOLEAN Linked, LinkGlobal;
    PDMA_ADAPTER Dma;
    PVOID Regs;
    ULONG RegsLen;
    PHYSICAL_ADDRESS RegsPa;            /* from the start's resources, kept for a cancel-stop */
    ULONG RegsFull;
    MSGIRQ_LINE_RESOURCE Line;
    BOOLEAN HaveLine, HaveRes;
    ULONG Bus, Dev, Func;
    ULONG CmdFound;                     /* the command register at start */
    BOOLEAN RestorePending;             /* CmdFound is still to be put back: set by the
                                           bring-up that read it, cleared by the first teardown */
    PMSGIRQ_MESSAGE_INFO Info;
    BOOLEAN Released;                   /* a query-stop released everything */
    BOOLEAN WasRunning;                 /* running when the query-stop came */
    BOOLEAN Quarantined;
    BOOLEAN Contained;                  /* MSI not proven off: Bus Master Enable left off */
    BOOLEAN Failed;                     /* reported to PnP as failed */
    LONG Busy;                          /* the removal rundown: requests inside, plus 1 */
    volatile BOOLEAN Removed;
    KEVENT Idle;
    PIO_WORKITEM Work;                  /* a device power-down above PASSIVE_LEVEL */
    KTIMER LookTimer;                   /* the driver's own look, four times a second, while connected */
    KDPC LookDpc;
    PIO_WORKITEM LookWork;              /* the look itself, at PASSIVE_LEVEL */
    LONG LookQueued;                    /* 1 while LookWork is queued or running (interlocked only) */
    BOOLEAN TimerOn;
    volatile BOOLEAN Accessible;        /* the ISR touches the controller only while set */
    KEVENT Lock;                        /* start, stop, Fire and Query */
    SYSTEM_POWER_STATE LastSystem;
    MSX_HC Hc;
    MSIMON_STATE St;
    volatile ULONG IsrCalls;
    BOOLEAN Claimed;                    /* an ISA IRQ is claimed for the function */
    BOOLEAN WasWaiting;                 /* the last look found an event waiting */
    BOOLEAN Stuck;                      /* and it is still there, with no interrupt since */
    ULONG LastInterrupts, LastLogged;   /* the counts at the last look, and at the last log line */
    int PeekWaiting;                    /* md_peek's snapshot, taken with the ISR excluded */
    ULONG PeekInterrupts;
} MD_EXT, *PMD_EXT;

static PDRIVER_OBJECT g_driver;
static ULONG g_init, g_mode;

/* ---- Logging: DbgPrint, and QEMU's debug console (port E9h) in the qemu
   flavour -------------------------------------------------------------- */

/* The last MSIMON_LOG_LINES lines, for IOCTL_MSIMON_LOG: each line is
   written whole into its slot by one caller (the slot number taken with an
   interlocked increment), at PASSIVE_LEVEL or DISPATCH_LEVEL, never from
   the ISR. The program shows them in "Copy all". */
static char g_log[MSIMON_LOG_LINES][MSIMON_LOG_CHARS];
static LONG g_logTotal;

static void md_put2(char *b, ULONG v)
{
    b[0] = (char)('0' + (v / 10) % 10);
    b[1] = (char)('0' + v % 10);
}

static void md_log(const char *what, ULONG v)
{
    static const char hx[] = "0123456789ABCDEF";
    LARGE_INTEGER now, local;
    TIME_FIELDS tf;
    char *b;
    int i, k;

    k = (int)((ULONG)(InterlockedIncrement(&g_logTotal) - 1) % MSIMON_LOG_LINES);
    b = g_log[k];
    KeQuerySystemTime(&now);
    ExSystemTimeToLocalTime(&now, &local);
    RtlTimeToTimeFields(&local, &tf);
    md_put2(b, tf.Hour); b[2] = ':';
    md_put2(b + 3, tf.Minute); b[5] = ':';
    md_put2(b + 6, tf.Second); b[8] = '.';
    b[9] = (char)('0' + (tf.Milliseconds / 100) % 10);
    md_put2(b + 10, tf.Milliseconds % 100);
    b[12] = ' ';
    for (i = 13; *what && i < MSIMON_LOG_CHARS - 10; i++)
        b[i] = *what++;
    b[i++] = ' ';
    for (k = 28; k >= 0; k -= 4)
        b[i++] = hx[(v >> k) & 15];
    b[i] = 0;
#if defined(MD_QEMU)
    {
        const char *s = "msgdemo: ";
        while (*s) WRITE_PORT_UCHAR((PUCHAR)0xE9, (UCHAR)*s++);
        for (k = 13; b[k]; k++) WRITE_PORT_UCHAR((PUCHAR)0xE9, (UCHAR)b[k]);
        WRITE_PORT_UCHAR((PUCHAR)0xE9, '\n');
    }
#endif
    DbgPrint("msgdemo: %s\n", b);
}

/* IOCTL_MSIMON_LOG: the lines in order, the oldest first. A line being
   written while it is copied may show half old, half new: the log is for
   reading by a person. */
static void md_log_copy(MSIMON_LOG *l)
{
    ULONG total = (ULONG)g_logTotal, n, first, i;

    RtlZeroMemory(l, sizeof(*l));
    l->Size = sizeof(*l);
    l->Version = MSIMON_VERSION;
    l->Total = total;
    n = total < MSIMON_LOG_LINES ? total : MSIMON_LOG_LINES;
    first = total - n;
    for (i = 0; i < n; i++) {
        RtlCopyMemory(l->Line[i], g_log[(first + i) % MSIMON_LOG_LINES], MSIMON_LOG_CHARS);
        l->Line[i][MSIMON_LOG_CHARS - 1] = 0;
    }
    l->Count = n;
}

/* ---- Configuration space through the PDO's stack (PASSIVE_LEVEL) ------------ */

static ULONG md_config(PMD_EXT x, BOOLEAN rd, ULONG off, PVOID buf, ULONG len)
{
    IO_STATUS_BLOCK io;

    MsgIrqpPnpConfigRequest(x->Pdo, rd, off, buf, len, &io);
    return NT_SUCCESS(io.Status) ? (ULONG)io.Information : 0;
}

static ULONG md_cfg_read(PMD_EXT x, ULONG off)
{
    ULONG v = 0xFFFFFFFFUL;
    if (md_config(x, TRUE, off, &v, 4) != 4)
        return 0xFFFFFFFFUL;
    return v;
}

static void md_cfg_write16(PMD_EXT x, ULONG off, ULONG v)
{
    USHORT w = (USHORT)v;
    (void)md_config(x, FALSE, off, &w, 2);
}

/* ---- Memory and delays for msxhci.c --------------------------------------- */

static void *md_alloc(void *ctx, unsigned long bytes, unsigned long *phys)
{
    PMD_EXT x = (PMD_EXT)ctx;
    PHYSICAL_ADDRESS pa;
    void *va;

    if (x->Dma == 0)
        return 0;
    va = x->Dma->DmaOperations->AllocateCommonBuffer(x->Dma, bytes, &pa, FALSE);
    if (va == 0)
        return 0;
    if (pa.HighPart != 0 || (pa.LowPart & (MSX_PAGE - 1))) {
        x->Dma->DmaOperations->FreeCommonBuffer(x->Dma, bytes, pa, va, FALSE);
        return 0;
    }
    *phys = pa.LowPart;
    return va;
}

static void md_free(void *ctx, void *va, unsigned long phys, unsigned long bytes)
{
    PMD_EXT x = (PMD_EXT)ctx;
    PHYSICAL_ADDRESS pa;
    pa.QuadPart = phys;
    x->Dma->DmaOperations->FreeCommonBuffer(x->Dma, bytes, pa, va, FALSE);
}

static void md_sleep(void *ctx, unsigned long ms)
{
    LARGE_INTEGER t;
    (void)ctx;
    /* relative, in 100 ns units: the product in 32 bits (ms at most 214748,
       so it fits a LONG), so that no 64-bit multiply helper is imported */
    if (ms > 214748UL)
        ms = 214748UL;
    t.QuadPart = -(LONGLONG)(LONG)(ms * 10000UL);
    KeDelayExecutionThread(KernelMode, FALSE, &t);
}

/* ---- ISR ------------------------------------------------------------------- */

static BOOLEAN __stdcall md_isr(PKINTERRUPT Interrupt, PVOID Context, ULONG MessageID)
{
    PMD_EXT x = (PMD_EXT)Context;
    (void)Interrupt; (void)MessageID;
    x->IsrCalls++;
    if (!x->Accessible)
        return FALSE;
    return MsxIsr(&x->Hc) ? TRUE : FALSE;
}

static BOOLEAN md_open(PVOID ctx)
{
    ((PMD_EXT)ctx)->Accessible = TRUE;
    return TRUE;
}

static BOOLEAN md_close(PVOID ctx)
{
    ((PMD_EXT)ctx)->Accessible = FALSE;
    return TRUE;
}

static void md_access(PMD_EXT x, BOOLEAN on)
{
    if (x->Info && x->Info->MessageInfo[0].InterruptObject)
        KeSynchronizeExecution(x->Info->MessageInfo[0].InterruptObject, on ? md_open : md_close, x);
    else
        x->Accessible = on;
}

/* ---- Start and stop --------------------------------------------------------- */

static ULONG md_reg_dword(PMD_EXT x, PCWSTR name, ULONG def)
{
    HANDLE h;
    UNICODE_STRING n;
    UCHAR buf[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 8];
    PKEY_VALUE_PARTIAL_INFORMATION vi = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    ULONG len, v = def;

    if (!NT_SUCCESS(IoOpenDeviceRegistryKey(x->Pdo, PLUGPLAY_REGKEY_DRIVER, KEY_READ, &h)))
        return def;
    RtlInitUnicodeString(&n, name);
    if (NT_SUCCESS(ZwQueryValueKey(h, &n, KeyValuePartialInformation, vi, sizeof(buf), &len)) &&
        vi->Type == REG_DWORD && vi->DataLength == 4)
        v = *(ULONG *)vi->Data;
    ZwClose(h);
    return v;
}

/* The command register's Memory Space, Bus Master Enable and Interrupt
   Disable back as they were found, once the controller is reset and the
   connection ended with MSI confirmed off (or never made). msi4nt leaves
   Interrupt Disable set after a disconnect (api.md, "Rules for clients"):
   a driver that takes the controller after the demo finds it as firmware
   left it. Never after the quarantine, which leaves Bus Master Enable off
   on purpose. Once per bring-up: the first teardown consumes it, so a
   later stop, removal or power-down never writes the command register
   again (by then the bus driver may have turned decoding off, or the
   resources moved). */
static void md_restore_command(PMD_EXT x)
{
    ULONG c;
    if (!x->RestorePending)
        return;
    x->RestorePending = FALSE;
    if (!x->HaveRes || x->Contained || x->Hc.MemoryKept)
        return;
    c = md_cfg_read(x, 4);
    if (c == 0xFFFFFFFFUL)
        return;
    md_cfg_write16(x, 4, (c & 0xFFFF & ~0x406UL) | (x->CmdFound & 0x406UL));
    md_log("command register put back", (c & 0xFFFF & ~0x406UL) | (x->CmdFound & 0x406UL));
}

/* End the connection, the controller already quiet: the integration
   guide's removal rows (a retry, then Bus Master Enable off and the
   quarantine, the image kept). At a query-stop (final FALSE) a failed
   disconnect keeps the connection and returns FALSE. */
static BOOLEAN md_disconnect(PMD_EXT x, ULONG flags, BOOLEAN final)
{
    ULONG st, c;

    if (x->Info == 0)
        return TRUE;
    md_access(x, FALSE);
    st = MsgIrqDisconnect(x->Info, flags);
    md_log("MsgIrqDisconnect", st);
    if (st == MSGIRQ_STATUS_CONFIG_ACCESS && final) {
        st = MsgIrqDisconnect(x->Info, flags);
        md_log("MsgIrqDisconnect again", st);
    }
    if (st == MSGIRQ_STATUS_OK) {
        x->Info = 0;
        return TRUE;
    }
    if (!final)
        return FALSE;
    c = md_cfg_read(x, 4);
    if (c != 0xFFFFFFFFUL)
        md_cfg_write16(x, 4, (c & 0xFFFF) & ~4UL);
    x->Contained = TRUE;
    st = MsgIrqDisconnect(x->Info, MSGIRQ_DISCONNECT_QUARANTINE);
    md_log("MsgIrqDisconnect QUARANTINE", st);
    x->Info = 0;
    x->Quarantined = TRUE;
    g_driver->DriverUnload = NULL;      /* design record 01: the image stays */
    return TRUE;
}

/* The function's connect parameters (the line, or none). */
static void md_params(PMD_EXT x, MSGIRQ_CONNECT_PARAMS *p, ULONG flags)
{
    RtlZeroMemory(p, sizeof(*p));
    p->Version = MSGIRQ_CONNECT_MESSAGE_BASED;
    p->MessageBased.PhysicalDeviceObject = x->Pdo;
    if (x->HaveLine)
        p->MessageBased.LineInterrupt = x->Line;
    p->MessageBased.Bus = x->Bus;
    p->MessageBased.Dev = x->Dev;
    p->MessageBased.Func = x->Func;
    p->MessageBased.MessageType = md_reg_dword(x, L"MessageType", MSGIRQ_MESSAGE_ANY);
    p->MessageBased.MessagesWanted = 1;
    p->MessageBased.Flags = flags;
    p->MessageBased.MessageServiceRoutine = md_isr;
    p->MessageBased.ServiceContext = x;
}

/* The ISA claim given back, after its connection has ended (record 05,
   section 2.4). A claim the library keeps for the boot (a quarantine, or
   a withdrawal it could not confirm) keeps this driver's image loaded. */
static void md_release_claim(PMD_EXT x)
{
    MSGIRQ_CONNECT_PARAMS p;
    ULONG st;

    if (!x->Claimed)
        return;
    md_params(x, &p, 0);
    st = MsgIrqIsaRelease(&p);
    md_log("MsgIrqIsaRelease", st);
    if (st == MSGIRQ_STATUS_CLAIM_KEPT) {
        md_log("claim kept for the boot: driver stays loaded", x->St.ClaimIrq);
        g_driver->DriverUnload = NULL;
    }
    x->Claimed = FALSE;
}

typedef VOID (NTAPI *MD_FLUSH_DPCS)(VOID);
static MD_FLUSH_DPCS g_flushDpcs;        /* KeFlushQueuedDpcs, XP and later; NULL on 2000 */

static VOID md_look_dpc(PKDPC dpc, PVOID ctx, PVOID a1, PVOID a2);

static void md_timer_start(PMD_EXT x)
{
    LARGE_INTEGER due;
    due.QuadPart = -2500000;            /* 250 ms */
    x->TimerOn = TRUE;
    KeSetTimerEx(&x->LookTimer, due, 250, &x->LookDpc);
}

/* Windows 2000 has no KeFlushQueuedDpcs: this thread runs, at PASSIVE_LEVEL,
   on each active processor in turn (its affinity set to that processor
   alone). A processor runs a thread only once it has left DISPATCH_LEVEL,
   that is once every DPC it was running or had queued has returned; so
   when the thread has been on every processor, a timer DPC that was
   running anywhere has returned. Nothing of this driver is left running
   behind it, unlike a helper DPC of its own. On a uniprocessor the one
   processor is visited: the timer DPC, cancelled and removed, either ran
   before this PASSIVE_LEVEL thread got the processor or does not run. */
#if !defined(_AMD64_)
/* The 2000 DDK's headers do not declare these two; its ntoskrnl.lib has them. */
VOID NTAPI KeSetSystemAffinityThread(KAFFINITY Affinity);
VOID NTAPI KeRevertToUserAffinityThread(VOID);
#endif

static void md_flush_dpcs(void)
{
    KAFFINITY active, bit;

    if (g_flushDpcs) {
        g_flushDpcs();
        return;
    }
    active = KeQueryActiveProcessors();
    for (bit = 1; bit != 0; bit <<= 1)
        if (active & bit)
            KeSetSystemAffinityThread(bit);
    KeRevertToUserAffinityThread();
}

/* At every teardown, with Lock held, at PASSIVE_LEVEL: the timer cancelled
   and every DPC of it drained, so that none runs after it (a work item the
   DPC queued holds a removal reference and finds TimerOn clear). */
static void md_timer_stop(PMD_EXT x)
{
    if (!x->TimerOn)
        return;
    x->TimerOn = FALSE;
    KeCancelTimer(&x->LookTimer);
    KeRemoveQueueDpc(&x->LookDpc);
    md_flush_dpcs();
}

#define MD_STOP     0                   /* halted, reset, handed back to the firmware */
#define MD_FINAL    1                   /* the same, at removal or shutdown */
#define MD_ABANDON  2                   /* a surprise removal: no register touched, memory kept */

/* Stop everything; the caller holds Lock. The ISR is shut out first. */
static void md_teardown(PMD_EXT x, int how, ULONG flags, ULONG why)
{
    ULONG st;

    md_timer_stop(x);
    x->Hc.Running = 0;
    md_access(x, FALSE);
    if (x->Regs) {
        if (how == MD_ABANDON) {
            MsxAbandon(&x->Hc);
        } else {
            st = MsxStop(&x->Hc);
            md_log("controller stopped", st);
        }
    }
    (void)md_disconnect(x, flags, TRUE);
    md_release_claim(x);
    if (how != MD_ABANDON && x->Regs && !x->Hc.MemoryKept)
        MsxRelease(&x->Hc);             /* every reset controller goes back as found */
    if (how != MD_ABANDON)
        md_restore_command(x);
    x->RestorePending = FALSE;          /* abandoned: nothing of the function is written */
    MsxFree(&x->Hc);
    if (x->Regs) {                      /* never touched again from here */
        MmUnmapIoSpace(x->Regs, x->RegsLen);
        x->Regs = 0;
        x->Hc.Regs = 0;
    }
    if (x->Dma && !x->Hc.MemoryKept) {  /* kept memory belongs to the adapter */
        x->Dma->DmaOperations->PutDmaAdapter(x->Dma);
        x->Dma = 0;
    }
    if (x->St.Stage == MSIMON_STAGE_RUNNING) {
        x->St.Stage = MSIMON_STAGE_STOPPED;
        x->St.StopReason = why;
    }
}

static void md_fail(PMD_EXT x)
{
    x->Failed = TRUE;
    md_log("delivery not restored: device reported failed", 0);
    IoInvalidateDeviceState(x->Pdo);
}

/* IRP_MN_QUERY_STOP_DEVICE (the integration guide's row): the controller
   stopped and the connection released. A disconnect that cannot prove MSI
   off fails the query: the connection stays, is re-armed and the
   controller runs again; when that fails the device is reported failed.
   TRUE when everything was released. The caller holds Lock. */
static BOOLEAN md_query_stop(PMD_EXT x)
{
    ULONG st;

    x->WasRunning = x->St.Stage == MSIMON_STAGE_RUNNING;
    x->Hc.Running = 0;
    md_access(x, FALSE);
    if (x->Regs) {
        st = MsxStop(&x->Hc);
        md_log("query-stop: controller stopped", st);
        if (st != MSX_OK) {
            /* not halted or not reset: the query is refused, the connection
               and the memory kept, and the device reported failed */
            x->St.Stage = MSIMON_STAGE_CONTROLLER;
            x->St.HcError = st;
            x->St.HcDetail = x->Hc.Detail;
            md_fail(x);
            return FALSE;
        }
    }
    if (md_disconnect(x, 0, FALSE)) {
        md_teardown(x, MD_STOP, 0, MSIMON_STOP_PNP);
        return TRUE;
    }
    st = MsgIrqReArm(x->Info);
    md_log("query-stop refused: MsgIrqReArm", st);
    if (st == MSGIRQ_STATUS_OK && MsxSetup(&x->Hc) == MSX_OK && MsxRun(&x->Hc) == MSX_OK) {
        md_access(x, TRUE);
        MsxUnmask(&x->Hc);
        x->St.Stage = MSIMON_STAGE_RUNNING;
    } else {
        (void)MsxStop(&x->Hc);
        x->St.Stage = MSIMON_STAGE_CONTROLLER;
        x->St.HcError = x->Hc.Error ? x->Hc.Error : MSX_HOST_ERROR;
        md_fail(x);
    }
    return FALSE;
}

static void md_connect_and_run(PMD_EXT x)
{
    MSGIRQ_CONNECT_PARAMS p;
    MSGIRQ_CAPABILITIES caps;
    ULONG s;

    /* the library's own answer is shown: a PIC-mode HAL initialises and
       then refuses the connect with HAL_UNSUPPORTED */
    if (g_init != MSGIRQ_STATUS_OK) {
        x->St.Stage = MSIMON_STAGE_LIBRARY;
        x->St.LibStatus = g_init;
        return;
    }
    x->St.NoLine = x->HaveLine ? 0 : 1;
    x->St.Source = MSIMON_SRC_LINE;
    md_params(x, &p, x->HaveLine && x->St.PinPrivate == 1 ? MSGIRQ_CONNECT_FLAG_PIN_PRIVATE : 0);
    RtlZeroMemory(&caps, sizeof(caps));
    s = MsgIrqQuery(&p, &caps);
    md_log("MsgIrqQuery", s);
    x->St.CapFlags = caps.Flags;
    x->St.MsiMessages = caps.MsiMessages;
    x->St.MsixMessages = caps.MsixMessages;
    if (s != MSGIRQ_STATUS_OK) {
        x->St.Stage = MSIMON_STAGE_QUERY;
        x->St.LibStatus = s;
        return;
    }
    /* Try a private own line before making a claim. The monitor reports
       the explicit claim's diagnostics when it needs the second route. */
    s = MSGIRQ_STATUS_NO_VECTORS;
    if (x->HaveLine) {
        p.MessageBased.Flags |= MSGIRQ_CONNECT_FLAG_NO_ISA;
        s = MsgIrqConnect(&p, &x->Info);
    }
    if (x->Info == NULL && MsgIrqpTryIsa(0, s)) {
        /* A free, exclusive IRQ from the ISA pool. */
        MSGIRQ_ISA_PARAMS o;
        MSGIRQ_ISA_RESULT r;
        ULONG k;

        RtlZeroMemory(&o, sizeof(o));
        o.Size = sizeof(o);
        o.DriverObject = g_driver;
        o.Pools = MSGIRQ_POOL_ISA;
        RtlZeroMemory(&r, sizeof(r));
        r.Size = sizeof(r);
        md_log(x->HaveLine ? "own line refused: claiming an ISA IRQ" :
                             "no line from the firmware: claiming an ISA IRQ", 0);
        s = MsgIrqIsaClaim(&p, &o, &r);
        md_log("MsgIrqIsaClaim", s);
        md_log("claimed IRQ", r.Irq);
        md_log("the FADT's SCI", r.Sci);
        for (k = 0; k < 16; k++)
            md_log("ISA IRQ (high word) and its reason (record 05)", (k << 16) | r.Reason[k]);
        x->St.ClaimStatus = s;
        x->St.ClaimIrq = r.Irq;
        if (s == MSGIRQ_STATUS_CLAIM_KEPT)
            g_driver->DriverUnload = NULL;      /* the library keeps a claim of this image's */
        if (s != MSGIRQ_STATUS_OK) {
            x->St.Stage = MSIMON_STAGE_CONNECT;
            x->St.LibStatus = s;
            return;
        }
        x->Claimed = TRUE;
        x->St.Source = MSIMON_SRC_CLAIM;
        md_params(x, &p, MSGIRQ_CONNECT_FLAG_ISA_LINE);
        s = MsgIrqConnect(&p, &x->Info);
    }
    md_log("MsgIrqConnect", s);
    if (s != MSGIRQ_STATUS_OK) {
        x->St.Stage = MSIMON_STAGE_CONNECT;
        x->St.LibStatus = s;
        md_disconnect(x, 0, TRUE);      /* a CONFIG_ACCESS that kept a live connection */
        return;
    }
    x->St.MessageCount = x->Info->MessageCount;
    x->St.Vector = x->Info->MessageInfo[0].Vector;
    x->St.MessageAddress = x->Info->MessageInfo[0].MessageAddress;
    x->St.MessageData = x->Info->MessageInfo[0].MessageData;
    md_log("vector", x->St.Vector);
    md_log("message address", x->St.MessageAddress);
    md_log("message data", x->St.MessageData);
    if (p.MessageBased.MessageType == MSGIRQ_MESSAGE_MSIX ||
        (p.MessageBased.MessageType == MSGIRQ_MESSAGE_ANY && !(caps.Flags & MSGIRQ_CAP_MSI)))
        x->St.MessageType = MSIMON_MSG_MSIX;
    else
        x->St.MessageType = MSIMON_MSG_MSI;
    /* run with every cause masked, then open the ISR, then unmask */
    s = MsxRun(&x->Hc);
    md_log("controller run", s);
    if (s != MSX_OK) {
        x->St.Stage = MSIMON_STAGE_CONTROLLER;
        x->St.HcError = s;
        x->St.HcDetail = x->Hc.Detail;
        return;                         /* md_bringup's failure path stops and disconnects */
    }
    md_access(x, TRUE);
    MsxUnmask(&x->Hc);
    x->St.Stage = MSIMON_STAGE_RUNNING;
    x->WasWaiting = x->Stuck = FALSE;
    x->LastInterrupts = x->LastLogged = 0;
    md_timer_start(x);
    md_log("running", 0);
}

/* The controller from the kept resources: at start, and at a cancel-stop
   after a query-stop that released it. The caller holds Lock. FALSE when
   the start must fail (IN_USE, CONFIG_ACCESS: the integration guide). */
static BOOLEAN md_bringup(PMD_EXT x)
{
    DEVICE_DESCRIPTION dd;
    ULONG i, n, cmd;

    RtlZeroMemory(&x->St, sizeof(x->St));
    x->St.Size = sizeof(x->St);
    x->St.Version = MSIMON_VERSION;
    x->St.Library = MSIMON_LIB_MSI4NT;
    x->St.LibMode = g_mode;
    x->St.Stage = MSIMON_STAGE_CONTROLLER;
    x->St.PinPrivate = md_reg_dword(x, L"PinPrivate", 0);
    x->Released = FALSE;
    x->Contained = FALSE;
    x->RestorePending = FALSE;
    if (!x->HaveRes) {
        x->St.HcError = MSX_NO_BAR;
        return TRUE;
    }
    x->St.Bus = x->Bus; x->St.Dev = x->Dev; x->St.Func = x->Func;
    i = md_cfg_read(x, 0);
    x->St.VendorId = i & 0xFFFF;
    x->St.DeviceId = i >> 16;
    x->St.ClassCode = md_cfg_read(x, 8) >> 8;
    if (x->St.ClassCode != 0x0C0330UL) {
        x->St.HcError = MSX_NOT_XHCI;
        x->St.HcDetail = x->St.ClassCode;
        return TRUE;
    }
    /* Memory Space Enable now; Bus Master Enable once the controller is
       halted and reset; both put back at the end */
    cmd = md_cfg_read(x, 4);
    x->CmdFound = cmd & 0xFFFF;
    x->RestorePending = TRUE;
    if ((cmd & 2) == 0)
        md_cfg_write16(x, 4, (cmd & 0xFFFF) | 2);
    RtlZeroMemory(&x->Hc, sizeof(x->Hc));
    x->RegsLen = x->RegsFull > 0x100000 ? 0x100000 : x->RegsFull;
    x->Regs = MmMapIoSpace(x->RegsPa, x->RegsLen, MmNonCached);
    if (x->Regs == 0) {
        x->St.HcError = MSX_MAP;
        md_restore_command(x);
        return TRUE;
    }
    RtlZeroMemory(&dd, sizeof(dd));
    dd.Version = DEVICE_DESCRIPTION_VERSION;
    dd.Master = TRUE;
    dd.ScatterGather = TRUE;
    dd.Dma32BitAddresses = TRUE;
    dd.InterfaceType = PCIBus;
    dd.MaximumLength = 0x10000;
    n = 0;
    x->Dma = IoGetDmaAdapter(x->Pdo, &dd, &n);
    x->Hc.Ops.Context = x;
    x->Hc.Ops.Alloc = md_alloc;
    x->Hc.Ops.Free = md_free;
    x->Hc.Ops.Sleep = md_sleep;
    i = MsxProbe(&x->Hc, (volatile unsigned char *)x->Regs, x->RegsLen);
    if (i == MSX_OK)
        i = MsxTakeAndReset(&x->Hc);
    if (i == MSX_OK) {
        cmd = md_cfg_read(x, 4);
        if ((cmd & 4) == 0)
            md_cfg_write16(x, 4, (cmd & 0xFFFF) | 4);
        i = x->Dma ? MsxSetup(&x->Hc) : MSX_NO_MEMORY;
    }
    x->St.HciVersion = x->Hc.HciVersion;
    x->St.MaxPorts = x->Hc.MaxPorts;
    x->St.Scratchpads = x->Hc.Scratchpads;
    md_log("controller setup", i);
    if (i == MSX_OK)
        md_connect_and_run(x);
    else {
        x->St.HcError = i;
        x->St.HcDetail = x->Hc.Detail;
    }
    if (x->St.Stage == MSIMON_STAGE_RUNNING)
        return TRUE;
    /* not running: a controller the demo owns is halted and reset, the
       connection ended, the registers unmapped, the command register put
       back */
    md_teardown(x, MD_STOP, 0, MSIMON_STOP_NONE);
    /* IN_USE and CONFIG_ACCESS (the integration guide), and a claim kept or
       braked (record 05, section 2.5) fail the start */
    return !(x->St.Stage == MSIMON_STAGE_CONNECT &&
             (x->St.LibStatus == MSGIRQ_STATUS_IN_USE || x->St.LibStatus == MSGIRQ_STATUS_CONFIG_ACCESS ||
              x->St.LibStatus == MSGIRQ_STATUS_CLAIM_KEPT || x->St.LibStatus == MSGIRQ_STATUS_BRAKED));
}

/* IRP_MN_START_DEVICE, after the lower drivers: the memory resource that
   is BAR0 and the line, kept for a cancel-stop. */
static NTSTATUS md_start(PMD_EXT x, PIRP irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    PCM_RESOURCE_LIST tl = sp->Parameters.StartDevice.AllocatedResourcesTranslated;
    PCM_RESOURCE_LIST rl = sp->Parameters.StartDevice.AllocatedResources;
    ULONG i, n, bus = 0, addr = 0, len, bar0;

    x->HaveRes = FALSE;
    x->HaveLine = FALSE;
    RtlZeroMemory(&x->Line, sizeof(x->Line));
    x->Failed = FALSE;
    if (NT_SUCCESS(IoGetDeviceProperty(x->Pdo, DevicePropertyBusNumber, sizeof(bus), &bus, &len)) &&
        NT_SUCCESS(IoGetDeviceProperty(x->Pdo, DevicePropertyAddress, sizeof(addr), &addr, &len))) {
        x->Bus = bus;
        x->Dev = (addr >> 16) & 0xFFFF;
        x->Func = addr & 0xFFFF;
    }
    bar0 = md_cfg_read(x, 0x10) & ~0xFUL;
    if (tl && rl && tl->Count && rl->Count) {
        n = rl->List[0].PartialResourceList.Count;
        if (tl->List[0].PartialResourceList.Count < n)
            n = tl->List[0].PartialResourceList.Count;
        for (i = 0; i < n; i++) {
            PCM_PARTIAL_RESOURCE_DESCRIPTOR r = &rl->List[0].PartialResourceList.PartialDescriptors[i];
            PCM_PARTIAL_RESOURCE_DESCRIPTOR t = &tl->List[0].PartialResourceList.PartialDescriptors[i];
            if (r->Type == CmResourceTypeMemory && t->Type == CmResourceTypeMemory && !x->HaveRes &&
                r->u.Memory.Start.HighPart == 0 && r->u.Memory.Start.LowPart == bar0) {
                x->RegsPa = t->u.Memory.Start;
                x->RegsFull = t->u.Memory.Length;
                x->HaveRes = TRUE;
            }
            if (t->Type == CmResourceTypeInterrupt && !x->HaveLine &&
                !(t->Flags & 0x0002 /* CM_RESOURCE_INTERRUPT_MESSAGE: Vista's */)) {
                x->Line.Vector = t->u.Interrupt.Vector;
                x->Line.Irql = (KIRQL)t->u.Interrupt.Level;
                x->Line.Affinity = t->u.Interrupt.Affinity;
                x->Line.Mode = (t->Flags & CM_RESOURCE_INTERRUPT_LATCHED) ? Latched : LevelSensitive;
                x->Line.ShareDisposition = t->ShareDisposition;
                x->HaveLine = TRUE;
            }
        }
    }
    md_log("BAR0 found", x->HaveRes);
    md_log("line found", x->HaveLine);
    return md_bringup(x) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

/* ---- Dispatch --------------------------------------------------------------- */

static NTSTATUS md_done(PDEVICE_OBJECT d, PIRP irp, PVOID ev)
{
    (void)d; (void)irp;
    KeSetEvent((PKEVENT)ev, 0, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS md_forward_wait(PMD_EXT x, PIRP irp)
{
    KEVENT ev;
    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(irp);
    IoSetCompletionRoutine(irp, md_done, &ev, TRUE, TRUE, TRUE);
    if (IoCallDriver(x->Lower, irp) == STATUS_PENDING)
        KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
    return irp->IoStatus.Status;
}

static void md_lock(PMD_EXT x)
{
    KeWaitForSingleObject(&x->Lock, Executive, KernelMode, FALSE, NULL);
}

static void md_unlock(PMD_EXT x)
{
    KeSetEvent(&x->Lock, 0, FALSE);
}

/* The removal rundown, for the program's requests and the power IRPs
   still in this driver: each counts itself in and out; removal takes the
   bias away and waits for zero before the device object goes. */
static BOOLEAN md_enter(PMD_EXT x)
{
    InterlockedIncrement(&x->Busy);
    if (x->Removed) {
        if (InterlockedDecrement(&x->Busy) == 0)
            KeSetEvent(&x->Idle, 0, FALSE);
        return FALSE;
    }
    return TRUE;
}

static void md_leave(PMD_EXT x)
{
    if (InterlockedDecrement(&x->Busy) == 0)
        KeSetEvent(&x->Idle, 0, FALSE);
}

static void md_link_name(PMD_EXT x, BOOLEAN global, WCHAR *b)
{
    static const WCHAR g[] = L"\\DosDevices\\Global\\MSIMON0";
    static const WCHAR l[] = L"\\DosDevices\\MSIMON0";
    const WCHAR *s = global ? g : l;
    int i;
    for (i = 0; s[i]; i++)
        b[i] = s[i];
    b[i] = 0;
    b[i - 1] = (WCHAR)(L'0' + x->Index);
}

static void md_unlink(PMD_EXT x)
{
    WCHAR b[40];
    UNICODE_STRING s;
    if (!x->Linked)
        return;
    md_link_name(x, x->LinkGlobal, b);
    RtlInitUnicodeString(&s, b);
    IoDeleteSymbolicLink(&s);
    x->Linked = FALSE;
}

/* IRP_MN_FILTER_RESOURCE_REQUIREMENTS, after the lower drivers (the bench
   driver's, src/samples/msgtest/msgtest.c, as xHCI98 does): on XP and XP
   x64 the configuration given stays first and a copy of it without its
   interrupt follows, so that a controller the firmware routes no
   interrupt for still starts (else Code 12); with NoLineTest 1 the copy
   alone. Only the one shape XP's PCI driver gives is rewritten: one
   alternative list, no ConfigData, no list opening on an alternative, no
   run that mixes an interrupt with another type, at least one interrupt
   and one other descriptor. Windows 2000, and every other shape: passed
   on unchanged. */
static BOOLEAN md_io_shape(PIO_RESOURCE_REQUIREMENTS_LIST L, ULONG *dropped)
{
    PIO_RESOURCE_LIST r;
    PIO_RESOURCE_DESCRIPTOR d;
    ULONG k;
    BOOLEAN runIntr = FALSE, runOther = FALSE;

    *dropped = 0;
    if (L->AlternativeLists != 1 ||
        L->ListSize < FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List) + FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors))
        return FALSE;
    r = &L->List[0];
    if (r->Count == 0 || r->Count > 256 ||
        L->ListSize < FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List) + FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) +
                      r->Count * sizeof(IO_RESOURCE_DESCRIPTOR))
        return FALSE;
    for (k = 0; k < r->Count; k++) {
        d = &r->Descriptors[k];
        if ((d->Option & IO_RESOURCE_ALTERNATIVE) == 0) {
            runIntr = FALSE;
            runOther = FALSE;
        } else if (k == 0) {
            return FALSE;
        }
        if (d->Type == CmResourceTypeConfigData)
            return FALSE;
        if (d->Type == CmResourceTypeInterrupt) {
            if (d->Flags & 0x0002)              /* CM_RESOURCE_INTERRUPT_MESSAGE: not NT 5's */
                return FALSE;
            runIntr = TRUE;
            (*dropped)++;
        } else {
            runOther = TRUE;
        }
        if (runIntr && runOther)
            return FALSE;
    }
    return (BOOLEAN)(*dropped != 0 && *dropped < r->Count);
}

static NTSTATUS md_filter(PMD_EXT x, PIRP irp)
{
    PIO_RESOURCE_REQUIREMENTS_LIST L, N = NULL;
    PIO_RESOURCE_LIST r, w;
    NTSTATUS st;
    ULONG major = 0, minor = 0, dropped, first, size, k;
    BOOLEAN alone;

    st = md_forward_wait(x, irp);
    L = (PIO_RESOURCE_REQUIREMENTS_LIST)irp->IoStatus.Information;
    (void)PsGetVersion(&major, &minor, NULL, NULL);
    if (major != 5 || minor == 0 || (!NT_SUCCESS(st) && st != STATUS_NOT_SUPPORTED) || L == NULL ||
        !md_io_shape(L, &dropped)) {
        md_log("resources passed on (NT minor, list given)", (minor << 16) | (L != NULL));
        irp->IoStatus.Status = st;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return st;
    }
    alone = (BOOLEAN)(md_reg_dword(x, L"NoLineTest", 0) == 1);
    r = &L->List[0];
    first = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List) + FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) +
            r->Count * sizeof(IO_RESOURCE_DESCRIPTOR);
    size = (alone ? FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List) : first) +
           FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) + (r->Count - dropped) * sizeof(IO_RESOURCE_DESCRIPTOR);
    N = (PIO_RESOURCE_REQUIREMENTS_LIST)ExAllocatePoolWithTag(PagedPool, size, MD_TAG);
    if (N == NULL) {
        md_log("resources passed on: no memory for the copy", size);
        irp->IoStatus.Status = st;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return st;
    }
    RtlZeroMemory(N, size);
    if (alone) {
        RtlCopyMemory(N, L, FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List));
        w = &N->List[0];
    } else {
        RtlCopyMemory(N, L, first);
        w = (PIO_RESOURCE_LIST)((PUCHAR)N + first);
    }
    w->Version = r->Version;
    w->Revision = r->Revision;
    w->Count = 0;
    for (k = 0; k < r->Count; k++)
        if (r->Descriptors[k].Type != CmResourceTypeInterrupt)
            w->Descriptors[w->Count++] = r->Descriptors[k];
    N->ListSize = size;
    N->AlternativeLists = alone ? 1 : 2;
    md_log(alone ? "resources: interrupt taken out (NoLineTest)"
                 : "resources: copy without the interrupt added", dropped);
    ExFreePool(L);
    irp->IoStatus.Information = (ULONG_PTR)N;
    irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS md_pnp(PDEVICE_OBJECT dev, PIRP irp)
{
    PMD_EXT x = (PMD_EXT)dev->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    NTSTATUS st;
    BOOLEAN ok;

    switch (sp->MinorFunction) {
    case IRP_MN_START_DEVICE:
        st = md_forward_wait(x, irp);
        if (NT_SUCCESS(st)) {
            md_lock(x);
            st = md_start(x, irp);
            md_unlock(x);
        }
        irp->IoStatus.Status = st;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return st;
    case IRP_MN_FILTER_RESOURCE_REQUIREMENTS:
        return md_filter(x, irp);
    case IRP_MN_QUERY_PNP_DEVICE_STATE:
        st = md_forward_wait(x, irp);
        if (x->Failed) {
            if (!NT_SUCCESS(st)) {
                st = STATUS_SUCCESS;
                irp->IoStatus.Information = 0;
            }
            irp->IoStatus.Information |= PNP_DEVICE_FAILED;
        }
        irp->IoStatus.Status = st;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return st;
    case IRP_MN_QUERY_STOP_DEVICE:
        md_lock(x);
        ok = md_query_stop(x);
        x->Released = ok;
        md_unlock(x);
        if (!ok) {
            irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
            IoCompleteRequest(irp, IO_NO_INCREMENT);
            return STATUS_UNSUCCESSFUL;
        }
        irp->IoStatus.Status = STATUS_SUCCESS;
        break;
    case IRP_MN_CANCEL_STOP_DEVICE:
        (void)md_forward_wait(x, irp);
        md_lock(x);
        if (x->Released) {
            /* as at start, with the same resources; delivery that was
               running and does not come back is reported */
            if (!md_bringup(x) || (x->WasRunning && x->St.Stage != MSIMON_STAGE_RUNNING))
                md_fail(x);
        }
        md_unlock(x);
        irp->IoStatus.Status = STATUS_SUCCESS;  /* a cancel always succeeds */
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return STATUS_SUCCESS;
    case IRP_MN_STOP_DEVICE:
        md_lock(x);
        md_teardown(x, MD_STOP, 0, MSIMON_STOP_PNP);
        x->HaveRes = FALSE;
        x->Released = FALSE;
        md_unlock(x);
        irp->IoStatus.Status = STATUS_SUCCESS;
        break;
    case IRP_MN_SURPRISE_REMOVAL:
        md_lock(x);
        md_teardown(x, MD_ABANDON, MSGIRQ_DISCONNECT_ABSENT_OK, MSIMON_STOP_PNP);
        x->HaveRes = FALSE;
        md_unlock(x);
        irp->IoStatus.Status = STATUS_SUCCESS;
        break;
    case IRP_MN_QUERY_REMOVE_DEVICE:
    case IRP_MN_CANCEL_REMOVE_DEVICE:
        irp->IoStatus.Status = STATUS_SUCCESS;
        break;
    case IRP_MN_REMOVE_DEVICE:
        /* no new request from here; the hardware released under the lock
           (a request already inside finds it stopped); the IRP passed
           down; then the wait for every request and power completion still
           holding a reference, before the device object goes */
        x->Removed = TRUE;
        md_unlink(x);
        md_lock(x);
        md_teardown(x, MD_FINAL, MSGIRQ_DISCONNECT_ABSENT_OK, MSIMON_STOP_PNP);
        x->HaveRes = FALSE;
        md_unlock(x);
        irp->IoStatus.Status = STATUS_SUCCESS;
        IoSkipCurrentIrpStackLocation(irp);
        st = IoCallDriver(x->Lower, irp);
        if (InterlockedDecrement(&x->Busy) != 0)     /* the bias taken in md_add */
            KeWaitForSingleObject(&x->Idle, Executive, KernelMode, FALSE, NULL);
        if (x->Work)
            IoFreeWorkItem(x->Work);
        if (x->LookWork)
            IoFreeWorkItem(x->LookWork);
        IoDetachDevice(x->Lower);
        IoDeleteDevice(dev);
        return st;
    default:
        break;
    }
    IoSkipCurrentIrpStackLocation(irp);
    return IoCallDriver(x->Lower, irp);
}

/* ---- Power: the device power policy owner's minimum ------------------------- */

static VOID md_dev_done(PDEVICE_OBJECT dev, UCHAR minor, POWER_STATE state, PVOID ctx, PIO_STATUS_BLOCK io)
{
    PIRP s = (PIRP)ctx;
    PMD_EXT x = (PMD_EXT)s->Tail.Overlay.DriverContext[0];      /* set by md_sys_done */
    (void)dev; (void)minor; (void)state; (void)io;
    PoStartNextPowerIrp(s);
    IoCompleteRequest(s, IO_NO_INCREMENT);
    md_leave(x);
}

/* The system set-power IRP, once the lower drivers have it: a device
   set-power to D0 for the working state, else D3 (msgtest's pattern). */
static NTSTATUS md_sys_done(PDEVICE_OBJECT dev, PIRP irp, PVOID ctx)
{
    PMD_EXT x = (PMD_EXT)ctx;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    POWER_STATE ps;

    (void)dev;
    if (!NT_SUCCESS(irp->IoStatus.Status)) {
        PoStartNextPowerIrp(irp);
        md_leave(x);
        return STATUS_SUCCESS;
    }
    irp->Tail.Overlay.DriverContext[0] = x;     /* the IRP is this driver's until md_dev_done */
    ps.DeviceState = sp->Parameters.Power.State.SystemState == PowerSystemWorking ? PowerDeviceD0 : PowerDeviceD3;
    if (!NT_SUCCESS(PoRequestPowerIrp(x->Pdo, IRP_MN_SET_POWER, ps, md_dev_done, irp, NULL))) {
        PoStartNextPowerIrp(irp);
        md_leave(x);
        return STATUS_SUCCESS;
    }
    return STATUS_MORE_PROCESSING_REQUIRED;     /* md_dev_done completes it */
}

/* A device power-down: the controller stopped first, at PASSIVE_LEVEL,
   then the IRP passed on (the demo does not resume the controller). */
static NTSTATUS md_power_down(PMD_EXT x, PIRP irp)
{
    NTSTATUS st;

    md_lock(x);
    md_teardown(x, x->LastSystem >= PowerSystemShutdown ? MD_FINAL : MD_STOP, 0,
                x->LastSystem >= PowerSystemShutdown ? MSIMON_STOP_SHUTDOWN : MSIMON_STOP_STANDBY);
    md_unlock(x);
    PoStartNextPowerIrp(irp);
    IoSkipCurrentIrpStackLocation(irp);
    st = PoCallDriver(x->Lower, irp);
    md_leave(x);
    return st;
}

static VOID md_power_work(PDEVICE_OBJECT dev, PVOID ctx)
{
    PMD_EXT x = (PMD_EXT)dev->DeviceExtension;
    (void)md_power_down(x, (PIRP)ctx);
}

/* DO_POWER_PAGABLE is set, so power IRPs normally arrive at PASSIVE_LEVEL;
   one that does not is pended and finished from a work item. */
static NTSTATUS md_power(PDEVICE_OBJECT dev, PIRP irp)
{
    PMD_EXT x = (PMD_EXT)dev->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);

    if (!md_enter(x)) {
        PoStartNextPowerIrp(irp);
        irp->IoStatus.Status = STATUS_DELETE_PENDING;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return STATUS_DELETE_PENDING;
    }
    if (sp->MinorFunction == IRP_MN_SET_POWER && sp->Parameters.Power.Type == SystemPowerState) {
        x->LastSystem = sp->Parameters.Power.State.SystemState;
        IoMarkIrpPending(irp);
        IoCopyCurrentIrpStackLocationToNext(irp);
        IoSetCompletionRoutine(irp, md_sys_done, x, TRUE, TRUE, TRUE);
        (void)PoCallDriver(x->Lower, irp);
        return STATUS_PENDING;                  /* md_leave in its completion */
    }
    if (sp->MinorFunction == IRP_MN_SET_POWER && sp->Parameters.Power.Type == DevicePowerState &&
        sp->Parameters.Power.State.DeviceState > PowerDeviceD0) {
        if (KeGetCurrentIrql() == PASSIVE_LEVEL)
            return md_power_down(x, irp);
        IoMarkIrpPending(irp);
        IoQueueWorkItem(x->Work, md_power_work, DelayedWorkQueue, irp);
        return STATUS_PENDING;
    }
    PoStartNextPowerIrp(irp);
    IoSkipCurrentIrpStackLocation(irp);
    {
        NTSTATUS st = PoCallDriver(x->Lower, irp);
        md_leave(x);
        return st;
    }
}

/* At each query of the program (four a second while it runs), with Lock
   held: an event the controller wrote that the ISR has not taken, found
   at two looks in a row with no interrupt between them, is a message that
   did not arrive (counted once per such episode, and logged); a log line
   whenever the interrupt count moved; the claimed IRQ's own entries. */
/* The event ring's state and the interrupt count together, with the ISR
   excluded (it moves the ring index through a value past the ring before
   it wraps it). */
static BOOLEAN md_peek(PVOID ctx)
{
    PMD_EXT x = (PMD_EXT)ctx;
    x->PeekWaiting = MsxEventWaiting(&x->Hc);
    x->PeekInterrupts = x->Hc.Interrupts;
    return TRUE;
}

static void md_teardown(PMD_EXT x, int how, ULONG flags, ULONG why);

/* The look, with Lock held, at PASSIVE_LEVEL: the driver's own, from its
   timer, whatever the program does and whatever the controller's stage. */
static void md_look(PMD_EXT x)
{
    int w;
    ULONG n;
    MSGIRQ_ISA_STATE is;

    if (!x->Info || !x->Info->MessageInfo[0].InterruptObject)
        return;
    if (x->St.Stage == MSIMON_STAGE_RUNNING && MsxCheck(&x->Hc) != MSX_OK) {
        md_access(x, FALSE);
        x->St.Stage = MSIMON_STAGE_CONTROLLER;
        x->St.HcError = x->Hc.Error;
        x->St.HcDetail = x->Hc.Detail;
        md_log("the controller stopped working", x->Hc.Error);
    }
    KeSynchronizeExecution(x->Info->MessageInfo[0].InterruptObject, md_peek, x);
    w = x->PeekWaiting;
    n = x->PeekInterrupts;

    if (w && x->WasWaiting && n == x->LastInterrupts) {
        if (!x->Stuck) {
            x->Stuck = TRUE;
            x->St.Lost++;
            md_log("LOST: event waiting, no interrupt; interrupts", n);
            md_log("LOST: No Ops sent", x->Hc.Fired);
            md_log("LOST: completions taken", x->Hc.Commands);
        }
    } else if (x->Stuck && n != x->LastInterrupts) {
        x->Stuck = FALSE;
        md_log("an interrupt came again; interrupts", n);
    }
    x->WasWaiting = (BOOLEAN)w;
    x->LastInterrupts = n;
    if (n != x->LastLogged) {
        md_log("interrupts", n);
        md_log("No Ops sent, completed (high, low word)", (x->Hc.Fired << 16) | (x->Hc.Commands & 0xFFFF));
        x->LastLogged = n;
    }
    if (x->Claimed && x->Info) {
        RtlZeroMemory(&is, sizeof(is));
        is.Size = sizeof(is);
        if (MsgIrqIsaQuery(x->Info, &is) == MSGIRQ_STATUS_OK) {
            x->St.ClaimEntries = is.MemberEntries;
            x->St.ClaimStray = is.MemberStray;
            if (is.Braked) {
                /* record 05, sections 2.7 and 2.5: the trampoline no longer
                   calls the ISR, and nothing else stops the input: the
                   controller stopped, the connection ended and the claim
                   released, here, in a system thread */
                md_log("BRAKED: the claimed IRQ fired without the controller; stray", is.Stray);
                md_teardown(x, MD_STOP, 0, MSIMON_STOP_NONE);
                x->St.Stage = MSIMON_STAGE_CONNECT;
                x->St.LibStatus = MSGIRQ_STATUS_BRAKED;
            }
        }
    }
}

static VOID md_look_work(PDEVICE_OBJECT dev, PVOID ctx)
{
    PMD_EXT x = (PMD_EXT)dev->DeviceExtension;
    (void)ctx;
    md_lock(x);
    if (x->TimerOn)                     /* not after the teardown that stopped the timer */
        md_look(x);
    md_unlock(x);
    InterlockedExchange(&x->LookQueued, 0);
    md_leave(x);
}

/* The timer's DPC: the look queued once at a time, with a removal
   reference that its work item gives back. */
static VOID md_look_dpc(PKDPC dpc, PVOID ctx, PVOID a1, PVOID a2)
{
    PMD_EXT x = (PMD_EXT)ctx;
    (void)dpc; (void)a1; (void)a2;
    if (InterlockedCompareExchange(&x->LookQueued, 1, 0) != 0)
        return;
    if (!md_enter(x)) {
        InterlockedExchange(&x->LookQueued, 0);
        return;
    }
    IoQueueWorkItem(x->LookWork, md_look_work, DelayedWorkQueue, NULL);
}

static NTSTATUS md_ioctl(PDEVICE_OBJECT dev, PIRP irp)
{
    PMD_EXT x = (PMD_EXT)dev->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    ULONG out = sp->Parameters.DeviceIoControl.OutputBufferLength;
    PVOID buf = irp->AssociatedIrp.SystemBuffer;
    NTSTATUS st = STATUS_SUCCESS;
    ULONG info = 0;

    if (!md_enter(x)) {
        irp->IoStatus.Status = STATUS_DELETE_PENDING;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return STATUS_DELETE_PENDING;
    }
    switch (sp->Parameters.DeviceIoControl.IoControlCode) {
    case IOCTL_MSIMON_QUERY:
        if (out < MSIMON_STATE_V1_SIZE || buf == 0) { st = STATUS_BUFFER_TOO_SMALL; break; }
        md_lock(x);                     /* the driver's own look keeps the stage and the counts */
        x->St.Interrupts = x->Hc.Interrupts;
        x->St.IsrCalls = x->IsrCalls;
        x->St.NotOurs = x->Hc.NotOurs;
        x->St.Commands = x->Hc.Commands;
        x->St.PortChanges = x->Hc.PortChanges;
        x->St.Others = x->Hc.Others;
        x->St.LastCause = x->Hc.LastCause;
        x->St.LastPort = x->Hc.LastPort;
        x->St.Fired = x->Hc.Fired;
        info = msimon_state_reply(&x->St, buf, out);    /* version 1's layout to a version 1 program */
        md_unlock(x);
        break;
    case IOCTL_MSIMON_FIRE:
        if (out < sizeof(ULONG) || buf == 0) { st = STATUS_BUFFER_TOO_SMALL; break; }
        md_lock(x);
        *(ULONG *)buf = x->St.Stage == MSIMON_STAGE_RUNNING && x->Accessible ?
                        MsxNoOp(&x->Hc) : MSIMON_FIRE_NOT_RUNNING;
        md_log("Fire: No Op (number, result)", (x->Hc.Fired << 16) | (*(ULONG *)buf & 0xFFFF));
        md_unlock(x);
        info = sizeof(ULONG);
        break;
    case IOCTL_MSIMON_LOG:
        if (out < sizeof(MSIMON_LOG) || buf == 0) { st = STATUS_BUFFER_TOO_SMALL; break; }
        md_log_copy((MSIMON_LOG *)buf);
        info = sizeof(MSIMON_LOG);
        break;
    default:
        st = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }
    irp->IoStatus.Status = st;
    irp->IoStatus.Information = info;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    md_leave(x);
    return st;
}

static NTSTATUS md_create_close(PDEVICE_OBJECT dev, PIRP irp)
{
    PMD_EXT x = (PMD_EXT)dev->DeviceExtension;
    NTSTATUS st = STATUS_SUCCESS;
    if (IoGetCurrentIrpStackLocation(irp)->MajorFunction == IRP_MJ_CREATE && x->Removed)
        st = STATUS_DELETE_PENDING;
    irp->IoStatus.Status = st;
    irp->IoStatus.Information = 0;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return st;
}

static NTSTATUS md_pass(PDEVICE_OBJECT dev, PIRP irp)
{
    PMD_EXT x = (PMD_EXT)dev->DeviceExtension;
    IoSkipCurrentIrpStackLocation(irp);
    return IoCallDriver(x->Lower, irp);
}

static NTSTATUS md_add(PDRIVER_OBJECT drv, PDEVICE_OBJECT pdo)
{
    PDEVICE_OBJECT dev = 0;
    PMD_EXT x;
    NTSTATUS st = STATUS_OBJECT_NAME_COLLISION;
    WCHAR nb[24] = L"\\Device\\MsiMon0";
    WCHAR lb[40];
    UNICODE_STRING name, link;
    ULONG i;

    for (i = 0; i < MSIMON_MAX_DEVICES; i++) {
        nb[14] = (WCHAR)(L'0' + i);
        RtlInitUnicodeString(&name, nb);
        st = IoCreateDevice(drv, sizeof(MD_EXT), &name, FILE_DEVICE_UNKNOWN, 0, FALSE, &dev);
        if (NT_SUCCESS(st))
            break;
    }
    if (!NT_SUCCESS(st))
        return st;
    x = (PMD_EXT)dev->DeviceExtension;
    RtlZeroMemory(x, sizeof(*x));
    x->Self = dev;
    x->Pdo = pdo;
    x->Index = i;
    x->St.Size = sizeof(x->St);
    x->St.Version = MSIMON_VERSION;
    x->St.Library = MSIMON_LIB_MSI4NT;
    x->LastSystem = PowerSystemWorking;
    KeInitializeEvent(&x->Lock, SynchronizationEvent, TRUE);
    KeInitializeEvent(&x->Idle, NotificationEvent, FALSE);
    x->Busy = 1;
    x->Work = IoAllocateWorkItem(dev);
    x->LookWork = IoAllocateWorkItem(dev);
    KeInitializeTimer(&x->LookTimer);
    KeInitializeDpc(&x->LookDpc, md_look_dpc, x);
    if (x->Work == 0 || x->LookWork == 0) {
        if (x->Work)
            IoFreeWorkItem(x->Work);
        if (x->LookWork)
            IoFreeWorkItem(x->LookWork);
        IoDeleteDevice(dev);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    x->Lower = IoAttachDeviceToDeviceStack(dev, pdo);
    if (x->Lower == 0) {
        IoFreeWorkItem(x->Work);
        IoFreeWorkItem(x->LookWork);
        IoDeleteDevice(dev);
        return STATUS_NO_SUCH_DEVICE;
    }
    /* \DosDevices\Global\ where the system has it (2000 and XP), so every
       session sees the link */
    md_link_name(x, TRUE, lb);
    RtlInitUnicodeString(&link, lb);
    x->Linked = NT_SUCCESS(IoCreateSymbolicLink(&link, &name));
    x->LinkGlobal = x->Linked;
    if (!x->Linked) {
        md_link_name(x, FALSE, lb);
        RtlInitUnicodeString(&link, lb);
        x->Linked = NT_SUCCESS(IoCreateSymbolicLink(&link, &name));
    }
    md_log("add device, link", (i << 8) | (x->LinkGlobal << 1) | x->Linked);
    dev->Flags |= DO_BUFFERED_IO | DO_POWER_PAGABLE;
    dev->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

/* Reached only when nothing is kept (DriverUnload is NULL otherwise) and
   every device is gone: the copy is ended, which on an APIC-mode HAL
   unmaps the local APIC page (design record 01, section 10). */
static VOID md_unload(PDRIVER_OBJECT drv)
{
    (void)drv;
    md_log("MsgIrqUninitialize", MsgIrqUninitialize());
}

NTSTATUS DriverEntry(PDRIVER_OBJECT drv, PUNICODE_STRING path)
{
    ULONG i;
    (void)path;
    g_driver = drv;
    g_init = MsgIrqInitializeForDriver(NULL, drv);
#if defined(MSI4NT_X86)
    if (!SnServices()) {
        (VOID)MsgIrqUninitialize();
        return STATUS_NOT_SUPPORTED;
    }
#endif
    {
        UNICODE_STRING n;
        RtlInitUnicodeString(&n, L"KeFlushQueuedDpcs");
        g_flushDpcs = (MD_FLUSH_DPCS)MmGetSystemRoutineAddress(&n);
    }
    g_mode = MsgIrqGetMode();
    md_log("MsgIrqInitialize", g_init);
    md_log("mode", g_mode);
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++)
        drv->MajorFunction[i] = md_pass;
    drv->MajorFunction[IRP_MJ_CREATE] = md_create_close;
    drv->MajorFunction[IRP_MJ_CLOSE] = md_create_close;
    drv->MajorFunction[IRP_MJ_DEVICE_CONTROL] = md_ioctl;
    drv->MajorFunction[IRP_MJ_PNP] = md_pnp;
    drv->MajorFunction[IRP_MJ_POWER] = md_power;
    drv->DriverExtension->AddDevice = md_add;
    drv->DriverUnload = md_unload;
    return STATUS_SUCCESS;
}
