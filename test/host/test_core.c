/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * test_core.c - host tests for msi4nt.h's pure core (Part A): the
 * capability walk, the MSI and MSI-X arm, re-arm and disarm sequences of
 * design record 04, the command register handling, the small decisions of
 * design record 01 (the pin rule, the vector-range probe, the target CPU,
 * the xAPIC test, the message encoding, the disconnect flags and the
 * absence proof), and the ISA claim's pure decisions of design record 05
 * (the brake's counting and threshold, the candidate list, the MADT and
 * ELCR readings, the order of the reasons), and the second pool's of its
 * section 2.9 (the call's pools, range and candidates, the MADT's I/O
 * APIC entries, what names an input above 23, the upper claim's loop run
 * against a fake machine, and the order of the sources in one call), and
 * the system class of a WDM build with its kernel-version floor (design
 * record 03, section 4). They run the header's own functions against a simulated PCI function.
 *
 * Built and run by test/host/run.cmd with any C compiler for the host.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>

/* The few DDK types the header's declarations and pure core use. */
typedef unsigned long ULONG;
typedef unsigned short USHORT;
typedef unsigned char UCHAR;
typedef long LONG;
typedef unsigned char BOOLEAN;
typedef unsigned char KIRQL;
typedef void VOID;
typedef void *PVOID;
typedef size_t ULONG_PTR;
typedef ULONG_PTR KAFFINITY;
typedef void *PKINTERRUPT;
typedef struct { signed char StackSize; } HOST_DEVICE, *PDEVICE_OBJECT;
typedef void *PDRIVER_OBJECT;
typedef ULONG *PKSPIN_LOCK;
typedef const unsigned short *PCWSTR;
typedef unsigned short WCHAR;
typedef struct { USHORT Length; USHORT MaximumLength; unsigned short *Buffer; } UNICODE_STRING;
typedef enum { LevelSensitive, Latched } KINTERRUPT_MODE;
#define TRUE 1
#define FALSE 0
#define FIELD_OFFSET(t, f) ((LONG)(size_t)&(((t *)0)->f))
#if !defined(_M_IX86) && !defined(_X86_) && !defined(_M_AMD64)
#define _X86_ 1
#endif
#ifndef __stdcall
#if !defined(_MSC_VER)
#define __stdcall
#endif
#endif

static int failures;
static int checks;

#define CHECK(cond) do { checks++; if (!(cond)) { failures++; \
    printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

/* Model the allocation, dispatch and completion of a PnP config IRP. */
typedef LONG NTSTATUS;
typedef struct { NTSTATUS Status; ULONG_PTR Information; } IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;
typedef int KEVENT, *PKEVENT;
typedef struct {
    UCHAR MajorFunction, MinorFunction;
    struct { struct { ULONG WhichSpace; PVOID Buffer; ULONG Offset, Length; } ReadWriteConfig; } Parameters;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct _HOST_IRP {
    IO_STATUS_BLOCK IoStatus;
    IO_STACK_LOCATION Stack;
    NTSTATUS (__stdcall *Complete)(PDEVICE_OBJECT, struct _HOST_IRP *, PVOID);
    PKEVENT Event;
} *PIRP;
#define NTAPI __stdcall
#define UNREFERENCED_PARAMETER(x) (void)(x)
#define IRP_MJ_PNP 0x1b
#define IRP_MN_READ_CONFIG 0x0f
#define IRP_MN_WRITE_CONFIG 0x10
#define PCI_WHICHSPACE_CONFIG 0
#define STATUS_NOT_SUPPORTED ((NTSTATUS)-1)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)-2)
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)-3)
#define STATUS_DEVICE_NOT_READY ((NTSTATUS)-4)
#define STATUS_PENDING ((NTSTATUS)1)
#define IO_NO_INCREMENT 0
#define NotificationEvent 0
#define SynchronizationEvent 1
#define Executive 0
#define KernelMode 0
#define IoGetNextIrpStackLocation(irp) (&(irp)->Stack)
#define IoSetCompletionRoutine(irp, fn, ctx, ok, error, cancel) do { \
    CHECK((ok) && (error) && (cancel)); (irp)->Complete = (fn); (irp)->Event = (ctx); \
} while (0)

enum { PnpInline, PnpPending, PnpEarlyCompletion, PnpDispatchMismatch,
       PnpDeviceNotReady, PnpUnsupported, PnpNoMemory };
static struct _HOST_IRP PnpIrp;
static int PnpMode, PnpWaits, PnpFrees, PnpRefs;
static HOST_DEVICE PnpTop = { 3 };

static PIRP IoAllocateIrp(signed char StackSize, BOOLEAN ChargeQuota)
{
    CHECK(PnpRefs == 1 && StackSize == PnpTop.StackSize && !ChargeQuota);
    memset(&PnpIrp, 0, sizeof(PnpIrp));
    PnpIrp.IoStatus.Information = 99;
    return PnpMode == PnpNoMemory ? NULL : &PnpIrp;
}

static void KeInitializeEvent(PKEVENT Event, int Type, BOOLEAN State)
{
    CHECK((Type == NotificationEvent && !State) || (Type == SynchronizationEvent && State));
    *Event = State;
}

static LONG KeSetEvent(PKEVENT Event, int Increment, BOOLEAN Wait)
{
    CHECK(!*Event && Increment == IO_NO_INCREMENT && !Wait);
    *Event = 1;
    return 0;
}

static void HostPnpComplete(void)
{
    if (PnpMode == PnpDeviceNotReady) {
        PnpIrp.IoStatus.Status = STATUS_DEVICE_NOT_READY;
    } else if (PnpMode != PnpUnsupported) {
        PnpIrp.IoStatus.Status = 0;
        PnpIrp.IoStatus.Information = PnpMode == PnpPending ? 2 : 4;
    }
    CHECK(PnpIrp.Complete(&PnpTop, &PnpIrp, PnpIrp.Event) == STATUS_MORE_PROCESSING_REQUIRED);
}

static NTSTATUS IoCallDriver(PDEVICE_OBJECT Target, PIRP Irp)
{
    PIO_STACK_LOCATION sp = &Irp->Stack;

    CHECK(Target == &PnpTop && Irp == &PnpIrp && !*Irp->Event);
    CHECK(Irp->IoStatus.Status == STATUS_NOT_SUPPORTED && Irp->IoStatus.Information == 0);
    CHECK(sp->MajorFunction == IRP_MJ_PNP &&
          sp->MinorFunction == (PnpMode == PnpPending ? IRP_MN_WRITE_CONFIG : IRP_MN_READ_CONFIG));
    CHECK(sp->Parameters.ReadWriteConfig.WhichSpace == PCI_WHICHSPACE_CONFIG &&
          sp->Parameters.ReadWriteConfig.Offset == 8 &&
          sp->Parameters.ReadWriteConfig.Length == 4 &&
          sp->Parameters.ReadWriteConfig.Buffer != NULL);
    if (PnpMode == PnpPending)
        return STATUS_PENDING;
    HostPnpComplete();
    if (PnpMode == PnpEarlyCompletion)
        return STATUS_PENDING;
    if (PnpMode == PnpDispatchMismatch)
        return STATUS_NOT_SUPPORTED;
    return Irp->IoStatus.Status;
}

static NTSTATUS KeWaitForSingleObject(PKEVENT Event, int Reason, int Mode, BOOLEAN Alertable, PVOID Timeout)
{
    CHECK(Event == PnpIrp.Event && Reason == Executive && Mode == KernelMode &&
          !Alertable && Timeout == NULL);
    CHECK(*Event == (PnpMode == PnpEarlyCompletion));
    if (!*Event)
        HostPnpComplete();
    PnpWaits++;
    return 0;
}

static void IoFreeIrp(PIRP Irp)
{
    CHECK(Irp == &PnpIrp && *Irp->Event && PnpRefs == 1);
    PnpFrees++;
    /* The caller must copy both fields before freeing. */
    Irp->IoStatus.Status = STATUS_MORE_PROCESSING_REQUIRED;
    Irp->IoStatus.Information = 0;
}

static PDEVICE_OBJECT IoGetAttachedDeviceReference(PDEVICE_OBJECT Pdo)
{
    CHECK(Pdo != &PnpTop);
    PnpRefs++;
    return &PnpTop;
}

static void ObDereferenceObject(PDEVICE_OBJECT Device)
{
    CHECK(Device == &PnpTop && PnpRefs == 1);
    PnpRefs--;
}

/* The header's device-memory accessor, counted (design record 04, section
 * 3): every table access of the arm and the disarm must be one of these. */
static unsigned long MmioReads, MmioWrites;
static ULONG HostMmioRead(volatile ULONG *r)
{
    MmioReads++;
    return *r;
}
static void HostMmioWrite(volatile ULONG *r, ULONG v)
{
    MmioWrites++;
    *r = v;
}
#define MSGIRQP_MMIO_READ(r) HostMmioRead(r)
#define MSGIRQP_MMIO_WRITE(r, v) HostMmioWrite((r), (v))

static ULONG Wdm110Calls;
static BOOLEAN Wdm110Available;

static BOOLEAN IoIsWdmVersionAvailable(UCHAR Major, UCHAR Minor)
{
    CHECK(Major == 1 && Minor == 0x10);
    Wdm110Calls++;
    return Wdm110Available;
}

#define MSI4NT_HOST_TEST
#include "msi4nt.h"

/* The state and kernel calls used by the real initialize and uninitialize
 * entry points. Hardware discovery and publication are outside this fixture. */
static struct {
    BOOLEAN Initialized, HaveHost, PubOn;
    ULONG Mode, NoneStatus, Quarantined, PubInitReason;
    PVOID List, IsaList, IsaMembers, ApicVa, Thread;
    PDRIVER_OBJECT IsaDriver;
    MSGIRQ_HOST Host;
    KEVENT Lock, PubLock;
    struct { ULONG Count, Inputs[8]; } HighSpent;
#if MSGIRQP_CLASS4
    BOOLEAN Class4, NoKernelHandle;
    PVOID CpuNumber;
#endif
} MsgIrqpG;

static KIRQL InitIrql;
static BOOLEAN InitOnOwnThread;
static ULONG InitLockCalls;
static PDRIVER_OBJECT InitOwnerAtLock, InitOwnerAtUnlock;

#define PASSIVE_LEVEL 0
#define KeGetCurrentIrql() InitIrql
#define MsgIrqpOnOwnThread() InitOnOwnThread
#define MsgIrqpPubInit() ((void)0)
#define MsgIrqpPubBegin() ((void)0)
#define MsgIrqpPubEnd() ((void)0)
#define MsgIrqpEv(event, where, mode, a, b, c, fast) ((void)(mode))
#define MsgIrqpEvRefused(where, call, status, kind, detail) ((void)0)
#define MSGIRQP_EV_EARLY(call, status) ((void)0)
#define MsgIrqpThreadEnd(thread) CHECK((thread) == NULL)
#define MmUnmapIoSpace(base, length) CHECK((base) == NULL)

static void MsgIrqpLock(void)
{
    CHECK(MsgIrqpG.Lock == 1);
    MsgIrqpG.Lock = 0;
    InitLockCalls++;
    InitOwnerAtLock = MsgIrqpG.IsaDriver;
}

static void MsgIrqpUnlock(void)
{
    CHECK(MsgIrqpG.Lock == 0);
    InitOwnerAtUnlock = MsgIrqpG.IsaDriver;
    MsgIrqpG.Lock = 1;
}

#define MSI4NT_IMPLEMENTATION
/* What "another CPU" does to Run between one entry's read and its
 * compare-exchange: 0 nothing, 1 a claimed entry's reset, 2 an unclaimed
 * entry's count. One shot. */
static int BrakeHookDo;
static int BrakeHookRan;
#define MSGIRQP_BRAKE_HOOK(b) BrakeHook((volatile long *)&(b)->Run)
static void BrakeHook(volatile long *Run)
{
    int what = BrakeHookDo;

    BrakeHookDo = 0;
    if (what == 1) {
        *Run = 0;
        BrakeHookRan++;
    } else if (what == 2) {
        *Run = *Run + 1;
        BrakeHookRan++;
    }
}
#include "msi4nt.h"

/* ------------------------------------------------------------------ */
/* A simulated function                                                */
/* ------------------------------------------------------------------ */

typedef struct {
    UCHAR cfg[256];
    UCHAR wmask[256];           /* writable bits per byte */
    ULONG table[64 * 4];        /* MSI-X table, up to 64 entries */
    int fail_read_at;           /* fail the Nth read (1-based), 0 = never */
    int fail_write_at;
    int apply_failed_write;     /* the failed write takes effect all the same */
    int reads, writes;
    int seq;                    /* one counter over reads and writes */
    struct { ULONG off, len, val; int seq; } log[256];
    int nlog;
    struct { ULONG off, len; int seq; } rlog[512];
    int nrlog;
} SIM;

static BOOLEAN SimRead(PVOID c, ULONG off, PVOID buf, ULONG len)
{
    SIM *s = (SIM *)c;

    s->reads++;
    if (s->fail_read_at && s->reads == s->fail_read_at) {
        return FALSE;
    }
    if (off + len > 256) {
        return FALSE;
    }
    memcpy(buf, &s->cfg[off], len);
    if (s->nrlog < 512) {
        s->rlog[s->nrlog].off = off;
        s->rlog[s->nrlog].len = len;
        s->rlog[s->nrlog].seq = ++s->seq;
        s->nrlog++;
    }
    return TRUE;
}

static BOOLEAN SimWrite(PVOID c, ULONG off, PVOID buf, ULONG len)
{
    SIM *s = (SIM *)c;
    const UCHAR *b = (const UCHAR *)buf;
    ULONG i;
    ULONG v = 0;

    s->writes++;
    if (s->fail_write_at && s->writes == s->fail_write_at && !s->apply_failed_write) {
        return FALSE;
    }
    if (off + len > 256) {
        return FALSE;
    }
    for (i = 0; i < len; i++) {
        s->cfg[off + i] = (UCHAR)((s->cfg[off + i] & ~s->wmask[off + i]) | (b[i] & s->wmask[off + i]));
        v |= (ULONG)b[i] << (8 * i);
    }
    if (s->fail_write_at && s->writes == s->fail_write_at) {
        return FALSE;
    }
    if (s->nlog < 256) {
        s->log[s->nlog].off = off;
        s->log[s->nlog].len = len;
        s->log[s->nlog].val = v;
        s->log[s->nlog].seq = ++s->seq;
        s->nlog++;
    }
    return TRUE;
}

static void Put16(SIM *s, ULONG off, USHORT v, USHORT wm)
{
    s->cfg[off] = (UCHAR)v;
    s->cfg[off + 1] = (UCHAR)(v >> 8);
    s->wmask[off] = (UCHAR)wm;
    s->wmask[off + 1] = (UCHAR)(wm >> 8);
}

static void Put32(SIM *s, ULONG off, ULONG v, ULONG wm)
{
    Put16(s, off, (USHORT)v, (USHORT)wm);
    Put16(s, off + 2, (USHORT)(v >> 16), (USHORT)(wm >> 16));
}

static USHORT Get16(SIM *s, ULONG off)
{
    return (USHORT)(s->cfg[off] | (s->cfg[off + 1] << 8));
}

static ULONG Get32(SIM *s, ULONG off)
{
    return Get16(s, off) | ((ULONG)Get16(s, off + 2) << 16);
}

/* A function with a power-management capability at 40h, MSI at 50h and
 * (optionally) MSI-X at 70h. msiCtl: the read-only Message Control bits. */
static void SimInit(SIM *s, USHORT msiCtl, int withMsix, int intd)
{
    memset(s, 0, sizeof(*s));
    Put16(s, 0x00, 0x1234, 0);
    Put16(s, 0x02, 0x11E8, 0);
    Put16(s, 0x04, 0x0002, (USHORT)(0x0007 | (intd ? 0x0400 : 0)));
    Put16(s, 0x06, 0x0010, 0);
    s->cfg[0x34] = 0x40;
    s->cfg[0x40] = 0x01;
    s->cfg[0x41] = 0x50;
    s->cfg[0x50] = 0x05;
    s->cfg[0x51] = (UCHAR)(withMsix ? 0x70 : 0x00);
    Put16(s, 0x52, msiCtl, 0x0071);
    Put32(s, 0x54, 0, 0xFFFFFFFC);
    Put32(s, 0x58, 0, 0xFFFFFFFF);
    Put32(s, 0x5C, 0, 0xFFFFFFFF);
    Put32(s, 0x60, 0, 0xFFFFFFFF);
    if (withMsix) {
        s->cfg[0x70] = 0x11;
        s->cfg[0x71] = 0x00;
        Put16(s, 0x72, 7, 0xC000);          /* 8 entries */
        Put32(s, 0x74, 0x2000, 0);          /* BIR 0, offset 2000h */
        Put32(s, 0x78, 0x3000, 0);
        Put32(s, 0x10, 0xFEB00000, 0);
        Put16(s, 0x04, 0x0002, (USHORT)(0x0007 | (intd ? 0x0400 : 0)));
    }
}

/* A removed function: every byte reads all ones, writes are ignored. */
static void SimRemove(SIM *s)
{
    memset(s->cfg, 0xFF, sizeof(s->cfg));
    memset(s->wmask, 0, sizeof(s->wmask));
}

static MSGIRQP_IO SimIo(SIM *s)
{
    MSGIRQP_IO io;

    io.Context = s;
    io.Read = SimRead;
    io.Write = SimWrite;
    return io;
}

/* ------------------------------------------------------------------ */


/* The index in the write log of the first write to [off, off+len). */
static int FirstWrite(SIM *s, ULONG off)
{
    int i;

    for (i = 0; i < s->nlog; i++) {
        if (s->log[i].off <= off && off < s->log[i].off + s->log[i].len) {
            return i;
        }
    }
    return -1;
}

static int WriteSetting(SIM *s, ULONG off, ULONG bit)
{
    int i;

    for (i = 0; i < s->nlog; i++) {
        if (s->log[i].off == off && (s->log[i].val & bit)) {
            return i;
        }
    }
    return -1;
}

static void TestWalk(void)
{
    SIM s;
    MSGIRQP_IO io;
    MSGIRQP_CAPS caps;
    MSGIRQ_CAPABILITIES pub;

    SimInit(&s, 0x0080 | 0x0004, 1, 1);      /* 64-bit, MMC = 4 messages */
    io = SimIo(&s);
    CHECK(MsgIrqpWalk(&io, &caps) == MSGIRQ_STATUS_OK);
    CHECK(caps.MsiOffset == 0x50 && caps.MsixOffset == 0x70);
    MsgIrqpCapsToPublic(&caps, &pub);
    CHECK(pub.MsiMessages == 4 && pub.MsixMessages == 8);
    CHECK(pub.Flags == (MSGIRQ_CAP_MSI | MSGIRQ_CAP_MSIX | MSGIRQ_CAP_64BIT));
    CHECK(MsgIrqpChoose(&caps, MSGIRQ_MESSAGE_ANY) == MSGIRQ_MESSAGE_MSI);
    CHECK(MsgIrqpChoose(&caps, MSGIRQ_MESSAGE_MSIX) == MSGIRQ_MESSAGE_MSIX);

    /* No capabilities list. */
    Put16(&s, 0x06, 0, 0);
    CHECK(MsgIrqpWalk(&io, &caps) == MSGIRQ_STATUS_OK && caps.MsiOffset == 0 && caps.MsixOffset == 0);
    CHECK(MsgIrqpChoose(&caps, MSGIRQ_MESSAGE_ANY) == 0);

    /* A malformed list fails closed (record 04, section 7): a loop (past
     * the 48-entry guard) and a nonzero pointer below 40h are
     * CONFIG_ACCESS, not a list without the capabilities not reached. The
     * low two bits are masked. */
    SimInit(&s, 0, 0, 1);
    s.cfg[0x51] = 0x40;
    CHECK(MsgIrqpWalk(&io, &caps) == MSGIRQ_STATUS_CONFIG_ACCESS);
    SimInit(&s, 0, 0, 1);
    s.cfg[0x34] = 0x43;
    s.cfg[0x41] = 0x20;
    CHECK(MsgIrqpWalk(&io, &caps) == MSGIRQ_STATUS_CONFIG_ACCESS);
    SimInit(&s, 0, 0, 1);
    s.cfg[0x34] = 0x43;                              /* masked to 40h */
    s.cfg[0x41] = 0x53;                              /* masked to 50h */
    s.cfg[0x51] = 0x03;                              /* masked to 0: the end */
    CHECK(MsgIrqpWalk(&io, &caps) == MSGIRQ_STATUS_OK && caps.PmOffset == 0x40 && caps.MsiOffset == 0x50);

    /* A failed read is a configuration-access failure. */
    SimInit(&s, 0, 0, 1);
    s.fail_read_at = 3;
    CHECK(MsgIrqpWalk(&io, &caps) == MSGIRQ_STATUS_CONFIG_ACCESS);

    /* An absent function reads all ones. */
    SimInit(&s, 0, 0, 1);
    Put16(&s, 0x00, 0xFFFF, 0);
    CHECK(MsgIrqpWalk(&io, &caps) == MSGIRQ_STATUS_OK && caps.Vendor == 0xFFFF);
}

static void ArmTarget(SIM *s, MSGIRQP_TARGET *t, ULONG type)
{
    MSGIRQP_IO io = SimIo(s);
    MSGIRQP_CAPS caps;

    (void)MsgIrqpWalk(&io, &caps);
    memset(t, 0, sizeof(*t));
    t->Type = type;
    t->Cap = (type == MSGIRQ_MESSAGE_MSIX) ? caps.MsixOffset : caps.MsiOffset;
    t->Control = (type == MSGIRQ_MESSAGE_MSIX) ? caps.MsixControl : caps.MsiControl;
    t->PmCap = caps.PmOffset;
}

static void TestMsi32(void)
{
    SIM s;
    MSGIRQP_IO io;
    MSGIRQP_TARGET t;
    BOOLEAN capable;
    int iAddr, iData, iEnable, iIntd;

    SimInit(&s, 0x0000, 0, 1);              /* 32-bit, no PVM */
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
    CHECK(MsgIrqpProbeIntd(&io, &capable) && capable);
    CHECK((Get16(&s, 0x04) & 0x0400) != 0);  /* the probe leaves it set */
    Put16(&s, 0x04, 0x0002, 0x0407);         /* as handed over: INTD and BME clear */
    t.IntdCapable = capable;
    s.nlog = 0;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(3), MsgIrqpData(0x61)) == MSGIRQ_STATUS_OK);
    CHECK(Get32(&s, 0x54) == 0xFEE03000UL);
    CHECK(Get16(&s, 0x58) == 0x0061);
    CHECK((Get16(&s, 0x52) & 0x0071) == 0x0001);
    CHECK((Get16(&s, 0x04) & 0x0406) == 0x0406);     /* BME and INTD set, MEM kept */
    /* The owner's order (2026-11-10): Enable cleared, address, data,
     * INTD and BME, then Enable. */
    CHECK(s.log[0].off == 0x52 && (s.log[0].val & 0x0001) == 0);
    iAddr = FirstWrite(&s, 0x54);
    iData = FirstWrite(&s, 0x58);
    iIntd = WriteSetting(&s, 0x04, 0x0400);
    iEnable = WriteSetting(&s, 0x52, 0x0001);
    CHECK(iAddr > 0 && iData > iAddr && iIntd > iData && iEnable > iIntd);
    CHECK(WriteSetting(&s, 0x04, 0x0004) == iIntd);  /* BME in the same write */
    /* Disarm: INTD kept set, Enable cleared, read back. */
    s.nlog = 0;
    CHECK(MsgIrqpDisarm(&io, &t));
    CHECK((Get16(&s, 0x52) & 0x0001) == 0 && (Get16(&s, 0x04) & 0x0400) != 0);
    CHECK((Get16(&s, 0x04) & 0x0004) != 0);          /* BME left set */
    CHECK(s.nlog == 1 && s.log[0].off == 0x52);      /* no command write */
    CHECK(s.nrlog > 0 && s.rlog[s.nrlog - 1].off == 0x52 &&
          s.rlog[s.nrlog - 1].seq > s.log[0].seq);   /* the flushing read */
}

/*
 * D3 -> D0: the capability reset (Enable, address, upper address, data and
 * mask bits zero, or stale) while the bus driver restored its cached
 * command register (Interrupt Disable clear). The re-arm rewrites all of
 * it, in the arm's order, and confirms the command register.
 */
static void TestReArm(void)
{
    SIM s;
    MSGIRQP_IO io;
    MSGIRQP_TARGET t;
    int iEnableOff, iAddr, iUpper, iData, iCmd, iEnable;
    int i, lastCmdRead;

    SimInit(&s, 0x0180, 0, 1);              /* 64-bit, PVM */
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
    t.IntdCapable = TRUE;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(5), 0x93) == MSGIRQ_STATUS_OK);
    /* The power transition. */
    Put16(&s, 0x52, 0x0180, 0x0071);
    Put32(&s, 0x54, 0, 0xFFFFFFFC);
    Put32(&s, 0x58, 0x0000ABCD, 0xFFFFFFFF);         /* a stale upper address */
    Put32(&s, 0x5C, 0, 0xFFFFFFFF);
    Put32(&s, 0x60, 0, 0xFFFFFFFF);
    Put16(&s, 0x04, 0x0006, 0x0407);                 /* pci.sys's cache: MEM, BME */
    s.nlog = 0;
    s.nrlog = 0;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(5), 0x93) == MSGIRQ_STATUS_OK);
    CHECK(Get32(&s, 0x54) == 0xFEE05000UL && Get32(&s, 0x58) == 0);
    CHECK(Get16(&s, 0x5C) == 0x0093 && Get32(&s, 0x60) == 0xFFFFFFFEUL);
    CHECK((Get16(&s, 0x52) & 0x0071) == 0x0001);
    CHECK((Get16(&s, 0x04) & 0x0406) == 0x0406);
    iEnableOff = (s.log[0].off == 0x52 && (s.log[0].val & 1) == 0) ? 0 : -1;
    iAddr = FirstWrite(&s, 0x54);
    iUpper = FirstWrite(&s, 0x58);
    iData = FirstWrite(&s, 0x5C);
    iCmd = WriteSetting(&s, 0x04, 0x0400);
    iEnable = WriteSetting(&s, 0x52, 0x0001);
    CHECK(iEnableOff == 0 && iAddr > iEnableOff && iUpper > iAddr && iData > iUpper &&
          iCmd > iData && iEnable > iCmd);
    lastCmdRead = -1;
    for (i = 0; i < s.nrlog; i++) {
        if (s.rlog[i].off == 0x04) {
            lastCmdRead = s.rlog[i].seq;
        }
    }
    CHECK(iEnable >= 0 && lastCmdRead > s.log[iEnable].seq);  /* command read back */

    /* A function that kept its configuration with a stale address: Enable
     * is cleared before the address is rewritten. */
    Put16(&s, 0x52, 0x0181, 0x0071);
    Put32(&s, 0x54, 0xFEE07000UL, 0xFFFFFFFC);
    s.nlog = 0;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(5), 0x93) == MSGIRQ_STATUS_OK);
    CHECK(s.log[0].off == 0x52 && (s.log[0].val & 1) == 0 && FirstWrite(&s, 0x54) > 0);
    CHECK(Get32(&s, 0x54) == 0xFEE05000UL);

    /* Bus Master Enable lost too: set again before the enable. */
    Put16(&s, 0x52, 0x0180, 0x0071);
    Put16(&s, 0x04, 0x0002, 0x0407);
    s.nlog = 0;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(5), 0x93) == MSGIRQ_STATUS_OK);
    CHECK((Get16(&s, 0x04) & 0x0406) == 0x0406);
    CHECK(WriteSetting(&s, 0x04, 0x0004) >= 0 &&
          WriteSetting(&s, 0x04, 0x0004) < WriteSetting(&s, 0x52, 0x0001));

    /* Interrupt Disable that no longer holds is a failed re-arm. */
    Put16(&s, 0x52, 0x0180, 0x0071);
    Put16(&s, 0x04, 0x0006, 0x0003);                 /* bit 10 stuck clear */
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(5), 0x93) == MSGIRQ_STATUS_CONFIG_ACCESS);
    /* ... and the teardown that follows cannot succeed with it clear. */
    CHECK(!MsgIrqpDisarm(&io, &t));
    s.wmask[0x05] = 0x04;
    CHECK(MsgIrqpDisarm(&io, &t) && (Get16(&s, 0x04) & 0x0400) != 0);

    /* A capability that is not the one found at connect (a function that
     * reads all ones) is refused before any write. */
    memset(s.cfg, 0xFF, sizeof(s.cfg));
    memset(s.wmask, 0, sizeof(s.wmask));
    s.nlog = 0;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(5), 0x93) == MSGIRQ_STATUS_CONFIG_ACCESS);
    CHECK(s.nlog == 0);
}

/* The absence proof and the teardown decision (owner, 2026-11-10). */
static int pauses;
static SIM *pauseSim;
static int replugAt;

static VOID CountPause(VOID)
{
    pauses++;
    if (replugAt && pauses == replugAt) {
        Put16(pauseSim, 0x00, 0x1234, 0);            /* answering again */
        Put16(pauseSim, 0x02, 0x11E8, 0);
    }
}

static void TestAbsent(void)
{
    SIM s;
    MSGIRQP_IO io;
    MSGIRQP_TARGET t;

    CHECK(MsgIrqpDisconnectFlagsValid(0));
    CHECK(MsgIrqpDisconnectFlagsValid(MSGIRQ_DISCONNECT_QUARANTINE));
    CHECK(MsgIrqpDisconnectFlagsValid(MSGIRQ_DISCONNECT_ABSENT_OK));
    CHECK(!MsgIrqpDisconnectFlagsValid(MSGIRQ_DISCONNECT_QUARANTINE | MSGIRQ_DISCONNECT_ABSENT_OK));
    CHECK(!MsgIrqpDisconnectFlagsValid(0x1));        /* withdrawn */
    CHECK(MsgIrqpDisconnectFlagsValid(MSGIRQ_DISCONNECT_ABSENT_ONLY));
    CHECK(!MsgIrqpDisconnectFlagsValid(MSGIRQ_DISCONNECT_ABSENT_ONLY | MSGIRQ_DISCONNECT_ABSENT_OK));
    CHECK(!MsgIrqpDisconnectFlagsValid(MSGIRQ_DISCONNECT_ABSENT_ONLY | MSGIRQ_DISCONNECT_QUARANTINE));
    CHECK(!MsgIrqpDisconnectFlagsValid(0x10));

    /* A present function: disabled, no pause. */
    SimInit(&s, 0, 0, 1);
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
    t.IntdCapable = TRUE;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x61) == MSGIRQ_STATUS_OK);
    pauses = 0;
    replugAt = 0;
    pauseSim = &s;
    CHECK(MsgIrqpTeardown(&io, &t, MSGIRQ_DISCONNECT_ABSENT_OK, CountPause) == MSGIRQP_OFF_DISABLED);
    CHECK(pauses == 0 && (Get16(&s, 0x52) & 1) == 0);

    /* A removed function: all ones, writes ignored. Without the flag the
     * connection stays; with it, three reads two pauses apart prove it. */
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x61) == MSGIRQ_STATUS_OK);
    SimRemove(&s);
    CHECK(MsgIrqpTeardown(&io, &t, 0, CountPause) == MSGIRQP_OFF_NONE && pauses == 0);
    s.nrlog = 0;
    CHECK(MsgIrqpTeardown(&io, &t, MSGIRQ_DISCONNECT_ABSENT_OK, CountPause) == MSGIRQP_OFF_ABSENT);
    CHECK(pauses == MSGIRQP_ABSENT_READS - 1);
    CHECK(s.nrlog >= MSGIRQP_ABSENT_READS && s.rlog[s.nrlog - 1].off == 0 &&
          s.rlog[s.nrlog - 1].len == 4);

    /* A failed read is not proof. */
    s.reads = 0;
    s.fail_read_at = 3;                              /* vendor, proof 1, proof 2 */
    pauses = 0;
    CHECK(MsgIrqpTeardown(&io, &t, MSGIRQ_DISCONNECT_ABSENT_OK, CountPause) == MSGIRQP_OFF_NONE);
    s.reads = 0;
    s.fail_read_at = 0;
    CHECK(MsgIrqpProveAbsent(&io, CountPause));
    s.reads = 0;
    s.fail_read_at = 3;                              /* the third proof read */
    pauses = 0;
    CHECK(!MsgIrqpProveAbsent(&io, CountPause));
    s.fail_read_at = 0;

    /* A function that answered with its vendor ID and then fails the
     * disarm (a write that fails mid-teardown) is present: no absence
     * proof is tried, and the connection stays. */
    SimInit(&s, 0, 0, 1);
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
    t.IntdCapable = TRUE;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x61) == MSGIRQ_STATUS_OK);
    s.writes = 0;
    s.fail_write_at = 1;
    Put16(&s, 0x04, 0x0006, 0x0407);                 /* so the disarm writes */
    pauses = 0;
    CHECK(MsgIrqpTeardown(&io, &t, MSGIRQ_DISCONNECT_ABSENT_OK, CountPause) == MSGIRQP_OFF_NONE);
    CHECK(pauses == 0 && (Get16(&s, 0x52) & 1) != 0);
    s.fail_write_at = 0;
    SimRemove(&s);
    pauseSim = &s;

    /* A function that answers again between the reads is present. */
    pauses = 0;
    replugAt = 1;
    CHECK(!MsgIrqpProveAbsent(&io, CountPause) && pauses == 1);
    replugAt = 0;

    /* All ones in the vendor ID alone (a device ID that answers) is not
     * absence. */
    SimRemove(&s);
    Put16(&s, 0x02, 0x11E8, 0);
    CHECK(!MsgIrqpProveAbsent(&io, CountPause));
}

static void TestMsi64Pvm(void)
{
    SIM s;
    MSGIRQP_IO io;
    MSGIRQP_TARGET t;

    SimInit(&s, 0x0180 | 0x000A, 0, 0);     /* 64-bit, PVM, MMC = 32; no INTD */
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
    t.IntdCapable = FALSE;
    Put16(&s, 0x52, 0x0180 | 0x000A | 0x0050, 0x0071);  /* MME left at 5 by someone */
    s.nlog = 0;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(0), MsgIrqpData(0xB1)) == MSGIRQ_STATUS_OK);
    CHECK(Get32(&s, 0x58) == 0);                     /* upper address */
    CHECK(Get16(&s, 0x5C) == 0x00B1);                /* data at +0Ch */
    CHECK(Get32(&s, 0x60) == 0xFFFFFFFEUL);          /* mask bits: only 0 open */
    CHECK((Get16(&s, 0x52) & 0x0071) == 0x0001);     /* MME 0, enabled */
    CHECK((Get16(&s, 0x04) & 0x0400) == 0);          /* no INTD on 2.2 */
    CHECK(MsgIrqpDisarm(&io, &t));
    CHECK((Get16(&s, 0x52) & 0x0071) == 0);

    /* An upper address that does not take is a failed arm. */
    SimInit(&s, 0x0080, 0, 1);
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
    Put32(&s, 0x58, 0x00000001, 0);                  /* stuck at 1 */
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(0), 0x61) == MSGIRQ_STATUS_CONFIG_ACCESS);
}

static void TestMsiFailures(void)
{
    SIM s;
    MSGIRQP_IO io;
    MSGIRQP_TARGET t;
    BOOLEAN set;
    MSGIRQP_CAPS caps;

    /* Enable that does not stick is a failed arm. */
    SimInit(&s, 0, 0, 1);
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
    s.wmask[0x52] = 0x70;                            /* Enable read-only */
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x41) == MSGIRQ_STATUS_CONFIG_ACCESS);

    /* A disarm whose write fails is not confirmed. */
    SimInit(&s, 0, 0, 1);
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x41) == MSGIRQ_STATUS_OK);
    s.writes = 0;
    s.fail_write_at = 1;
    CHECK(!MsgIrqpDisarm(&io, &t));
    s.fail_write_at = 0;
    CHECK(MsgIrqpDisarm(&io, &t));

    /* Enabled detection, and the conservative answer on a failed read. */
    SimInit(&s, 0, 1, 1);
    io = SimIo(&s);
    (void)MsgIrqpWalk(&io, &caps);
    CHECK(MsgIrqpEnabled(&io, &caps, &set) && !set);
    Put16(&s, 0x72, 0x8007, 0xC000);
    CHECK(MsgIrqpEnabled(&io, &caps, &set) && set);
    s.reads = 0;
    s.fail_read_at = 1;
    CHECK(!MsgIrqpEnabled(&io, &caps, &set) && set);
}

static void TestMsix(void)
{
    SIM s;
    MSGIRQP_IO io;
    MSGIRQP_TARGET t;
    ULONG i;
    int iFmaskEnable, iClearFmask;

    SimInit(&s, 0, 1, 1);
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSIX);
    t.IntdCapable = TRUE;
    t.Table = s.table;
    t.TableEntries = 8;
    for (i = 0; i < 8; i++) {
        s.table[i * 4 + 3] = 0;                      /* left unmasked by a previous owner */
    }
    s.nlog = 0;
    MmioReads = 0;
    MmioWrites = 0;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(2), 0x71) == MSGIRQ_STATUS_OK);
    /* Through the accessor only: eight masks (a read and a write each),
     * the entry's three words and its unmask (a read and a write), and the
     * read-back of all four. */
    CHECK(MmioReads == 8 + 1 + 4 && MmioWrites == 8 + 3 + 1);
    CHECK(s.table[0] == 0xFEE02000UL && s.table[1] == 0 && s.table[2] == 0x71);
    CHECK((s.table[3] & 1) == 0);
    for (i = 1; i < 8; i++) {
        CHECK((s.table[i * 4 + 3] & 1) == 1);
    }
    CHECK((Get16(&s, 0x72) & 0xC000) == 0x8000);     /* enabled, function unmasked */
    iFmaskEnable = -1;
    iClearFmask = -1;
    for (i = 0; i < (ULONG)s.nlog; i++) {
        if (s.log[i].off == 0x72 && (s.log[i].val & 0xC000) == 0xC000 && iFmaskEnable < 0) {
            iFmaskEnable = (int)i;
        }
        if (s.log[i].off == 0x72 && (s.log[i].val & 0xC000) == 0x8000) {
            iClearFmask = (int)i;
        }
    }
    CHECK(iFmaskEnable >= 0 && iClearFmask > iFmaskEnable);
    /* First of all, Enable cleared under Function Mask. */
    CHECK(s.log[0].off == 0x72 && (s.log[0].val & 0xC000) == 0x4000 && iFmaskEnable > 0);
    CHECK(WriteSetting(&s, 0x04, 0x0400) > iFmaskEnable && WriteSetting(&s, 0x04, 0x0400) < iClearFmask);
    CHECK(WriteSetting(&s, 0x04, 0x0004) == WriteSetting(&s, 0x04, 0x0400));
    MmioReads = 0;
    MmioWrites = 0;
    CHECK(MsgIrqpDisarm(&io, &t));
    CHECK(MmioReads == 1 && MmioWrites == 1);
    CHECK((Get16(&s, 0x72) & 0xC000) == 0);
    CHECK((s.table[3] & 1) == 1);
    CHECK((Get16(&s, 0x04) & 0x0400) != 0);          /* kept set */

    /* Decoding off: the arm refuses before touching the table, and the
     * disarm needs configuration space only. */
    SimInit(&s, 0, 1, 1);
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSIX);
    t.Table = s.table;
    t.TableEntries = 8;
    Put16(&s, 0x04, 0x0000, 0x0405);
    memset(s.table, 0, sizeof(s.table));
    MmioReads = 0;
    MmioWrites = 0;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(2), 0x71) == MSGIRQP_STATUS_UNREACHED);
    CHECK(s.table[0] == 0 && s.table[3] == 0 && MmioReads == 0 && MmioWrites == 0);
    Put16(&s, 0x72, 0x8007, 0xC000);
    CHECK(MsgIrqpDisarm(&io, &t));
    CHECK((Get16(&s, 0x72) & 0x8000) == 0 && s.table[3] == 0 && MmioReads == 0 && MmioWrites == 0);

    /* No table mapped: refused before any write. */
    SimInit(&s, 0, 1, 1);
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSIX);
    t.Table = NULL;
    s.nlog = 0;
    CHECK(MsgIrqpMsixArm(&io, &t, MsgIrqpAddress(2), 0x71) == MSGIRQP_STATUS_UNREACHED);
    CHECK(s.nlog == 0);
    /* An entry left masked by an earlier owner is unmasked by the arm. */
    t.Table = s.table;
    t.TableEntries = 8;
    s.table[3] = 1;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(2), 0x71) == MSGIRQ_STATUS_OK && s.table[3] == 0 &&
          s.table[7] == 1);
    CHECK(MsgIrqpDisarm(&io, &t));
    /* Function Mask that will not clear is a failed arm. */
    SimInit(&s, 0, 1, 1);
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSIX);
    t.Table = s.table;
    t.TableEntries = 8;
    Put16(&s, 0x72, 0x4007, 0x8000);                 /* Function Mask stuck set */
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(2), 0x71) == MSGIRQ_STATUS_CONFIG_ACCESS);
    CHECK(MsgIrqpDisarm(&io, &t) && (Get16(&s, 0x72) & 0x8000) == 0);
    SimInit(&s, 0, 1, 1);
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSIX);
    t.Table = s.table;
    t.TableEntries = 0;                              /* (masking loop skipped) */
    s.table[3] = 1;
    {
        /* The arm with the masking loop skipped, then a table entry
         * that changes under the connection before the disarm: the
         * disarm does not depend on the table's contents. */
        ULONG addr = MsgIrqpAddress(2);
        CHECK(MsgIrqpArm(&io, &t, addr, 0x71) == MSGIRQ_STATUS_OK);
        s.table[2] = 0xFFFFFFFF;
        (void)MsgIrqpDisarm(&io, &t);
    }

    /* A re-arm of a function that reads all ones: refused before any
     * configuration or table write. */
    SimInit(&s, 0, 1, 1);
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSIX);
    t.Table = s.table;
    t.TableEntries = 8;
    memset(s.table, 0, sizeof(s.table));
    SimRemove(&s);
    s.nlog = 0;
    /* (its PMCSR reads all ones too: not D0, so refused as unreachable) */
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(2), 0x71) == MSGIRQP_STATUS_UNREACHED);
    CHECK(s.nlog == 0 && s.table[0] == 0 && s.table[3] == 0);
}

/* The power state (design record 04, section 7): the MSI-X table only in
 * D0 with decoding on; no PM capability counts as D0; a failed PMCSR read
 * as not D0. The simulated function's PM capability is at 40h (PMCSR
 * 44h). */
static void PowerSim(SIM *s, MSGIRQP_TARGET *t, USHORT pmcsr)
{
    ULONG i;

    SimInit(s, 0, 1, 1);
    ArmTarget(s, t, MSGIRQ_MESSAGE_MSIX);
    t->IntdCapable = TRUE;
    t->Table = s->table;
    t->TableEntries = 8;
    for (i = 0; i < 8; i++) {
        s->table[i * 4 + 3] = 0;
    }
    Put16(s, 0x44, pmcsr, 0x0003);
}

static void TestPower(void)
{
    SIM s;
    MSGIRQP_IO io;
    MSGIRQP_TARGET t;
    MSGIRQP_CAPS caps;
    USHORT d;

    /* The walk finds the PM capability. */
    SimInit(&s, 0, 1, 1);
    io = SimIo(&s);
    CHECK(MsgIrqpWalk(&io, &caps) == MSGIRQ_STATUS_OK && caps.PmOffset == 0x40);
    CHECK(MsgIrqpInD0(&io, 0x40) && MsgIrqpInD0(&io, 0));

    /* D0: as before (the arm and the disarm touch the table). */
    PowerSim(&s, &t, 0);
    io = SimIo(&s);
    CHECK(t.PmCap == 0x40);
    MmioReads = MmioWrites = 0;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(2), 0x71) == MSGIRQ_STATUS_OK && MmioWrites != 0);
    MmioReads = MmioWrites = 0;
    CHECK(MsgIrqpDisarm(&io, &t) && MmioReads == 1 && MmioWrites == 1);

    /* D1, D2, D3hot: the arm refuses before any write (configuration or
     * table); the disarm disables through configuration space alone. */
    for (d = 1; d <= 3; d++) {
        PowerSim(&s, &t, d);
        io = SimIo(&s);
        s.nlog = 0;
        MmioReads = MmioWrites = 0;
        CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(2), 0x71) == MSGIRQP_STATUS_UNREACHED);
        CHECK(s.nlog == 0 && MmioReads == 0 && MmioWrites == 0);
        CHECK(!MsgIrqpTableReachable(&io, &t) && !MsgIrqpInD0(&io, t.PmCap));
        Put16(&s, 0x72, 0x8007, 0xC000);             /* enabled, as a D3 entry may leave it */
        CHECK(MsgIrqpDisarm(&io, &t) && (Get16(&s, 0x72) & 0x8000) == 0);
        CHECK(MmioReads == 0 && MmioWrites == 0 && (s.table[3] & 1) == 0);
    }

    /* No PM capability: counts as D0. */
    PowerSim(&s, &t, 3);
    s.cfg[0x40] = 0x09;                              /* a vendor capability, not PM */
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSIX);
    t.Table = s.table;
    t.TableEntries = 8;
    io = SimIo(&s);
    CHECK(t.PmCap == 0 && MsgIrqpTableReachable(&io, &t));
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(2), 0x71) == MSGIRQ_STATUS_OK);

    /* Decoding off in D0: not reachable either. */
    PowerSim(&s, &t, 0);
    io = SimIo(&s);
    Put16(&s, 0x04, 0x0000, 0x0405);
    CHECK(!MsgIrqpTableReachable(&io, &t));
    MmioReads = MmioWrites = 0;
    CHECK(MsgIrqpDisarm(&io, &t) && MmioReads == 0 && MmioWrites == 0);

    /* A failed PMCSR read: not D0, nothing touched. The reachability check
     * reads the command register, then PMCSR (the second read). */
    PowerSim(&s, &t, 0);
    io = SimIo(&s);
    s.reads = 0;
    s.fail_read_at = 2;
    CHECK(!MsgIrqpTableReachable(&io, &t));
    s.reads = 0;
    s.fail_read_at = 2;
    s.nlog = 0;
    MmioReads = MmioWrites = 0;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(2), 0x71) == MSGIRQP_STATUS_UNREACHED);
    CHECK(s.nlog == 0 && MmioReads == 0 && MmioWrites == 0);
    s.fail_read_at = 0;
    s.reads = 0;
    s.fail_read_at = 1;
    CHECK(!MsgIrqpInD0(&io, 0x40));
    s.fail_read_at = 0;

    /* A malformed list that hides the PM capability (the list starts past
     * it, and MSI-X links to itself, or to a pointer below 40h): the walk
     * fails, so no connection is made and nothing is touched, never
     * "no PM capability, so D0". A complete list without it: D0. */
    {
        static const UCHAR bad[] = { 0x70, 0x20 };
        ULONG k;

        for (k = 0; k < sizeof(bad); k++) {
            SimInit(&s, 0, 1, 1);
            Put16(&s, 0x44, 3, 0x0003);                  /* D3hot, behind the bad link */
            s.cfg[0x34] = 0x50;
            s.cfg[0x71] = bad[k];
            io = SimIo(&s);
            s.nlog = 0;
            MmioReads = MmioWrites = 0;
            CHECK(MsgIrqpWalk(&io, &caps) == MSGIRQ_STATUS_CONFIG_ACCESS);
            CHECK(s.nlog == 0 && MmioReads == 0 && MmioWrites == 0);
        }
        SimInit(&s, 0, 1, 1);
        s.cfg[0x34] = 0x50;
        io = SimIo(&s);
        CHECK(MsgIrqpWalk(&io, &caps) == MSGIRQ_STATUS_OK && caps.PmOffset == 0 && caps.MsixOffset == 0x70);
        CHECK(MsgIrqpInD0(&io, caps.PmOffset));
    }

    /* MSI is configuration space only: the power state does not stop it. */
    SimInit(&s, 0, 0, 1);
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
    Put16(&s, 0x44, 3, 0x0003);
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x61) == MSGIRQ_STATUS_OK && MsgIrqpDisarm(&io, &t));
}

/* MSGIRQ_DISCONNECT_ABSENT_ONLY (design record 01, section 2): reads only;
 * released only when proven absent. */
static void TestAbsentOnly(void)
{
    SIM s;
    MSGIRQP_IO io;
    MSGIRQP_TARGET t;
    ULONG outcome;
    ULONG id;

    /* Present: nothing written, the connection stays. */
    SimInit(&s, 0, 0, 1);
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x61) == MSGIRQ_STATUS_OK);
    s.nlog = 0;
    pauses = 0;
    replugAt = 0;
    pauseSim = &s;
    CHECK(!MsgIrqpAbsentOnly(&io, CountPause, &outcome, &id));
    CHECK(outcome == MSGIRQP_AO_PRESENT && id == 0x11E81234UL && s.nlog == 0 && pauses == 0);
    CHECK((Get16(&s, 0x52) & 1) != 0);               /* still enabled: nothing written */

    /* Removed: proven absent. */
    SimRemove(&s);
    s.nlog = 0;
    CHECK(MsgIrqpAbsentOnly(&io, CountPause, &outcome, &id));
    CHECK(outcome == MSGIRQP_AO_ABSENT && id == 0xFFFFFFFFUL && s.nlog == 0 &&
          pauses == MSGIRQP_ABSENT_READS - 1);

    /* A failed read: not proven, nothing written (the vendor read; a proof read). */
    s.reads = 0;
    s.fail_read_at = 1;
    CHECK(!MsgIrqpAbsentOnly(&io, CountPause, &outcome, &id) && outcome == MSGIRQP_AO_READFAIL &&
          id == 0 && s.nlog == 0);
    s.reads = 0;
    s.fail_read_at = 2;                              /* the first proof read: the last good dword stays */
    CHECK(!MsgIrqpAbsentOnly(&io, CountPause, &outcome, &id) && outcome == MSGIRQP_AO_READFAIL &&
          id == 0xFFFFFFFFUL && s.nlog == 0);
    s.reads = 0;
    s.fail_read_at = 3;
    CHECK(!MsgIrqpAbsentOnly(&io, CountPause, &outcome, &id) && outcome == MSGIRQP_AO_READFAIL &&
          s.nlog == 0);
    s.fail_read_at = 0;

    /* All ones in the vendor ID, then an answer during the proof: unproven. */
    pauses = 0;
    replugAt = 1;
    CHECK(!MsgIrqpAbsentOnly(&io, CountPause, &outcome, &id) && outcome == MSGIRQP_AO_UNPROVEN &&
          s.nlog == 0);
    replugAt = 0;
}

static void TestIntdAndCommand(void)
{
    SIM s;
    MSGIRQP_IO io;
    BOOLEAN capable;

    /* A read failing right after the probe write is a failed probe. */
    SimInit(&s, 0, 0, 1);
    io = SimIo(&s);
    s.fail_read_at = 2;
    CHECK(!MsgIrqpProbeIntd(&io, &capable));
    /* So is a failed write. */
    SimInit(&s, 0, 0, 1);
    io = SimIo(&s);
    s.fail_write_at = 1;
    CHECK(!MsgIrqpProbeIntd(&io, &capable) && !capable);
    /* Already set (a reconnect after a teardown that kept it): capable,
     * nothing written. */
    SimInit(&s, 0, 0, 1);
    io = SimIo(&s);
    Put16(&s, 0x04, 0x0402, 0x0407);
    s.nlog = 0;
    CHECK(MsgIrqpProbeIntd(&io, &capable) && capable && s.nlog == 0);

    /* The teardown keeps Interrupt Disable set (owner, 2026-11-10): one the
     * bus driver cleared since the arm is set again before Enable is
     * cleared, and the disarm still succeeds. */
    {
        MSGIRQP_TARGET t;
        int nth;

        SimInit(&s, 0, 0, 1);
        io = SimIo(&s);
        ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
        t.IntdCapable = TRUE;
        CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(0), 0x61) == MSGIRQ_STATUS_OK);
        Put16(&s, 0x04, 0x0006, 0x0407);
        s.nlog = 0;
        CHECK(MsgIrqpDisarm(&io, &t) && (Get16(&s, 0x04) & 0x0400) != 0);
        CHECK(WriteSetting(&s, 0x04, 0x0400) == 0 && FirstWrite(&s, 0x52) == 1);
        /* A command write that fails is not a confirmed disarm. */
        CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(0), 0x61) == MSGIRQ_STATUS_OK);
        Put16(&s, 0x04, 0x0006, 0x0407);
        s.writes = 0;
        s.fail_write_at = 1;
        CHECK(!MsgIrqpDisarm(&io, &t));
        s.fail_write_at = 0;
        CHECK(MsgIrqpDisarm(&io, &t));
        /* A function without the bit: no command write at all. */
        t.IntdCapable = FALSE;
        CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(0), 0x61) == MSGIRQ_STATUS_OK);
        s.nlog = 0;
        CHECK(MsgIrqpDisarm(&io, &t) && FirstWrite(&s, 0x04) == -1);
        /* Interrupt Disable stuck at 1: the teardown keeps it set, so the
         * disarm is confirmed. */
        SimInit(&s, 0, 0, 1);
        io = SimIo(&s);
        ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
        t.IntdCapable = TRUE;
        CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(0), 0x61) == MSGIRQ_STATUS_OK);
        s.wmask[0x05] = 0x00;                        /* bit 10 stuck at 1 */
        CHECK(MsgIrqpDisarm(&io, &t) && (Get16(&s, 0x04) & 0x0400) != 0 &&
              (Get16(&s, 0x52) & 1) == 0);
        /* The command write of the arm takes but reports failure: a
         * failed arm; the disarm that follows leaves Interrupt Disable
         * set and MSI off. Find the write that sets the bit, then fail
         * exactly that one with its effect applied. */
        SimInit(&s, 0, 0, 1);
        io = SimIo(&s);
        ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
        t.IntdCapable = TRUE;
        CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(0), 0x61) == MSGIRQ_STATUS_OK);
        nth = WriteSetting(&s, 0x04, 0x0400) + 1;
        CHECK(nth > 0);
        SimInit(&s, 0, 0, 1);
        io = SimIo(&s);
        ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
        t.IntdCapable = TRUE;
        s.fail_write_at = nth;
        s.apply_failed_write = 1;
        CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(0), 0x61) == MSGIRQ_STATUS_CONFIG_ACCESS);
        CHECK((Get16(&s, 0x04) & 0x0400) != 0);
        s.fail_write_at = 0;
        CHECK(MsgIrqpDisarm(&io, &t) && (Get16(&s, 0x04) & 0x0400) != 0 &&
              (Get16(&s, 0x52) & 1) == 0);
        /* The command register is read back by the arm (record 04):
         * Bus Master Enable that does not take ... */
        SimInit(&s, 0, 0, 1);
        io = SimIo(&s);
        ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
        Put16(&s, 0x04, 0x0002, 0x0403);
        CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(0), 0x61) == MSGIRQ_STATUS_CONFIG_ACCESS);
        CHECK(MsgIrqpDisarm(&io, &t) && (Get16(&s, 0x52) & 1) == 0);
        /* ... and Interrupt Disable that the probe saw and the function
         * then does not hold: a failed arm, and no confirmed disarm
         * either, since the bit cannot be shown set. MSI Enable is clear
         * all the same. */
        SimInit(&s, 0, 0, 0);
        io = SimIo(&s);
        ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
        t.IntdCapable = TRUE;
        CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(0), 0x61) == MSGIRQ_STATUS_CONFIG_ACCESS);
        CHECK(!MsgIrqpDisarm(&io, &t));
        t.IntdCapable = FALSE;
        CHECK(MsgIrqpDisarm(&io, &t) && (Get16(&s, 0x52) & 1) == 0);
        /* Per-vector masking: message 0 left masked is a failed arm. */
        SimInit(&s, 0x0100, 0, 1);
        io = SimIo(&s);
        ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
        Put32(&s, 0x5C, 0x00000001, 0xFFFFFFFE);     /* 32-bit layout: mask bits at +0Ch */
        CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(0), 0x61) == MSGIRQ_STATUS_CONFIG_ACCESS);
        CHECK(MsgIrqpDisarm(&io, &t) && (Get16(&s, 0x52) & 1) == 0);
        SimInit(&s, 0x0100, 0, 1);
        io = SimIo(&s);
        ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
        Put32(&s, 0x5C, 0x00000001, 0xFFFFFFFF);
        CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(0), 0x61) == MSGIRQ_STATUS_OK &&
              Get32(&s, 0x5C) == 0xFFFFFFFEUL && Get16(&s, 0x58) == 0x61);
    }

    SimInit(&s, 0, 0, 0);
    io = SimIo(&s);
    CHECK(MsgIrqpProbeIntd(&io, &capable) && !capable);
    CHECK(Get16(&s, 0x04) == 0x0002);
    /* The status register beside the command register is never written. */
    s.nlog = 0;
    CHECK(MsgIrqpCommandBits(&io, 0x0004, 0));
    CHECK(s.nlog == 1 && s.log[0].off == 0x04 && s.log[0].len == 2);
    /* Nothing to change: no write. */
    s.nlog = 0;
    CHECK(MsgIrqpCommandBits(&io, 0x0004, 0) && s.nlog == 0);
}

static void TestDecisions(void)
{
    ULONG cpu;

    CHECK(MsgIrqpPinAccepted(1, 0));                 /* DeviceExclusive */
    CHECK(!MsgIrqpPinAccepted(3, 0));                /* Shared */
    CHECK(!MsgIrqpPinAccepted(2, 0));                /* DriverExclusive */
    CHECK(!MsgIrqpPinAccepted(0, 0));                /* Undetermined */
    CHECK(MsgIrqpPinAccepted(3, MSGIRQ_CONNECT_FLAG_PIN_PRIVATE));
    CHECK(!MsgIrqpVectorIsApic(0x39));               /* PIC-mode IRQ 9 */
    CHECK(!MsgIrqpVectorIsApic(0x41));
    CHECK(MsgIrqpVectorIsApic(0x51) && MsgIrqpVectorIsApic(0xB3));
    CHECK(MsgIrqpLowestCpu(0x6, &cpu) && cpu == 1);
    CHECK(MsgIrqpLowestCpu(0x1, &cpu) && cpu == 0);
    CHECK(!MsgIrqpLowestCpu(0, &cpu));
    CHECK(MsgIrqpAddress(0x1FF) == 0xFEEFF000UL);
    CHECK(MsgIrqpData(0x1B1) == 0xB1);
    CHECK(MsgIrqpVectorIsApic(0x50) && !MsgIrqpVectorIsApic(0x4F) && MsgIrqpVectorIsApic(0xFF) &&
          !MsgIrqpVectorIsApic(0x100));
    {
        MSGIRQP_CAPS c;
        MSGIRQ_CAPABILITIES pub;

        memset(&c, 0, sizeof(c));
        CHECK(MsgIrqpChoose(&c, MSGIRQ_MESSAGE_ANY) == 0);
        c.MsixOffset = 0x70;
        c.MsixControl = 0x07FF;
        CHECK(MsgIrqpChoose(&c, MSGIRQ_MESSAGE_ANY) == MSGIRQ_MESSAGE_MSIX);
        CHECK(MsgIrqpChoose(&c, MSGIRQ_MESSAGE_MSI) == 0);
        c.MsiOffset = 0x50;
        c.MsiControl = 0x018E;                       /* MMC 7 (reserved), 64-bit, PVM */
        CHECK(MsgIrqpChoose(&c, MSGIRQ_MESSAGE_ANY) == MSGIRQ_MESSAGE_MSI);
        CHECK(MsgIrqpChoose(&c, MSGIRQ_MESSAGE_MSIX) == MSGIRQ_MESSAGE_MSIX);
        CHECK(MsgIrqpChoose(&c, 3) == 0);
        MsgIrqpCapsToPublic(&c, &pub);
        CHECK(pub.MsiMessages == 32 && pub.MsixMessages == 2048 &&
              pub.Flags == (MSGIRQ_CAP_MSI | MSGIRQ_CAP_MSIX | MSGIRQ_CAP_64BIT |
                            MSGIRQ_CAP_PER_VECTOR_MASK));
    }
    /* Physical destination, no redirection hint; fixed delivery, edge. */
    CHECK((MsgIrqpAddress(0xFF) & 0x0000000CUL) == 0);
    CHECK((MsgIrqpData(0xFFFF) & 0xFF00UL) == 0);
    CHECK(MsgIrqpIdtVector(0x183) == 0x83);         /* halmacpi: system vector 183h */
    CHECK(MsgIrqpVectorIsApic(MsgIrqpIdtVector(0x183)));
    /* IA32_APIC_BASE: enabled and xAPIC only (record 01, section 1). */
    CHECK(MsgIrqpApicBaseUsable(0xFEE00900UL));      /* enabled, BSP */
    CHECK(!MsgIrqpApicBaseUsable(0xFEE00100UL));     /* globally disabled */
    CHECK(!MsgIrqpApicBaseUsable(0xFEE00D00UL));     /* x2APIC mode */
    CHECK(!MsgIrqpApicBaseUsable(0xFEE00400UL));     /* the invalid combination */
}

/* The brake (design record 05, section 2.7). */
static void TestBrake(void)
{
    MSGIRQP_BRAKE b;
    ULONG k;

    CHECK(MsgIrqpBrakeThreshold(0, 3) == 0);                    /* off stays off */
    CHECK(MsgIrqpBrakeThreshold(16, 1) == 16);
    CHECK(MsgIrqpBrakeThreshold(16, 2) == 32);
    CHECK(MsgIrqpBrakeThreshold(1000000, 2147) == 2147000000UL);
    CHECK(MsgIrqpBrakeThreshold(1000000, 2148) == 0x7FFFFFFFUL); /* saturated */
    CHECK(MsgIrqpBrakeThreshold(1000000, 0xFFFFFFFFUL) == 0x7FFFFFFFUL);
    CHECK(MsgIrqpBrakeThreshold(16, 0) == 0);
    /* The largest cap (16 members): exact at both ends of BrakeEntries,
     * far from the saturation, which needs 2148 members at 1000000. */
    CHECK(MsgIrqpBrakeThreshold(16, 16) == 256);
    CHECK(MsgIrqpBrakeThreshold(1000, 16) == 16000);
    CHECK(MsgIrqpBrakeThreshold(1000000, 16) == 16000000UL);
    CHECK(MsgIrqpBrakeThreshold(1000000, MSGIRQP_ISA_MAX_MEMBERS) < 0x7FFFFFFFUL);

    /* Sixteen members on one latched vector (record 05, section 2.8): each
     * message is one pass in which the sender's routine claims and every
     * other routine does not, then a pass in which none claims, so 32
     * entries and 31 unclaimed a message, and a run of at most
     * 2 x 16 - 1 + 15 = 46 before a claim resets it. At the lowest
     * BrakeEntries (16, threshold 256) no sender position trips the brake
     * in a thousand messages; then a storm of edges nobody claims (16
     * unclaimed entries an edge) trips it on the edge that takes the run
     * to 256, and from the run the last message left. */
    {
        ULONG pos;
        ULONG m;
        ULONG e;
        ULONG j;
        ULONG tripped;
        ULONG maxrun;
        LONG left;

        for (pos = 0; pos < 16; pos++) {
            memset(&b, 0, sizeof(b));
            b.At = MsgIrqpBrakeThreshold(16, 16);
            tripped = 0;
            maxrun = 0;
            for (m = 0; m < 1000; m++) {
                for (j = 0; j < 32; j++) {
                    if (MsgIrqpBrakeCount(&b, (BOOLEAN)(j == pos))) {
                        tripped++;
                    }
                    if ((ULONG)b.Run > maxrun) {
                        maxrun = (ULONG)b.Run;
                    }
                }
            }
            CHECK(tripped == 0 && b.Braked == 0 && b.Stray == 31000UL && maxrun <= 46 &&
                  (ULONG)b.Run == 31 - pos);
            left = b.Run;
            for (e = 1; e <= 32 && b.Braked == 0; e++) {
                for (j = 0; j < 16; j++) {
                    if (MsgIrqpBrakeCount(&b, FALSE)) {
                        tripped++;
                        CHECK((ULONG)b.Run == 256 && (ULONG)left + 16 * (e - 1) + j + 1 == 256);
                    }
                }
            }
            CHECK(tripped == 1 && b.Braked == 1 && e - 1 == (256 - (ULONG)left + 15) / 16);
        }
    }

    /* Trips at exactly the threshold, once, and not before. */
    memset(&b, 0, sizeof(b));
    b.At = 16;
    for (k = 0; k < 15; k++) {
        MsgIrqpBrakeCount(&b, FALSE);
    }
    CHECK(b.Run == 15 && b.Stray == 15 && b.Braked == 0);
    CHECK(MsgIrqpBrakeCount(&b, FALSE) == TRUE);        /* the tripping entry (record 08) */
    CHECK(b.Run == 16 && b.Braked == 1);
    CHECK(MsgIrqpBrakeCount(&b, FALSE) == FALSE);       /* only that one */
    CHECK(MsgIrqpBrakeCount(&b, TRUE) == FALSE);

    /* A claimed entry restarts the run. */
    memset(&b, 0, sizeof(b));
    b.At = 16;
    for (k = 0; k < 15; k++) {
        MsgIrqpBrakeCount(&b, FALSE);
    }
    MsgIrqpBrakeCount(&b, TRUE);
    CHECK(b.Run == 0 && b.Braked == 0 && b.Stray == 15);
    for (k = 0; k < 15; k++) {
        MsgIrqpBrakeCount(&b, FALSE);
    }
    CHECK(b.Run == 15 && b.Braked == 0);

    /* A threshold lowered below a run already counted (a member left a
     * shared claim) trips at the next unclaimed entry. */
    memset(&b, 0, sizeof(b));
    b.At = MsgIrqpBrakeThreshold(16, 2);
    for (k = 0; k < 20; k++) {
        MsgIrqpBrakeCount(&b, FALSE);
    }
    CHECK(b.Run == 20 && b.Braked == 0);
    b.At = MsgIrqpBrakeThreshold(16, 1);
    CHECK(b.Braked == 0);                           /* the store alone trips nothing */
    MsgIrqpBrakeCount(&b, FALSE);
    CHECK(b.Run == 21 && b.Braked == 1);

    /* A raised threshold (a member joined) does not trip. */
    memset(&b, 0, sizeof(b));
    b.At = 16;
    for (k = 0; k < 15; k++) {
        MsgIrqpBrakeCount(&b, FALSE);
    }
    b.At = 32;
    MsgIrqpBrakeCount(&b, FALSE);
    CHECK(b.Run == 16 && b.Braked == 0);

    /* Off: counts, never trips; the run stops at its maximum. */
    memset(&b, 0, sizeof(b));
    for (k = 0; k < 100; k++) {
        MsgIrqpBrakeCount(&b, FALSE);
    }
    CHECK(b.Run == 100 && b.Braked == 0);
    b.Run = 0x7FFFFFFE;
    MsgIrqpBrakeCount(&b, FALSE);
    CHECK(b.Run == 0x7FFFFFFF && b.Braked == 0);
    MsgIrqpBrakeCount(&b, FALSE);
    CHECK(b.Run == 0x7FFFFFFF && b.Braked == 0);
    b.At = 0x7FFFFFFFUL;                            /* saturated threshold, run at it */
    MsgIrqpBrakeCount(&b, FALSE);
    CHECK(b.Run == 0x7FFFFFFF && b.Braked == 1);

    /* Two CPUs (the hook stands in for the other one). An unclaimed entry
     * that read a run just below the threshold must not overwrite a reset
     * a claimed entry made meanwhile: it counts again from zero. */
    memset(&b, 0, sizeof(b));
    b.At = 16;
    b.Run = 15;
    BrakeHookRan = 0;
    BrakeHookDo = 1;
    MsgIrqpBrakeCount(&b, FALSE);
    CHECK(BrakeHookRan == 1 && b.Run == 1 && b.Braked == 0);
    /* Two unclaimed entries at once: both are counted, and the one that
     * takes the run to the threshold trips. */
    memset(&b, 0, sizeof(b));
    b.At = 16;
    b.Run = 14;
    BrakeHookRan = 0;
    BrakeHookDo = 2;
    MsgIrqpBrakeCount(&b, FALSE);
    CHECK(BrakeHookRan == 1 && b.Run == 16 && b.Braked == 1);
    /* A claimed entry whose reset loses to an unclaimed count resets again. */
    memset(&b, 0, sizeof(b));
    b.At = 16;
    b.Run = 5;
    BrakeHookRan = 0;
    BrakeHookDo = 2;
    MsgIrqpBrakeCount(&b, TRUE);
    CHECK(BrakeHookRan == 1 && b.Run == 0 && b.Braked == 0);
    /* A claimed entry that finds the run already reset writes nothing. */
    b.Run = 5;
    BrakeHookDo = 1;
    MsgIrqpBrakeCount(&b, TRUE);
    CHECK(b.Run == 0);

    /* The compare-exchange itself. */
    b.Run = 5;
    CHECK(MsgIrqpCas(&b.Run, 9, 4) == 5 && b.Run == 5);
    CHECK(MsgIrqpCas(&b.Run, 9, 5) == 5 && b.Run == 9);
}

/* The candidate list and the picker's sources (record 05, section 2.3). */
static void TestIsaPicker(void)
{
    static const UCHAR never[] = { 0, 1, 2, 8, 9, 12, 13, 14, 15 };
    UCHAR order[MSGIRQ_ISA_MAX_CANDIDATES];
    UCHAR cand[MSGIRQ_ISA_MAX_CANDIDATES + 1];
    UCHAR madt[44 + 8 + 10 + 10 + 10 + 3];
    MSGIRQP_ISA_PICK k;
    ULONG count = 0;
    ULONG i;

    CHECK(MsgIrqpIsaOrder(cand, 0, order, &count) && count == 7 && order[0] == 10 &&
          order[1] == 11 && order[2] == 5 && order[3] == 7 && order[4] == 6 && order[5] == 3 &&
          order[6] == 4);
    cand[0] = 7;
    cand[1] = 3;
    CHECK(MsgIrqpIsaOrder(cand, 2, order, &count) && count == 2 && order[0] == 7 && order[1] == 3);
    cand[1] = 7;
    CHECK(!MsgIrqpIsaOrder(cand, 2, order, &count));            /* listed twice */
    cand[1] = 16;
    CHECK(!MsgIrqpIsaOrder(cand, 2, order, &count));            /* above 15 */
    for (i = 0; i < sizeof(never); i++) {
        cand[1] = never[i];
        CHECK(!MsgIrqpIsaOrder(cand, 2, order, &count));        /* the never set */
    }
    CHECK(!MsgIrqpIsaOrder(cand, MSGIRQ_ISA_MAX_CANDIDATES + 1, order, &count));

    /* A MADT with a local APIC entry (type 0, 8 bytes), the usual 0-to-2
     * override, IRQ 9 level and an override of 5 to GSI 20, then a
     * truncated entry that must end the walk. */
    memset(madt, 0, sizeof(madt));
    madt[44] = 0;  madt[45] = 8;
    madt[52] = 2;  madt[53] = 10; madt[55] = 0; madt[56] = 2;
    madt[62] = 2;  madt[63] = 10; madt[65] = 9; madt[66] = 9;
    madt[72] = 2;  madt[73] = 10; madt[75] = 5; madt[76] = 20;
    madt[82] = 2;  madt[83] = 10; madt[84] = 0;                 /* 3 bytes left of 10 */
    memset(&k, 0, sizeof(k));
    MsgIrqpIsaMadt(&k, madt, sizeof(madt));
    CHECK(k.Override == ((1UL << 0) | (1UL << 2) | (1UL << 9) | (1UL << 5)));
    CHECK(k.OverrideGsi[0] == 2 && k.OverrideGsi[2] == 2 && k.OverrideGsi[5] == 20);
    memset(&k, 0, sizeof(k));
    madt[53] = 0;                                               /* a zero length ends it */
    MsgIrqpIsaMadt(&k, madt, sizeof(madt));
    CHECK(k.Override == 0);
    MsgIrqpIsaMadt(&k, madt, 44);                               /* no entries at all */
    MsgIrqpIsaMadt(&k, madt, 45);
    CHECK(k.Override == 0);

    /* The ELCR: taken only when its must-be-zero bits are zero. */
    memset(&k, 0, sizeof(k));
    MsgIrqpIsaElcrValue(&k, 0x00, 0x0C);
    CHECK(k.Level == 0x0C00 && (k.Sources & MSGIRQ_ISA_SOURCE_ELCR));
    memset(&k, 0, sizeof(k));
    MsgIrqpIsaElcrValue(&k, 0xFF, 0xFF);
    CHECK(k.Level == 0 && k.Sources == 0 && k.Elcr == 0xFFFF);
    memset(&k, 0, sizeof(k));
    MsgIrqpIsaElcrValue(&k, 0x04, 0x0C);                        /* IRQ 2 level: not an ELCR */
    CHECK(k.Level == 0 && k.Sources == 0);
    memset(&k, 0, sizeof(k));
    MsgIrqpIsaElcrValue(&k, 0x20, 0x20);                        /* IRQ 13 level: not an ELCR */
    CHECK(k.Level == 0 && k.Sources == 0);

    /* The first reason that applies, in section 2.3's order. */
    memset(&k, 0, sizeof(k));
    k.Sci = 10;
    k.Override = (1UL << 9) | (1UL << 10) | (1UL << 11);
    k.OverrideGsi[11] = 11;
    k.Elcr = k.Level = (1UL << 11) | (1UL << 5);
    k.Configured = (1UL << 5) | (1UL << 4);
    k.Possible = (1UL << 4) | (1UL << 3);
    k.Pirq = (1UL << 3) | (1UL << 7);
    k.PirqOffset[7] = 0x62;
    MsgIrqpIsaReasons(&k, FALSE, 0);
    CHECK(k.Reason[9] == MSGIRQ_ISA_NEVER && k.Reason[0] == MSGIRQ_ISA_NEVER);
    CHECK(k.Reason[10] == MSGIRQ_ISA_SCI);
    CHECK(k.Reason[11] == MSGIRQ_ISA_OVERRIDE && k.Detail[11] == 11);
    CHECK(k.Reason[5] == MSGIRQ_ISA_LEVEL && k.Detail[5] == k.Elcr);
    CHECK(k.Reason[4] == MSGIRQ_ISA_CONFIGURED);
    CHECK(k.Reason[3] == MSGIRQ_ISA_POSSIBLE);
    CHECK(k.Reason[7] == MSGIRQ_ISA_PIRQ && k.Detail[7] == 0x62);
    CHECK(k.Reason[6] == MSGIRQ_ISA_NOT_TRIED);
    /* The user's choice skips only the possible configurations. */
    memset(k.Reason, 0, sizeof(k.Reason));
    MsgIrqpIsaReasons(&k, TRUE, 0);
    CHECK(k.Reason[3] == MSGIRQ_ISA_PIRQ && k.Reason[4] == MSGIRQ_ISA_CONFIGURED &&
          k.Reason[10] == MSGIRQ_ISA_SCI && k.Reason[9] == MSGIRQ_ISA_NEVER);
    /* The client's exclusion (section 2.11) comes after every source: it
     * marks only an IRQ nothing else excludes, and the sources keep their
     * own reasons. */
    memset(k.Reason, 0, sizeof(k.Reason));
    MsgIrqpIsaReasons(&k, FALSE, (1UL << 6) | (1UL << 5) | (1UL << 9) | (1UL << 3));
    CHECK(k.Reason[6] == MSGIRQ_ISA_EXCLUDED && k.Detail[6] == 0);
    CHECK(k.Reason[5] == MSGIRQ_ISA_LEVEL && k.Reason[9] == MSGIRQ_ISA_NEVER &&
          k.Reason[3] == MSGIRQ_ISA_POSSIBLE);
    /* With the user's choice, an IRQ only a possible configuration names
     * and the client excludes is the client's exclusion. */
    memset(&k, 0, sizeof(k));
    k.Sci = 0xFFFFFFFFUL;
    k.Possible = 1UL << 3;
    MsgIrqpIsaReasons(&k, TRUE, 1UL << 3);
    CHECK(k.Reason[3] == MSGIRQ_ISA_EXCLUDED && k.Reason[4] == MSGIRQ_ISA_NOT_TRIED);
    /* No FADT read: no IRQ is the SCI. */
    memset(&k, 0, sizeof(k));
    k.Sci = 0xFFFFFFFFUL;
    MsgIrqpIsaReasons(&k, FALSE, 0);
    CHECK(k.Reason[10] == MSGIRQ_ISA_NOT_TRIED && k.Reason[3] == MSGIRQ_ISA_NOT_TRIED);

    /* Which claim to join (section 2.8). */
    {
        static const UCHAR ord[] = { 10, 11, 5, 7, 6, 3, 4 };
        UCHAR one[1];
        UCHAR reason[16];
        ULONG members[16];
        ULONG caps[16];
        ULONG full;
        ULONG cap;
        ULONG i;

        memset(reason, 0, sizeof(reason));
        memset(members, 0, sizeof(members));
        for (i = 0; i < 16; i++) {
            caps[i] = 2;
        }
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, FALSE, &full) == 0 && full == 0);
        members[3] = 1;
        reason[3] = MSGIRQ_ISA_CONFLICT;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, FALSE, &full) == 3 && full == 0);
        /* The fewest members first, then the caller's order. */
        members[5] = 1;
        reason[5] = MSGIRQ_ISA_CONFLICT;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, FALSE, &full) == 5);
        members[5] = 2;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, FALSE, &full) == 3 && full == 5);
        /* Full everywhere: none, and the full one named. */
        members[3] = 2;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, FALSE, &full) == 0 && full == 5);
        /* A reason of the picker's own is never joined over. */
        members[3] = 1;
        members[5] = 0;
        reason[3] = MSGIRQ_ISA_CONFIGURED;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, FALSE, &full) == 0 && full == 0);
        reason[3] = MSGIRQ_ISA_LEVEL;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, FALSE, &full) == 0);
        reason[3] = MSGIRQ_ISA_NOT_TRIED;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, FALSE, &full) == 0);
        /* A forced IRQ joins only a claim on that IRQ. */
        reason[3] = MSGIRQ_ISA_CONFLICT;
        one[0] = 7;
        CHECK(MsgIrqpIsaJoinChoice(one, 1, reason, members, caps, FALSE, &full) == 0 && full == 0);
        one[0] = 3;
        CHECK(MsgIrqpIsaJoinChoice(one, 1, reason, members, caps, FALSE, &full) == 3);
        members[3] = 2;
        CHECK(MsgIrqpIsaJoinChoice(one, 1, reason, members, caps, FALSE, &full) == 0 && full == 3);
        /* The cap is the claim's (section 2.11): a claim that allows
         * three takes a third member and refuses a fourth; a claim with
         * no room is passed over for one with room. */
        caps[3] = 3;
        CHECK(MsgIrqpIsaJoinChoice(one, 1, reason, members, caps, FALSE, &full) == 3 && full == 0);
        members[3] = 3;
        CHECK(MsgIrqpIsaJoinChoice(one, 1, reason, members, caps, FALSE, &full) == 0 && full == 3);
        members[5] = 7;
        caps[5] = 8;
        reason[5] = MSGIRQ_ISA_CONFLICT;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, FALSE, &full) == 5 && full == 3);
        members[5] = 8;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, FALSE, &full) == 0 && full == 5);
        /* The largest cap, 16 (owner, 2026-11-13): the claim takes its
         * ninth to sixteenth members and refuses a seventeenth; between
         * two claims with room the fewer members wins whatever the counts
         * above 8, and a claim of 15 is passed over for one of 9. */
        memset(reason, 0, sizeof(reason));
        memset(members, 0, sizeof(members));
        for (i = 0; i < 16; i++) {
            caps[i] = 16;
        }
        reason[3] = MSGIRQ_ISA_CONFLICT;
        one[0] = 3;
        for (i = 1; i < 16; i++) {
            members[3] = i;
            CHECK(MsgIrqpIsaJoinChoice(one, 1, reason, members, caps, FALSE, &full) == 3 && full == 0);
        }
        members[3] = 16;
        CHECK(MsgIrqpIsaJoinChoice(one, 1, reason, members, caps, FALSE, &full) == 0 && full == 3);
        members[3] = 15;
        members[5] = 9;
        reason[5] = MSGIRQ_ISA_CONFLICT;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, FALSE, &full) == 5 && full == 0);
        members[5] = 16;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, FALSE, &full) == 3 && full == 5);
        members[3] = 16;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, FALSE, &full) == 0 && full == 5);
        /* A claim of 9 whose cap a 16-asking joiner meets at the claim's
         * own 9 (the lower of the two) is full. */
        members[3] = 9;
        caps[3] = 9;
        members[5] = 0;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, FALSE, &full) == 0 && full == 3);

        /* Shared line first (section 2.12): before anything is reported,
         * so a claim's IRQ is joined where no source excluded it
         * (NOT_TRIED), never over a reason of the picker's own nor over
         * a CONFLICT (there is none yet); the fullest with room first,
         * ties in the caller's order. Own-first on the same facts takes
         * the emptiest. */
        memset(reason, MSGIRQ_ISA_NOT_TRIED, sizeof(reason));
        memset(members, 0, sizeof(members));
        for (i = 0; i < 16; i++) {
            caps[i] = 4;
        }
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, TRUE, &full) == 0 && full == 0);
        members[3] = 1;                             /* order 10, 11, 5, 7, 6, 3, 4 */
        members[7] = 3;
        members[11] = 2;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, TRUE, &full) == 7 && full == 0);
        members[7] = 4;                             /* full: the next fullest */
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, TRUE, &full) == 11 && full == 7);
        members[3] = 2;                             /* a tie: the caller's order (11 before 3) */
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, TRUE, &full) == 11 && full == 7);
        /* The same facts reported as conflicts: own-first takes the
         * emptiest, shared-first none (it runs before any report). */
        reason[3] = reason[7] = reason[11] = MSGIRQ_ISA_CONFLICT;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, FALSE, &full) == 11 && full == 7);
        members[3] = 1;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, FALSE, &full) == 3);
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, TRUE, &full) == 0 && full == 0);
        reason[3] = reason[7] = reason[11] = MSGIRQ_ISA_NOT_TRIED;
        /* A reason of a source (here the client's exclusion and a level
         * bit) is never joined over, shared-first or not. */
        reason[11] = MSGIRQ_ISA_EXCLUDED;
        reason[3] = MSGIRQ_ISA_LEVEL;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, TRUE, &full) == 0 && full == 7);
        reason[11] = reason[3] = MSGIRQ_ISA_NOT_TRIED;
        /* A forced single IRQ joins only its own line; an IRQ not among
         * the candidates is never joined. */
        one[0] = 3;
        CHECK(MsgIrqpIsaJoinChoice(one, 1, reason, members, caps, TRUE, &full) == 3 && full == 0);
        one[0] = 7;
        CHECK(MsgIrqpIsaJoinChoice(one, 1, reason, members, caps, TRUE, &full) == 0 && full == 7);
        members[12] = 3;                            /* 12 is not in the order */
        members[11] = 0;
        members[3] = 0;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, TRUE, &full) == 0 && full == 7);
        /* Sixteen: N functions in turn with cap N fill one line, then a
         * fresh one (the members set below stand in for the IRQ of its
         * own the call then takes). */
        memset(members, 0, sizeof(members));
        for (i = 0; i < 16; i++) {
            caps[i] = 16;
        }
        members[10] = 1;                            /* the first function's own IRQ */
        for (i = 2; i <= 16; i++) {
            CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, TRUE, &full) == 10);
            members[10]++;
        }
        CHECK(members[10] == 16 &&
              MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, TRUE, &full) == 0 && full == 10);
        members[11] = 1;                            /* the seventeenth's own */
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, TRUE, &full) == 11 && full == 10);
        /* A member of the full line leaves; the fullest with room is that
         * line again (15 against 1): no memory of who was where. */
        members[10] = 15;
        CHECK(MsgIrqpIsaJoinChoice(ord, 7, reason, members, caps, TRUE, &full) == 10);

        /* The range of the cap a call may ask for: 0 is the default, 2. */
        cap = 99;
        CHECK(MsgIrqpIsaCap(0, &cap) && cap == 2);
        CHECK(MsgIrqpIsaCap(2, &cap) && cap == 2);
        CHECK(MsgIrqpIsaCap(8, &cap) && cap == 8);
        CHECK(MsgIrqpIsaCap(9, &cap) && cap == 9);
        CHECK(MsgIrqpIsaCap(16, &cap) && cap == 16);
        CHECK(MSGIRQP_ISA_MAX_MEMBERS == 16 && MSGIRQP_ISA_DEFAULT_MEMBERS == 2);
        cap = 99;
        CHECK(!MsgIrqpIsaCap(1, &cap) && !MsgIrqpIsaCap(17, &cap) &&
              !MsgIrqpIsaCap(0xFFFFFFFFUL, &cap) && cap == 99);
    }

    /* The signature's text: the name, the header's version, the holder. */
    CHECK(strcmp(MSI4NT_SIGNATURE, "msi4nt 1 (c) 2026 Yeo Kheng Meng") == 0 && MSI4NT_VERSION == 1);
    /* The header's version: the integer is the major number, the string
     * and the comparable number follow the three parts, the date is ISO. */
    {
        unsigned int ma = 0, mi = 0, pa = 0;
        char tail = 0;
        CHECK(MSI4NT_VERSION == MSI4NT_VERSION_MAJOR);
        CHECK(sscanf(MSI4NT_VERSION_STRING, "%u.%u.%u%c", &ma, &mi, &pa, &tail) == 3 &&
              ma == MSI4NT_VERSION_MAJOR && mi == MSI4NT_VERSION_MINOR &&
              pa == MSI4NT_VERSION_PATCH);
        CHECK(MSI4NT_VERSION_NUM == ma * 10000UL + mi * 100UL + pa);
        CHECK(strlen(MSI4NT_DATE) == 10 && MSI4NT_DATE[4] == '-' && MSI4NT_DATE[7] == '-');
    }
    CHECK(MsgIrqpLe16((const UCHAR *)"\x34\x12") == 0x1234);
    CHECK(MsgIrqpLe32((const UCHAR *)"\x78\x56\x34\x12") == 0x12345678UL);
    CHECK(MsgIrqpSumZero((const UCHAR *)"\x01\xFF", 2) && !MsgIrqpSumZero((const UCHAR *)"\x01\xFE", 2));
}

/* ------------------------------------------------------------------ */
/* The second pool (record 05, section 2.9): a fake machine            */
/* ------------------------------------------------------------------ */

/* What the HAL, the arbiter and the inputs of a machine do, for the four
 * operations of the upper claim; and a log of what the library did. */
typedef struct {
    UCHAR exists[256];          /* the HAL translates the input */
    UCHAR notapic[256];         /* ... to a vector that is not an APIC-mode one */
    UCHAR noline[256];          /* ... to a vector with no processor to take it */
    UCHAR conflict[256];        /* 1: the report fails with a conflict; 2: it succeeds with the flag */
    UCHAR nomem[256];           /* the report fails for want of memory */
    UCHAR refused[256];         /* the report's list is refused */
    UCHAR held[256];            /* the listen's connect fails */
    UCHAR heard[256];           /* the listen hears this many */
    UCHAR listenmem[256];       /* the listen cannot allocate */
    UCHAR stuck[256];           /* the withdrawal fails */
    int translated[256];
    int vectors;                /* translations that gave a vector: each may have cost the
                                   HAL one for the rest of the boot */
    int twice;                  /* an input translated a second time in one call */
    int fresh;                  /* the input whose translation succeeded last, nothing else
                                   done since; 0: none */
    int order[64];              /* the inputs reported, in order */
    int reports;
    int withdrawals;
    int listens;
    int now;                    /* the input reported at this moment, or 0 */
    int persists;               /* the record's writes */
    int persistFailAt;          /* this write fails (1-based); 0: none */
    int persistFailFrom;        /* this write and every later one fail; 0: none */
    ULONG ledger[8];            /* the set as last written */
    int checkLedger;            /* count translations of an input the record lacks */
    int unrecorded;
    int bad;                    /* a report not immediately preceded by a successful
                                   translation of that input, a second report over one in
                                   place, a listen or withdrawal without a report */
} MACH;

static void MachInit(MACH *m, ULONG inputs)
{
    ULONG n;

    memset(m, 0, sizeof(*m));
    for (n = 0; n < inputs && n < 256; n++) {
        m->exists[n] = 1;
    }
}

static ULONG MachTranslate(PVOID c, ULONG n, ULONG *detail)
{
    MACH *m = (MACH *)c;

    if (m->checkLedger && !MsgIrqpBit(m->ledger, n)) {
        m->unrecorded++;                        /* translated before it was charged */
    }
    if (m->translated[n]++ != 0) {
        m->twice++;
    }
    m->fresh = 0;
    if (!m->exists[n]) {
        *detail = 0;
        return MSGIRQP_OP_NONE;
    }
    m->vectors++;
    if (m->notapic[n]) {
        *detail = 0x30 + (n & 0xF);
        return MSGIRQP_OP_NOT_APIC;
    }
    if (m->noline[n]) {
        *detail = 0x100 + n;
        return MSGIRQP_OP_NONE;
    }
    *detail = 0x100 + n;
    m->fresh = (int)n;
    return MSGIRQP_OP_OK;
}

static ULONG MachReport(PVOID c, ULONG n, ULONG *detail)
{
    MACH *m = (MACH *)c;

    if (m->fresh != (int)n || m->now != 0) {
        m->bad++;
    }
    m->fresh = 0;
    if (m->reports < 64) {
        m->order[m->reports] = (int)n;
    }
    m->reports++;
    if (m->conflict[n] == 1) {
        *detail = 0xC0000018UL;
        return MSGIRQP_OP_CONFLICT;
    }
    if (m->nomem[n]) {
        *detail = 0xC000009AUL;
        return MSGIRQP_OP_NO_MEMORY;
    }
    if (m->refused[n]) {
        *detail = 0xC000000DUL;
        return MSGIRQP_OP_REFUSED;
    }
    m->now = (int)n;
    *detail = 0;
    return m->conflict[n] == 2 ? MSGIRQP_OP_HELD : MSGIRQP_OP_OK;
}

static ULONG MachWithdraw(PVOID c, ULONG n, ULONG *detail)
{
    MACH *m = (MACH *)c;

    if (m->now != (int)n) {
        m->bad++;
    }
    m->fresh = 0;
    m->withdrawals++;
    if (m->stuck[n]) {
        *detail = 0xC0000001UL;
        return MSGIRQP_OP_REFUSED;
    }
    m->now = 0;
    *detail = 0;
    return MSGIRQP_OP_OK;
}

static ULONG MachListen(PVOID c, ULONG n, ULONG *detail)
{
    MACH *m = (MACH *)c;

    if (m->now != (int)n) {
        m->bad++;
    }
    m->fresh = 0;
    m->listens++;
    if (m->listenmem[n]) {
        *detail = 0xC000009AUL;
        return MSGIRQP_OP_NO_MEMORY;
    }
    if (m->held[n]) {
        *detail = 0xC000000DUL;
        return MSGIRQP_OP_HELD;
    }
    if (m->heard[n]) {
        *detail = m->heard[n];
        return MSGIRQP_OP_HEARD;
    }
    return MSGIRQP_OP_OK;
}

static ULONG MachPersist(PVOID c, const MSGIRQP_HIGH_SPENT *s, ULONG *detail)
{
    MACH *m = (MACH *)c;

    m->persists++;
    if ((m->persistFailAt != 0 && m->persists == m->persistFailAt) ||
        (m->persistFailFrom != 0 && m->persists >= m->persistFailFrom)) {
        *detail = 0xC000009AUL;
        return MSGIRQP_OP_REFUSED;
    }
    memcpy(m->ledger, s->Inputs, sizeof(m->ledger));
    *detail = 0;
    return MSGIRQP_OP_OK;
}

static MSGIRQP_HIGH_OPS MachOps(MACH *m)
{
    MSGIRQP_HIGH_OPS o;

    o.Context = m;
    o.Translate = MachTranslate;
    o.Report = MachReport;
    o.Withdraw = MachWithdraw;
    o.Listen = MachListen;
    o.Persist = MachPersist;
    return o;
}

/* A MADT with the given I/O APIC bases (type 1), override targets (type
 * 2) and NMI sources (type 3). Returns its length. */
static ULONG MakeMadt(UCHAR *t, const ULONG *bases, ULONG nbases, const ULONG *ovr, ULONG novr,
                      const ULONG *nmi, ULONG nnmi)
{
    ULONG off = 44;
    ULONG k;

    memset(t, 0, 44);
    for (k = 0; k < nbases; k++, off += 12) {
        memset(t + off, 0, 12);
        t[off] = 1;
        t[off + 1] = 12;
        t[off + 2] = (UCHAR)k;
        t[off + 8] = (UCHAR)bases[k];
        t[off + 9] = (UCHAR)(bases[k] >> 8);
        t[off + 10] = (UCHAR)(bases[k] >> 16);
        t[off + 11] = (UCHAR)(bases[k] >> 24);
    }
    for (k = 0; k < novr; k++, off += 10) {
        memset(t + off, 0, 10);
        t[off] = 2;
        t[off + 1] = 10;
        t[off + 3] = 9;
        t[off + 4] = (UCHAR)ovr[k];
        t[off + 5] = (UCHAR)(ovr[k] >> 8);
        t[off + 6] = (UCHAR)(ovr[k] >> 16);
        t[off + 7] = (UCHAR)(ovr[k] >> 24);
    }
    for (k = 0; k < nnmi; k++, off += 8) {
        memset(t + off, 0, 8);
        t[off] = 3;
        t[off + 1] = 8;
        t[off + 4] = (UCHAR)nmi[k];
        t[off + 5] = (UCHAR)(nmi[k] >> 8);
        t[off + 6] = (UCHAR)(nmi[k] >> 16);
        t[off + 7] = (UCHAR)(nmi[k] >> 24);
    }
    return off;
}

/* A driver's RegistryPath, as DriverEntry receives it. */
static unsigned short TestPathText[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\msgtest";
static UNICODE_STRING TestPath = { sizeof(TestPathText) - 2, sizeof(TestPathText), TestPathText };

/* The options of a call, full size; with the upper pool, the path too. */
static void Opt(MSGIRQ_ISA_PARAMS *o, ULONG pools, ULONG first, ULONG last)
{
    memset(o, 0, sizeof(*o));
    o->Size = sizeof(*o);
    o->Pools = pools;
    o->HighFirst = first;
    o->HighLast = last;
    o->RegistryPath = (pools & MSGIRQ_POOL_HIGH) ? &TestPath : NULL;
}

/* The machine of the legs: a wide IOAPIC (or two), the devices declared
 * at 30, 33 and 40 with a boot and a possible configuration each, and
 * the PCI devices' requirement for any interrupt. */
static void DeclareLegs(MSGIRQP_HIGH *h)
{
    static const ULONG decl[] = { 30, 33, 40 };
    ULONG k;

    for (k = 0; k < 3; k++) {
        MsgIrqpHighMarkCm(h, decl[k], decl[k]);
        MsgIrqpHighMarkIo(h, decl[k], decl[k]);
    }
    MsgIrqpHighMarkIo(h, 0, 0xFF);
    MsgIrqpHighMarkCm(h, 11, 11);
    MsgIrqpHighMarkCm(h, 21, 21);
}

static ULONG stepIsa, stepHigh, stepJoin, stepFirst;
static int stepCalls[4];
static int stepOrder[4];
static int stepN;
static ULONG StepFirst(PVOID c)
{
    (void)c;
    stepCalls[3]++;
    stepOrder[stepN++] = 3;
    return stepFirst;
}
static ULONG StepIsa(PVOID c)
{
    (void)c;
    stepCalls[0]++;
    stepOrder[stepN++] = 0;
    return stepIsa;
}
static ULONG StepHigh(PVOID c)
{
    (void)c;
    stepCalls[1]++;
    stepOrder[stepN++] = 1;
    return stepHigh;
}
static ULONG StepJoin(PVOID c)
{
    (void)c;
    stepCalls[2]++;
    stepOrder[stepN++] = 2;
    return stepJoin;
}
static ULONG Run(ULONG pools, ULONG scan, BOOLEAN share, ULONG isa, ULONG high, ULONG join,
                 ULONG *scanned, ULONG *from)
{
    stepIsa = isa;
    stepHigh = high;
    stepJoin = join;
    memset(stepCalls, 0, sizeof(stepCalls));
    stepN = 0;
    return MsgIrqpPoolRun(pools, scan, share, NULL, StepIsa, StepHigh, StepJoin, NULL, scanned, from);
}
/* Shared line first (record 05, section 2.12): the first join's result. */
static ULONG RunFirst(ULONG pools, ULONG scan, BOOLEAN share, ULONG first, ULONG isa, ULONG high,
                      ULONG join, ULONG *scanned, ULONG *from)
{
    stepIsa = isa;
    stepHigh = high;
    stepJoin = join;
    stepFirst = first;
    memset(stepCalls, 0, sizeof(stepCalls));
    stepN = 0;
    return MsgIrqpPoolRun(pools, scan, share, StepFirst, StepIsa, StepHigh, StepJoin, NULL, scanned, from);
}

static void TestPools(void)
{
    static const ULONG one[] = { 0 };
    static const ULONG two[] = { 0, 24 };
    static const ULONG gap[] = { 0, 64 };
    static const ULONG rev[] = { 24, 0 };
    static const ULONG high[] = { 32 };
    static const ULONG wide[] = { 0, 0x100, 0x1000018UL };
    static const ULONG same[] = { 0, 24, 24 };
    static UCHAR madt[44 + 40 * 12 + 64];
    static MSGIRQP_HIGH h;
    static MACH m;
    MSGIRQP_HIGH_SPENT spent;
    MSGIRQ_ISA_PARAMS o;
    MSGIRQP_POOLS p;
    MSGIRQP_HIGH_OPS ops;
    ULONG bases[40];
    ULONG ovr[2];
    ULONG nmi[1];
    ULONG len;
    ULONG n;
    ULONG input;
    ULONG fresh;
    ULONG scanned;
    ULONG from;
    ULONG st;

    /* ---- the call's choice of pools (sections 2.9 and 2.11) ---- */
    /* Pools 0 and an earlier client's structure: the ISA IRQs only, in
     * the library's order, and no upper range. */
    Opt(&o, 0, 0, 0);
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.Pools == MSGIRQ_POOL_ISA && p.IsaCount == 7 &&
          p.IsaOrder[0] == 10 && p.HighCount == 0 && !p.Listed && p.First == 0 && p.Last == 0);
    Opt(&o, MSGIRQ_POOL_HIGH, 30, 40);
    o.HighIoApics = 2;
    o.HighExcludeCount = 9;
    o.Size = MSGIRQ_ISA_PARAMS_V1_SIZE;             /* the new fields are not the caller's */
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.Pools == MSGIRQ_POOL_ISA && p.First == 0 && p.IoApics == 0 &&
          p.ExcludeCount == 0 && p.IsaCount == 7);
    o.Size = sizeof(o) - 1;                         /* anything short of the full size */
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.Pools == MSGIRQ_POOL_ISA && p.First == 0);
    /* ... but the claim takes only the earlier size exactly, or the
     * present size or more: a size between is refused, so an upper-pool
     * request is never read as an ISA one. An earlier draft's layout
     * (100 and 388 bytes on x86, before HighBudget) was never released. */
    CHECK(MsgIrqpIsaSizes(MSGIRQ_ISA_PARAMS_V1_SIZE, 0, FALSE) &&
          MsgIrqpIsaSizes(sizeof(MSGIRQ_ISA_PARAMS), 0, FALSE) &&
          MsgIrqpIsaSizes(sizeof(MSGIRQ_ISA_PARAMS) + 8, 0, FALSE));
    CHECK(!MsgIrqpIsaSizes(MSGIRQ_ISA_PARAMS_V1_SIZE - 4, 0, FALSE) &&
          !MsgIrqpIsaSizes(MSGIRQ_ISA_PARAMS_V1_SIZE + 4, 0, FALSE) &&
          !MsgIrqpIsaSizes(100, 0, FALSE) && !MsgIrqpIsaSizes(sizeof(MSGIRQ_ISA_PARAMS) - 1, 0, FALSE) &&
          !MsgIrqpIsaSizes(0, 0, FALSE));
    CHECK(MsgIrqpIsaSizes(MSGIRQ_ISA_PARAMS_V1_SIZE, MSGIRQ_ISA_RESULT_V1_SIZE, TRUE) &&
          MsgIrqpIsaSizes(sizeof(MSGIRQ_ISA_PARAMS), MSGIRQ_ISA_RESULT_V1_SIZE, TRUE) &&
          MsgIrqpIsaSizes(MSGIRQ_ISA_PARAMS_V1_SIZE, sizeof(MSGIRQ_ISA_RESULT), TRUE) &&
          MsgIrqpIsaSizes(sizeof(MSGIRQ_ISA_PARAMS), sizeof(MSGIRQ_ISA_RESULT) + 4, TRUE));
    CHECK(!MsgIrqpIsaSizes(sizeof(MSGIRQ_ISA_PARAMS), 388, TRUE) &&
          !MsgIrqpIsaSizes(sizeof(MSGIRQ_ISA_PARAMS), MSGIRQ_ISA_RESULT_V1_SIZE + 8, TRUE) &&
          !MsgIrqpIsaSizes(sizeof(MSGIRQ_ISA_PARAMS), MSGIRQ_ISA_RESULT_V1_SIZE - 4, TRUE) &&
          !MsgIrqpIsaSizes(sizeof(MSGIRQ_ISA_PARAMS), sizeof(MSGIRQ_ISA_RESULT) - 1, TRUE));
#if defined(MSI4NT_AMD64)
    CHECK(MSGIRQ_ISA_PARAMS_V1_SIZE == 56 && sizeof(MSGIRQ_ISA_PARAMS) == 120);
#else
    CHECK(MSGIRQ_ISA_PARAMS_V1_SIZE == 48 && sizeof(MSGIRQ_ISA_PARAMS) == 108);
#endif
    CHECK(MSGIRQ_ISA_RESULT_V1_SIZE == 100 && sizeof(MSGIRQ_ISA_RESULT) == 400);
    Opt(&o, MSGIRQ_POOL_ISA, 0, 0);
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.Pools == MSGIRQ_POOL_ISA);
    Opt(&o, MSGIRQ_POOL_HIGH, 0, 0);
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.Pools == MSGIRQ_POOL_HIGH && p.First == 24 && p.Last == 255 &&
          p.IsaCount == 0 && p.HighCount == 0 && !p.Listed);
    Opt(&o, MSGIRQ_POOL_ISA | MSGIRQ_POOL_HIGH, 0, 0);
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.Pools == 3 && p.First == 24 && p.Last == 255 && p.IsaCount == 7);
    Opt(&o, 4, 0, 0);
    CHECK(!MsgIrqpPoolCheck(&o, &p));               /* an unknown pool */
    Opt(&o, 7, 0, 0);
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    /* The range: 24 <= first <= last <= 255, or both zero. */
    Opt(&o, MSGIRQ_POOL_HIGH, 24, 24);
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.First == 24 && p.Last == 24);
    Opt(&o, MSGIRQ_POOL_HIGH, 255, 255);
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.First == 255 && p.Last == 255);
    Opt(&o, MSGIRQ_POOL_HIGH, 40, 30);
    CHECK(!MsgIrqpPoolCheck(&o, &p));               /* inverted */
    Opt(&o, MSGIRQ_POOL_HIGH, 23, 30);
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    Opt(&o, MSGIRQ_POOL_HIGH, 0, 30);
    CHECK(!MsgIrqpPoolCheck(&o, &p));               /* one end left zero */
    Opt(&o, MSGIRQ_POOL_HIGH, 30, 0);
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    Opt(&o, MSGIRQ_POOL_HIGH, 30, 256);
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    /* A range, an IOAPIC choice or an exclusion without the upper pool. */
    Opt(&o, MSGIRQ_POOL_ISA, 24, 255);
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    Opt(&o, 0, 0, 40);
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    Opt(&o, MSGIRQ_POOL_ISA, 0, 0);
    o.HighIoApics = 1;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    Opt(&o, 0, 0, 0);
    o.HighExcludeCount = 1;
    o.HighExclude[0].First = 30;
    o.HighExclude[0].Last = 31;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    /* The exclusions: at most four, each in 24..255 and not inverted. */
    Opt(&o, MSGIRQ_POOL_HIGH, 0, 0);
    o.HighExcludeCount = 4;
    for (n = 0; n < 4; n++) {
        o.HighExclude[n].First = 30 + 10 * n;
        o.HighExclude[n].Last = 32 + 10 * n;
    }
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.ExcludeCount == 4 && MsgIrqpHighExcluded(&p, 30) &&
          MsgIrqpHighExcluded(&p, 62) && !MsgIrqpHighExcluded(&p, 33) && !MsgIrqpHighExcluded(&p, 29));
    o.HighExcludeCount = 5;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    o.HighExcludeCount = 1;
    o.HighExclude[0].First = 23;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    o.HighExclude[0].First = 40;
    o.HighExclude[0].Last = 39;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    o.HighExclude[0].Last = 256;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    o.HighExclude[0].Last = 255;
    CHECK(MsgIrqpPoolCheck(&o, &p));
    /* Candidates: a list is the whole list across both pools. */
    Opt(&o, 3, 0, 0);
    o.CandidateCount = 4;
    o.Candidates[0] = 40;
    o.Candidates[1] = 7;
    o.Candidates[2] = 26;
    o.Candidates[3] = 3;
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.Listed && p.IsaCount == 2 && p.IsaOrder[0] == 7 &&
          p.IsaOrder[1] == 3 && p.HighCount == 2 && p.HighOrder[0] == 40 && p.HighOrder[1] == 26);
    o.CandidateCount = 1;                           /* only input 40: the ISA pool has no entry */
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.Listed && p.IsaCount == 0 && p.HighCount == 1);
    o.Candidates[0] = 10;                           /* only IRQ 10 */
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.Listed && p.IsaCount == 1 && p.HighCount == 0);
    for (n = 16; n < 24; n++) {
        o.Candidates[0] = (UCHAR)n;                 /* 16..23 are in no pool */
        CHECK(!MsgIrqpPoolCheck(&o, &p));
    }
    o.Candidates[0] = 9;                            /* the never set */
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    o.CandidateCount = 2;
    o.Candidates[0] = 40;
    o.Candidates[1] = 40;                           /* listed twice */
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    o.Candidates[0] = 7;
    o.Candidates[1] = 7;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    o.CandidateCount = 17;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    /* A candidate outside the pools the call chose. */
    Opt(&o, MSGIRQ_POOL_ISA, 0, 0);
    o.CandidateCount = 1;
    o.Candidates[0] = 26;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    Opt(&o, 0, 0, 0);
    o.CandidateCount = 1;
    o.Candidates[0] = 255;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    Opt(&o, MSGIRQ_POOL_HIGH, 0, 0);
    o.CandidateCount = 1;
    o.Candidates[0] = 7;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    /* An upper candidate outside the call's range, or in its exclusions. */
    Opt(&o, MSGIRQ_POOL_HIGH, 24, 47);
    o.CandidateCount = 1;
    o.Candidates[0] = 50;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    o.Candidates[0] = 47;
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.HighCount == 1);
    o.HighExcludeCount = 1;
    o.HighExclude[0].First = 44;
    o.HighExclude[0].Last = 47;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    o.Candidates[0] = 43;
    CHECK(MsgIrqpPoolCheck(&o, &p));

    /* ---- the MADT ---- */
    ovr[0] = 9;
    ovr[1] = 28;
    nmi[0] = 35;
    len = MakeMadt(madt, two, 2, ovr, 2, nmi, 1);
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMadt(&h, madt, len);
    CHECK(h.ApicCount == 2 && h.ApicBase[0] == 0 && h.ApicBase[1] == 24);
    CHECK(MsgIrqpBit(h.Override, 28) && MsgIrqpBit(h.Override, 35) && !MsgIrqpBit(h.Override, 9) &&
          !MsgIrqpBit(h.Override, 24));
    CHECK(MsgIrqpHighOwner(&h, 23) == 0 && MsgIrqpHighOwner(&h, 24) == 1 &&
          MsgIrqpHighOwner(&h, 255) == 1);
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMadt(&h, madt, 44 + 12 + 5);         /* the second entry cut short */
    CHECK(h.ApicCount == 1);
    memset(&h, 0, sizeof(h));
    madt[45] = 0;                                   /* a zero length ends the walk */
    MsgIrqpHighMadt(&h, madt, len);
    CHECK(h.ApicCount == 0 && MsgIrqpHighOwner(&h, 30) == MSGIRQP_HIGH_NONE);
    /* Every byte of a base and of a target counts: an IOAPIC at 100h or
     * at 1000018h owns no input below 256, and an override or an NMI
     * source at 11Eh or 10028h is not input 30 or 40. */
    ovr[0] = 0x11E;
    ovr[1] = 0x10028UL;
    nmi[0] = 0x1000021UL;
    len = MakeMadt(madt, wide, 3, ovr, 2, nmi, 1);
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMadt(&h, madt, len);
    CHECK(h.ApicCount == 3 && h.ApicBase[1] == 0x100 && h.ApicBase[2] == 0x1000018UL);
    CHECK(MsgIrqpHighOwner(&h, 24) == 0 && MsgIrqpHighOwner(&h, 255) == 0);
    for (n = 0; n < 8 && h.Override[n] == 0; n++) {
    }
    CHECK(n == 8);
    /* Two entries with one base: the first of them owns the inputs. */
    len = MakeMadt(madt, same, 3, NULL, 0, NULL, 0);
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMadt(&h, madt, len);
    CHECK(MsgIrqpHighOwner(&h, 30) == 1 && MsgIrqpHighOwner(&h, 23) == 0);
    /* The table's order is the bit order, whatever the bases. */
    len = MakeMadt(madt, rev, 2, NULL, 0, NULL, 0);
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMadt(&h, madt, len);
    CHECK(MsgIrqpHighOwner(&h, 30) == 0 && MsgIrqpHighOwner(&h, 10) == 1);
    /* An input below every base belongs to no IOAPIC. */
    len = MakeMadt(madt, high, 1, NULL, 0, NULL, 0);
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMadt(&h, madt, len);
    CHECK(MsgIrqpHighOwner(&h, 31) == MSGIRQP_HIGH_NONE && MsgIrqpHighOwner(&h, 32) == 0);
    Opt(&o, MSGIRQ_POOL_HIGH, 24, 40);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    CHECK(!MsgIrqpBit(h.Scope, 31) && MsgIrqpBit(h.Client, 31) && MsgIrqpBit(h.Scope, 32) &&
          !MsgIrqpBit(h.Client, 32) && !MsgIrqpBit(h.Scope, 41) && !MsgIrqpBit(h.Client, 41));
    o.CandidateCount = 1;
    o.Candidates[0] = 30;                           /* a candidate on no IOAPIC */
    CHECK(MsgIrqpPoolCheck(&o, &p) && !MsgIrqpHighScope(&h, &p));
    /* More I/O APIC entries than HighIoApics can name: not served. */
    for (n = 0; n < 40; n++) {
        bases[n] = n * 4;
    }
    len = MakeMadt(madt, bases, 33, NULL, 0, NULL, 0);
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMadt(&h, madt, len);
    Opt(&o, MSGIRQ_POOL_HIGH, 0, 0);
    o.HighIoApics = 0x80000000UL;
    CHECK(h.ApicCount == 33 && MsgIrqpHighOwner(&h, 30) == MSGIRQP_HIGH_NONE);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p) && h.IoApics == 0);
    for (n = 24; n < 256 && !MsgIrqpBit(h.Scope, n); n++) {
    }
    CHECK(n == 256);
    MachInit(&m, 256);
    ops = MachOps(&m);
    memset(&spent, 0, sizeof(spent));
    CHECK(MsgIrqpHighClaim(&h, &ops, &spent, 16, FALSE, p.HighOrder, p.HighCount, &input, &fresh) ==
          MSGIRQ_STATUS_NO_INPUTS && h.End == MSGIRQP_HIGH_NONE && m.translated[30] == 0 &&
          m.vectors == 0 && m.reports == 0);
    /* Exactly 32 entries: every bit names one. */
    len = MakeMadt(madt, bases, 32, NULL, 0, NULL, 0);
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMadt(&h, madt, len);
    CHECK(MsgIrqpHighScope(&h, &p) && h.IoApics == 0x80000000UL && MsgIrqpHighOwner(&h, 124) == 31 &&
          MsgIrqpBit(h.Scope, 124) && MsgIrqpBit(h.Scope, 255) && !MsgIrqpBit(h.Scope, 123) &&
          MsgIrqpBit(h.Client, 123));
    o.HighIoApics = 0;
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p) && h.IoApics == 0xFFFFFFFFUL);

    /* ---- the scope: HighIoApics, the range, the exclusions ---- */
    len = MakeMadt(madt, gap, 2, NULL, 0, NULL, 0);
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMadt(&h, madt, len);
    Opt(&o, MSGIRQ_POOL_HIGH, 0, 0);
    o.HighIoApics = 4;                              /* a bit beyond the two entries */
    CHECK(MsgIrqpPoolCheck(&o, &p) && !MsgIrqpHighScope(&h, &p));
    o.HighIoApics = 2;                              /* the second IOAPIC only */
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p) && h.IoApics == 2);
    CHECK(MsgIrqpBit(h.Client, 24) && MsgIrqpBit(h.Client, 63) && MsgIrqpBit(h.Scope, 64) &&
          MsgIrqpBit(h.Scope, 255) && !MsgIrqpBit(h.Scope, 63));
    o.CandidateCount = 1;
    o.Candidates[0] = 30;                           /* a candidate on an IOAPIC not chosen */
    CHECK(MsgIrqpPoolCheck(&o, &p) && !MsgIrqpHighScope(&h, &p));
    o.Candidates[0] = 70;
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    Opt(&o, MSGIRQ_POOL_HIGH, 30, 33);
    o.HighExcludeCount = 1;
    o.HighExclude[0].First = 31;
    o.HighExclude[0].Last = 32;
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p) && h.IoApics == 3 && h.First == 30 &&
          h.Last == 33);
    CHECK(MsgIrqpBit(h.Scope, 30) && MsgIrqpBit(h.Client, 31) && MsgIrqpBit(h.Client, 32) &&
          MsgIrqpBit(h.Scope, 33) && !MsgIrqpBit(h.Scope, 29) && !MsgIrqpBit(h.Client, 29) &&
          !MsgIrqpBit(h.Scope, 34));
    /* No MADT: nothing is in scope, an IOAPIC bit is refused, and a
     * listed candidate contradicts nothing. */
    memset(&h, 0, sizeof(h));
    Opt(&o, MSGIRQ_POOL_HIGH, 0, 0);
    o.CandidateCount = 1;
    o.Candidates[0] = 30;
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p) && h.IoApics == 0 &&
          !MsgIrqpBit(h.Scope, 30));
    MachInit(&m, 120);
    ops = MachOps(&m);
    CHECK(MsgIrqpHighClaim(&h, &ops, &spent, 16, FALSE, p.HighOrder, p.HighCount, &input, &fresh) ==
          MSGIRQ_STATUS_NO_INPUTS && m.translated[30] == 0 && m.reports == 0 &&
          h.Reason[30] == MSGIRQ_ISA_NOT_TRIED);
    MsgIrqpHighMarkCm(&h, 30, 30);                  /* a stale key names it: still nothing in scope */
    CHECK(MsgIrqpHighClaim(&h, &ops, &spent, 16, FALSE, p.HighOrder, p.HighCount, &input, &fresh) ==
          MSGIRQ_STATUS_NO_INPUTS && m.translated[30] == 0 && h.Reason[30] == MSGIRQ_ISA_CONFIGURED &&
          spent.Count == 0);
    o.HighIoApics = 1;
    CHECK(MsgIrqpPoolCheck(&o, &p) && !MsgIrqpHighScope(&h, &p));

    /* ---- what names an input ---- */
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMarkCm(&h, 30, 30);
    MsgIrqpHighMarkCm(&h, 9, 40);                   /* level and vector each count */
    MsgIrqpHighMarkCm(&h, 255, 256);
    MsgIrqpHighMarkCm(&h, 23, 0x1A4);
    CHECK(MsgIrqpBit(h.Configured, 30) && MsgIrqpBit(h.Configured, 40) && MsgIrqpBit(h.Configured, 255) &&
          !MsgIrqpBit(h.Configured, 23) && !MsgIrqpBit(h.Configured, 9) && !MsgIrqpBit(h.Configured, 31));
    MsgIrqpHighMarkIo(&h, 0, 0xFF);                 /* every PCI device: any interrupt */
    MsgIrqpHighMarkIo(&h, 0, 0xFFFFFFFFUL);
    MsgIrqpHighMarkIo(&h, 0, 0x100);
    MsgIrqpHighMarkIo(&h, 40, 30);                  /* inverted */
    MsgIrqpHighMarkIo(&h, 3, 3);
    for (n = 0; n < 8 && h.Possible[n] == 0; n++) {
    }
    CHECK(n == 8);
    MsgIrqpHighMarkIo(&h, 33, 33);                  /* a firmware-declared device's */
    MsgIrqpHighMarkIo(&h, 20, 27);                  /* a bounded range across 24 */
    MsgIrqpHighMarkIo(&h, 250, 300);
    MsgIrqpHighMarkIo(&h, 0, 24);                   /* begins at 0 but is bounded */
    CHECK(MsgIrqpBit(h.Possible, 33) && MsgIrqpBit(h.Possible, 24) && MsgIrqpBit(h.Possible, 27) &&
          !MsgIrqpBit(h.Possible, 28) && !MsgIrqpBit(h.Possible, 20) && MsgIrqpBit(h.Possible, 250) &&
          MsgIrqpBit(h.Possible, 255) && !MsgIrqpBit(h.Possible, 249) && !MsgIrqpBit(h.Possible, 32));
    MsgIrqpHighMarkIo(&h, 16, 255);                 /* not "any": it names every upper input */
    CHECK(MsgIrqpBit(h.Possible, 100) && MsgIrqpBit(h.Possible, 28));
    /* A range that begins at 0 and stops short of 255 is bounded too. */
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMarkIo(&h, 0, 254);
    CHECK(MsgIrqpBit(h.Possible, 24) && MsgIrqpBit(h.Possible, 254) && !MsgIrqpBit(h.Possible, 255));
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMarkIo(&h, 1, 255);
    CHECK(MsgIrqpBit(h.Possible, 24) && MsgIrqpBit(h.Possible, 255));

    /* ---- the reasons' order ---- */
    len = MakeMadt(madt, one, 1, NULL, 0, NULL, 0);
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMadt(&h, madt, len);
    MsgIrqpBitSet(h.Override, 50);
    MsgIrqpBitSet(h.Override, 51);
    MsgIrqpBitSet(h.Configured, 51);
    MsgIrqpBitSet(h.Configured, 52);
    MsgIrqpBitSet(h.Possible, 52);
    MsgIrqpBitSet(h.Possible, 53);
    MsgIrqpBitSet(h.Possible, 54);
    MsgIrqpBitSet(h.Configured, 200);               /* outside the range: still said */
    Opt(&o, MSGIRQ_POOL_HIGH, 40, 60);
    o.HighExcludeCount = 1;
    o.HighExclude[0].First = 54;
    o.HighExclude[0].Last = 55;
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MsgIrqpHighReasons(&h, FALSE);
    CHECK(h.Reason[50] == MSGIRQ_ISA_OVERRIDE && h.Reason[51] == MSGIRQ_ISA_OVERRIDE &&
          h.Reason[52] == MSGIRQ_ISA_CONFIGURED && h.Reason[53] == MSGIRQ_ISA_POSSIBLE &&
          h.Reason[54] == MSGIRQ_ISA_POSSIBLE && h.Reason[55] == MSGIRQ_ISA_EXCLUDED &&
          h.Reason[56] == MSGIRQ_ISA_NOT_TRIED && h.Reason[200] == MSGIRQ_ISA_CONFIGURED &&
          h.Reason[39] == MSGIRQ_ISA_NOT_TRIED && h.Reason[61] == MSGIRQ_ISA_NOT_TRIED &&
          h.Reason[3] == MSGIRQ_ISA_NOT_TRIED);
    /* The user's choice lifts the possible configurations only. */
    MsgIrqpHighReasons(&h, TRUE);
    CHECK(h.Reason[52] == MSGIRQ_ISA_CONFIGURED && h.Reason[53] == MSGIRQ_ISA_NOT_TRIED &&
          h.Reason[54] == MSGIRQ_ISA_EXCLUDED && h.Reason[50] == MSGIRQ_ISA_OVERRIDE);

    /* ---- the upper claim's loop on the fake machine ---- */
#define CLAIM(ov) MsgIrqpHighClaim(&h, &ops, &spent, p.Budget, (ov), p.HighOrder, p.HighCount, &input, &fresh)
#define FRESH() memset(&spent, 0, sizeof(spent))        /* a copy just initialised */
    /* A wide IOAPIC of 120 inputs, the legs' devices declared, the whole
     * range: the first undeclared input is taken, and it is the only
     * input translated (a translation costs the HAL a vector). */
    len = MakeMadt(madt, one, 1, NULL, 0, NULL, 0);
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMadt(&h, madt, len);
    DeclareLegs(&h);
    Opt(&o, MSGIRQ_POOL_HIGH, 0, 0);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 120);
    ops = MachOps(&m);
    FRESH();
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_OK && input == 24 && h.Reason[24] == MSGIRQ_ISA_CHOSEN &&
          h.Detail == 0x118 && h.LastInput == 24 && h.End == 24 && spent.Count == 1 &&
          MsgIrqpBit(spent.Inputs, 24));
    CHECK(m.reports == 1 && m.order[0] == 24 && m.listens == 1 && m.withdrawals == 0 && m.now == 24 &&
          m.bad == 0 && m.vectors == 1 && m.twice == 0 && m.translated[24] == 1 &&
          m.translated[25] == 0 && m.translated[30] == 0 && m.translated[120] == 0);
    CHECK(h.Reason[30] == MSGIRQ_ISA_CONFIGURED && h.Reason[33] == MSGIRQ_ISA_CONFIGURED &&
          h.Reason[40] == MSGIRQ_ISA_CONFIGURED && h.Reason[36] == MSGIRQ_ISA_NOT_TRIED &&
          h.Reason[44] == MSGIRQ_ISA_NOT_TRIED && h.Reason[25] == MSGIRQ_ISA_NOT_TRIED &&
          h.Reason[120] == MSGIRQ_ISA_NOT_TRIED);
    /* The declared inputs are never chosen, never translated and never
     * reported: with everything else taken by the arbiter, heard or held,
     * the loop walks past 30, 33 and 40; and the copy's budget ends it
     * at the sixteenth input the HAL gave a vector for. */
    MsgIrqpHighScope(&h, &p);
    MachInit(&m, 48);
    FRESH();
    for (n = 24; n < 48; n++) {
        m.conflict[n] = 1;
    }
    m.conflict[24] = 2;                             /* granted with the conflict flag: withdrawn */
    m.conflict[26] = 0;
    m.heard[26] = 3;
    m.conflict[27] = 0;
    m.held[27] = 1;
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_VECTORS && input == 0);
    CHECK(m.reports == 16 && m.vectors == 16 && m.twice == 0 && m.bad == 0 && m.now == 0 &&
          m.withdrawals == 3 && m.listens == 2);
    for (n = 0; n < 16 && m.order[n] != 30 && m.order[n] != 33 && m.order[n] != 40; n++) {
    }
    CHECK(n == 16 && m.order[0] == 24 && m.order[15] == 42 && m.translated[43] == 0 &&
          m.translated[30] == 0 && m.translated[33] == 0 && m.translated[40] == 0);
    CHECK(h.Reason[24] == MSGIRQ_ISA_CONFLICT && h.Reason[25] == MSGIRQ_ISA_CONFLICT &&
          h.Reason[26] == MSGIRQ_ISA_HEARD && h.Reason[27] == MSGIRQ_ISA_HELD &&
          h.Reason[30] == MSGIRQ_ISA_CONFIGURED && h.Reason[42] == MSGIRQ_ISA_CONFLICT &&
          h.Reason[43] == MSGIRQ_ISA_BUDGET && h.Reason[47] == MSGIRQ_ISA_BUDGET &&
          h.Reason[48] == MSGIRQ_ISA_BUDGET && h.Reason[255] == MSGIRQ_ISA_BUDGET &&
          h.LastInput == 42 && h.Detail == 0xC0000018UL && h.End == 42 && spent.Count == 16);
    /* The budget is the copy's for the boot, not the call's: a second
     * call meets the same sixteen again (they cost nothing more) and
     * still translates no other; a call over another range translates
     * nothing at all, and says the inputs may be there. */
    MachInit(&m, 48);
    for (n = 24; n < 48; n++) {
        m.conflict[n] = 1;
    }
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_VECTORS && m.vectors == 16 && m.translated[43] == 0 &&
          spent.Count == 16 && h.Reason[43] == MSGIRQ_ISA_BUDGET);
    m.conflict[29] = 0;                             /* one of the sixteen comes free */
    memset(m.translated, 0, sizeof(m.translated));
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_OK && input == 29 && spent.Count == 16 && m.bad == 0);
    Opt(&o, MSGIRQ_POOL_HIGH, 43, 47);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 48);
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_VECTORS && m.vectors == 0 && m.reports == 0 &&
          h.Reason[43] == MSGIRQ_ISA_BUDGET && h.Reason[47] == MSGIRQ_ISA_BUDGET && h.End == MSGIRQP_HIGH_NONE &&
          spent.Count == 16);
    /* Five calls over five ranges of sixteen inputs each, everything
     * refused: sixteen vectors in all, not eighty. */
    FRESH();
    MachInit(&m, 120);
    for (n = 24; n < 120; n++) {
        m.conflict[n] = 1;
    }
    for (n = 0; n < 5; n++) {
        Opt(&o, MSGIRQ_POOL_HIGH, 24 + 16 * n, 39 + 16 * n);
        CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
        CHECK(CLAIM(TRUE) == MSGIRQ_STATUS_NO_VECTORS);
    }
    CHECK(m.vectors == 16 && spent.Count == 16 && m.twice == 0);
    /* A vector the HAL gives with no processor for it is spent all the
     * same, and is not reported. */
    FRESH();
    Opt(&o, MSGIRQ_POOL_HIGH, 50, 119);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 120);
    for (n = 50; n < 120; n++) {
        m.noline[n] = 1;
    }
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_VECTORS && m.vectors == 16 && spent.Count == 16 &&
          m.reports == 0 && h.Reason[50] == MSGIRQ_ISA_TRANSLATE && h.Reason[66] == MSGIRQ_ISA_BUDGET &&
          h.End == 65);
    /* Inputs that do not exist are not counted: ten that exist and are
     * refused, then every number up to the range's end, none reported. */
    Opt(&o, MSGIRQ_POOL_HIGH, 110, 140);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 120);
    FRESH();
    for (n = 110; n < 120; n++) {
        m.conflict[n] = 1;
    }
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_VECTORS && m.reports == 10 && m.vectors == 10 &&
          m.translated[120] == 1 && m.translated[140] == 1 && m.translated[141] == 0 && m.bad == 0 &&
          h.Reason[119] == MSGIRQ_ISA_CONFLICT && h.Reason[120] == MSGIRQ_ISA_TRANSLATE &&
          h.Reason[140] == MSGIRQ_ISA_TRANSLATE && h.End == 119 && h.LastInput == 140 && h.Detail == 0 &&
          spent.Count == 10);
    /* Sixteen and no more, on the wide machine with everything refused;
     * the sixteenth may still be the one. */
    Opt(&o, MSGIRQ_POOL_HIGH, 50, 119);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 120);
    FRESH();
    for (n = 50; n < 120; n++) {
        m.conflict[n] = 1;
    }
    m.conflict[65] = 0;
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_OK && input == 65 && m.vectors == 16 && m.reports == 16 &&
          m.translated[66] == 0 && h.Reason[66] == MSGIRQ_ISA_NOT_TRIED && h.End == 65 && m.bad == 0);

    /* ---- the driver's record of charges (section 2.9) ---- */
    /* Every new input is charged and written before it is translated;
     * an input already charged is not written again. */
    Opt(&o, MSGIRQ_POOL_HIGH, 0, 0);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p) && p.Budget == 16);
    MachInit(&m, 120);
    m.checkLedger = 1;
    FRESH();
    for (n = 24; n < 28; n++) {
        m.conflict[n] = 1;
    }
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_OK && input == 28 && m.unrecorded == 0 && m.persists == 5 &&
          fresh == 5 && spent.Count == 5 && MsgIrqpBit(m.ledger, 24) && MsgIrqpBit(m.ledger, 28) &&
          !MsgIrqpBit(m.ledger, 29) && m.bad == 0);
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_OK && input == 28 && m.persists == 5 && fresh == 0 &&
          spent.Count == 5 && m.unrecorded == 0);
    /* A number that gives no vector is charged, then cleared: the record
     * ends with the inputs that exist only. */
    Opt(&o, MSGIRQ_POOL_HIGH, 118, 125);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 120);
    m.checkLedger = 1;
    FRESH();
    m.conflict[118] = 1;
    m.conflict[119] = 1;
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_VECTORS && m.unrecorded == 0 && m.persists == 14 &&
          fresh == 2 && spent.Count == 2 && MsgIrqpBit(m.ledger, 118) && MsgIrqpBit(m.ledger, 119) &&
          !MsgIrqpBit(m.ledger, 120) && !MsgIrqpBit(m.ledger, 125) && !MsgIrqpBit(spent.Inputs, 125));
    /* A write ahead that fails ends the claim before that input is
     * translated; what was charged stays charged. */
    Opt(&o, MSGIRQ_POOL_HIGH, 0, 0);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 120);
    m.checkLedger = 1;
    FRESH();
    for (n = 24; n < 48; n++) {
        m.conflict[n] = 1;
    }
    m.persistFailAt = 3;
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_UNSUPPORTED && input == 0 && h.LastInput == 26 &&
          h.Detail == 0xC000009AUL && m.translated[26] == 0 && m.translated[25] == 1 &&
          spent.Count == 2 && !MsgIrqpBit(spent.Inputs, 26) && fresh == 2 && m.now == 0 &&
          m.unrecorded == 0 && m.bad == 0);
    /* A clear that fails leaves the number charged (the safe side), and
     * the claim goes on. */
    Opt(&o, MSGIRQ_POOL_HIGH, 120, 121);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 120);
    m.checkLedger = 1;
    FRESH();
    m.persistFailAt = 2;
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_INPUTS && m.persists == 4 && m.translated[121] == 1 &&
          MsgIrqpBit(spent.Inputs, 120) && !MsgIrqpBit(spent.Inputs, 121) && spent.Count == 1 &&
          fresh == 1 && MsgIrqpBit(m.ledger, 120) && m.unrecorded == 0);
    /* Charges carried in from an earlier load (the record read at the
     * start of the step): a reloaded driver gets no new budget. */
    Opt(&o, MSGIRQ_POOL_HIGH, 0, 0);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 120);
    FRESH();
    for (n = 24; n < 40; n++) {
        MsgIrqpBitSet(spent.Inputs, n);
        m.conflict[n] = 1;
    }
    spent.Count = 16;
    memcpy(m.ledger, spent.Inputs, sizeof(m.ledger));
    m.checkLedger = 1;
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_VECTORS && m.vectors == 14 && m.translated[41] == 0 &&
          h.Reason[41] == MSGIRQ_ISA_BUDGET && h.Reason[119] == MSGIRQ_ISA_BUDGET && m.persists == 0 &&
          fresh == 0 && spent.Count == 16 && m.unrecorded == 0);
    /* The client's budget: 1 serves one input for the boot; a call whose
     * budget is below what is charged translates nothing new, and still
     * meets the inputs it was charged for. */
    o.HighBudget = 1;
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.Budget == 1);
    MachInit(&m, 120);
    FRESH();
    m.conflict[24] = 1;
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_VECTORS && m.vectors == 1 && h.Reason[24] == MSGIRQ_ISA_CONFLICT &&
          h.Reason[25] == MSGIRQ_ISA_BUDGET && spent.Count == 1 && fresh == 1);
    m.conflict[24] = 0;
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_OK && input == 24 && spent.Count == 1 && fresh == 0);
    o.HighBudget = 32;
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.Budget == 32);
    o.HighBudget = 3;
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.Budget == 3);
    FRESH();
    for (n = 24; n < 29; n++) {
        MsgIrqpBitSet(spent.Inputs, n);
    }
    spent.Count = 5;
    MachInit(&m, 120);
    for (n = 24; n < 29; n++) {
        m.conflict[n] = 1;
    }
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_VECTORS && m.vectors == 5 && h.Reason[29] == MSGIRQ_ISA_BUDGET &&
          m.translated[29] == 0 && spent.Count == 5 && fresh == 0);
    /* The budget's bounds, and the fields without the upper pool. */
    o.HighBudget = 33;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    o.HighBudget = 0xFFFFFFFFUL;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    Opt(&o, MSGIRQ_POOL_ISA, 0, 0);
    o.HighBudget = 16;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    Opt(&o, MSGIRQ_POOL_ISA, 0, 0);
    o.RegistryPath = &TestPath;
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    Opt(&o, MSGIRQ_POOL_ISA, 0, 0);
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.Budget == 0);
    Opt(&o, MSGIRQ_POOL_HIGH, 0, 0);
    o.RegistryPath = NULL;                          /* the upper pool needs the path */
    CHECK(!MsgIrqpPoolCheck(&o, &p));
    Opt(&o, MSGIRQ_POOL_ISA | MSGIRQ_POOL_HIGH, 0, 0);
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.Budget == 16 && p.NameStart == 52 && p.NameChars == 7);
    o.Size = MSGIRQ_ISA_PARAMS_V1_SIZE;             /* an earlier client: none of it read */
    o.HighBudget = 99;
    CHECK(MsgIrqpPoolCheck(&o, &p) && p.Pools == MSGIRQ_POOL_ISA && p.Budget == 0);
    /* The service name: the last component of the path. */
    {
        static unsigned short bare[] = L"msgtest";
        static unsigned short tail[] = L"\\Registry\\Machine\\System\\Services\\";
        static unsigned short longname[300];
        UNICODE_STRING u;
        ULONG s;
        ULONG c;

        u.Buffer = bare;
        u.Length = 14;
        u.MaximumLength = 16;
        CHECK(MsgIrqpServiceName(&u, &s, &c) && s == 0 && c == 7);
        u.Length = 13;                              /* odd */
        CHECK(!MsgIrqpServiceName(&u, &s, &c));
        u.Length = 18;                              /* beyond the buffer */
        CHECK(!MsgIrqpServiceName(&u, &s, &c));
        u.Length = 0;
        CHECK(!MsgIrqpServiceName(&u, &s, &c));
        u.Length = 14;
        u.Buffer = NULL;
        CHECK(!MsgIrqpServiceName(&u, &s, &c) && !MsgIrqpServiceName(NULL, &s, &c));
        u.Buffer = tail;                            /* ends in a separator */
        u.Length = sizeof(tail) - 2;
        u.MaximumLength = sizeof(tail);
        CHECK(!MsgIrqpServiceName(&u, &s, &c));
        longname[0] = '\\';
        for (n = 1; n < 300; n++) {
            longname[n] = 'a';
        }
        u.Buffer = longname;
        u.Length = 2 * 256;                         /* a name of 255 characters */
        u.MaximumLength = sizeof(longname);
        CHECK(MsgIrqpServiceName(&u, &s, &c) && s == 1 && c == 255);
        u.Length = 2 * 257;                         /* 256: longer than a key name may be */
        CHECK(!MsgIrqpServiceName(&u, &s, &c));
    }
    /* The record's value: 32 bytes, bit n % 8 of byte n / 8. */
    {
        UCHAR bytes[MSGIRQP_LEDGER_BYTES];
        MSGIRQP_HIGH_SPENT a;
        MSGIRQP_HIGH_SPENT b;

        memset(bytes, 0, sizeof(bytes));
        bytes[3] = 0x01;                            /* input 24 */
        bytes[31] = 0x80;                           /* input 255 */
        bytes[5] = 0x04;                            /* input 42 */
        CHECK(MsgIrqpLedgerLoad(&a, bytes) && a.Count == 3 && MsgIrqpBit(a.Inputs, 24) &&
              MsgIrqpBit(a.Inputs, 42) && MsgIrqpBit(a.Inputs, 255) && !MsgIrqpBit(a.Inputs, 25));
        memset(bytes, 0xEE, sizeof(bytes));
        MsgIrqpLedgerStore(&a, bytes);
        CHECK(bytes[3] == 0x01 && bytes[5] == 0x04 && bytes[31] == 0x80 && bytes[0] == 0 && bytes[4] == 0);
        bytes[2] = 0x80;                            /* input 23: not a record of this library */
        CHECK(!MsgIrqpLedgerLoad(&b, bytes));
        bytes[2] = 0;
        bytes[0] = 0x01;
        CHECK(!MsgIrqpLedgerLoad(&b, bytes));
        memset(&b, 0, sizeof(b));
        MsgIrqpBitSet(b.Inputs, 42);
        MsgIrqpBitSet(b.Inputs, 50);
        b.Count = 2;
        CHECK(MsgIrqpLedgerUnion(&a, &b) && a.Count == 4 && MsgIrqpBit(a.Inputs, 50));
        CHECK(!MsgIrqpLedgerUnion(&a, &b) && a.Count == 4);
    }
    /* The agreement of vector and IRQL for the ISA translations the legs
     * measured (record 05, section 2.9): 2000 and XP halmacpi, XP halaacpi
     * and halmps on x86, XP x64 on amd64. */
    CHECK(MsgIrqpHighAgrees(0x51, 4, FALSE) && MsgIrqpHighAgrees(0x62, 5, FALSE) &&
          MsgIrqpHighAgrees(0x91, 8, FALSE) && MsgIrqpHighAgrees(0xB2, 10, FALSE) &&
          MsgIrqpHighAgrees(0xA2, 9, FALSE) && MsgIrqpHighAgrees(0xB3, 10, FALSE) &&
          MsgIrqpHighAgrees(0x71, 6, FALSE) && MsgIrqpHighAgrees(0x72, 6, FALSE) &&
          MsgIrqpHighAgrees(0xB2, 11, TRUE) && MsgIrqpHighAgrees(0xA2, 10, TRUE));
    CHECK(!MsgIrqpHighAgrees(0x51, 3, FALSE) && !MsgIrqpHighAgrees(0x91, 7, FALSE) &&
          !MsgIrqpHighAgrees(0xB2, 10, TRUE) && !MsgIrqpHighAgrees(0x93, 8, TRUE));
    Opt(&o, MSGIRQ_POOL_HIGH, 50, 119);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    FRESH();
    /* The hidden devices' inputs are eligible: a range of just 36, of
     * just 44. */
    for (n = 36; n <= 44; n += 8) {
        Opt(&o, MSGIRQ_POOL_HIGH, n, n);
        CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
        MachInit(&m, 48);
        CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_OK && input == n && m.reports == 1 && m.translated[n] == 1 &&
              m.translated[n + 1] == 0 && h.End == n);
    }
    /* A range of declared inputs and the client's exclusions: nothing is
     * translated or reported; NO_VECTORS, since a device is configured
     * for an input in scope. */
    Opt(&o, MSGIRQ_POOL_HIGH, 30, 33);
    o.HighExcludeCount = 1;
    o.HighExclude[0].First = 31;
    o.HighExclude[0].Last = 32;
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 120);
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_VECTORS && h.End == MSGIRQP_HIGH_NONE && h.LastInput == 0);
    CHECK(h.Reason[30] == MSGIRQ_ISA_CONFIGURED && h.Reason[31] == MSGIRQ_ISA_EXCLUDED &&
          h.Reason[32] == MSGIRQ_ISA_EXCLUDED && h.Reason[33] == MSGIRQ_ISA_CONFIGURED &&
          m.translated[30] == 0 && m.translated[31] == 0 && m.vectors == 0 && m.reports == 0);
    /* Only the client's exclusions in scope: no input at all. */
    o.HighFirst = 31;
    o.HighLast = 32;
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_INPUTS && m.vectors == 0 && m.reports == 0 &&
          h.Reason[31] == MSGIRQ_ISA_EXCLUDED);
    /* The stock machine, 24 inputs, nothing declared: every number is
     * asked for, none exists, no input at all. */
    len = MakeMadt(madt, one, 1, NULL, 0, NULL, 0);
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMadt(&h, madt, len);
    Opt(&o, MSGIRQ_POOL_HIGH, 0, 0);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 24);
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_INPUTS && h.End == MSGIRQP_HIGH_NONE &&
          h.Reason[24] == MSGIRQ_ISA_TRANSLATE && h.Reason[255] == MSGIRQ_ISA_TRANSLATE &&
          m.reports == 0 && m.vectors == 0 && m.translated[24] == 1 && m.translated[255] == 1 &&
          m.translated[23] == 0 && m.twice == 0 && h.LastInput == 255);
    /* The same machine with a stale key naming an input: the input is
     * taken to be there, so NO_VECTORS. */
    MsgIrqpHighMarkCm(&h, 30, 30);
    MachInit(&m, 24);
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_VECTORS && m.reports == 0 && m.translated[30] == 0 &&
          h.Reason[30] == MSGIRQ_ISA_CONFIGURED);
    /* A range past the last input: no input either. */
    Opt(&o, MSGIRQ_POOL_HIGH, 130, 140);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 120);
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_INPUTS && m.translated[119] == 0 && m.translated[130] == 1 &&
          m.reports == 0);
    /* A second IOAPIC with a gap before it: the gap ends nothing and
     * costs nothing. */
    len = MakeMadt(madt, gap, 2, NULL, 0, NULL, 0);
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMadt(&h, madt, len);
    Opt(&o, MSGIRQ_POOL_HIGH, 0, 0);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 24);
    for (n = 64; n < 88; n++) {
        m.exists[n] = 1;
    }
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_OK && input == 64 && m.reports == 1 && m.bad == 0 &&
          m.vectors == 1 && m.translated[63] == 1 && h.Reason[63] == MSGIRQ_ISA_TRANSLATE &&
          h.Reason[24] == MSGIRQ_ISA_TRANSLATE && h.End == 64);
    /* A translation that is not an APIC-mode one refuses the claim, that
     * input not reported: at the first candidate, and after another. */
    MsgIrqpHighScope(&h, &p);
    MachInit(&m, 24);
    for (n = 64; n < 88; n++) {
        m.exists[n] = 1;
    }
    m.notapic[64] = 1;
    FRESH();
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_HAL_UNSUPPORTED && m.reports == 0 &&
          h.Reason[64] == MSGIRQ_ISA_TRANSLATE && h.LastInput == 64 && h.Detail == 0x30 &&
          h.End == 64 && spent.Count == 1);
    m.notapic[64] = 0;
    m.conflict[64] = 2;
    m.notapic[65] = 1;
    memset(m.translated, 0, sizeof(m.translated));
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_HAL_UNSUPPORTED && m.reports == 1 && m.order[0] == 64 &&
          m.withdrawals == 1 && m.now == 0 && m.bad == 0 && h.Reason[64] == MSGIRQ_ISA_CONFLICT &&
          h.Reason[65] == MSGIRQ_ISA_TRANSLATE && h.Detail == 0x31 && h.End == 65 && spent.Count == 2);
    FRESH();
    /* The candidate list: tried in its order; an input a source excludes
     * is passed over; the forced declared input is not taken. */
    len = MakeMadt(madt, one, 1, NULL, 0, NULL, 0);
    memset(&h, 0, sizeof(h));
    MsgIrqpHighMadt(&h, madt, len);
    DeclareLegs(&h);
    Opt(&o, MSGIRQ_POOL_HIGH, 0, 0);
    o.CandidateCount = 3;
    o.Candidates[0] = 40;
    o.Candidates[1] = 100;
    o.Candidates[2] = 26;
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 120);
    m.conflict[100] = 1;
    CHECK(CLAIM(TRUE) == MSGIRQ_STATUS_OK && input == 26 && m.reports == 2 && m.order[0] == 100 &&
          m.order[1] == 26 && m.bad == 0 && m.vectors == 2 && m.translated[24] == 0 &&
          m.translated[40] == 0 && h.Reason[40] == MSGIRQ_ISA_CONFIGURED &&
          h.Reason[100] == MSGIRQ_ISA_CONFLICT && h.Reason[24] == MSGIRQ_ISA_NOT_TRIED && h.End == 100);
    o.CandidateCount = 1;                           /* the declared input by force */
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 120);
    CHECK(CLAIM(TRUE) == MSGIRQ_STATUS_NO_VECTORS && m.reports == 0 && m.vectors == 0 &&
          h.Reason[40] == MSGIRQ_ISA_CONFIGURED);
    /* The user's choice of an input only a possible configuration names. */
    MsgIrqpHighMarkIo(&h, 60, 60);
    o.Candidates[0] = 60;
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 120);
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_VECTORS && h.Reason[60] == MSGIRQ_ISA_POSSIBLE &&
          m.vectors == 0 && m.reports == 0);
    CHECK(CLAIM(TRUE) == MSGIRQ_STATUS_OK && input == 60 && h.Reason[60] == MSGIRQ_ISA_CHOSEN);
    /* A listed candidate the HAL does not translate: never reported, and
     * the call tried no input that exists. */
    o.Candidates[0] = 130;
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 120);
    CHECK(CLAIM(TRUE) == MSGIRQ_STATUS_NO_INPUTS && h.Reason[130] == MSGIRQ_ISA_TRANSLATE &&
          m.reports == 0 && m.translated[130] == 1 && m.translated[24] == 0);
    /* The endings that stop the claim. */
    Opt(&o, MSGIRQ_POOL_HIGH, 50, 59);
    CHECK(MsgIrqpPoolCheck(&o, &p) && MsgIrqpHighScope(&h, &p));
    MachInit(&m, 120);
    m.conflict[50] = 1;
    m.nomem[51] = 1;                                /* the report: no memory, nothing in place */
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_MEMORY && input == 0 && m.reports == 2 && m.withdrawals == 0 &&
          m.now == 0 && m.bad == 0 && h.LastInput == 51 && h.Detail == 0xC000009AUL &&
          h.Reason[51] == MSGIRQ_ISA_NOT_TRIED && m.translated[52] == 0);
    MachInit(&m, 120);
    m.refused[50] = 1;                              /* the list itself refused */
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_UNSUPPORTED && m.reports == 1 && m.now == 0 &&
          h.Detail == 0xC000000DUL);
    MachInit(&m, 120);
    m.listenmem[50] = 1;                            /* the listen: no memory; the report withdrawn */
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_NO_MEMORY && input == 0 && m.reports == 1 && m.withdrawals == 1 &&
          m.now == 0 && m.bad == 0);
    MachInit(&m, 120);
    m.listenmem[50] = 1;
    m.stuck[50] = 1;                                /* ... and that withdrawal fails: kept */
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_CLAIM_KEPT && input == 50 && m.now == 50 && m.reports == 1);
    MachInit(&m, 120);
    m.heard[50] = 9;
    m.stuck[50] = 1;                                /* a heard input whose withdrawal fails: kept */
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_CLAIM_KEPT && input == 50 && m.now == 50 && m.reports == 1 &&
          h.Reason[50] == MSGIRQ_ISA_HEARD && h.Detail == 9);
    MachInit(&m, 120);
    m.conflict[50] = 2;
    m.stuck[50] = 1;                                /* granted with the flag, withdrawal fails */
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_CLAIM_KEPT && input == 50 && m.listens == 0 &&
          h.Reason[50] == MSGIRQ_ISA_CONFLICT);
    MachInit(&m, 120);
    m.heard[50] = 1;
    m.held[51] = 1;                                 /* heard, held, then a quiet one */
    CHECK(CLAIM(FALSE) == MSGIRQ_STATUS_OK && input == 52 && m.reports == 3 && m.withdrawals == 2 &&
          m.now == 52 && m.bad == 0 && m.vectors == 3 && h.Reason[50] == MSGIRQ_ISA_HEARD &&
          h.Reason[51] == MSGIRQ_ISA_HELD && h.Reason[52] == MSGIRQ_ISA_CHOSEN &&
          h.Detail == 0x100 + 52 && h.End == 52);
#undef CLAIM
#undef FRESH

    /* ---- a translation's vector and IRQL must agree ---- */
    /* As measured: XP 183h at IRQL 7, 1B4h at 10, 163h at 5; 2000 A3h at
     * 9, 53h at 4; XP x64 1B2h at 11. And what the HAL returned once its
     * bands had run over: C0h at 10, 183h at 6. */
    CHECK(MsgIrqpHighAgrees(0x83, 7, FALSE) && MsgIrqpHighAgrees(0xB4, 10, FALSE) &&
          MsgIrqpHighAgrees(0x63, 5, FALSE) && MsgIrqpHighAgrees(0xA3, 9, FALSE) &&
          MsgIrqpHighAgrees(0x53, 4, FALSE) && MsgIrqpHighAgrees(0xB2, 11, TRUE));
    CHECK(!MsgIrqpHighAgrees(0xC0, 10, FALSE) && !MsgIrqpHighAgrees(0x83, 6, FALSE) &&
          !MsgIrqpHighAgrees(0xA3, 8, FALSE) && !MsgIrqpHighAgrees(0x83, 8, FALSE) &&
          !MsgIrqpHighAgrees(0xB2, 10, TRUE) && !MsgIrqpHighAgrees(0xB2, 11, FALSE) &&
          MsgIrqpHighAgrees(0x50, 4, FALSE) && !MsgIrqpHighAgrees(0x50, 5, FALSE));

    /* ---- the order of the sources in one call ---- */
#define OKS MSGIRQ_STATUS_OK
#define NOV MSGIRQ_STATUS_NO_VECTORS
    /* The ISA pool alone: as before the second pool. */
    CHECK(Run(1, 1, FALSE, OKS, OKS, OKS, &scanned, &from) == OKS && scanned == 1 &&
          from == MSGIRQP_FROM_ISA && stepCalls[1] == 0 && stepCalls[2] == 0);
    CHECK(Run(1, 1, FALSE, NOV, OKS, OKS, &scanned, &from) == NOV && scanned == 1 &&
          from == MSGIRQP_FROM_NONE && stepCalls[1] == 0 && stepCalls[2] == 0);
    CHECK(Run(1, 1, TRUE, NOV, OKS, OKS, &scanned, &from) == OKS && from == MSGIRQP_FROM_JOIN &&
          stepCalls[1] == 0 && stepCalls[2] == 1);
    CHECK(Run(1, 1, TRUE, NOV, OKS, NOV, &scanned, &from) == NOV && from == MSGIRQP_FROM_NONE);
    CHECK(Run(1, 1, TRUE, OKS, OKS, OKS, &scanned, &from) == OKS && from == MSGIRQP_FROM_ISA &&
          stepCalls[2] == 0);                       /* an IRQ of its own: never a join */
    /* Both: the ISA pool first; an ISA IRQ leaves the upper pool unreached. */
    CHECK(Run(3, 3, FALSE, OKS, OKS, OKS, &scanned, &from) == OKS && scanned == 1 &&
          from == MSGIRQP_FROM_ISA && stepCalls[1] == 0);
    CHECK(Run(3, 3, FALSE, NOV, OKS, OKS, &scanned, &from) == OKS && scanned == 3 &&
          from == MSGIRQP_FROM_HIGH && stepOrder[0] == 0 && stepOrder[1] == 1 && stepN == 2);
    /* An ISA claim that could be joined and an upper input that can be
     * had: the upper input wins. */
    CHECK(Run(3, 3, TRUE, NOV, OKS, OKS, &scanned, &from) == OKS && from == MSGIRQP_FROM_HIGH &&
          stepCalls[2] == 0);
    /* The upper pool exhausted, then the join. */
    CHECK(Run(3, 3, TRUE, NOV, NOV, OKS, &scanned, &from) == OKS && scanned == 3 &&
          from == MSGIRQP_FROM_JOIN && stepN == 3 && stepOrder[2] == 2);
    CHECK(Run(3, 3, TRUE, NOV, NOV, NOV, &scanned, &from) == NOV && from == MSGIRQP_FROM_NONE);
    CHECK(Run(3, 3, FALSE, NOV, NOV, OKS, &scanned, &from) == NOV && stepCalls[2] == 0);
    /* With both pools the upper pool's "no input" is the ISA pool's
     * result, and a join may still follow. */
    CHECK(Run(3, 3, FALSE, NOV, MSGIRQ_STATUS_NO_INPUTS, OKS, &scanned, &from) == NOV && scanned == 3);
    CHECK(Run(3, 3, TRUE, NOV, MSGIRQ_STATUS_NO_INPUTS, OKS, &scanned, &from) == OKS &&
          from == MSGIRQP_FROM_JOIN);
    /* The upper pool alone: NO_INPUTS is its own status, never an ISA
     * claim, never a join, share flag or not. */
    CHECK(Run(2, 2, TRUE, OKS, MSGIRQ_STATUS_NO_INPUTS, OKS, &scanned, &from) == MSGIRQ_STATUS_NO_INPUTS &&
          scanned == 2 && stepCalls[0] == 0 && stepCalls[2] == 0);
    CHECK(Run(2, 2, TRUE, OKS, NOV, OKS, &scanned, &from) == NOV && stepCalls[0] == 0 && stepCalls[2] == 0);
    CHECK(Run(2, 2, TRUE, OKS, OKS, OKS, &scanned, &from) == OKS && from == MSGIRQP_FROM_HIGH &&
          stepCalls[0] == 0);
    /* Any other ending stops the call: no later pool, no join. */
    {
        static const ULONG stop[] = { MSGIRQ_STATUS_NO_MEMORY, MSGIRQ_STATUS_HAL_UNSUPPORTED,
                                      MSGIRQ_STATUS_UNSUPPORTED, MSGIRQ_STATUS_CLAIM_KEPT };

        for (n = 0; n < 4; n++) {
            st = Run(3, 3, TRUE, stop[n], OKS, OKS, &scanned, &from);
            CHECK(st == stop[n] && scanned == 1 && from == MSGIRQP_FROM_NONE && stepCalls[1] == 0 &&
                  stepCalls[2] == 0);
            st = Run(3, 3, TRUE, NOV, stop[n], OKS, &scanned, &from);
            CHECK(st == stop[n] && scanned == 3 && from == MSGIRQP_FROM_NONE && stepCalls[2] == 0);
        }
    }
    /* Shared line first: the join before anything of the function's own;
     * a join ends the call with nothing else tried. */
    CHECK(RunFirst(1, 1, TRUE, OKS, OKS, OKS, OKS, &scanned, &from) == OKS && scanned == 1 &&
          from == MSGIRQP_FROM_JOIN && stepN == 1 && stepOrder[0] == 3);
    CHECK(RunFirst(3, 3, TRUE, OKS, OKS, OKS, OKS, &scanned, &from) == OKS && scanned == 1 &&
          from == MSGIRQP_FROM_JOIN && stepN == 1);
    /* No line with room: then the order of own-first, from its start. */
    CHECK(RunFirst(1, 1, TRUE, NOV, OKS, OKS, OKS, &scanned, &from) == OKS && from == MSGIRQP_FROM_ISA &&
          stepN == 2 && stepOrder[0] == 3 && stepOrder[1] == 0);
    CHECK(RunFirst(3, 3, TRUE, NOV, NOV, OKS, OKS, &scanned, &from) == OKS && from == MSGIRQP_FROM_HIGH &&
          scanned == 3 && stepN == 3 && stepOrder[2] == 1);
    CHECK(RunFirst(3, 3, TRUE, NOV, NOV, NOV, NOV, &scanned, &from) == NOV && from == MSGIRQP_FROM_NONE &&
          stepN == 4 && stepOrder[0] == 3 && stepOrder[3] == 2);   /* the last join names a full line */
    CHECK(RunFirst(3, 3, TRUE, NOV, MSGIRQ_STATUS_NO_MEMORY, OKS, OKS, &scanned, &from) ==
              MSGIRQ_STATUS_NO_MEMORY && stepCalls[1] == 0 && stepCalls[2] == 0);
    /* Without the share flag, or with the ISA pool not scanned, there is no
     * first join (the claim call refuses JOIN_FIRST without SHARE anyway). */
    CHECK(RunFirst(1, 1, FALSE, OKS, NOV, OKS, OKS, &scanned, &from) == NOV && stepCalls[3] == 0 &&
          stepCalls[2] == 0);
    CHECK(RunFirst(3, 2, TRUE, OKS, OKS, NOV, OKS, &scanned, &from) == NOV && scanned == 2 &&
          stepCalls[3] == 0 && stepCalls[0] == 0 && stepCalls[2] == 0);
    /* The flags a claim may pass: JOIN_FIRST only with SHARE. */
    CHECK(MsgIrqpIsaFlagsOk(0) && MsgIrqpIsaFlagsOk(MSGIRQ_ISA_FLAG_OVERRIDE) &&
          MsgIrqpIsaFlagsOk(MSGIRQ_ISA_FLAG_SHARE) &&
          MsgIrqpIsaFlagsOk(MSGIRQ_ISA_FLAG_SHARE | MSGIRQ_ISA_FLAG_JOIN_FIRST) &&
          MsgIrqpIsaFlagsOk(MSGIRQ_ISA_FLAG_OVERRIDE | MSGIRQ_ISA_FLAG_SHARE | MSGIRQ_ISA_FLAG_JOIN_FIRST));
    CHECK(!MsgIrqpIsaFlagsOk(MSGIRQ_ISA_FLAG_JOIN_FIRST) &&
          !MsgIrqpIsaFlagsOk(MSGIRQ_ISA_FLAG_OVERRIDE | MSGIRQ_ISA_FLAG_JOIN_FIRST) &&
          !MsgIrqpIsaFlagsOk(0x8) && !MsgIrqpIsaFlagsOk(MSGIRQ_ISA_FLAG_SHARE | 0x8) &&
          !MsgIrqpIsaFlagsOk(0x80000000UL));
    CHECK(MSGIRQ_ISA_FLAG_JOIN_FIRST == 0x4);
    /* A list with entries for one pool only: the other is not scanned,
     * and without the ISA pool scanned nothing is joined. */
    CHECK(Run(3, 2, TRUE, OKS, NOV, OKS, &scanned, &from) == NOV && scanned == 2 && stepCalls[0] == 0 &&
          stepCalls[2] == 0);
    CHECK(Run(3, 2, FALSE, OKS, MSGIRQ_STATUS_NO_INPUTS, OKS, &scanned, &from) == NOV && scanned == 2);
    CHECK(Run(3, 1, TRUE, NOV, OKS, OKS, &scanned, &from) == OKS && scanned == 1 &&
          from == MSGIRQP_FROM_JOIN && stepCalls[1] == 0);
    CHECK(Run(3, 1, FALSE, NOV, OKS, OKS, &scanned, &from) == NOV && scanned == 1 && stepCalls[1] == 0);
#undef OKS
#undef NOV
}


/* ------------------------------------------------------------------ */
/* The published state's pure decisions (design record 07)             */
/* ------------------------------------------------------------------ */

static void PubF(MSGIRQP_PUB_FACTS *f, ULONG call, ULONG status)
{
    memset(f, 0, sizeof(*f));
    f->Call = call;
    f->Status = status;
    f->Mode = MSGIRQ_MODE_FAKE_IRQ;
}

static void PubConnFacts(MSGIRQP_PUB_FACTS *f)
{
    f->Live = TRUE;
    f->Type = MSGIRQ_MESSAGE_MSIX;
    f->Messages = 1;
    f->Vector = 0x1B2;
    f->Irql = 10;
    f->Affinity = 1;
    f->MessageAddress = 0xFEE00000UL;
    f->MessageData = 0xB2;
    f->Source = 2;
    f->Counted = 1;
}

static void TestPub(void)
{
    static MSGIRQP_PUB_SLOT t[MSGIRQP_PUB_SLOTS];
    MSGIRQP_PUB_SNAP s;
    MSGIRQP_PUB_FACTS f;
    WCHAR name[40];
    UCHAR dn[16];
    static const WCHAR drv[] = L"\\Driver\\msgtest";
    static const WCHAR longname[] = L"\\Driver\\averyveryverylongdrivername";
    static const WCHAR bare[] = L"plain";
    ULONG n;
    ULONG lost;
    LONG i;
    MSGIRQP_PUB_SNAP scratch;
    MSGIRQP_PUB_SNAP *sp;

    /* The layout of section 3. */
    CHECK(sizeof(MSGIRQP_PUB_SNAP) == 200 && FIELD_OFFSET(MSGIRQP_PUB_SNAP, Flags) == 196 &&
          FIELD_OFFSET(MSGIRQP_PUB_SNAP, ConnState) == 28 &&
          FIELD_OFFSET(MSGIRQP_PUB_SNAP, InitReason) == 56 && FIELD_OFFSET(MSGIRQP_PUB_SNAP, Source) == 88 &&
          FIELD_OFFSET(MSGIRQP_PUB_SNAP, Irq) == 100 && FIELD_OFFSET(MSGIRQP_PUB_SNAP, Counted) == 120 &&
          FIELD_OFFSET(MSGIRQP_PUB_SNAP, NotMine) == 128 && FIELD_OFFSET(MSGIRQP_PUB_SNAP, DriverName) == 132 &&
          FIELD_OFFSET(MSGIRQP_PUB_SNAP, IsaResult) == 148 && FIELD_OFFSET(MSGIRQP_PUB_SNAP, IsaReason) == 180);

    /* connect OK: connected, the connection fields fresh, counts 0. */
    memset(&s, 0, sizeof(s));
    s.Calls = 77;
    PubF(&f, MSGIRQP_PUB_CONNECT, MSGIRQ_STATUS_OK);
    PubConnFacts(&f);
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ConnState == MSGIRQP_CONN_CONNECTED && s.Vector == 0x1B2 && s.Source == 2 && s.Counted == 1 &&
          s.Calls == 0 && s.LastCall == MSGIRQP_PUB_CONNECT && s.LastStatus == 0 && s.Mode == 1);
    /* a second connect of the same function: IN_USE keeps the live state. */
    PubF(&f, MSGIRQP_PUB_CONNECT, MSGIRQ_STATUS_IN_USE);
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ConnState == MSGIRQP_CONN_CONNECTED && s.Vector == 0x1B2 && s.LastStatus == MSGIRQ_STATUS_IN_USE);
    /* re-arm OK: refreshed, counts now; BRAKED: live, not proven safe. */
    PubF(&f, MSGIRQP_PUB_REARM, MSGIRQ_STATUS_OK);
    f.Vector = 0x1B2;
    f.MessageAddress = 0xFEE01000UL;
    f.MessageData = 0xB2;
    f.HaveCounts = TRUE;
    f.Calls = 1000;
    f.NotMine = 3;
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ConnState == MSGIRQP_CONN_CONNECTED && s.MessageAddress == 0xFEE01000UL && s.Calls == 1000 &&
          s.NotMine == 3);
    PubF(&f, MSGIRQP_PUB_REARM, MSGIRQ_STATUS_BRAKED);
    f.HaveCounts = TRUE;
    f.Calls = 1016;
    f.NotMine = 19;
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ConnState == MSGIRQP_CONN_LIVE && s.Calls == 1016 && s.LastStatus == MSGIRQ_STATUS_BRAKED);
    /* disconnect CONFIG_ACCESS: live; OK: disconnected, the route kept. */
    PubF(&f, MSGIRQP_PUB_DISCONNECT, MSGIRQ_STATUS_CONFIG_ACCESS);
    f.DetailKind = MSGIRQP_DETAIL_CONFIG;
    f.Detail = 0x72;
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ConnState == MSGIRQP_CONN_LIVE && s.DetailKind == 2 && s.Detail == 0x72);
    PubF(&f, MSGIRQP_PUB_DISCONNECT, MSGIRQ_STATUS_OK);
    f.HaveCounts = TRUE;
    f.Calls = 1100;
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ConnState == MSGIRQP_CONN_DOWN && s.Vector == 0x1B2 && s.Calls == 1100 && s.DetailKind == 0);
    /* a refused connect with nothing live changes no state. */
    PubF(&f, MSGIRQP_PUB_CONNECT, MSGIRQ_STATUS_HAL_UNSUPPORTED);
    f.DetailKind = MSGIRQP_DETAIL_HAL;
    f.Detail = MSGIRQP_HAL_VECTOR;
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ConnState == MSGIRQP_CONN_DOWN && s.Vector == 0x1B2 && s.DetailKind == 4 && s.Detail == 4);
    /* connect CONFIG_ACCESS with a live Info: state 2, fields fresh. */
    PubF(&f, MSGIRQP_PUB_CONNECT, MSGIRQ_STATUS_CONFIG_ACCESS);
    PubConnFacts(&f);
    f.Vector = 0x51;
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ConnState == MSGIRQP_CONN_LIVE && s.Vector == 0x51 && s.Calls == 0);
    /* quarantine of a connection on a claim: quarantined, the claim kept. */
    PubF(&f, MSGIRQP_PUB_DISCONNECT, MSGIRQ_STATUS_OK);
    f.Quarantine = TRUE;
    f.OnClaim = TRUE;
    f.HaveCounts = TRUE;
    f.Calls = 5;
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ConnState == MSGIRQP_CONN_QUARANTINE && s.ClaimState == MSGIRQP_CLAIM_KEPT && s.Calls == 5);

    /* The claims. */
    memset(&s, 0, sizeof(s));
    s.ConnState = MSGIRQP_CONN_DOWN;                /* an ended connection's view */
    s.Vector = 0x91;
    PubF(&f, MSGIRQP_PUB_CLAIM, MSGIRQ_STATUS_OK);
    f.Reached = TRUE;
    f.HoldsClaim = TRUE;
    f.MembersNow = 1;
    f.Irq = 7;
    f.Joinable = 1;
    f.Budget = 16;
    f.BudgetUsed = 2;
    f.IsaResult[0] = 7;
    f.IsaReason[7] = MSGIRQ_ISA_CHOSEN;
    memcpy(f.DriverName, "msgtest", 8);
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ConnState == MSGIRQP_CONN_NONE && s.Vector == 0 && s.ClaimState == MSGIRQP_CLAIM_HELD &&
          s.Irq == 7 && s.Joinable == 1 && s.Members == 1 && s.Budget == 16 && s.BudgetUsed == 2 &&
          s.IsaResult[0] == 7 && s.IsaReason[7] == 1 && s.DriverName[0] == 'm');
    /* IN_USE: Last* only (the member count refreshed from the claim). */
    PubF(&f, MSGIRQP_PUB_CLAIM, MSGIRQ_STATUS_IN_USE);
    f.HoldsClaim = TRUE;
    f.MembersNow = 2;
    f.Irq = 7;
    f.Joinable = 1;
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ClaimState == MSGIRQP_CLAIM_HELD && s.Irq == 7 && s.Members == 2 && s.Budget == 16 &&
          s.LastStatus == MSGIRQ_STATUS_IN_USE);
    /* another member's quarantine made the claim kept: refreshed. */
    PubF(&f, MSGIRQP_PUB_REARM, MSGIRQ_STATUS_OK);
    f.HoldsClaim = TRUE;
    f.KeptNow = TRUE;
    f.MembersNow = 2;
    f.Irq = 7;
    f.Joinable = 1;
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ClaimState == MSGIRQP_CLAIM_KEPT);
    /* release IN_USE and CLAIM_KEPT. */
    PubF(&f, MSGIRQP_PUB_RELEASE, MSGIRQ_STATUS_CLAIM_KEPT);
    f.HoldsClaim = TRUE;
    f.KeptNow = TRUE;
    f.MembersNow = 2;
    f.Irq = 7;
    f.Joinable = 1;
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ClaimState == MSGIRQP_CLAIM_KEPT && s.LastCall == MSGIRQP_PUB_RELEASE);
    /* a function's release OK: released, the members left. */
    memset(&s, 0, sizeof(s));
    s.ClaimState = MSGIRQP_CLAIM_HELD;
    s.Irq = 3;
    s.Members = 2;
    PubF(&f, MSGIRQP_PUB_RELEASE, MSGIRQ_STATUS_IN_USE);
    f.HoldsClaim = TRUE;
    f.MembersNow = 2;
    f.Irq = 3;
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ClaimState == MSGIRQP_CLAIM_HELD && s.Members == 2);
    PubF(&f, MSGIRQP_PUB_RELEASE, MSGIRQ_STATUS_OK);
    f.MembersLeft = 1;
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ClaimState == MSGIRQP_CLAIM_RELEASED && s.Members == 1 && s.Irq == 3);
    /* a failed claim with no claim held: none, the attempt recorded. */
    PubF(&f, MSGIRQP_PUB_CLAIM, MSGIRQ_STATUS_NO_VECTORS);
    f.Reached = TRUE;
    f.Budget = 16;
    f.BudgetUsed = 5;
    f.IsaReason[3] = MSGIRQ_ISA_CONFLICT;
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ClaimState == MSGIRQP_CLAIM_NONE && s.BudgetUsed == 5 && s.IsaReason[3] == MSGIRQ_ISA_CONFLICT &&
          s.Irq == 3);
    /* CLAIM_KEPT fresh (a claim made, its withdrawal failed) and repeated. */
    PubF(&f, MSGIRQP_PUB_CLAIM, MSGIRQ_STATUS_CLAIM_KEPT);
    f.Fresh = TRUE;
    f.Reached = TRUE;
    f.HoldsClaim = TRUE;
    f.KeptNow = TRUE;
    f.MembersNow = 1;
    f.Irq = 10;
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ClaimState == MSGIRQP_CLAIM_KEPT && s.Irq == 10 && s.Members == 1);
    PubF(&f, MSGIRQP_PUB_CLAIM, MSGIRQ_STATUS_CLAIM_KEPT);
    f.HoldsClaim = TRUE;
    f.KeptNow = TRUE;
    f.MembersNow = 1;
    f.Irq = 10;                                     /* the claim held, read afresh */
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ClaimState == MSGIRQP_CLAIM_KEPT && s.Irq == 10 && s.LastStatus == MSGIRQ_STATUS_CLAIM_KEPT);
    /* the held claim's Irq and Joinable rebuilt on an empty entry. */
    memset(&s, 0, sizeof(s));
    PubF(&f, MSGIRQP_PUB_CONNECT, MSGIRQ_STATUS_IN_USE);
    f.HoldsClaim = TRUE;
    f.MembersNow = 2;
    f.Irq = 5;
    f.Joinable = 1;
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ClaimState == MSGIRQP_CLAIM_HELD && s.Irq == 5 && s.Joinable == 1 && s.Members == 2);
    /* a claim beside a live connection keeps the connection's route. */
    memset(&s, 0, sizeof(s));
    s.ConnState = MSGIRQP_CONN_CONNECTED;
    s.Source = 1;
    s.Vector = 0x72;
    PubF(&f, MSGIRQP_PUB_CLAIM, MSGIRQ_STATUS_OK);
    f.Reached = TRUE;
    f.HoldsClaim = TRUE;
    f.MembersNow = 1;
    f.Irq = 24;
    MsgIrqpPubApply(&s, &f);
    CHECK(s.ConnState == MSGIRQP_CONN_CONNECTED && s.Source == 1 && s.Vector == 0x72 && s.Irq == 24);

    /* The table: a function's own entry, a free one, then the one longest
     * unchanged that is over; none when every entry is live. Free entries
     * lose nothing (complete); a replacement loses the replaced function's
     * history, so it and every entry after it are incomplete. */
    lost = 0;
    MsgIrqpPubTableInit(t, MSGIRQP_PUB_SLOTS);
    for (n = 0; n < MSGIRQP_PUB_SLOTS; n++) {
        i = MsgIrqpPubSlotFor(t, MSGIRQP_PUB_SLOTS, 0, n, 0, &lost);
        CHECK(i == (LONG)n && t[i].Snap.Flags == 0);
        t[i].Stamp = 100 + n;
        t[i].Snap.ConnState = MSGIRQP_CONN_CONNECTED;
    }
    CHECK(MsgIrqpPubSlotFor(t, MSGIRQP_PUB_SLOTS, 0, 5, 0, &lost) == 5);
    CHECK(MsgIrqpPubSlotFor(t, MSGIRQP_PUB_SLOTS, 1, 0, 0, &lost) == -1 && lost == 0);
    t[9].Snap.ConnState = MSGIRQP_CONN_DOWN;
    t[20].Snap.ConnState = MSGIRQP_CONN_DOWN;
    t[20].Stamp = 50;                               /* longer unchanged */
    t[4].Snap.ConnState = MSGIRQP_CONN_DOWN;
    t[4].Snap.ClaimState = MSGIRQP_CLAIM_HELD;      /* a claim held: not replaceable */
    t[4].Stamp = 1;
    i = MsgIrqpPubSlotFor(t, MSGIRQP_PUB_SLOTS, 1, 0, 0, &lost);
    CHECK(i == 20 && t[20].Bus == 1 && t[20].Dev == 0 && t[20].Snap.ConnState == 0 && t[20].Stamp == 0 &&
          lost == 1 && t[20].Snap.Flags == MSGIRQP_PUB_INCOMPLETE);
    t[20].Stamp = 200;                              /* the commit that follows */
    t[20].Snap.ConnState = MSGIRQP_CONN_CONNECTED;
    CHECK(MsgIrqpPubSlotFor(t, MSGIRQP_PUB_SLOTS, 2, 0, 0, &lost) == 9 && lost == 2);
    t[9].Stamp = 201;
    t[9].Snap.ClaimState = MSGIRQP_CLAIM_HELD;
    CHECK(MsgIrqpPubSlotFor(t, MSGIRQP_PUB_SLOTS, 3, 0, 0, &lost) == -1 && lost == 2);
    CHECK(MsgIrqpPubSlotFor(t, MSGIRQP_PUB_SLOTS, 0, 5, 0, &lost) == 5 && t[5].Snap.Flags == 0);
    /* review: the replaced function returns with a refused connect: its
     * new entry is incomplete, not a clean "never connected". */
    t[12].Snap.ConnState = MSGIRQP_CONN_DOWN;
    sp = MsgIrqpPubEntry(t, MSGIRQP_PUB_SLOTS, 0, 20, 0, &lost, &scratch, &i);
    PubF(&f, MSGIRQP_PUB_CONNECT, MSGIRQ_STATUS_HAL_UNSUPPORTED);
    MsgIrqpPubApply(sp, &f);
    CHECK(i == 12 && sp->ConnState == MSGIRQP_CONN_NONE && sp->Flags == MSGIRQP_PUB_INCOMPLETE && lost == 3);

    /* A 33rd function with 32 live entries (2026-11-12):
     * its connect is written, not kept, incomplete; once an entry is free
     * its duplicate connect (IN_USE) and re-arm land in a new entry that
     * stays incomplete, and so does any entry taken after the loss. */
    lost = 0;
    MsgIrqpPubTableInit(t, MSGIRQP_PUB_SLOTS);
    for (n = 0; n < MSGIRQP_PUB_SLOTS; n++) {
        i = MsgIrqpPubSlotFor(t, MSGIRQP_PUB_SLOTS, 0, n, 0, &lost);
        t[i].Stamp = 100 + n;
        t[i].Snap.ConnState = MSGIRQP_CONN_CONNECTED;
    }
    sp = MsgIrqpPubEntry(t, MSGIRQP_PUB_SLOTS, 1, 0, 0, &lost, &scratch, &i);
    PubF(&f, MSGIRQP_PUB_CONNECT, MSGIRQ_STATUS_OK);
    PubConnFacts(&f);
    MsgIrqpPubApply(sp, &f);
    CHECK(i == -1 && sp == &scratch && lost == 1 && scratch.Flags == MSGIRQP_PUB_INCOMPLETE &&
          scratch.ConnState == MSGIRQP_CONN_CONNECTED && scratch.Vector == 0x1B2);
    sp = MsgIrqpPubEntry(t, MSGIRQP_PUB_SLOTS, 0, 3, 0, &lost, &scratch, &i);
    CHECK(i == 3 && sp == &t[3].Snap && t[3].Snap.Flags == 0 && lost == 1);   /* its own: complete */
    t[7].Snap.ConnState = MSGIRQP_CONN_DOWN;        /* another function disconnects */
    sp = MsgIrqpPubEntry(t, MSGIRQP_PUB_SLOTS, 1, 0, 0, &lost, &scratch, &i);
    PubF(&f, MSGIRQP_PUB_CONNECT, MSGIRQ_STATUS_IN_USE);
    MsgIrqpPubApply(sp, &f);
    CHECK(i == 7 && sp == &t[7].Snap && t[7].Bus == 1 && lost == 2 &&
          t[7].Snap.Flags == MSGIRQP_PUB_INCOMPLETE && t[7].Snap.ConnState == MSGIRQP_CONN_NONE);
    sp = MsgIrqpPubEntry(t, MSGIRQP_PUB_SLOTS, 1, 0, 0, &lost, &scratch, &i);
    PubF(&f, MSGIRQP_PUB_REARM, MSGIRQ_STATUS_OK);
    f.Vector = 0x1B2;
    MsgIrqpPubApply(sp, &f);
    CHECK(i == 7 && lost == 2 && t[7].Snap.Flags == MSGIRQP_PUB_INCOMPLETE &&
          t[7].Snap.ConnState == MSGIRQP_CONN_CONNECTED);
    /* the count saturates: a loss never makes later entries complete again */
    lost = 0xFFFFFFFFUL;
    t[12].Snap.ConnState = MSGIRQP_CONN_DOWN;
    i = MsgIrqpPubSlotFor(t, MSGIRQP_PUB_SLOTS, 2, 0, 0, &lost);
    CHECK(i == 12 && lost == 0xFFFFFFFFUL && t[12].Snap.Flags == MSGIRQP_PUB_INCOMPLETE);
    for (n = 0; n < MSGIRQP_PUB_SLOTS; n++) {
        t[n].Snap.ConnState = MSGIRQP_CONN_CONNECTED;
    }
    sp = MsgIrqpPubEntry(t, MSGIRQP_PUB_SLOTS, 3, 0, 0, &lost, &scratch, &i);
    CHECK(i == -1 && lost == 0xFFFFFFFFUL && sp->Flags == MSGIRQP_PUB_INCOMPLETE);

    /* The key names and the driver's name. */
    n = MsgIrqpPubHex(name, (ULONG_PTR)0x8F3A0010UL, 8);
    CHECK(n == 8 && name[0] == '8' && name[1] == 'F' && name[2] == '3' && name[3] == 'A' && name[7] == '0' &&
          name[8] == 0);
    n = MsgIrqpPubFunctionName(name, 255, 31, 7);
    CHECK(n == 8 && name[0] == '2' && name[3] == '_' && name[4] == '3' && name[6] == '_' && name[7] == '7' &&
          name[8] == 0);
    n = MsgIrqpPubFunctionName(name, 0, 6, 0);
    CHECK(n == 5 && name[0] == '0' && name[1] == '_' && name[2] == '6' && name[4] == '0');
    MsgIrqpPubDriverName(dn, drv, sizeof(drv) / 2 - 1);
    CHECK(memcmp(dn, "msgtest", 8) == 0 && dn[15] == 0);
    MsgIrqpPubDriverName(dn, longname, sizeof(longname) / 2 - 1);
    CHECK(memcmp(dn, "averyveryverylo", 15) == 0 && dn[15] == 0);
    MsgIrqpPubDriverName(dn, bare, sizeof(bare) / 2 - 1);
    CHECK(memcmp(dn, "plain", 6) == 0);
    MsgIrqpPubDriverName(dn, NULL, 0);
    CHECK(dn[0] == 0);
}

/* ------------------------------------------------------------------ */
/* The event history's ring (design record 08)                         */
/* ------------------------------------------------------------------ */

static MSGIRQP_RING Ring;
static ULONG RingTime;

static void RingReset(void)
{
    memset(&Ring, 0, sizeof(Ring));
    RingTime = 0;
}

static void RingNote(ULONG Kind, ULONG Where, ULONG A0, ULONG A1, ULONG A2, ULONG A3, BOOLEAN Fold)
{
    ULONG a[4];

    a[0] = A0;
    a[1] = A1;
    a[2] = A2;
    a[3] = A3;
    RingTime += 10;
    MsgIrqpRingNote(&Ring, Kind, Where, a, RingTime, 0, Fold);
}

/* The newest record. */
static MSGIRQ_EVENT *RingNewest(void)
{
    return &Ring.Slot[(Ring.Written - 1) & MSGIRQP_RING_MASK];
}

/* What a read with After would copy (the loop of MsgIrqReadHistory). */
static ULONG RingRead(ULONG After, MSGIRQ_EVENT *Out, ULONG Max, ULONG *Skipped)
{
    ULONG p;
    ULONG n = 0;
    MSGIRQ_EVENT e;

    *Skipped = (After != 0) ? MsgIrqpRingSkipped(Ring.Overwritten, Ring.LastOverwritten, After)
                            : Ring.Overwritten;
    for (p = Ring.Written - Ring.Held; p != Ring.Written && n < Max; p++) {
        if (!MsgIrqpRingAt(&Ring, p, &e)) {
            continue;
        }
        if (After == 0 || MsgIrqpSeqAfter(e.Sequence, After)) {
            Out[n++] = e;
        }
    }
    return n;
}

static void TestHistory(void)
{
    static ULONG buf[(MSGIRQP_HIST_HEADER + MSI4NT_HISTORY_EVENTS * 32) / 4];
    MSGIRQP_HIST_HEAD *h = (MSGIRQP_HIST_HEAD *)buf;
    MSGIRQ_EVENT *rec = (MSGIRQ_EVENT *)((UCHAR *)buf + MSGIRQP_HIST_HEADER);
    MSGIRQ_EVENT out[MSI4NT_HISTORY_EVENTS + 8];
    MSGIRQP_RING_STAGE st;
    ULONG skipped;
    ULONG n;
    ULONG k;
    ULONG bytes;
    BOOLEAN ok;

    /* Sizes and offsets (record 08, sections 3 to 5). */
    CHECK(sizeof(MSGIRQ_EVENT) == 32 && FIELD_OFFSET(MSGIRQ_EVENT, Kind) == 12 &&
          FIELD_OFFSET(MSGIRQ_EVENT, Location) == 14 && FIELD_OFFSET(MSGIRQ_EVENT, Arg) == 16);
    CHECK(sizeof(MSGIRQ_HISTORY) == 32);
    CHECK(sizeof(MSGIRQP_HIST_HEAD) == 56 && FIELD_OFFSET(MSGIRQP_HIST_HEAD, NowLow) == 40 &&
          FIELD_OFFSET(MSGIRQP_HIST_HEAD, LoadTimeLow) == 48);
    CHECK(MSI4NT_HISTORY_EVENTS == 64);
    CHECK(MsgIrqpEvLocation(0, 6, 0) == 0x30 && MsgIrqpEvLocation(255, 31, 7) == 0xFFFF &&
          MsgIrqpEvLocation(256, 0, 0) == MSGIRQP_EV_COPY);
    CHECK(MsgIrqpPowerOfTwo(1) && MsgIrqpPowerOfTwo(2) && !MsgIrqpPowerOfTwo(3) &&
          MsgIrqpPowerOfTwo(0x80000000UL) && !MsgIrqpPowerOfTwo(0));

    /* An empty ring. */
    RingReset();
    CHECK(RingRead(0, out, 8, &skipped) == 0 && skipped == 0);
    CHECK(MsgIrqpRingDirty(&Ring));                         /* nothing written yet */

    /* A copy's own event, then a function's. */
    RingNote(MSGIRQ_EVENT_INIT, MSGIRQP_EV_COPY, 1, 0, 1, 0, FALSE);
    CHECK(Ring.Slot[0].Kind == (MSGIRQ_EVENT_INIT | MSGIRQ_EVENT_COPY) && Ring.Slot[0].Location == 0 &&
          Ring.Slot[0].Sequence == 1 && Ring.Slot[0].TimeLow == 10);
    RingNote(MSGIRQ_EVENT_CONNECT, MsgIrqpEvLocation(255, 31, 7), 0, 0x1B2, 10, 0xB2, FALSE);
    CHECK(Ring.Slot[1].Kind == MSGIRQ_EVENT_CONNECT && Ring.Slot[1].Location == 0xFFFF &&
          Ring.Slot[1].Sequence == 2);
    CHECK(MSGIRQ_EVENT_KIND(Ring.Slot[0].Kind) == MSGIRQ_EVENT_INIT);

    /* Wrap: 70 more records; the ring holds the newest 64, oldest first. */
    for (k = 0; k < 70; k++) {
        RingNote(MSGIRQ_EVENT_STRAY, 0x30, k, k, 0x51, 0, FALSE);
    }
    CHECK(Ring.Written == 72 && Ring.Held == 64 && Ring.Sequence == 72);
    CHECK(Ring.Overwritten == 8 && Ring.LastOverwritten == 8);
    n = RingRead(0, out, MSI4NT_HISTORY_EVENTS + 8, &skipped);
    CHECK(n == 64 && out[0].Sequence == 9 && out[63].Sequence == 72 && skipped == 8);
    for (k = 1, ok = TRUE; k < n; k++) {
        ok = (BOOLEAN)(ok && out[k].Sequence == out[k - 1].Sequence + 1);
    }
    CHECK(ok);
    n = RingRead(4, out, 64, &skipped);                     /* 5..8 gone */
    CHECK(n == 64 && skipped == 4 && out[0].Sequence == 9);
    n = RingRead(8, out, 64, &skipped);
    CHECK(n == 64 && skipped == 0);
    n = RingRead(70, out, 64, &skipped);
    CHECK(n == 2 && out[0].Sequence == 71 && skipped == 0);
    n = RingRead(72, out, 64, &skipped);
    CHECK(n == 0 && skipped == 0);
    n = RingRead(0, out, 3, &skipped);                      /* a short buffer: the oldest */
    CHECK(n == 3 && out[0].Sequence == 9 && out[2].Sequence == 11);
    CHECK(!MsgIrqpRingAt(&Ring, 7, &out[0]) && MsgIrqpRingAt(&Ring, 8, &out[0]) &&
          out[0].Sequence == 9 && !MsgIrqpRingAt(&Ring, 72, &out[0]));

    /* The sequence crossing 0xFFFFFFFF: 0 is skipped, positions are not. */
    RingReset();
    Ring.Sequence = 0xFFFFFFFEUL;
    for (k = 0; k < 66; k++) {
        RingNote(MSGIRQ_EVENT_STRAY, 0x30, k, 0, 0, 0, FALSE);
    }
    CHECK(Ring.Held == 64 && Ring.Written == 66);
    n = RingRead(0, out, 64, &skipped);
    CHECK(n == 64 && out[0].Arg[0] == 2 && out[63].Arg[0] == 65);   /* the newest 64, in order */
    for (k = 0, ok = TRUE; k < n; k++) {
        ok = (BOOLEAN)(ok && out[k].Sequence != 0);
    }
    CHECK(ok);
    CHECK(out[0].Sequence == 2 && out[63].Sequence == 65);          /* FFFFFFFF, 1, 2 ... */
    CHECK(Ring.LastOverwritten == 1 && Ring.Overwritten == 2);
    n = RingRead(0xFFFFFFFEUL, out, 64, &skipped);
    CHECK(n == 64 && skipped == 2);                                  /* FFFFFFFF and 1 overwritten */
    n = RingRead(0xFFFFFFFFUL, out, 64, &skipped);
    CHECK(n == 64 && skipped == 1);

    /* Folding: re-arms with changing counts fold; the fold takes a new
     * number and moves the change count. */
    RingReset();
    RingNote(MSGIRQ_EVENT_REARM, 0x30, 0, 0x000000B2, 5, 0, TRUE);
    k = Ring.Changes;
    RingNote(MSGIRQ_EVENT_REARM, 0x30, 0, 0x000000B2, 6, 1, TRUE);
    CHECK(Ring.Held == 1 && Ring.Sequence == 2 && RingNewest()->Sequence == 2 &&
          RingNewest()->Arg[0] == (1UL << 16) && RingNewest()->Arg[2] == 6 && RingNewest()->Arg[3] == 1 &&
          RingNewest()->TimeLow == 20 && Ring.Changes == k + 1);
    RingNote(MSGIRQ_EVENT_REARM, 0x30, 0, 0x000000B2, 7, 1, TRUE);
    CHECK(Ring.Held == 1 && RingNewest()->Arg[0] == (2UL << 16));
    RingNote(MSGIRQ_EVENT_REARM, 0x30, 10, 0x000000B2, 7, 1, TRUE);  /* another status */
    CHECK(Ring.Held == 2 && RingNewest()->Arg[0] == 10);
    RingNote(MSGIRQ_EVENT_REARM, 0x30, 10, 0x010000B2, 7, 1, TRUE);  /* another target */
    CHECK(Ring.Held == 3);
    RingNote(MSGIRQ_EVENT_REARM, 0x38, 10, 0x010000B2, 7, 1, TRUE);  /* another function */
    CHECK(Ring.Held == 4);
    /* Refusals fold only when every argument matches. */
    RingNote(MSGIRQ_EVENT_REFUSED, 0x30, 9, 1, 0, 0, TRUE);
    RingNote(MSGIRQ_EVENT_REFUSED, 0x30, 9, 1, 0, 0, TRUE);
    CHECK(Ring.Held == 5 && RingNewest()->Arg[0] == ((1UL << 16) | 9));
    RingNote(MSGIRQ_EVENT_REFUSED, 0x30, 9, 1, 5, 2, TRUE);
    CHECK(Ring.Held == 6);
    RingNote(MSGIRQ_EVENT_REFUSED, MSGIRQP_EV_COPY, 9, 1, 5, 2, TRUE);   /* the copy's, not the function's */
    CHECK(Ring.Held == 7);
    /* A record no longer the newest is not folded into. */
    RingNote(MSGIRQ_EVENT_STRAY, 0x30, 1, 1, 0x51, 0, FALSE);
    RingNote(MSGIRQ_EVENT_REFUSED, MSGIRQP_EV_COPY, 9, 1, 5, 2, TRUE);
    CHECK(Ring.Held == 9 && RingNewest()->Arg[0] == 9);
    /* Saturation. */
    RingNewest()->Arg[0] = 9 | (0xFFFFUL << 16);
    RingNote(MSGIRQ_EVENT_REFUSED, MSGIRQP_EV_COPY, 9, 1, 5, 2, TRUE);
    CHECK(Ring.Held == 9 && RingNewest()->Arg[0] == (9 | (0xFFFFUL << 16)));
    /* A note that is not foldable never folds. */
    RingNote(MSGIRQ_EVENT_STRAY, 0x30, 1, 1, 0x51, 0, FALSE);
    RingNote(MSGIRQ_EVENT_STRAY, 0x30, 1, 1, 0x51, 0, FALSE);
    CHECK(Ring.Held == 11);
    /* A read across a fold's gap. */
    n = RingRead(1, out, 64, &skipped);
    CHECK(n == 11 && out[0].Sequence == 3 && skipped == 0);

    /* Staging and its settling: Lost exact, a failed write commits nothing. */
    RingReset();
    for (k = 0; k < 10; k++) {
        RingNote(MSGIRQ_EVENT_STRAY, 0x30, k, 0, 0, 0, FALSE);
    }
    bytes = MsgIrqpRingStage(&Ring, buf, MSGIRQ_TIME_NT, 7, 8, 0x11, 0x22, &st);
    CHECK(bytes == 56 + 10 * 32 && h->Size == bytes && h->Version == 1 && h->HeaderSize == 56 &&
          h->RecordSize == 32 && h->Capacity == 64 && h->Count == 10 && h->Newest == 10 && h->Lost == 0 &&
          h->Dropped == 0 && h->TimeUnit == 100 && h->NowLow == 7 && h->NowHigh == 8 &&
          h->LoadTimeLow == 0x11 && h->LoadTimeHigh == 0x22);
    CHECK(rec[0].Sequence == 1 && rec[9].Sequence == 10 && rec[9].Arg[0] == 9);
    CHECK(Ring.Mark[0] == MSGIRQP_MARK_STAGED && Ring.Mark[9] == MSGIRQP_MARK_STAGED);
    CHECK(MsgIrqpRingDirty(&Ring));                         /* staged, not yet written */
    MsgIrqpRingSettle(&Ring, &st, TRUE);
    CHECK(!MsgIrqpRingDirty(&Ring) && Ring.Mark[0] == MSGIRQP_MARK_DONE && Ring.Mark[9] == MSGIRQP_MARK_DONE &&
          Ring.PubLost == 0);
    /* 60 more: 6 of the first ten overwritten, but they were written. */
    for (k = 0; k < 60; k++) {
        RingNote(MSGIRQ_EVENT_STRAY, 0x30, k, 0, 0, 0, FALSE);
    }
    CHECK(MsgIrqpRingDirty(&Ring) && Ring.PubLost == 0);
    (VOID)MsgIrqpRingStage(&Ring, buf, MSGIRQ_TIME_NT, 0, 0, 0, 0, &st);
    CHECK(h->Count == 64 && h->Lost == 0 && rec[0].Sequence == 7);
    MsgIrqpRingSettle(&Ring, &st, TRUE);
    /* 100 more (36 lost: the first 64 overwrite written records), a
     * failed write, 20 more (20 lost), another failed write, then one
     * that succeeds: 56, each counted once. */
    for (k = 0; k < 100; k++) {
        RingNote(MSGIRQ_EVENT_STRAY, 0x30, k, 0, 0, 0, FALSE);
    }
    CHECK(Ring.PubLost == 36);
    (VOID)MsgIrqpRingStage(&Ring, buf, MSGIRQ_TIME_NT, 0, 0, 0, 0, &st);
    CHECK(h->Lost == 36);
    MsgIrqpRingSettle(&Ring, &st, FALSE);
    CHECK(Ring.Mark[0] == MSGIRQP_MARK_NEW && Ring.PubLost == 36 && MsgIrqpRingDirty(&Ring));
    for (k = 0; k < 20; k++) {
        RingNote(MSGIRQ_EVENT_STRAY, 0x30, k, 0, 0, 0, FALSE);
    }
    (VOID)MsgIrqpRingStage(&Ring, buf, MSGIRQ_TIME_NT, 0, 0, 0, 0, &st);
    CHECK(h->Lost == 56);
    MsgIrqpRingSettle(&Ring, &st, FALSE);
    (VOID)MsgIrqpRingStage(&Ring, buf, MSGIRQ_TIME_NT, 0, 0, 0, 0, &st);
    CHECK(h->Lost == 56);                                   /* nothing counted twice */
    MsgIrqpRingSettle(&Ring, &st, TRUE);
    CHECK(Ring.PubLost == 56 && !MsgIrqpRingDirty(&Ring));
    /* Events noted while a value is written stay due. */
    RingNote(MSGIRQ_EVENT_STRAY, 0x30, 1, 0, 0, 0, FALSE);
    (VOID)MsgIrqpRingStage(&Ring, buf, MSGIRQ_TIME_NT, 0, 0, 0, 0, &st);
    RingNote(MSGIRQ_EVENT_STRAY, 0x30, 2, 0, 0, 0, FALSE); /* during the write */
    MsgIrqpRingSettle(&Ring, &st, TRUE);
    CHECK(MsgIrqpRingDirty(&Ring) && RingNewest() == &Ring.Slot[(Ring.Written - 1) & MSGIRQP_RING_MASK] &&
          Ring.Mark[(Ring.Written - 1) & MSGIRQP_RING_MASK] == MSGIRQP_MARK_NEW);
    (VOID)MsgIrqpRingStage(&Ring, buf, MSGIRQ_TIME_NT, 0, 0, 0, 0, &st);
    CHECK(h->Lost == 56 && rec[63].Arg[0] == 2);
    MsgIrqpRingSettle(&Ring, &st, TRUE);
    CHECK(!MsgIrqpRingDirty(&Ring));
    /* A fold after a write makes the ring due again, and loses nothing. */
    RingNote(MSGIRQ_EVENT_REARM, 0x30, 0, 1, 0, 0, TRUE);
    (VOID)MsgIrqpRingStage(&Ring, buf, 0, 0, 0, 0, 0, &st);
    MsgIrqpRingSettle(&Ring, &st, TRUE);
    RingNote(MSGIRQ_EVENT_REARM, 0x30, 0, 1, 1, 0, TRUE);
    CHECK(MsgIrqpRingDirty(&Ring));
    (VOID)MsgIrqpRingStage(&Ring, buf, 0, 0, 0, 0, 0, &st);
    CHECK(h->Lost == 56 && h->Newest == Ring.Sequence && rec[63].Arg[0] == (1UL << 16));
    MsgIrqpRingSettle(&Ring, &st, TRUE);

    /* Staged records overwritten while their value is written: not lost
     * when it is written, lost when it is not. */
    RingReset();
    for (k = 0; k < 64; k++) {
        RingNote(MSGIRQ_EVENT_STRAY, 0x30, k, 0, 0, 0, FALSE);
    }
    (VOID)MsgIrqpRingStage(&Ring, buf, MSGIRQ_TIME_NT, 0, 0, 0, 0, &st);
    for (k = 0; k < 64; k++) {
        RingNote(MSGIRQ_EVENT_STRAY, 0x30, 100 + k, 0, 0, 0, FALSE);   /* during the write */
    }
    CHECK(Ring.PubLost == 0 && Ring.PubPending == 64);
    MsgIrqpRingSettle(&Ring, &st, TRUE);
    CHECK(Ring.PubLost == 0 && Ring.PubPending == 0 && Ring.Mark[0] == MSGIRQP_MARK_NEW);
    for (k = 0; k < 64; k++) {
        RingNote(MSGIRQ_EVENT_STRAY, 0x30, 200 + k, 0, 0, 0, FALSE);    /* the 64 noted during it, lost */
    }
    CHECK(Ring.PubLost == 64);
    (VOID)MsgIrqpRingStage(&Ring, buf, MSGIRQ_TIME_NT, 0, 0, 0, 0, &st);
    for (k = 0; k < 10; k++) {
        RingNote(MSGIRQ_EVENT_STRAY, 0x30, 300 + k, 0, 0, 0, FALSE);    /* 10 staged ones overwritten */
    }
    MsgIrqpRingSettle(&Ring, &st, FALSE);
    CHECK(Ring.PubLost == 74 && Ring.PubPending == 0);

    /* Folds stop once the oldest record held is a horizon behind; the
     * repeats are then new records until the old ones are gone. */
    RingReset();
    RingNote(MSGIRQ_EVENT_STRAY, 0x30, 1, 0, 0, 0, FALSE);
    RingNote(MSGIRQ_EVENT_REARM, 0x30, 0, 1, 0, 0, TRUE);
    Ring.Sequence = MSGIRQP_FOLD_HORIZON - 1;               /* as if folded that often */
    RingNewest()->Sequence = Ring.Sequence;
    RingNote(MSGIRQ_EVENT_REARM, 0x30, 0, 1, 0, 0, TRUE);  /* number H, H - 1 from the oldest: folds */
    CHECK(Ring.Held == 2);
    RingNote(MSGIRQ_EVENT_REARM, 0x30, 0, 1, 0, 0, TRUE);  /* now a horizon apart: a new record */
    CHECK(Ring.Held == 3 && RingNewest()->Arg[0] == 0);
    for (k = 0; k < 61; k++) {
        RingNote(MSGIRQ_EVENT_REARM, 0x30, 0, 1, 0, 0, TRUE);  /* still new records */
    }
    CHECK(Ring.Held == 64 && Ring.Slot[0].Sequence == 1);
    RingNote(MSGIRQ_EVENT_REARM, 0x30, 0, 1, 0, 0, TRUE);  /* pushes out record 1 */
    CHECK(Ring.Slot[0].Sequence != 1 && Ring.Overwritten == 1);
    RingNote(MSGIRQ_EVENT_REARM, 0x30, 0, 1, 0, 0, TRUE);  /* every record now near: folds again */
    CHECK(Ring.Written == 65 && (RingNewest()->Arg[0] >> 16) == 1);

    /* Saturating counts. */
    CHECK(MsgIrqpSatAdd(0xFFFFFFF0UL, 0x20) == 0xFFFFFFFFUL && MsgIrqpSatAdd(1, 2) == 3);
    CHECK(MsgIrqpRingSkipped(0, 5, 1) == 0 && MsgIrqpRingSkipped(3, 10, 2) == 3 &&
          MsgIrqpRingSkipped(30, 10, 2) == 8 && MsgIrqpRingSkipped(30, 10, 10) == 0);
}

/* ------------------------------------------------------------------ */
/* MsgIrqUninitialize's decision (design record 01, section 10)        */
/* ------------------------------------------------------------------ */

/* A copy as the decision sees it, with the one resource MsgIrqInitialize
 * keeps (the local APIC page's mapping) counted. The kernel half of the
 * two calls is not run here: this model applies the header's decision the
 * way MsgIrqUninitialize does. */
typedef struct {
    MSGIRQP_HELD held;
    int mapped;                 /* the page is mapped now */
    int maps, unmaps;
} COPY;

static void CopyInit(COPY *c, int apicHal)
{
    if (c->held.Initialized)
        return;                 /* MsgIrqInitialize on a started copy: OK, nothing done */
    c->held.Initialized = TRUE;
    if (apicHal) {
        c->mapped = 1;
        c->maps++;
    }
}

static ULONG CopyUninit(COPY *c)
{
    BOOLEAN go = (BOOLEAN)2;
    ULONG st = MsgIrqpUninitDecide(&c->held, &go);

    CHECK(go == TRUE || go == FALSE);                /* always written */
    if (go) {
        CHECK(st == MSGIRQ_STATUS_OK);
        if (c->mapped) {
            c->mapped = 0;
            c->unmaps++;
        }
        c->held.Initialized = FALSE;
    }
    return st;
}

static void TestUninit(void)
{
    COPY c;
    MSGIRQP_HELD h;
    BOOLEAN go;
    int k;

    /* Every refusal, each alone and all together: nothing is to be done. */
    for (k = 1; k < 16; k++) {
        memset(&h, 0, sizeof(h));
        h.Passive = TRUE;
        h.Initialized = TRUE;
        h.Connections = (BOOLEAN)((k & 1) != 0);
        h.Claims = (BOOLEAN)((k & 2) != 0);
        h.Quarantined = (k & 4) ? 3 : 0;
        if (k & 8)
            h.Passive = FALSE;
        go = TRUE;
        CHECK(MsgIrqpUninitDecide(&h, &go) ==
              (ULONG)((k & 8) ? MSGIRQ_STATUS_INVALID_PARAMETER : MSGIRQ_STATUS_IN_USE));
        CHECK(go == FALSE);
    }
    /* Above PASSIVE_LEVEL the answer is the same whatever the copy holds,
     * and on a copy that never started too. */
    memset(&h, 0, sizeof(h));
    go = TRUE;
    CHECK(MsgIrqpUninitDecide(&h, &go) == MSGIRQ_STATUS_INVALID_PARAMETER && go == FALSE);
    h.Initialized = TRUE;
    go = TRUE;
    CHECK(MsgIrqpUninitDecide(&h, &go) == MSGIRQ_STATUS_INVALID_PARAMETER && go == FALSE);

    /* The no-op cases: a copy that never started (or whose start failed). */
    memset(&h, 0, sizeof(h));
    h.Passive = TRUE;
    go = TRUE;
    CHECK(MsgIrqpUninitDecide(&h, &go) == MSGIRQ_STATUS_OK && go == FALSE);
    /* ... whatever the other fields say: only a started copy is looked at. */
    h.Connections = TRUE;
    h.Quarantined = 1;
    go = TRUE;
    CHECK(MsgIrqpUninitDecide(&h, &go) == MSGIRQ_STATUS_OK && go == FALSE);

    /* A started copy that holds nothing is ended. */
    memset(&h, 0, sizeof(h));
    h.Passive = TRUE;
    h.Initialized = TRUE;
    go = FALSE;
    CHECK(MsgIrqpUninitDecide(&h, &go) == MSGIRQ_STATUS_OK && go == TRUE);

    /* init -> uninit -> init -> uninit on an APIC-mode HAL: each start's
     * mapping is released by its end, and a second end does nothing. */
    memset(&c, 0, sizeof(c));
    c.held.Passive = TRUE;
    CHECK(CopyUninit(&c) == MSGIRQ_STATUS_OK && c.unmaps == 0);     /* before any start */
    CopyInit(&c, 1);
    CopyInit(&c, 1);                                 /* a second start changes nothing */
    CHECK(c.maps == 1 && c.mapped == 1);
    CHECK(CopyUninit(&c) == MSGIRQ_STATUS_OK);
    CHECK(c.maps == 1 && c.unmaps == 1 && c.mapped == 0 && !c.held.Initialized);
    CHECK(CopyUninit(&c) == MSGIRQ_STATUS_OK);       /* idempotent */
    CHECK(c.unmaps == 1);
    CopyInit(&c, 1);
    CHECK(c.held.Initialized && c.maps == 2 && c.mapped == 1);
    CHECK(CopyUninit(&c) == MSGIRQ_STATUS_OK);
    CHECK(c.maps == 2 && c.unmaps == 2 && c.mapped == 0);

    /* Nothing mapped (a PIC-mode HAL, Vista and later, 98 and ME): the
     * copy is ended all the same, and there is nothing to unmap. */
    memset(&c, 0, sizeof(c));
    c.held.Passive = TRUE;
    CopyInit(&c, 0);
    CHECK(CopyUninit(&c) == MSGIRQ_STATUS_OK);
    CHECK(c.maps == 0 && c.unmaps == 0 && !c.held.Initialized);
    CopyInit(&c, 0);
    CHECK(c.held.Initialized);
    CHECK(CopyUninit(&c) == MSGIRQ_STATUS_OK && !c.held.Initialized);

    /* A refusal changes nothing: the mapping stays, the copy stays
     * started, and the call succeeds once the connection has ended. */
    memset(&c, 0, sizeof(c));
    c.held.Passive = TRUE;
    CopyInit(&c, 1);
    c.held.Connections = TRUE;
    CHECK(CopyUninit(&c) == MSGIRQ_STATUS_IN_USE);
    CHECK(c.held.Initialized && c.mapped == 1 && c.unmaps == 0);
    c.held.Connections = FALSE;
    c.held.Claims = TRUE;
    CHECK(CopyUninit(&c) == MSGIRQ_STATUS_IN_USE);
    CHECK(c.held.Initialized && c.mapped == 1 && c.unmaps == 0);
    c.held.Claims = FALSE;
    c.held.Passive = FALSE;
    CHECK(CopyUninit(&c) == MSGIRQ_STATUS_INVALID_PARAMETER);
    CHECK(c.held.Initialized && c.mapped == 1 && c.unmaps == 0);
    c.held.Passive = TRUE;
    CHECK(CopyUninit(&c) == MSGIRQ_STATUS_OK);
    CHECK(!c.held.Initialized && c.mapped == 0 && c.unmaps == 1);

    /* A quarantine is for the rest of the boot: the copy is never ended
     * after one, however often the call is made. */
    memset(&c, 0, sizeof(c));
    c.held.Passive = TRUE;
    CopyInit(&c, 1);
    c.held.Quarantined = 1;
    for (k = 0; k < 3; k++) {
        CHECK(CopyUninit(&c) == MSGIRQ_STATUS_IN_USE);
        CHECK(c.held.Initialized && c.mapped == 1 && c.unmaps == 0);
    }
}

/* The library's thread (design record 01, section 11): the decisions the
 * kernel half makes through the pure core. */
/* The arrival check's loop (record 01, section 7.5, point 4), driven by a
 * look that finds the thread on its processor at its ArriveAt-th call
 * (0: never) and a wait that counts. */
static ULONG ArriveLooks, ArriveWaits, ArriveAt;
static BOOLEAN ArriveLook(MSGIRQP_BOUND *R)
{
    ArriveLooks++;
    if (ArriveAt != 0 && ArriveLooks == ArriveAt) {
        R->Id = 7;
        return TRUE;
    }
    return FALSE;
}
static VOID ArriveWait(VOID)
{
    ArriveWaits++;
}
static BOOLEAN ArriveRun(ULONG At, ULONG *Waits)
{
    MSGIRQP_BOUND r;

    memset(&r, 0, sizeof(r));
    ArriveLooks = ArriveWaits = 0;
    ArriveAt = At;
    *Waits = 0xFFFFFFFFUL;
    return MsgIrqpArrive(&r, ArriveLook, ArriveWait, Waits);
}

static void TestThread(void)
{
    ULONG none, reason, mode;
    ULONG cpu, bits = (ULONG)(sizeof(KAFFINITY) * 8);
    KAFFINITY active;

    /* The start: with the thread created, the fake-IRQ path, and nothing
     * else touched. */
    none = MSGIRQ_STATUS_HAL_UNSUPPORTED;
    reason = 0;
    mode = MsgIrqpThreadDecide(FALSE, TRUE, &none, &reason);
    CHECK(mode == MSGIRQ_MODE_FAKE_IRQ && none == MSGIRQ_STATUS_HAL_UNSUPPORTED && reason == 0);
    /* Not created: mode none, the status of its own, reason 7; never the
     * caller's thread instead. */
    none = MSGIRQ_STATUS_HAL_UNSUPPORTED;
    reason = 0;
    mode = MsgIrqpThreadDecide(FALSE, FALSE, &none, &reason);
    CHECK(mode == MSGIRQ_MODE_NONE && none == MSGIRQ_STATUS_NO_THREAD && reason == 7);
    CHECK(MSGIRQ_STATUS_NO_THREAD == 15);
    /* The option's build has no thread to miss. */
    none = MSGIRQ_STATUS_HAL_UNSUPPORTED;
    reason = 0;
    mode = MsgIrqpThreadDecide(TRUE, FALSE, &none, &reason);
    CHECK(mode == MSGIRQ_MODE_FAKE_IRQ && none == MSGIRQ_STATUS_HAL_UNSUPPORTED && reason == 0);
    mode = MsgIrqpThreadDecide(TRUE, TRUE, &none, &reason);
    CHECK(mode == MSGIRQ_MODE_FAKE_IRQ && reason == 0);

    /* A request's processor: a bit of the mask's own width, and active. */
    active = (KAFFINITY)0x5;                            /* processors 0 and 2 */
    CHECK(MsgIrqpTargetValid(0, active) && MsgIrqpTargetValid(2, active));
    CHECK(!MsgIrqpTargetValid(1, active) && !MsgIrqpTargetValid(3, active));
    CHECK(!MsgIrqpTargetValid(0, 0));
    for (cpu = 0; cpu < bits; cpu++) {
        CHECK(MsgIrqpTargetValid(cpu, ((KAFFINITY)1) << cpu));
        CHECK(!MsgIrqpTargetValid(cpu, (KAFFINITY)~(((KAFFINITY)1) << cpu)));
    }
    /* Past the width nothing is valid, whatever the mask (no shift is made). */
    CHECK(!MsgIrqpTargetValid(bits, (KAFFINITY)~(KAFFINITY)0));
    CHECK(!MsgIrqpTargetValid(bits + 31, (KAFFINITY)~(KAFFINITY)0));
    CHECK(!MsgIrqpTargetValid(0xFFFFFFFFUL, (KAFFINITY)~(KAFFINITY)0));

    /* The drain counts only when it was served and ran where the message
     * goes: the ID read there is the address's destination. */
    CHECK(MsgIrqpDrainCounts(TRUE, 0, MsgIrqpAddress(0)));
    CHECK(MsgIrqpDrainCounts(TRUE, 5, MsgIrqpAddress(5)));
    CHECK(MsgIrqpDrainCounts(TRUE, 0xFF, MsgIrqpAddress(0xFF)));
    CHECK(!MsgIrqpDrainCounts(TRUE, 0, MsgIrqpAddress(1)));     /* ran on another processor */
    CHECK(!MsgIrqpDrainCounts(TRUE, 1, MsgIrqpAddress(0)));
    CHECK(!MsgIrqpDrainCounts(FALSE, 5, MsgIrqpAddress(5)));    /* not served: no thread, no valid target */
    CHECK(!MsgIrqpDrainCounts(FALSE, 0, MsgIrqpAddress(0)));
    CHECK(!MsgIrqpDrainCounts(TRUE, 5, 0));
    for (cpu = 0; cpu < 256; cpu++) {
        CHECK(MsgIrqpDrainCounts(TRUE, cpu, MsgIrqpAddress(cpu)));
        CHECK(!MsgIrqpDrainCounts(TRUE, cpu, MsgIrqpAddress((cpu + 1) & 0xFF)));
    }

    /* The IDT confirmation's window: from the object, the window's length,
     * and no wrap below the object. */
    CHECK(MsgIrqpGateInObject(0x80001000UL, 0x80001000UL, 0x400));
    CHECK(MsgIrqpGateInObject(0x800013FFUL, 0x80001000UL, 0x400));
    CHECK(!MsgIrqpGateInObject(0x80001400UL, 0x80001000UL, 0x400));
    CHECK(!MsgIrqpGateInObject(0x80000FFFUL, 0x80001000UL, 0x400));
    CHECK(!MsgIrqpGateInObject(0, 0x80001000UL, 0x400));        /* a gate past the IDT's limit reads 0 */
    CHECK(MsgIrqpGateInObject(0xFFFFFFF0UL, 0xFFFFFF00UL, 0x400));
    CHECK(!MsgIrqpGateInObject(0x10UL, 0xFFFFFF00UL, 0x400));   /* no wrap past the top */

    /* The request's operations are distinct, and none is 0 (an unset record). */
    CHECK(MSGIRQP_BOUND_ID != 0 && MSGIRQP_BOUND_IDT != 0 && MSGIRQP_BOUND_DRAIN != 0 &&
          MSGIRQP_BOUND_END != 0);
    CHECK(MSGIRQP_BOUND_ID != MSGIRQP_BOUND_IDT && MSGIRQP_BOUND_ID != MSGIRQP_BOUND_DRAIN &&
          MSGIRQP_BOUND_ID != MSGIRQP_BOUND_END && MSGIRQP_BOUND_IDT != MSGIRQP_BOUND_DRAIN &&
          MSGIRQP_BOUND_IDT != MSGIRQP_BOUND_END && MSGIRQP_BOUND_DRAIN != MSGIRQP_BOUND_END);

    /* Record 01, section 7.5, point 5: a request served but not reached
     * has no ID, confirms nothing and drains nothing, although the ID it
     * holds (0, a valid one) would otherwise match. */
    {
        MSGIRQP_BOUND r;
        ULONG id;

        memset(&r, 0, sizeof(r));
        r.Op = MSGIRQP_BOUND_ID;
        r.Id = 0;
        r.Reached = FALSE;
        id = 0x55;
        CHECK(!MsgIrqpIdAnswer(&r, TRUE, &id) && id == 0);
        r.Reached = TRUE;
        r.Id = 3;
        CHECK(MsgIrqpIdAnswer(&r, TRUE, &id) && id == 3);
        CHECK(!MsgIrqpIdAnswer(&r, FALSE, &id) && id == 0);     /* not served */
        r.Id = 0;
        CHECK(MsgIrqpIdAnswer(&r, TRUE, &id) && id == 0);       /* ID 0, reached: an answer */

        r.Op = MSGIRQP_BOUND_IDT;
        r.Confirms = TRUE;
        r.Reached = FALSE;
        CHECK(!MsgIrqpIdtAnswer(&r, TRUE));
        r.Reached = TRUE;
        CHECK(MsgIrqpIdtAnswer(&r, TRUE) && !MsgIrqpIdtAnswer(&r, FALSE));
        r.Confirms = FALSE;
        CHECK(!MsgIrqpIdtAnswer(&r, TRUE));

        r.Op = MSGIRQP_BOUND_DRAIN;
        r.Id = 0;
        r.Reached = FALSE;
        CHECK(!MsgIrqpDrainAnswer(&r, TRUE, MsgIrqpAddress(0)));
        r.Reached = TRUE;
        CHECK(MsgIrqpDrainAnswer(&r, TRUE, MsgIrqpAddress(0)));
        CHECK(!MsgIrqpDrainAnswer(&r, FALSE, MsgIrqpAddress(0)));
        CHECK(!MsgIrqpDrainAnswer(&r, TRUE, MsgIrqpAddress(1)));
        for (cpu = 0; cpu < 256; cpu++) {
            r.Id = cpu;
            r.Reached = FALSE;
            CHECK(!MsgIrqpDrainAnswer(&r, TRUE, MsgIrqpAddress(cpu)));
            r.Reached = TRUE;
            CHECK(MsgIrqpDrainAnswer(&r, TRUE, MsgIrqpAddress(cpu)));
        }
    }

    /* Record 01, section 7.5, point 4: one look, then at most 16 waits each
     * followed by a look; reached at the first look with no wait, at the
     * last with 16, never after it. */
    {
        ULONG at, waits;

        CHECK(MSGIRQP_ARRIVAL_WAITS == 16);
        CHECK(ArriveRun(1, &waits) && waits == 0 && ArriveLooks == 1 && ArriveWaits == 0);
        CHECK(ArriveRun(2, &waits) && waits == 1 && ArriveLooks == 2 && ArriveWaits == 1);
        CHECK(ArriveRun(17, &waits) && waits == 16 && ArriveLooks == 17 && ArriveWaits == 16);
        CHECK(!ArriveRun(18, &waits) && waits == 16 && ArriveLooks == 17 && ArriveWaits == 16);
        CHECK(!ArriveRun(0, &waits) && waits == 16 && ArriveLooks == 17 && ArriveWaits == 16);
        for (at = 1; at <= 17; at++) {
            CHECK(ArriveRun(at, &waits) && waits == at - 1 && ArriveWaits == at - 1);
        }
    }

    /* Record 01, section 7.5, point 6: the mask of a processor count, the
     * low bits, never a shift by the full width. */
    CHECK(MsgIrqpMaskOfCount(0) == 0);
    CHECK(MsgIrqpMaskOfCount(1) == (KAFFINITY)0x1);
    CHECK(MsgIrqpMaskOfCount(2) == (KAFFINITY)0x3);
    CHECK(MsgIrqpMaskOfCount(31) == (KAFFINITY)0x7FFFFFFFUL);
    CHECK(MsgIrqpMaskOfCount(bits) == (KAFFINITY)~(KAFFINITY)0);
    CHECK(MsgIrqpMaskOfCount(bits + 1) == (KAFFINITY)~(KAFFINITY)0);
    CHECK(MsgIrqpMaskOfCount(255) == (KAFFINITY)~(KAFFINITY)0);
    if (bits == 32) {
        CHECK(MsgIrqpMaskOfCount(32) == (KAFFINITY)0xFFFFFFFFUL);
    }
    for (cpu = 1; cpu <= bits; cpu++) {
        KAFFINITY m = MsgIrqpMaskOfCount(cpu);

        CHECK(MsgIrqpTargetValid(cpu - 1, m) && MsgIrqpTargetValid(0, m));
        CHECK(cpu == bits || !MsgIrqpTargetValid(cpu, m));
    }
    CHECK(!MsgIrqpTargetValid(0, MsgIrqpMaskOfCount(0)));
    /* One processor: only processor 0; two: 0 and 1, and 2 is refused (the
     * bit past the count). */
    CHECK(MsgIrqpTargetValid(0, MsgIrqpMaskOfCount(1)) && !MsgIrqpTargetValid(1, MsgIrqpMaskOfCount(1)));
    CHECK(MsgIrqpTargetValid(1, MsgIrqpMaskOfCount(2)) && !MsgIrqpTargetValid(2, MsgIrqpMaskOfCount(2)));
}

/* The PIC-mode path's pure decisions (design record 11, sections 3 to 5). */
static void PicApicQuiet(MSGIRQP_PIC_APIC *a)
{
    memset(a, 0, sizeof(*a));
    a->Version = 0x00050014UL;          /* last LVT entry 5: perf and thermal read */
    a->Tpr = 0;
    a->Timer = a->Thermal = a->Perf = a->Error = MSGIRQP_LVT_MASKED;
    a->Lint0 = 0x700UL;                 /* ExtINT, unmasked: virtual wire */
    a->Lint1 = 0x400UL;                 /* NMI */
}

/* Section 15: the recovery's look. First the rule case by case, then a
   model of one connection: messages delivered and ended at once, deferred
   by the HAL and dispatched again when the IRQL falls (always before the
   next look, the thread having run at PASSIVE_LEVEL), or dropped by the
   HAL (stranded), with now and then a higher vector in service at a look;
   the looks must end every stranded message within two looks of the
   stranding and never run the trampoline for any other. */
static void TestPicLook(void)
{
    BOOLEAN armed = FALSE;
    ULONG snap = 0;
    ULONG seed = 12345;
    ULONG step;
    ULONG seen = 0;
    BOOLEAN inService = FALSE;
    BOOLEAN stranded = FALSE;
    ULONG strandedAt = 0;
    ULONG looks = 0;
    ULONG strandings = 0;
    ULONG recoveries = 0;
    ULONG wrong = 0;
    ULONG slow = 0;

    /* Nothing in service: idle, and an armed look disarms. */
    CHECK(MsgIrqpPicLook(MSGIRQP_PIC_EOI_NONE, 0, &armed, &snap) == MSGIRQP_PIC_LOOK_IDLE && !armed);
    /* In service: the first look arms, keeping the count. */
    CHECK(MsgIrqpPicLook(MSGIRQP_PIC_EOI_WRITE, 7, &armed, &snap) == MSGIRQP_PIC_LOOK_ARM &&
          armed && snap == 7);
    /* Still in service, an entry made since: a later message, armed again. */
    CHECK(MsgIrqpPicLook(MSGIRQP_PIC_EOI_WRITE, 8, &armed, &snap) == MSGIRQP_PIC_LOOK_ARM &&
          armed && snap == 8);
    /* Still in service, no entry since: stranded, and disarmed. */
    CHECK(MsgIrqpPicLook(MSGIRQP_PIC_EOI_WRITE, 8, &armed, &snap) == MSGIRQP_PIC_LOOK_RECOVER && !armed);
    /* After a recovery a look must arm again before it recovers again. */
    CHECK(MsgIrqpPicLook(MSGIRQP_PIC_EOI_WRITE, 8, &armed, &snap) == MSGIRQP_PIC_LOOK_ARM);
    /* A higher vector in service disarms: no EOI could end this one. */
    CHECK(MsgIrqpPicLook(MSGIRQP_PIC_EOI_ODD, 8, &armed, &snap) == MSGIRQP_PIC_LOOK_IDLE && !armed);
    CHECK(MsgIrqpPicLook(MSGIRQP_PIC_EOI_WRITE, 8, &armed, &snap) == MSGIRQP_PIC_LOOK_ARM);
    /* Not in service between two looks disarms, even with the count unchanged. */
    CHECK(MsgIrqpPicLook(MSGIRQP_PIC_EOI_NONE, 8, &armed, &snap) == MSGIRQP_PIC_LOOK_IDLE);
    CHECK(MsgIrqpPicLook(MSGIRQP_PIC_EOI_WRITE, 8, &armed, &snap) == MSGIRQP_PIC_LOOK_ARM);

    armed = FALSE;
    snap = 0;
    for (step = 0; step < 200000; step++) {
        ULONG r;
        ULONG eoi;
        ULONG k;

        /* Up to three deliveries between two looks. */
        for (k = 0; k < 3; k++) {
            seed = seed * 1103515245UL + 12345UL;
            r = (seed >> 16) % 100;
            if (inService || r >= 60) {
                continue;               /* a message waits while its vector is in service */
            }
            if (r < 2) {
                inService = TRUE;       /* dropped by the HAL: nothing enters */
                stranded = TRUE;
                strandedAt = looks;
                strandings++;
            } else {
                seen++;                 /* at once, or deferred and dispatched again: */
            }                           /* an entry, then the EOI */
        }
        seed = seed * 1103515245UL + 12345UL;
        eoi = !inService ? MSGIRQP_PIC_EOI_NONE
                         : (((seed >> 16) % 50) == 0 ? MSGIRQP_PIC_EOI_ODD : MSGIRQP_PIC_EOI_WRITE);
        looks++;
        if (MsgIrqpPicLook(eoi, seen, &armed, &snap) == MSGIRQP_PIC_LOOK_RECOVER) {
            if (!stranded) {
                wrong++;
            }
            if (looks - strandedAt > 2) {
                slow++;                 /* only a higher vector in service may delay it */
            }
            recoveries++;
            seen++;                     /* the trampoline, run by the look */
            inService = FALSE;
            stranded = FALSE;
        }
    }
    CHECK(wrong == 0);
    CHECK(strandings > 1000 && (recoveries == strandings || (stranded && recoveries + 1 == strandings)));
    CHECK(slow < strandings / 10);
}

/* Section 13: the enable's plan, applied to the registers of a
   software-disabled local APIC as the hardware leaves them (every LVT entry
   masked, the spurious vector FFh, bit 8 clear), passes section 3's checks;
   the entries the version does not name are left alone. */
static void TestPicEnable(void)
{
    MSGIRQP_PIC_WRITE w[MSGIRQP_PIC_PLAN_MAX];
    MSGIRQP_PIC_APIC a;
    ULONG regs[0x400 / 4];
    ULONG n, k, ver;

    for (ver = 0x00030014UL; ver <= 0x00050014UL; ver += 0x10000UL) {
        memset(regs, 0, sizeof(regs));
        regs[0xF0 / 4] = 0xFF;
        regs[0x80 / 4] = 0x20;
        regs[0x320 / 4] = regs[0x330 / 4] = regs[0x340 / 4] = regs[0x350 / 4] =
            regs[0x360 / 4] = regs[0x370 / 4] = MSGIRQP_LVT_MASKED;
        regs[0x30 / 4] = ver;
        n = MsgIrqpPicEnablePlan(ver, w);
        CHECK(n == 6 + ((ver >> 16) & 0xFF) - 3 && n <= MSGIRQP_PIC_PLAN_MAX);
        CHECK(w[0].Offset == 0xF0 && w[n - 1].Offset == 0x80);   /* the SVR first, the TPR last */
        for (k = 0; k < n; k++) {
            CHECK(!MsgIrqpPicWriteHolds(&w[k], regs[w[k].Offset / 4]) || w[k].Value == MSGIRQP_LVT_MASKED);
            regs[w[k].Offset / 4] = MsgIrqpPicWriteValue(&w[k], regs[w[k].Offset / 4]);
            CHECK(MsgIrqpPicWriteHolds(&w[k], regs[w[k].Offset / 4]));
        }
        CHECK((regs[0xF0 / 4] & 0x1FF) == 0x1FF);
        CHECK(regs[0x350 / 4] == 0x700 && regs[0x360 / 4] == 0x400);
        memset(&a, 0, sizeof(a));
        a.Version = ver;
        a.Tpr = regs[0x80 / 4];
        a.Timer = regs[0x320 / 4];
        a.Thermal = regs[0x330 / 4];
        a.Perf = regs[0x340 / 4];
        a.Lint0 = regs[0x350 / 4];
        a.Lint1 = regs[0x360 / 4];
        a.Error = regs[0x370 / 4];
        CHECK(MsgIrqpPicApicOk(&a, 0x3A) == MSGIRQP_PIC_OK);
    }
    /* The spurious-vector register keeps its bits above 8 (focus). */
    memset(w, 0, sizeof(w));
    (VOID)MsgIrqpPicEnablePlan(0x00040014UL, w);
    CHECK(MsgIrqpPicWriteValue(&w[0], 0x2F0UL) == 0x3FFUL);
    /* A read-back that differs does not hold. */
    CHECK(!MsgIrqpPicWriteHolds(&w[1], 0x10700UL) && !MsgIrqpPicWriteHolds(&w[1], 0x400UL));
}

static void TestPic(void)
{
    MSGIRQP_PIC_APIC a;
    ULONG isr[8];
    ULONG n;

    /* The Standard PC HAL's numbering: 30h + n with IRQL 27 - n. */
    CHECK(MsgIrqpPicLineOk(0x3A, 17));
    CHECK(!MsgIrqpPicLineOk(0x3A, 16) && !MsgIrqpPicLineOk(0x3A, 18));
    for (n = 0; n < 16; n++) {
        BOOLEAN device = (BOOLEAN)(n != 0 && n != 2 && n != 7 && n != 8 && n != 13 && n != 15);

        CHECK(MsgIrqpPicLineOk(0x30 + n, 27 - n) == device);
    }
    CHECK(!MsgIrqpPicLineOk(0x2F, 28) && !MsgIrqpPicLineOk(0x40, 11) && !MsgIrqpPicLineOk(0xB2, 10));

    /* Section 3: the firmware's virtual wire passes. */
    PicApicQuiet(&a);
    CHECK(MsgIrqpPicApicOk(&a, 0x3A) == MSGIRQP_PIC_OK);
    /* The task priority: class 2 passes, class 3 holds a 3xh vector off. */
    a.Tpr = 0x2F;
    CHECK(MsgIrqpPicApicOk(&a, 0x3A) == MSGIRQP_PIC_OK);
    a.Tpr = 0x30;
    CHECK(MsgIrqpPicApicOk(&a, 0x3A) == MSGIRQP_PIC_TPR);
    /* Each local source unmasked is refused; perf and thermal only when the
     * version says they exist. */
    PicApicQuiet(&a);
    a.Timer = 0xEF;
    CHECK(MsgIrqpPicApicOk(&a, 0x3A) == MSGIRQP_PIC_LVT);
    PicApicQuiet(&a);
    a.Error = 0xFE;
    CHECK(MsgIrqpPicApicOk(&a, 0x3A) == MSGIRQP_PIC_LVT);
    PicApicQuiet(&a);
    a.Perf = 0x400;
    CHECK(MsgIrqpPicApicOk(&a, 0x3A) == MSGIRQP_PIC_LVT);
    a.Version = 0x00030014UL;
    CHECK(MsgIrqpPicApicOk(&a, 0x3A) == MSGIRQP_PIC_OK);
    PicApicQuiet(&a);
    a.Thermal = 0x0;
    CHECK(MsgIrqpPicApicOk(&a, 0x3A) == MSGIRQP_PIC_LVT);
    a.Version = 0x00040014UL;
    CHECK(MsgIrqpPicApicOk(&a, 0x3A) == MSGIRQP_PIC_OK);
    /* A LINT pin in Fixed mode, unmasked, is refused; masked, or ExtINT or
     * NMI, it is not. */
    PicApicQuiet(&a);
    a.Lint0 = 0x31;
    CHECK(MsgIrqpPicApicOk(&a, 0x3A) == MSGIRQP_PIC_LINT);
    a.Lint0 = 0x10031UL;
    CHECK(MsgIrqpPicApicOk(&a, 0x3A) == MSGIRQP_PIC_OK);
    a.Lint1 = 0x0;
    CHECK(MsgIrqpPicApicOk(&a, 0x3A) == MSGIRQP_PIC_LINT);
    /* The vector pending or in service; another vector's bit is not looked at. */
    PicApicQuiet(&a);
    a.Isr[1] = 1UL << 26;
    CHECK(MsgIrqpPicApicOk(&a, 0x3A) == MSGIRQP_PIC_PENDING);
    PicApicQuiet(&a);
    a.Irr[1] = 1UL << 26;
    CHECK(MsgIrqpPicApicOk(&a, 0x3A) == MSGIRQP_PIC_PENDING);
    PicApicQuiet(&a);
    a.Irr[1] = 1UL << 27;
    a.Isr[7] = 0x80000000UL;
    CHECK(MsgIrqpPicApicOk(&a, 0x3A) == MSGIRQP_PIC_OK);

    /* Section 4: the EOI rule. */
    memset(isr, 0, sizeof(isr));
    CHECK(MsgIrqpPicEoiWanted(isr, 0x3A) == MSGIRQP_PIC_EOI_NONE);
    isr[1] = 1UL << 26;
    CHECK(MsgIrqpPicEoiWanted(isr, 0x3A) == MSGIRQP_PIC_EOI_WRITE);
    isr[1] |= 1UL << 10;                /* a lower vector (2Ah) in service: still ours */
    CHECK(MsgIrqpPicEoiWanted(isr, 0x3A) == MSGIRQP_PIC_EOI_WRITE);
    isr[0] = 0xFFFFFFFFUL;              /* below the vector's word: not looked at */
    CHECK(MsgIrqpPicEoiWanted(isr, 0x3A) == MSGIRQP_PIC_EOI_WRITE);
    isr[1] |= 1UL << 27;                /* 3Bh above it in the same word */
    CHECK(MsgIrqpPicEoiWanted(isr, 0x3A) == MSGIRQP_PIC_EOI_ODD);
    isr[1] = 1UL << 26;
    isr[6] = 1UL;                       /* C0h in a higher word */
    CHECK(MsgIrqpPicEoiWanted(isr, 0x3A) == MSGIRQP_PIC_EOI_ODD);
    memset(isr, 0, sizeof(isr));
    isr[1] = 0x80000000UL;              /* 3Fh, the word's last bit */
    CHECK(MsgIrqpPicEoiWanted(isr, 0x3F) == MSGIRQP_PIC_EOI_WRITE);
    isr[2] = 1UL;
    CHECK(MsgIrqpPicEoiWanted(isr, 0x3F) == MSGIRQP_PIC_EOI_ODD);

    /* Section 14: a PIC-mode connection is connected Latched, whatever the
     * line resource says (the Standard PC HAL's PCI lines are level); any
     * other connection keeps the line's own mode. */
    CHECK(MsgIrqpConnectMode(TRUE, LevelSensitive) == Latched);
    CHECK(MsgIrqpConnectMode(TRUE, Latched) == Latched);
    CHECK(MsgIrqpConnectMode(FALSE, LevelSensitive) == LevelSensitive);
    CHECK(MsgIrqpConnectMode(FALSE, Latched) == Latched);
    TestPicLook();
    TestPicEnable();
}

/* Design record 13: the legacy build always admits; the WDM build
 * admits only class 4 with one processor, refusing a two-processor PIC
 * host and classes 0, 5 and 6. */
static void TestPicAllowed(void)
{
    static const ULONG systems[] = {0, MSGIRQP_CLASS4_CLASS, 5, 6};
    ULONG i, one;

    for (i = 0; i < sizeof(systems) / sizeof(systems[0]); i++) {
        for (one = 0; one < 2; one++) {
            CHECK(MsgIrqpPicAllowed(FALSE, systems[i], (BOOLEAN)one));
            CHECK(MsgIrqpPicAllowed(TRUE, systems[i], (BOOLEAN)one) ==
                  (BOOLEAN)(systems[i] == MSGIRQP_CLASS4_CLASS && one));
        }
    }
}

/*
 * The line every fake-IRQ connect is made on, a client's own or a claimed
 * one (design record 01, section 2, step 3), and the re-arm's check of
 * the route (section 6).
 */
static void TestRoute(void)
{
    SIM s;
    MSGIRQP_IO io;
    MSGIRQP_TARGET t;
    MSGIRQP_BOUND r;
    ULONG v;

    /* Not an APIC-mode line: a PIC-mode vector, a vector past FFh, an
     * IRQL at or below DISPATCH_LEVEL. The answer the connect had before
     * the agreement rule applied to a client's own line, unchanged. */
    CHECK(MSGIRQP_DISPATCH_IRQL == 2);
    CHECK(MsgIrqpLineCheck(0x39, 17, FALSE) == MSGIRQP_LINE_NOT_APIC);      /* PIC-mode IRQ 9 */
    CHECK(MsgIrqpLineCheck(0x3A, 17, FALSE) == MSGIRQP_LINE_NOT_APIC);      /* NT 4.0, Standard PC */
    CHECK(MsgIrqpLineCheck(0x4F, 3, FALSE) == MSGIRQP_LINE_NOT_APIC);
    CHECK(MsgIrqpLineCheck(0x100, 15, FALSE) == MSGIRQP_LINE_NOT_APIC);
    CHECK(MsgIrqpLineCheck(0x51, 2, FALSE) == MSGIRQP_LINE_NOT_APIC);
    CHECK(MsgIrqpLineCheck(0x51, 0, TRUE) == MSGIRQP_LINE_NOT_APIC);
    /* The pairs the HALs run give a device's own line (the rig's expected
     * files): x86, the IRQL is the class less one; amd64, the class. */
    CHECK(MsgIrqpLineCheck(MsgIrqpIdtVector(0x183), 7, FALSE) == MSGIRQP_LINE_OK);
    CHECK(MsgIrqpLineCheck(MsgIrqpIdtVector(0x172), 6, FALSE) == MSGIRQP_LINE_OK);
    CHECK(MsgIrqpLineCheck(MsgIrqpIdtVector(0x1B2), 10, FALSE) == MSGIRQP_LINE_OK);
    CHECK(MsgIrqpLineCheck(0x82, 7, FALSE) == MSGIRQP_LINE_OK);
    CHECK(MsgIrqpLineCheck(0x81, 7, FALSE) == MSGIRQP_LINE_OK);
    CHECK(MsgIrqpLineCheck(0x71, 6, FALSE) == MSGIRQP_LINE_OK);
    CHECK(MsgIrqpLineCheck(0x51, 4, FALSE) == MSGIRQP_LINE_OK);
    CHECK(MsgIrqpLineCheck(0xB2, 10, FALSE) == MSGIRQP_LINE_OK);            /* NT 4.0, halapic and halmps */
    CHECK(MsgIrqpLineCheck(MsgIrqpIdtVector(0x171), 7, TRUE) == MSGIRQP_LINE_OK);
    CHECK(MsgIrqpLineCheck(MsgIrqpIdtVector(0x1A2), 10, TRUE) == MSGIRQP_LINE_OK);
    CHECK(MsgIrqpLineCheck(MsgIrqpIdtVector(0x1B2), 11, TRUE) == MSGIRQP_LINE_OK);
    /* What a HAL whose bands have run over returned (record 05, section
     * 3.5): APIC-mode vectors with an IRQL that is not their class's.
     * Refused for a client's own line as for a claimed one. */
    CHECK(MsgIrqpLineCheck(MsgIrqpIdtVector(0x1C0), 10, FALSE) == MSGIRQP_LINE_PAIR);
    CHECK(MsgIrqpLineCheck(MsgIrqpIdtVector(0x1B0), 9, FALSE) == MSGIRQP_LINE_PAIR);
    CHECK(MsgIrqpLineCheck(MsgIrqpIdtVector(0x170), 5, FALSE) == MSGIRQP_LINE_PAIR);
    CHECK(MsgIrqpLineCheck(0xC0, 10, FALSE) == MSGIRQP_LINE_PAIR);
    CHECK(MsgIrqpLineCheck(0xB0, 9, FALSE) == MSGIRQP_LINE_PAIR);
    CHECK(MsgIrqpLineCheck(0x83, 6, FALSE) == MSGIRQP_LINE_PAIR);
    CHECK(MsgIrqpLineCheck(0x83, 8, FALSE) == MSGIRQP_LINE_PAIR);
    /* Each architecture's rule refuses the other's pairs. */
    CHECK(MsgIrqpLineCheck(0xB2, 10, TRUE) == MSGIRQP_LINE_PAIR);
    CHECK(MsgIrqpLineCheck(0xB2, 11, FALSE) == MSGIRQP_LINE_PAIR);
    CHECK(MsgIrqpLineCheck(0x71, 7, FALSE) == MSGIRQP_LINE_PAIR);
    /* The lowest APIC-mode pair of each rule, and the first IRQL above
     * DISPATCH_LEVEL (class 4 on x86, 3 on amd64, which has no such
     * vector: below 50h). */
    CHECK(MsgIrqpLineCheck(0x50, 4, FALSE) == MSGIRQP_LINE_OK);
    CHECK(MsgIrqpLineCheck(0x50, 3, FALSE) == MSGIRQP_LINE_PAIR);
    CHECK(MsgIrqpLineCheck(0x50, 5, TRUE) == MSGIRQP_LINE_OK);
    CHECK(MsgIrqpLineCheck(0x50, 3, TRUE) == MSGIRQP_LINE_PAIR);
    /* Every vector and IRQL: OK exactly where the vector is an APIC-mode
     * one, the IRQL is above DISPATCH_LEVEL and the two agree. */
    {
        ULONG irql;
        int amd64;

        for (amd64 = 0; amd64 < 2; amd64++) {
            for (v = 0; v < 0x110; v++) {
                for (irql = 0; irql < 32; irql++) {
                    ULONG want = MSGIRQP_LINE_OK;

                    if (v < 0x50 || v > 0xFF || irql <= 2) {
                        want = MSGIRQP_LINE_NOT_APIC;
                    } else if (irql + (amd64 ? 0 : 1) != ((v >> 4) & 0xF)) {
                        want = MSGIRQP_LINE_PAIR;
                    }
                    CHECK(MsgIrqpLineCheck(v, irql, (BOOLEAN)amd64) == want);
                }
            }
        }
    }

    /* The gate's three answers at a re-arm: not served, or served and not
     * reached, says nothing of the gate; reached, it leads into the
     * object or elsewhere. */
    memset(&r, 0, sizeof(r));
    r.Op = MSGIRQP_BOUND_IDT;
    r.Reached = TRUE;
    r.Confirms = TRUE;
    CHECK(MsgIrqpGateAnswer(&r, TRUE) == MSGIRQP_GATE_OWN);
    CHECK(MsgIrqpGateAnswer(&r, FALSE) == MSGIRQP_GATE_UNREAD);
    r.Confirms = FALSE;
    CHECK(MsgIrqpGateAnswer(&r, TRUE) == MSGIRQP_GATE_ELSEWHERE);
    CHECK(MsgIrqpGateAnswer(&r, FALSE) == MSGIRQP_GATE_UNREAD);
    r.Reached = FALSE;
    CHECK(MsgIrqpGateAnswer(&r, TRUE) == MSGIRQP_GATE_UNREAD);
    r.Confirms = TRUE;
    CHECK(MsgIrqpGateAnswer(&r, TRUE) == MSGIRQP_GATE_UNREAD);              /* a stale answer is not one */
    /* The connect's answer is the same question with two answers. */
    r.Reached = TRUE;
    CHECK(MsgIrqpIdtAnswer(&r, TRUE) && MsgIrqpGateAnswer(&r, TRUE) == MSGIRQP_GATE_OWN);

    /* A re-arm whose route no longer holds, MSI: the function, still
     * armed from before the sleep, is disabled and nothing else is
     * written; the address and the data are not rewritten. */
    SimInit(&s, 0x0000, 0, 1);
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSI);
    t.IntdCapable = TRUE;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(3), MsgIrqpData(0x61)) == MSGIRQ_STATUS_OK);
    CHECK((Get16(&s, 0x52) & 0x0001) != 0);
    s.nlog = 0;
    CHECK(MsgIrqpReArmRefuse(&io, &t) == MSGIRQ_STATUS_HAL_UNSUPPORTED);
    CHECK((Get16(&s, 0x52) & 0x0001) == 0);
    CHECK(FirstWrite(&s, 0x54) == -1 && FirstWrite(&s, 0x58) == -1);
    CHECK(WriteSetting(&s, 0x52, 0x0001) == -1);                            /* never enabled */
    CHECK((Get16(&s, 0x04) & 0x0400) != 0);                                 /* INTx stays off */
    /* The function as a sleep left it (the capability reset, the bus
     * driver's command register): refused the same, and MSI stays off. */
    Put16(&s, 0x52, 0x0000, 0x0071);
    Put32(&s, 0x54, 0, 0xFFFFFFFC);
    s.nlog = 0;
    CHECK(MsgIrqpReArmRefuse(&io, &t) == MSGIRQ_STATUS_HAL_UNSUPPORTED);
    CHECK((Get16(&s, 0x52) & 0x0001) == 0 && FirstWrite(&s, 0x54) == -1 && Get32(&s, 0x54) == 0);
    /* Idempotent, and the connection's target is as it was: a later
     * re-arm, the route holding again, arms as ever. */
    CHECK(MsgIrqpReArmRefuse(&io, &t) == MSGIRQ_STATUS_HAL_UNSUPPORTED);
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(3), MsgIrqpData(0x61)) == MSGIRQ_STATUS_OK);
    CHECK((Get16(&s, 0x52) & 0x0001) != 0 && Get32(&s, 0x54) == 0xFEE03000UL);
    /* The disable not confirmed (a write that fails): MSI is in an unknown
     * state, and the status says so, not HAL_UNSUPPORTED. */
    s.writes = 0;
    s.fail_write_at = 1;
    CHECK(MsgIrqpReArmRefuse(&io, &t) == MSGIRQ_STATUS_CONFIG_ACCESS);
    s.fail_write_at = 0;
    s.reads = 0;
    s.fail_read_at = 1;
    CHECK(MsgIrqpReArmRefuse(&io, &t) == MSGIRQ_STATUS_CONFIG_ACCESS);
    s.fail_read_at = 0;
    CHECK(MsgIrqpReArmRefuse(&io, &t) == MSGIRQ_STATUS_HAL_UNSUPPORTED);
    CHECK((Get16(&s, 0x52) & 0x0001) == 0);
    /* A function that no longer answers: not confirmed. */
    SimRemove(&s);
    CHECK(MsgIrqpReArmRefuse(&io, &t) == MSGIRQ_STATUS_CONFIG_ACCESS);

    /* MSI-X: the Enable bit cleared, as the disarm does it. */
    SimInit(&s, 0x0000, 1, 1);
    io = SimIo(&s);
    ArmTarget(&s, &t, MSGIRQ_MESSAGE_MSIX);
    t.Table = s.table;
    t.TableEntries = 8;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x61) == MSGIRQ_STATUS_OK);
    CHECK((Get16(&s, 0x72) & 0x8000) != 0);
    CHECK(MsgIrqpReArmRefuse(&io, &t) == MSGIRQ_STATUS_HAL_UNSUPPORTED);
    CHECK((Get16(&s, 0x72) & 0x8000) == 0);
}

/* The system class of a WDM build (design record 03, section 4, and design
 * record 12, section 3.1): WDM 1.10 is NT 5 only on a kernel of major
 * version 5 or more. A WDM layer that answers WDM 1.10 (or 6.0) on NT 3.1
 * to 4.0 leaves the build without a path there unless the NT names resolve
 * (class 4, the x86 WDM build, default or hosted, with Class4Build TRUE):
 * those systems are the legacy build's otherwise (design record 14). */
static void TestSystemClass(void)
{
    /* Stock 98 and 98 SE (WDM 1.00) and Me (WDM 1.05) miss the floor. */
    CHECK(MsgIrqpSystemClass(FALSE, FALSE, FALSE, 0, FALSE, FALSE) == 0);
    CHECK(MsgIrqpSystemClass(FALSE, FALSE, TRUE, 5, FALSE, FALSE) == 0);
    CHECK(MsgIrqpSystemClass(FALSE, TRUE, TRUE, 6, FALSE, FALSE) == 0);
    /* NT 3.1, 3.5 and 3.51 under a WDM 1.10 layer: no PsGetVersion. */
    CHECK(MsgIrqpSystemClass(TRUE, FALSE, FALSE, 0, FALSE, FALSE) == 0);
    CHECK(MsgIrqpSystemClass(TRUE, FALSE, FALSE, 5, FALSE, FALSE) == 0);   /* major unread */
    /* A routine that answers 3 (3.1, 3.5, 3.51) or 4 (4.0), with missing NT names. */
    CHECK(MsgIrqpSystemClass(TRUE, FALSE, TRUE, 3, FALSE, FALSE) == 0);
    CHECK(MsgIrqpSystemClass(TRUE, FALSE, TRUE, 4, FALSE, FALSE) == 0);
    /* With all NT names, but Class4Build FALSE: still refused. */
    CHECK(MsgIrqpSystemClass(TRUE, FALSE, TRUE, 3, TRUE, FALSE) == 0);
    CHECK(MsgIrqpSystemClass(TRUE, FALSE, TRUE, 4, TRUE, FALSE) == 0);
    /* With all NT names, in the WDM build (default or hosted): class 4. */
    CHECK(MsgIrqpSystemClass(TRUE, FALSE, TRUE, 3, TRUE, TRUE) == 4);
    CHECK(MsgIrqpSystemClass(TRUE, FALSE, TRUE, 4, TRUE, TRUE) == 4);
    /* The names without a version to ask (NT 3.5 and 3.51): no class 4. */
    CHECK(MsgIrqpSystemClass(TRUE, FALSE, FALSE, 0, TRUE, TRUE) == 0);
    /* A major below 3, even with all NT names: no class 4. */
    CHECK(MsgIrqpSystemClass(TRUE, FALSE, TRUE, 2, TRUE, TRUE) == 0);
    /* The layer answering WDM 6.0 too on those kernels. */
    CHECK(MsgIrqpSystemClass(TRUE, TRUE, FALSE, 0, FALSE, FALSE) == 0);
    CHECK(MsgIrqpSystemClass(TRUE, TRUE, TRUE, 3, FALSE, FALSE) == 0);
    CHECK(MsgIrqpSystemClass(TRUE, TRUE, TRUE, 4, FALSE, FALSE) == 0);
    /* WDM 6.0 does not trump the class-4 rule: the major is still below 5. */
    CHECK(MsgIrqpSystemClass(TRUE, TRUE, TRUE, 3, TRUE, TRUE) == 4);
    CHECK(MsgIrqpSystemClass(TRUE, TRUE, TRUE, 4, TRUE, TRUE) == 4);
    /* 2000, XP and 2003 (5.0, 5.1, 5.2), their own WDM 1.10 to 1.30, or
     * the layer on them: never class 4, whatever the NT names. */
    CHECK(MsgIrqpSystemClass(TRUE, FALSE, TRUE, 5, FALSE, FALSE) == 5);
    CHECK(MsgIrqpSystemClass(TRUE, FALSE, TRUE, 5, TRUE, TRUE) == 5);
    CHECK(MsgIrqpSystemClass(TRUE, FALSE, TRUE, 0xFFFFFFFFUL, FALSE, FALSE) == 5);
    /* Vista and later. */
    CHECK(MsgIrqpSystemClass(TRUE, TRUE, TRUE, 6, FALSE, FALSE) == 6);
    CHECK(MsgIrqpSystemClass(TRUE, TRUE, TRUE, 10, FALSE, FALSE) == 6);
    CHECK(MsgIrqpSystemClass(TRUE, TRUE, TRUE, 5, FALSE, FALSE) == 6);     /* the WDM answer decides 5 or 6 */
    /* The floor and the new class itself. */
    CHECK(MSGIRQP_NT_MAJOR_MIN == 5UL);
    CHECK(MSGIRQP_CLASS4_CLASS == 4UL);
}

/* Design record 14: enabling class 4 in the WDM build (default or hosted)
 * cannot change 98/ME, 2000/XP/2003 or Vista and later. All Boolean inputs
 * are crossed with the major-version cases below, including the ULONG
 * maximum. On major 5 and later the NT-family names are not asked; a
 * line below 50h is refused as in a WDM build without the PIC path, and
 * publishing on 5 and 6 is unchanged (0 still does not publish).
 * Class 4 now publishes too: design record 07, section 8, and record 12,
 * section 3.4. Only majors 3 and 4 with all NT names gain
 * class 4; a layer missing any name is still refused. */
static void TestWdmUnchanged(void)
{
    static const ULONG majors[] = {0, 1, 2, 3, 4, 5, 6, 10, 0xFFFFFFFFUL};
    static const ULONG systems[] = {0, 5, 6};
    ULONG i, wdm110, wdm60, have, names, major, expected;

    for (i = 0; i < sizeof(majors) / sizeof(majors[0]); i++) {
        major = majors[i];
        for (wdm110 = 0; wdm110 < 2; wdm110++) {
            for (wdm60 = 0; wdm60 < 2; wdm60++) {
                for (have = 0; have < 2; have++) {
                    for (names = 0; names < 2; names++) {
                        expected = wdm110 && have && major >= 5 ? (wdm60 ? 6UL : 5UL) : 0UL;
                        CHECK(MsgIrqpSystemClass((BOOLEAN)wdm110, (BOOLEAN)wdm60,
                                  (BOOLEAN)have, major, (BOOLEAN)names, FALSE) == expected);
                        if (wdm110 && have && (major == 3 || major == 4) && names) {
                            expected = 4;
                        }
                        CHECK(MsgIrqpSystemClass((BOOLEAN)wdm110, (BOOLEAN)wdm60,
                                  (BOOLEAN)have, major, (BOOLEAN)names, TRUE) == expected);
                        if (!wdm110 || (have && major >= 5)) {
                            CHECK(MsgIrqpSystemClass((BOOLEAN)wdm110, (BOOLEAN)wdm60,
                                      (BOOLEAN)have, major, (BOOLEAN)names, TRUE) ==
                                  MsgIrqpSystemClass((BOOLEAN)wdm110, (BOOLEAN)wdm60,
                                      (BOOLEAN)have, major, (BOOLEAN)names, FALSE));
                        }
                        if (major == 3 || major == 4) {
                            expected = wdm110 && have && names ? 4UL : 0UL;
                            CHECK(MsgIrqpSystemClass((BOOLEAN)wdm110, (BOOLEAN)wdm60,
                                      (BOOLEAN)have, major, (BOOLEAN)names, TRUE) == expected);
                            CHECK(MsgIrqpSystemClass((BOOLEAN)wdm110, (BOOLEAN)wdm60,
                                      (BOOLEAN)have, major, (BOOLEAN)names, FALSE) == 0);
                        }
                    }
                }
            }
        }
        if (major >= 5) {
            CHECK(!MsgIrqpAsksForNames(TRUE, major));
        }
    }
    for (i = 0; i < sizeof(systems) / sizeof(systems[0]); i++) {
        for (names = 0; names < 2; names++) {
            CHECK(!MsgIrqpPicAllowed(TRUE, systems[i], (BOOLEAN)names));
        }
    }
    CHECK(MsgIrqpPublishes(5));
    CHECK(MsgIrqpPublishes(6));
    CHECK(!MsgIrqpPublishes(0));
    CHECK(MsgIrqpPublishes(MSGIRQP_CLASS4_CLASS));
}

/* The class-4 decisions of design record 12, extracted into the pure core
 * so they are tested here: the names asked and answered, what publishes,
 * the resolved processor's number, and the arrival look's comparison. */

static ULONG FakeCpu, FakeCpuTarget, FakeCpuMoveAfter, FakeCpuWaits, FakeCpuWork;
static UCHAR __stdcall FakeCpuNumber(VOID)
{
    return (UCHAR)FakeCpu;
}
static VOID FakeCpuWait(VOID)
{
    FakeCpuWaits++;
    if (FakeCpuMoveAfter != 0 && FakeCpuWaits == FakeCpuMoveAfter) {
        FakeCpu = FakeCpuTarget;
    }
}
static BOOLEAN FakeCpuLook(MSGIRQP_BOUND *R)
{
    if (!MsgIrqpOnProcessor((ULONG)FakeCpuNumber(), R)) {
        return FALSE;
    }
    R->Id = 7;
    FakeCpuWork++;
    return TRUE;
}
static BOOLEAN FakeArriveRun(ULONG Cpu, ULONG Initial, ULONG MoveAfter, ULONG *Waits)
{
    MSGIRQP_BOUND r;

    memset(&r, 0, sizeof(r));
    r.Cpu = Cpu;
    FakeCpu = Initial;
    FakeCpuTarget = Cpu;
    FakeCpuMoveAfter = MoveAfter;
    FakeCpuWaits = FakeCpuWork = 0;
    *Waits = 0xFFFFFFFFUL;
    return MsgIrqpArrive(&r, FakeCpuLook, FakeCpuWait, Waits);
}

/* (a) The version/major table: the names are asked where the version floor
 * is not met (no version to ask, or a major below 5), never on 2000 and
 * later. */
static void TestClass4AsksNames(void)
{
    CHECK(MsgIrqpAsksForNames(FALSE, 0));
    CHECK(MsgIrqpAsksForNames(FALSE, 5));                 /* major unread */
    CHECK(MsgIrqpAsksForNames(TRUE, 2));                  /* a major below 3 asks too, and is refused later */
    CHECK(MsgIrqpAsksForNames(TRUE, 3));                  /* NT 3.1, 3.5, 3.51 */
    CHECK(MsgIrqpAsksForNames(TRUE, 4));                  /* NT 4.0 */
    CHECK(!MsgIrqpAsksForNames(TRUE, MSGIRQP_NT_MAJOR_MIN));
    CHECK(!MsgIrqpAsksForNames(TRUE, 5));                 /* 2000, XP, 2003 */
    CHECK(!MsgIrqpAsksForNames(TRUE, 6));                 /* Vista */
    CHECK(!MsgIrqpAsksForNames(TRUE, 10));
    CHECK(!MsgIrqpAsksForNames(TRUE, 0xFFFFFFFFUL));
}

/* (b) The NT-family names (design record 12, section 3.1): all three
 * must resolve; the active-processor name alone, also answered by
 * rdc-winwdm's 9x backend, is not enough. */
static void TestClass4NtNames(void)
{
    ULONG set, active, cpu;
    PVOID p = &set;

    for (set = 0; set < 2; set++) {
        for (active = 0; active < 2; active++) {
            for (cpu = 0; cpu < 2; cpu++) {
                CHECK(MsgIrqpNtNames(set ? p : NULL, active ? p : NULL,
                                    cpu ? p : NULL) == (BOOLEAN)(set && active && cpu));
            }
        }
    }
    CHECK(!MsgIrqpNtNames(NULL, p, NULL));
}

/* Stock 98, 98 SE and Me miss the WDM 1.10 floor. Also exercise class
 * selection with a raised WDM answer and missing NT routines.
 * TestNtAndHelper separately covers the platform gate before the WDM probe. */
static void TestWin9x(void)
{
    ULONG build, wdm60, have, names, i;
    static const ULONG majors[] = {0, 3, 4, 5, 6, 0xFFFFFFFFUL};
    PVOID p = &build;

    for (build = 0; build < 2; build++) {
        for (wdm60 = 0; wdm60 < 2; wdm60++) {
            for (have = 0; have < 2; have++) {
                for (names = 0; names < 2; names++) {
                    for (i = 0; i < sizeof(majors) / sizeof(majors[0]); i++) {
                        CHECK(MsgIrqpSystemClass(FALSE, (BOOLEAN)wdm60, (BOOLEAN)have,
                                  majors[i], (BOOLEAN)names, (BOOLEAN)build) == 0);
                    }
                }
            }
            for (names = 0; names < 2; names++) {
                CHECK(MsgIrqpSystemClass(TRUE, (BOOLEAN)wdm60, FALSE, 4,
                          (BOOLEAN)names, (BOOLEAN)build) == 0);
            }
            CHECK(MsgIrqpSystemClass(TRUE, (BOOLEAN)wdm60, TRUE, 4,
                      FALSE, (BOOLEAN)build) == 0);
            CHECK(MsgIrqpSystemClass(TRUE, (BOOLEAN)wdm60, TRUE, 4,
                      MsgIrqpNtNames(NULL, p, NULL), (BOOLEAN)build) == 0);
        }
    }
}

/* (c) Design record 07, section 8, and record 12, section 3.4:
 * class 4, 5 and 6 publish; system 0 does not. */
static void TestClass4Publishes(void)
{
    CHECK(!MsgIrqpPublishes(0));
    CHECK(MsgIrqpPublishes(MSGIRQP_CLASS4_CLASS));
    CHECK(MsgIrqpPublishes(5));
    CHECK(MsgIrqpPublishes(6));
}

/* (d) The resolved processor's number: NULL makes class 4 unusable, a
 * routine makes it usable. */
static void TestClass4Usable(void)
{
    CHECK(!MsgIrqpClass4Usable(NULL));
    CHECK(MsgIrqpClass4Usable(FakeCpuNumber));
}

/* (e) The arrival look's comparison: equal numbers for every operation,
 * unequal for every operation; and, end to end, MsgIrqpArrive with a look
 * built on it and a processor number that changes after n waits (immediate,
 * delayed, never). */
static void TestClass4OnProcessor(void)
{
    static const ULONG ops[] = {
        MSGIRQP_BOUND_ID, MSGIRQP_BOUND_IDT, MSGIRQP_BOUND_DRAIN,
        MSGIRQP_BOUND_END, MSGIRQP_BOUND_CONNECT, MSGIRQP_BOUND_DISCONNECT
    };
    MSGIRQP_BOUND r;
    ULONG i, waits;

    memset(&r, 0, sizeof(r));
    for (i = 0; i < sizeof(ops) / sizeof(ops[0]); i++) {
        r.Op = ops[i];
        r.Cpu = 3;
        CHECK(MsgIrqpOnProcessor(3, &r));
        CHECK(!MsgIrqpOnProcessor(2, &r));
        CHECK(!MsgIrqpOnProcessor(4, &r));
        CHECK(!MsgIrqpOnProcessor(0, &r));
        r.Cpu = 0;
        CHECK(MsgIrqpOnProcessor(0, &r));
        CHECK(!MsgIrqpOnProcessor(0xFFFFFFFFUL, &r));
        r.Cpu = 0xFFFFFFFFUL;
        CHECK(MsgIrqpOnProcessor(0xFFFFFFFFUL, &r));
        CHECK(!MsgIrqpOnProcessor(0, &r));
    }

    /* Immediate: the number is the request's from the first look. */
    CHECK(FakeArriveRun(3, 3, 0, &waits) && waits == 0);
    /* Delayed: it becomes the request's after one wait, and after all 16. */
    CHECK(FakeArriveRun(3, 0, 1, &waits) && waits == 1);
    CHECK(FakeArriveRun(3, 0, 16, &waits) && waits == 16);
    /* Never: not reached after them all. */
    CHECK(!FakeArriveRun(3, 0, 0, &waits) && waits == 16);
    CHECK(!FakeArriveRun(3, 2, 0, &waits) && waits == 16);
    /* Two processors, a no-op affinity routine: the thread stays on 0.
     * A request for 1 cannot do its work; a request for 0 is already there. */
    CHECK(!FakeArriveRun(1, 0, 0, &waits));
    CHECK(waits == MSGIRQP_ARRIVAL_WAITS && FakeCpuWaits == MSGIRQP_ARRIVAL_WAITS);
    CHECK(FakeCpuWork == 0);
    CHECK(FakeArriveRun(0, 0, 0, &waits));
    CHECK(waits == 0 && FakeCpuWaits == 0 && FakeCpuWork == 1);
}

/* Synthetic, page-aligned PE images. Only pages in PePages are readable. */
static UCHAR PeStorage[4098 * 4096];
static ULONG_PTR PeRangeBase;
static ULONG PeRangePages;
static ULONG_PTR PePages[4];
static ULONG PePageCount, PeValidCalls;

static BOOLEAN PeValid(ULONG_PTR Page)
{
    ULONG i;
    PeValidCalls++;
    if (PeRangePages && Page >= PeRangeBase &&
        (Page - PeRangeBase) / 4096 < PeRangePages) {
        return TRUE;
    }
    for (i = 0; i < PePageCount; i++) {
        if (PePages[i] == Page) {
            return TRUE;
        }
    }
    return FALSE;
}

static void Pe16(UCHAR *p, ULONG Value)
{
    p[0] = (UCHAR)Value;
    p[1] = (UCHAR)(Value >> 8);
}

static void Pe32(UCHAR *p, ULONG Value)
{
    Pe16(p, Value);
    Pe16(p + 2, Value >> 16);
}

static void PeImage(UCHAR *p)
{
    memset(p, 0, 4 * 4096);
    Pe16(p, 0x5A4D);
    Pe32(p + 0x3C, 0x80);
    Pe32(p + 0x80, 0x4550);
    Pe16(p + 0x84, 0x14C);
    Pe16(p + 0x86, 2);
    Pe16(p + 0x94, 0xE0);
    Pe16(p + 0x98, 0x10B);
    Pe32(p + 0x98 + 56, 0x4000);
    Pe32(p + 0x98 + 92, 16);
    Pe32(p + 0x98 + 96, 0x1000);
    Pe32(p + 0x98 + 100, 0x100);
    /* Two kept sections: tables and code, then names and data. */
    Pe32(p + 0x178 + 8, 0x1000);
    Pe32(p + 0x178 + 12, 0x1000);
    Pe32(p + 0x178 + 16, 0x1000);
    Pe32(p + 0x1A0 + 8, 0x2000);
    Pe32(p + 0x1A0 + 12, 0x2000);
    Pe32(p + 0x1A0 + 16, 0x2000);
    Pe32(p + 0x1000 + 20, 2);
    Pe32(p + 0x1000 + 24, 2);
    Pe32(p + 0x1000 + 28, 0x1100);
    Pe32(p + 0x1000 + 32, 0x1120);
    Pe32(p + 0x1000 + 36, 0x1140);
    Pe32(p + 0x1100, 0x1800);
    Pe32(p + 0x1104, 0x3000);
    Pe32(p + 0x1120, 0x2000);
    Pe32(p + 0x1124, 0x2020);
    Pe16(p + 0x1140, 0);
    Pe16(p + 0x1142, 1);
    strcpy((char *)p + 0x2000, "Routine");
    strcpy((char *)p + 0x2020, "Data");
}

static void TestClassicPe(void)
{
    UCHAR *p = (UCHAR *)(((ULONG_PTR)PeStorage + 4095) & ~(ULONG_PTR)4095);
    ULONG_PTR base = (ULONG_PTR)p;
    ULONG_PTR inside = base + 0x3800;
    ULONG before = checks;

    PeImage(p);
    PePageCount = 4;
    PePages[0] = base;
    PePages[1] = base + 4096;
    PePages[2] = base + 8192;
    PePages[3] = base + 12288;
    CHECK(MsgIrqpPeFind(inside, PeValid) == base);
    CHECK(MsgIrqpPeExport(p, "Routine") == 0x1800);
    CHECK(MsgIrqpPeExport(p, "Data") == 0x3000);
    CHECK(MsgIrqpPeFind(base + MsgIrqpPeExport(p, "Data"), PeValid) == base);
    CHECK(MsgIrqpPeExport(p, "Absent") == 0);
    CHECK(MsgIrqpPeExport(p, "routine") == 0);
    CHECK(MsgIrqpPeExport(p, "Routin") == 0);
    CHECK(MsgIrqpPeExport(p, "RoutineExtra") == 0);
    /* An earlier nonmatching name must not hide a later matching one. */
    strcpy((char *)p + 0x2000, "data");
    CHECK(MsgIrqpPeExport(p, "Data") == 0x3000);
    strcpy((char *)p + 0x2000, "Dat");
    CHECK(MsgIrqpPeExport(p, "Data") == 0x3000);
    PeImage(p);
    Pe32(p + 0x1100, 0x1050);
    CHECK(MsgIrqpPeExport(p, "Routine") == 0);
    PeImage(p);
    Pe32(p + 0x178 + 36, 0x02000000);
    CHECK(MsgIrqpPeExport(p, "Routine") == 0);
    PeImage(p);
    /* A discarded name is skipped; the second name remains readable. */
    strcpy((char *)p + 0x1200, "Data");
    Pe32(p + 0x1124, 0x1200);
    Pe32(p + 0x1A0 + 36, 0x02000000);
    Pe32(p + 0x1104, 0x1800);
    CHECK(MsgIrqpPeExport(p, "Routine") == 0);
    CHECK(MsgIrqpPeExport(p, "Data") == 0x1800);
    PeImage(p);
    Pe32(p + 0x178 + 8, 0);
    Pe32(p + 0x1A0 + 8, 0);
    CHECK(MsgIrqpPeFind(inside, PeValid) == base);
    CHECK(MsgIrqpPeExport(p, "Routine") == 0x1800);
    CHECK(MsgIrqpPeExport(p, "Data") == 0x3000);
    /* Stop at each possible hole, even with a valid header below it. */
    {
        ULONG i;
        for (i = 0; i < 4; i++) {
            ULONG_PTR saved = PePages[i];
            PePages[i] = 0;
            PeValidCalls = 0;
            CHECK(MsgIrqpPeFind(inside, PeValid) == 0);
            CHECK(PeValidCalls == 4 - i);
            PePages[i] = saved;
        }
    }
    /* The first MZ ends the search, even with a valid header below it. */
    memcpy(p + 4096, p, 4096);
    Pe32(p + 4096 + 0x98 + 56, 4096);
    PeValidCalls = 0;
    CHECK(MsgIrqpPeFind(inside, PeValid) == 0);
    CHECK(PeValidCalls == 3);
    Pe32(p + 4096 + 0x80, 0);
    PeValidCalls = 0;
    CHECK(MsgIrqpPeFind(inside, PeValid) == 0);
    CHECK(PeValidCalls == 3);
    PeImage(p);
    Pe16(p + 0x84, 0x8664);
    CHECK(MsgIrqpPeFind(inside, PeValid) == 0);
    PeImage(p);
    Pe16(p + 0x98, 0x20B);
    CHECK(MsgIrqpPeFind(inside, PeValid) == 0);
    PeImage(p);
    Pe32(p + 0x3C, 0xFFFFFFFC);
    CHECK(MsgIrqpPeFind(inside, PeValid) == 0);
    PeImage(p);
    Pe32(p + 0x3C, 0x81);
    CHECK(MsgIrqpPeFind(inside, PeValid) == 0);
    PeImage(p);
    Pe16(p + 0x94, 4096);
    CHECK(MsgIrqpPeFind(inside, PeValid) == 0);
    PeImage(p);
    Pe16(p + 0x1140, 2);
    CHECK(MsgIrqpPeExport(p, "Routine") == 0);
    PeImage(p);
    Pe32(p + 0x1100, 0x4000);
    CHECK(MsgIrqpPeExport(p, "Routine") == 0);
    PeImage(p);
    Pe32(p + 0x80, 0);
    CHECK(MsgIrqpPeFind(inside, PeValid) == 0);
    PeImage(p);
    Pe16(p, 0);
    CHECK(MsgIrqpPeFind(inside, PeValid) == 0);
    PeImage(p);
    /* The last candidate is included, but the next page is never read. */
    memset(p + 4096, 0, 4096UL * 4096);
    PeRangeBase = base;
    PeRangePages = 4097;
    Pe32(p + 0x98 + 56, 4097UL * 4096);
    PeValidCalls = 0;
    CHECK(MsgIrqpPeFind(base + 4095UL * 4096, PeValid) == base);
    CHECK(PeValidCalls == 4096);
    PeValidCalls = 0;
    CHECK(MsgIrqpPeFind(base + 4096UL * 4096, PeValid) == 0);
    CHECK(PeValidCalls == 4096);
    PeRangePages = 0;
    printf("classic PE tests: %lu checks\n", (ULONG)checks - before);
}

static void TestClassicChoices(void)
{
    static const ULONG majors[] = { 0, 1, 2, 3, 4, 5, 6, 7, 0xFFFFFFFFUL };
    static const ULONG processors[] = { 0, 1, 2, 32, 0xFFFFFFFFUL };
    ULONG have, get, set, i, expected;
    ULONG before = checks;

    /* All boolean combinations and each integer decision partition. */
    for (have = 0; have < 2; have++) {
        for (i = 0; i < sizeof(majors) / sizeof(majors[0]); i++) {
            CHECK(MsgIrqpClassicSystem((BOOLEAN)have, majors[i]) ==
                  ((have && majors[i] >= 6) ? 6UL : 5UL));
            CHECK(MsgIrqpClassicPicAllowed((BOOLEAN)have, majors[i]) ==
                  (BOOLEAN)(!have || majors[i] <= 4));
        }
    }
    for (get = 0; get < 2; get++) {
        for (set = 0; set < 2; set++) {
            for (i = 0; i < sizeof(processors) / sizeof(processors[0]); i++) {
                expected = get && set ? MSGIRQP_ROUTE_HAL :
                    (processors[i] == 1 ? MSGIRQP_ROUTE_PORTS : MSGIRQP_ROUTE_NONE);
                CHECK(MsgIrqpClassicRoute((BOOLEAN)get, (BOOLEAN)set, processors[i]) == expected);
            }
        }
    }
    printf("classic choice tests: %lu checks\n", (ULONG)checks - before);
}

static void TestNtAndHelper(void)
{
    static const struct {
        ULONG Platform;
        USHORT Selector;
        BOOLEAN Nt;
    } cases[] = {
        { MSGIRQ_PLATFORM_VMM,     0x0008, FALSE },
        { MSGIRQ_PLATFORM_VMM,     0x0028, FALSE },
        { MSGIRQ_PLATFORM_NT,      0x0008, TRUE },
        { MSGIRQ_PLATFORM_NT,      0x0000, TRUE },
        { MSGIRQ_PLATFORM_UNKNOWN, 0x0008, TRUE },
#if defined(MSI4NT_X86)
        { MSGIRQ_PLATFORM_UNKNOWN, 0x0028, FALSE },
        { MSGIRQ_PLATFORM_UNKNOWN, 0x0000, FALSE },
        { 99,                      0x0028, FALSE },
#else
        { MSGIRQ_PLATFORM_UNKNOWN, 0x0000, TRUE },
#endif
    };
    ULONG i, wdm;
    ULONG before = checks;
    MSI4HLPR_REPLY r;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        for (wdm = 0; wdm < 2; wdm++) {
            Wdm110Available = (BOOLEAN)wdm;
            Wdm110Calls = 0;
            CHECK(MsgIrqpWdm110(cases[i].Platform, cases[i].Selector) ==
                  (BOOLEAN)(cases[i].Nt && Wdm110Available));
            CHECK(Wdm110Calls == (cases[i].Nt ? 1UL : 0UL));
        }
    }
    memset(&r, 0, sizeof(r));
    r.Size = sizeof(r);
    r.Magic = MSI4HLPR_MAGIC;
    r.Version = MSI4HLPR_VERSION;
    r.FindRoutine = &r;              /* non-NULL sentinel, never called */
    CHECK(MsgIrqpHelperReplyOk(&r, sizeof(r)));
    CHECK(MsgIrqpHelperReplyOk(&r, sizeof(r) + 1));
    CHECK(!MsgIrqpHelperReplyOk(&r, sizeof(r) - 1));
    CHECK(!MsgIrqpHelperReplyOk(&r, 0));
    r.Size--;
    CHECK(!MsgIrqpHelperReplyOk(&r, sizeof(r)));
    r.Size += 2;
    CHECK(!MsgIrqpHelperReplyOk(&r, sizeof(r)));
    r.Size = sizeof(r);
    r.Magic ^= 1;
    CHECK(!MsgIrqpHelperReplyOk(&r, sizeof(r)));
    r.Magic = MSI4HLPR_MAGIC;
    r.Version = 0;
    CHECK(!MsgIrqpHelperReplyOk(&r, sizeof(r)));
    r.Version = MSI4HLPR_VERSION + 1;
    CHECK(!MsgIrqpHelperReplyOk(&r, sizeof(r)));
    r.Version = MSI4HLPR_VERSION;
    r.Reserved = 1;
    /* A reply whose reserved word is not 0 is refused. */
    CHECK(!MsgIrqpHelperReplyOk(&r, sizeof(r)));
    r.Reserved = 0;
    r.FindRoutine = NULL;
    CHECK(!MsgIrqpHelperReplyOk(&r, sizeof(r)));
    printf("NT verdict and helper tests: %lu checks\n", (ULONG)checks - before);
}

static void TestPnpRequest(void)
{
    static const NTSTATUS status[] = { 0, 0, 0, 0, STATUS_DEVICE_NOT_READY,
                                       STATUS_NOT_SUPPORTED, STATUS_INSUFFICIENT_RESOURCES };
    static const ULONG bytes[] = { 4, 2, 4, 4, 0, 0, 0 };
    HOST_DEVICE pdo = { 1 };
    IO_STATUS_BLOCK io;
    ULONG value;

    for (PnpMode = PnpInline; PnpMode <= PnpNoMemory; PnpMode++) {
        PnpWaits = PnpFrees = 0;
        MsgIrqpPnpConfigRequest(&pdo, (BOOLEAN)(PnpMode != PnpPending), 8, &value, sizeof(value), &io);
        CHECK(PnpRefs == 0 && io.Status == status[PnpMode] && io.Information == bytes[PnpMode]);
        CHECK(PnpWaits == (PnpMode == PnpPending || PnpMode == PnpEarlyCompletion));
        CHECK(PnpFrees == (PnpMode != PnpNoMemory));
    }
}

typedef struct _FAKE_CONNECT_ROUTES {
    ULONG OwnStatus;
    ULONG IsaStatus;
    ULONG OwnCalls;
    ULONG IsaCalls;
    ULONG Prior;
    BOOLEAN Live;
} FAKE_CONNECT_ROUTES;

static ULONG TestAttempt(PVOID Context, BOOLEAN Isa, ULONG Prior, BOOLEAN *Live)
{
    FAKE_CONNECT_ROUTES *r = (FAKE_CONNECT_ROUTES *)Context;

    if (Isa) {
        r->IsaCalls++;
        r->Prior = Prior;
        return r->IsaStatus;
    }
    r->OwnCalls++;
    *Live = r->Live;
    return r->OwnStatus;
}

static void TestConnectRoutes(void)
{
    FAKE_CONNECT_ROUTES r;
    ULONG pin = MSGIRQ_CONNECT_FLAG_PIN_PRIVATE;
    ULONG noIsa = MSGIRQ_CONNECT_FLAG_NO_ISA;
    ULONG isa = MSGIRQ_CONNECT_FLAG_ISA_LINE;

    memset(&r, 0, sizeof(r));
    CHECK(MsgIrqpConnectRoutes(0, 1, &r, TestAttempt) == MSGIRQ_STATUS_OK);
    CHECK(r.OwnCalls == 1 && r.IsaCalls == 0);
    CHECK(MsgIrqpConnectRoutes(0, 3, &r, TestAttempt) == MSGIRQ_STATUS_OK);
    CHECK(r.OwnCalls == 1 && r.IsaCalls == 1 && r.Prior == MSGIRQ_STATUS_NO_VECTORS);
    r.OwnStatus = MSGIRQ_STATUS_HAL_UNSUPPORTED;
    CHECK(MsgIrqpConnectRoutes(pin, 3, &r, TestAttempt) == MSGIRQ_STATUS_OK);
    CHECK(r.OwnCalls == 2 && r.IsaCalls == 2 && r.Prior == MSGIRQ_STATUS_HAL_UNSUPPORTED);
    r.IsaStatus = MSGIRQ_STATUS_NO_VECTORS;
    CHECK(MsgIrqpConnectRoutes(0, 3, &r, TestAttempt) == MSGIRQ_STATUS_NO_VECTORS);
    r.IsaStatus = MSGIRQ_STATUS_HAL_UNSUPPORTED;
    CHECK(MsgIrqpConnectRoutes(0, 3, &r, TestAttempt) == MSGIRQ_STATUS_HAL_UNSUPPORTED);
    CHECK(r.OwnCalls == 2 && r.IsaCalls == 4);
    CHECK(MsgIrqpConnectRoutes(pin | noIsa, 3, &r, TestAttempt) == MSGIRQ_STATUS_HAL_UNSUPPORTED);
    CHECK(MsgIrqpConnectRoutes(noIsa, 3, &r, TestAttempt) == MSGIRQ_STATUS_NO_VECTORS);
    CHECK(r.OwnCalls == 3 && r.IsaCalls == 4);
    r.IsaStatus = MSGIRQ_STATUS_OK;
    CHECK(MsgIrqpConnectRoutes(isa, 1, &r, TestAttempt) == MSGIRQ_STATUS_OK);
    CHECK(r.OwnCalls == 3 && r.IsaCalls == 5);
    r.Live = TRUE;
    CHECK(MsgIrqpConnectRoutes(pin, 1, &r, TestAttempt) == MSGIRQ_STATUS_HAL_UNSUPPORTED);
    CHECK(r.OwnCalls == 4 && r.IsaCalls == 5);
    r.Live = FALSE;
    r.OwnStatus = MSGIRQ_STATUS_CONFIG_ACCESS;
    CHECK(MsgIrqpConnectRoutes(0, 1, &r, TestAttempt) == MSGIRQ_STATUS_CONFIG_ACCESS);
    CHECK(r.OwnCalls == 5 && r.IsaCalls == 5);
    r.OwnStatus = MSGIRQ_STATUS_NO_THREAD;
    CHECK(MsgIrqpConnectRoutes(0, 1, &r, TestAttempt) == MSGIRQ_STATUS_NO_THREAD);
    CHECK(r.OwnCalls == 6 && r.IsaCalls == 5);
    CHECK(MsgIrqpConnectFlagsOk(0) && MsgIrqpConnectFlagsOk(isa) && MsgIrqpConnectFlagsOk(pin | noIsa));
    CHECK(!MsgIrqpConnectFlagsOk(isa | pin) && !MsgIrqpConnectFlagsOk(isa | noIsa));
    CHECK(!MsgIrqpConnectFlagsOk(isa | MSGIRQ_CONNECT_FLAG_ATTACH) && !MsgIrqpConnectFlagsOk(0x10));
}

static void TestInitializeOwner(void)
{
    MSGIRQ_HOST host, invalid;
    PDRIVER_OBJECT driver = &host;
    PDRIVER_OBJECT other = &invalid;

    memset(&host, 0, sizeof(host));
    memset(&invalid, 0, sizeof(invalid));
    host.Size = sizeof(host);
    CHECK(MsgIrqInitialize(&host) == MSGIRQ_STATUS_OK);
    CHECK(MsgIrqpG.Initialized && MsgIrqpG.IsaDriver == NULL && InitLockCalls == 0);
    CHECK(MsgIrqInitializeForDriver(&invalid, driver) == MSGIRQ_STATUS_OK);
    CHECK(InitLockCalls == 1 && InitOwnerAtLock == NULL && InitOwnerAtUnlock == driver);
    CHECK(MsgIrqpG.IsaDriver == driver && MsgIrqpG.Host.Size == sizeof(host));
    CHECK(MsgIrqInitialize(NULL) == MSGIRQ_STATUS_OK);
    CHECK(MsgIrqpG.IsaDriver == driver && InitLockCalls == 1);

    InitIrql = PASSIVE_LEVEL + 1;
    CHECK(MsgIrqInitializeForDriver(NULL, other) == MSGIRQ_STATUS_INVALID_PARAMETER);
    InitIrql = PASSIVE_LEVEL;
    InitOnOwnThread = TRUE;
    CHECK(MsgIrqInitializeForDriver(NULL, other) == MSGIRQ_STATUS_INVALID_PARAMETER);
    InitOnOwnThread = FALSE;
    CHECK(MsgIrqpG.IsaDriver == driver && InitLockCalls == 1);

    MsgIrqpG.IsaMembers = &host;
    CHECK(MsgIrqUninitialize() == MSGIRQ_STATUS_IN_USE);
    CHECK(MsgIrqpG.Initialized && MsgIrqpG.IsaDriver == driver);
    MsgIrqpG.IsaMembers = NULL;
    CHECK(MsgIrqUninitialize() == MSGIRQ_STATUS_OK);
    CHECK(!MsgIrqpG.Initialized && MsgIrqpG.IsaDriver == NULL);
    CHECK(InitOwnerAtLock == driver && InitOwnerAtUnlock == NULL);

    host.Platform = MSGIRQ_PLATFORM_VMM;
    CHECK(MsgIrqInitialize(&host) == MSGIRQ_STATUS_OK);
    CHECK(MsgIrqpG.Host.Platform == MSGIRQ_PLATFORM_VMM);
    CHECK(MsgIrqUninitialize() == MSGIRQ_STATUS_OK);

    CHECK(MsgIrqInitialize(NULL) == MSGIRQ_STATUS_OK);
    CHECK(MsgIrqpG.Initialized && MsgIrqpG.IsaDriver == NULL && !MsgIrqpG.HaveHost);
    CHECK(MsgIrqpG.Host.Platform == MSGIRQ_PLATFORM_UNKNOWN);
    CHECK(MsgIrqUninitialize() == MSGIRQ_STATUS_OK);

    host.Size = FIELD_OFFSET(MSGIRQ_HOST, Platform);
    CHECK(MsgIrqInitialize(&host) == MSGIRQ_STATUS_OK);
    CHECK(MsgIrqpG.HaveHost && MsgIrqpG.Host.Platform == MSGIRQ_PLATFORM_UNKNOWN);
    CHECK(MsgIrqUninitialize() == MSGIRQ_STATUS_OK);

    host.Size += sizeof(host.Platform) - 1;
    CHECK(MsgIrqInitialize(&host) == MSGIRQ_STATUS_OK);
    CHECK(MsgIrqpG.Host.Platform == MSGIRQ_PLATFORM_UNKNOWN);
    CHECK(MsgIrqUninitialize() == MSGIRQ_STATUS_OK);

    host.Size = FIELD_OFFSET(MSGIRQ_HOST, Platform) - 1;
    CHECK(MsgIrqInitialize(&host) == MSGIRQ_STATUS_INVALID_PARAMETER);
    CHECK(!MsgIrqpG.Initialized);
}

static void CheckUnknownHostPlatform(const MSGIRQ_HOST *Host)
{
    ULONG wdm;

    CHECK(MsgIrqInitialize(Host) == MSGIRQ_STATUS_OK);
    CHECK(MsgIrqpG.HaveHost && MsgIrqpG.Host.Platform == MSGIRQ_PLATFORM_UNKNOWN);
    for (wdm = 0; wdm < 2; wdm++) {
        Wdm110Available = (BOOLEAN)wdm;
        Wdm110Calls = 0;
        CHECK(MsgIrqpWdm110(MsgIrqpG.Host.Platform, 0x0008) == Wdm110Available);
        CHECK(Wdm110Calls == 1);
#if defined(MSI4NT_X86)
        Wdm110Calls = 0;
        CHECK(!MsgIrqpWdm110(MsgIrqpG.Host.Platform, 0x0028));
        CHECK(Wdm110Calls == 0);
#endif
    }
    CHECK(MsgIrqUninitialize() == MSGIRQ_STATUS_OK);
}

static void TestHostPlatform(void)
{
    static const ULONG garbage[] = {
        1UL, 2UL, 0xCCCCCCCCUL, 0xFFFFFFFFUL,
        MSGIRQ_PLATFORM_NT ^ 1UL, MSGIRQ_PLATFORM_VMM ^ 1UL
    };
    MSGIRQ_HOST host;
    ULONG i;
    ULONG before = checks;

    /* Model a recompiled caller that fills only the original fields. */
    memset(&host, 0xCC, sizeof(host));
    host.Size = sizeof(host);
    host.HostContext = NULL;
    host.Resolve = NULL;
    host.Allocate = NULL;
    host.Free = NULL;
    CheckUnknownHostPlatform(&host);

    for (i = 0; i < sizeof(garbage) / sizeof(garbage[0]); i++) {
        host.Platform = garbage[i];
        CheckUnknownHostPlatform(&host);
    }

    /* The original Size ignores even a valid platform magic beyond it. */
    host.Size = FIELD_OFFSET(MSGIRQ_HOST, Platform);
    host.Platform = MSGIRQ_PLATFORM_NT;
    CheckUnknownHostPlatform(&host);

    /* Reinitialize after uninitialize leaves a valid platform stored. */
    host.Size = sizeof(host);
    CHECK(MsgIrqInitialize(&host) == MSGIRQ_STATUS_OK);
    CHECK(MsgIrqpG.Host.Platform == MSGIRQ_PLATFORM_NT);
    CHECK(MsgIrqUninitialize() == MSGIRQ_STATUS_OK);

    host.Platform = 0xCCCCCCCCUL;
    CHECK(MsgIrqInitialize(&host) == MSGIRQ_STATUS_OK);
    CHECK(MsgIrqpG.HaveHost && MsgIrqpG.Host.Platform == MSGIRQ_PLATFORM_UNKNOWN);
    CHECK(MsgIrqUninitialize() == MSGIRQ_STATUS_OK);

    host.Platform = MSGIRQ_PLATFORM_NT;
    CHECK(MsgIrqInitialize(&host) == MSGIRQ_STATUS_OK);
    CHECK(MsgIrqpG.Host.Platform == MSGIRQ_PLATFORM_NT);
    CHECK(MsgIrqUninitialize() == MSGIRQ_STATUS_OK);

    host.Size = FIELD_OFFSET(MSGIRQ_HOST, Platform);
    CHECK(MsgIrqInitialize(&host) == MSGIRQ_STATUS_OK);
    CHECK(MsgIrqpG.HaveHost && MsgIrqpG.Host.Platform == MSGIRQ_PLATFORM_UNKNOWN);
    CHECK(MsgIrqUninitialize() == MSGIRQ_STATUS_OK);
    printf("host platform compatibility tests: %lu checks\n", (ULONG)checks - before);
}

/* One reporter reservation and one function. The fake owns the storage
 * and replaces only the claim and withdrawal calls that need a kernel. */
static struct {
    MSGIRQP_ISA Claim;
    MSGIRQP_ISA_MEMBER Member;
    MSGIRQP_ISA *Claims;
    MSGIRQP_ISA_MEMBER *Members;
    ULONG Reserved;
    ULONG Reports;
    ULONG Withdrawals;
    BOOLEAN RefuseWithdrawal;
} TestIsa;

static ULONG TestIsaReport(const MSGIRQ_CONNECT_PARAMS *P, const MSGIRQ_ISA_PARAMS *Options,
                            MSGIRQ_ISA_RESULT *Result)
{
    (void)Result;
    CHECK(TestIsa.Reserved == 0 && TestIsa.Claims == NULL && TestIsa.Members == NULL);
    TestIsa.Reports++;
    memset(&TestIsa.Claim, 0, sizeof(TestIsa.Claim));
    TestIsa.Claim.State = MSGIRQP_ISA_HELD;
    TestIsa.Claim.Irq = (Options->Flags & MSGIRQ_ISA_FLAG_OVERRIDE) ? Options->Candidates[0] : 10;
    TestIsa.Reserved = TestIsa.Claim.Irq;
    TestIsa.Claims = &TestIsa.Claim;
    MsgIrqpIsaLinkMember(&TestIsa.Members, TestIsa.Claims, &TestIsa.Member, P);
    return MSGIRQ_STATUS_OK;
}

static BOOLEAN TestIsaWithdrawReport(MSGIRQP_ISA *I)
{
    CHECK(I->Irq == TestIsa.Reserved && TestIsa.Claims == I && TestIsa.Members->Claim == I);
    TestIsa.Withdrawals++;
    if (TestIsa.RefuseWithdrawal) {
        return FALSE;
    }
    TestIsa.Reserved = 0;
    return TRUE;
}

static ULONG TestIsaRelease(ULONG Bus, ULONG Dev, ULONG Func)
{
    MSGIRQP_ISA_MEMBER *m = MsgIrqpIsaFindMember(TestIsa.Members, Bus, Dev, Func);

    CHECK(m == &TestIsa.Member);
    return m == NULL ? MSGIRQ_STATUS_INVALID_PARAMETER :
           MsgIrqpIsaWithdraw(&TestIsa.Claims, &TestIsa.Members, m, TestIsaWithdrawReport);
}

static void TestIsaOwnerName(void)
{
    static const WCHAR first[] = L"\\Device\\msi4nt-000000";
    static const WCHAR collision[] = L"\\Device\\msi4nt-000001";
    static const WCHAR last[] = L"\\Device\\msi4nt-FFFFFF";
    WCHAR name[MSGIRQP_ISA_OWNER_CHARS + 1];

    name[MSGIRQP_ISA_OWNER_CHARS] = L'!';
    MsgIrqpIsaOwnerName(name, 0, 0);
    CHECK(sizeof(first) == MSGIRQP_ISA_OWNER_CHARS * sizeof(WCHAR));
    CHECK(memcmp(name, first, sizeof(first)) == 0);
    MsgIrqpIsaOwnerName(name, 0, 1);
    CHECK(memcmp(name, collision, sizeof(collision)) == 0);
    MsgIrqpIsaOwnerName(name, 0xFFFF, 0xFF);
    CHECK(memcmp(name, last, sizeof(last)) == 0);
    CHECK(name[MSGIRQP_ISA_OWNER_CHARS] == L'!');
}

static void TestIsaLifecycle(void)
{
    MSGIRQ_CONNECT_PARAMS p;
    MSGIRQ_ISA_PARAMS options;
    MSGIRQP_ISA *claim = NULL;
    PDRIVER_OBJECT driver = &TestIsa;
    ULONG status;

    memset(&p, 0, sizeof(p));
    p.MessageBased.Bus = 1;
    p.MessageBased.Dev = 2;
    p.MessageBased.Func = 3;

    /* A successful connect holds the reservation until safe teardown. */
    status = MsgIrqpIsaGetForConnect(&TestIsa.Members, &p, driver, MSGIRQ_STATUS_NO_VECTORS,
                                   TestIsaReport, &claim);
    CHECK(status == MSGIRQ_STATUS_OK && claim == &TestIsa.Claim && claim->Automatic);
    CHECK(TestIsa.Reserved == 10 && TestIsa.Reports == 1);
    CHECK(MsgIrqpIsaFinishConnect(claim, TRUE, &p, MSGIRQ_STATUS_OK, TestIsaRelease) == MSGIRQ_STATUS_OK);
    CHECK(TestIsa.Withdrawals == 0 && TestIsa.Reserved == 10);
    CHECK(MsgIrqpIsaFinishConnect(claim, TRUE, &p, MSGIRQ_STATUS_CONFIG_ACCESS, TestIsaRelease) ==
          MSGIRQ_STATUS_CONFIG_ACCESS);
    CHECK(TestIsa.Withdrawals == 0 && TestIsa.Reserved == 10);
    CHECK(MsgIrqpIsaReleaseAuto(claim, FALSE, 1, 2, 3, TestIsaRelease) == MSGIRQ_STATUS_OK);
    CHECK(TestIsa.Withdrawals == 1 && TestIsa.Reserved == 0);
    CHECK(TestIsa.Claims == NULL && TestIsa.Members == NULL);

    /* A failed connect with no live Info uses the same release path. */
    claim = NULL;
    status = MsgIrqpIsaGetForConnect(&TestIsa.Members, &p, driver, MSGIRQ_STATUS_NO_VECTORS,
                                   TestIsaReport, &claim);
    CHECK(status == MSGIRQ_STATUS_OK && claim == &TestIsa.Claim && claim->Automatic);
    CHECK(TestIsa.Reserved == 10 && TestIsa.Reports == 2);
    CHECK(MsgIrqpIsaFinishConnect(claim, FALSE, &p, MSGIRQ_STATUS_CONFIG_ACCESS, TestIsaRelease) ==
          MSGIRQ_STATUS_CONFIG_ACCESS);
    CHECK(TestIsa.Withdrawals == 2 && TestIsa.Reserved == 0);
    CHECK(TestIsa.Claims == NULL && TestIsa.Members == NULL);

    /* A caller's ordered override is reused without calling the reporter.
     * Both connect rollback and disconnect leave it for the caller. */
    memset(&options, 0, sizeof(options));
    options.Size = sizeof(options);
    options.DriverObject = driver;
    options.Flags = MSGIRQ_ISA_FLAG_OVERRIDE;
    options.CandidateCount = 2;
    options.Candidates[0] = 7;
    options.Candidates[1] = 3;
    CHECK(TestIsaReport(&p, &options, NULL) == MSGIRQ_STATUS_OK);
    claim = NULL;
    status = MsgIrqpIsaGetForConnect(&TestIsa.Members, &p, driver, MSGIRQ_STATUS_NO_VECTORS,
                                   TestIsaReport, &claim);
    CHECK(status == MSGIRQ_STATUS_OK && claim == &TestIsa.Claim && !claim->Automatic);
    CHECK(claim != NULL && claim->Irq == 7 && TestIsa.Reserved == 7 && TestIsa.Reports == 3);
    CHECK(MsgIrqpIsaFinishConnect(claim, FALSE, &p, MSGIRQ_STATUS_CONFIG_ACCESS, TestIsaRelease) ==
          MSGIRQ_STATUS_CONFIG_ACCESS);
    CHECK(MsgIrqpIsaReleaseAuto(claim, FALSE, 1, 2, 3, TestIsaRelease) == MSGIRQ_STATUS_INVALID_PARAMETER);
    CHECK(TestIsa.Withdrawals == 2 && TestIsa.Reserved == 7);
    CHECK(TestIsa.Claims == claim && TestIsa.Members == &TestIsa.Member);
    CHECK(TestIsaRelease(1, 2, 3) == MSGIRQ_STATUS_OK);
    CHECK(TestIsa.Withdrawals == 3 && TestIsa.Reserved == 0);
    CHECK(TestIsa.Claims == NULL && TestIsa.Members == NULL);

    /* A reporter failure keeps both the reservation and its records. */
    claim = NULL;
    status = MsgIrqpIsaGetForConnect(&TestIsa.Members, &p, driver, MSGIRQ_STATUS_NO_VECTORS,
                                   TestIsaReport, &claim);
    CHECK(status == MSGIRQ_STATUS_OK && claim == &TestIsa.Claim && claim->Automatic);
    TestIsa.RefuseWithdrawal = TRUE;
    CHECK(MsgIrqpIsaFinishConnect(claim, FALSE, &p, MSGIRQ_STATUS_CONFIG_ACCESS, TestIsaRelease) ==
          MSGIRQ_STATUS_CLAIM_KEPT);
    CHECK(TestIsa.Withdrawals == 4 && TestIsa.Reserved == 10 && claim->State == MSGIRQP_ISA_KEPT);
    CHECK(TestIsa.Claims == claim && TestIsa.Members == &TestIsa.Member);
}

/* ------------------------------------------------------------------ */
/* After a resume, or with another device in the place (1.1.2). The     */
/* tests run against 1.1.1 too, whose target cannot hold what connect   */
/* found: there they fail, which is their proof.                        */
/* ------------------------------------------------------------------ */
#if MSI4NT_VERSION_NUM >= 10102
static void Record(SIM *s, MSGIRQP_TARGET *t)
{
    MSGIRQP_IO io = SimIo(s);
    MSGIRQP_CAPS caps;

    CHECK(MsgIrqpWalk(&io, &caps) == MSGIRQ_STATUS_OK);
    t->Id = caps.Id;
    t->Other = (t->Type == MSGIRQ_MESSAGE_MSIX) ? caps.MsiOffset : caps.MsixOffset;
    if (t->Type == MSGIRQ_MESSAGE_MSIX) {
        CHECK(MsgIrqpTableAt(&io, t->Cap, t->Control, 0xFFFFFFFFUL, &t->TableLow, &t->TableHigh) == MSGIRQ_STATUS_OK);
    }
}
#else
#define Record(s, t) ((void)0)
#endif

static void ConnectedSim(SIM *s, MSGIRQP_TARGET *t, ULONG type)
{
    MSGIRQP_IO io = SimIo(s);

    SimInit(s, 0, 1, 1);
    Put32(s, 0x10, 0xFEB00000UL, 0xFFFFF000UL);
    ArmTarget(s, t, type);
    t->IntdCapable = TRUE;
    if (type == MSGIRQ_MESSAGE_MSIX) {
        t->Table = s->table;
        t->TableEntries = 8;
    }
    Record(s, t);
    CHECK(MsgIrqpArm(&io, t, MsgIrqpAddress(1), 0x61) == MSGIRQ_STATUS_OK);
    s->nlog = 0;
    MmioReads = MmioWrites = 0;
}

static void TestResume(void)
{
    SIM s;
    SIM before;
    MSGIRQP_IO io = SimIo(&s);
    MSGIRQP_TARGET t;
    ULONG type;
    int i;

    /* The table's BAR has another address: the old mapping is touched by
     * neither the arm nor the disarm, and the disarm still disables. */
    ConnectedSim(&s, &t, MSGIRQ_MESSAGE_MSIX);
    Put32(&s, 0x10, 0xFEA00000UL, 0xFFFFF000UL);
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x61) == MSGIRQP_STATUS_UNREACHED);
    CHECK(s.nlog == 0 && MmioReads == 0 && MmioWrites == 0);
    CHECK(MsgIrqpDisarm(&io, &t) && (Get16(&s, 0x72) & 0x8000) == 0);
    CHECK(MmioReads == 0 && MmioWrites == 0);
    /* The table elsewhere in the same BAR, and the BAR unassigned. */
    ConnectedSim(&s, &t, MSGIRQ_MESSAGE_MSIX);
    Put32(&s, 0x74, 0x4000, 0);
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x61) == MSGIRQP_STATUS_UNREACHED && MmioWrites == 0);
    ConnectedSim(&s, &t, MSGIRQ_MESSAGE_MSIX);
    Put32(&s, 0x10, 0, 0xFFFFF000UL);
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x61) == MSGIRQP_STATUS_UNREACHED && MmioWrites == 0);
    /* Another table size: not the table that is mapped. */
    ConnectedSim(&s, &t, MSGIRQ_MESSAGE_MSIX);
    Put16(&s, 0x72, 3, 0xC000);
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x61) != MSGIRQ_STATUS_OK && MmioWrites == 0);
    /* Unmoved: armed again as before. */
    ConnectedSim(&s, &t, MSGIRQ_MESSAGE_MSIX);
    Put16(&s, 0x72, 7, 0xC000);
    s.table[3] = 1;
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x61) == MSGIRQ_STATUS_OK && s.table[3] == 0);

    for (type = MSGIRQ_MESSAGE_MSI; type <= MSGIRQ_MESSAGE_MSIX; type++) {
        ULONG used = (type == MSGIRQ_MESSAGE_MSIX) ? 0x72UL : 0x52UL;
        USHORT on = (USHORT)((type == MSGIRQ_MESSAGE_MSIX) ? 0x8000 : 0x0001);

        /* Another device of the same layout in the place, in use by its
         * driver: neither armed nor disarmed, no byte of it changed. */
        ConnectedSim(&s, &t, type);
        Put16(&s, 0x02, 0x22B8, 0);
        before = s;
        CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x61) == MSGIRQP_STATUS_UNREACHED);
        CHECK(!MsgIrqpDisarm(&io, &t));
        CHECK(MsgIrqpTeardown(&io, &t, 0, CountPause) == MSGIRQP_OFF_NONE);
        CHECK(MsgIrqpReArmRefuse(&io, &t) == MSGIRQ_STATUS_CONFIG_ACCESS);
        CHECK(s.nlog == 0 && memcmp(s.cfg, before.cfg, sizeof(s.cfg)) == 0 && MmioWrites == 0);
        /* Its MSI and MSI-X off: no message can come from the place, so the
         * disconnect ends, still without a write. */
        Put16(&s, used, (USHORT)(Get16(&s, used) & ~on), 0xFFFF);
        before = s;
        CHECK(MsgIrqpTeardown(&io, &t, 0, CountPause) == MSGIRQP_OFF_DISABLED);
        CHECK(s.nlog == 0 && memcmp(s.cfg, before.cfg, sizeof(s.cfg)) == 0 && MmioWrites == 0);

        /* The other mechanism enabled by firmware: off after the arm. */
        ConnectedSim(&s, &t, type);
        if (type == MSGIRQ_MESSAGE_MSIX) {
            Put16(&s, 0x52, 0x0001, 0x0071);
        } else {
            Put16(&s, 0x72, 0x8007, 0xC000);
        }
        CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x61) == MSGIRQ_STATUS_OK);
        CHECK((Get16(&s, 0x52) & 1) + ((Get16(&s, 0x72) & 0x8000) ? 1 : 0) == 1 && (Get16(&s, used) & on) != 0);
        /* and off after a disable that no arm came before: left on, the
         * function would raise no line interrupt */
        ConnectedSim(&s, &t, type);
        Put16(&s, 0x52, 0x0001, 0x0071);
        Put16(&s, 0x72, 0x8007, 0xC000);
        CHECK(MsgIrqpTeardown(&io, &t, 0, CountPause) == MSGIRQP_OFF_DISABLED);
        CHECK((Get16(&s, 0x52) & 1) == 0 && (Get16(&s, 0x72) & 0x8000) == 0);
        ConnectedSim(&s, &t, type);
        Put16(&s, 0x52, 0x0001, 0x0071);
        Put16(&s, 0x72, 0x8007, 0xC000);
        CHECK(MsgIrqpReArmRefuse(&io, &t) == MSGIRQ_STATUS_HAL_UNSUPPORTED);
        CHECK((Get16(&s, 0x52) & 1) == 0 && (Get16(&s, 0x72) & 0x8000) == 0);

        /* The same IDs with other capabilities at the two places (another
         * revision of the card): no register of them is written. */
        for (i = 0; i < 2; i++) {
            ConnectedSim(&s, &t, type);
            s.cfg[i ? 0x50 : 0x70] = 0x09;           /* vendor-specific */
            Put16(&s, i ? 0x52 : 0x72, 0x8001, 0xFFFF);
            before = s;
            CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x61) == MSGIRQP_STATUS_UNREACHED);
            (void)MsgIrqpDisarm(&io, &t);
            CHECK(s.nlog == 0 && memcmp(s.cfg, before.cfg, sizeof(s.cfg)) == 0 && MmioWrites == 0);
        }
    }
    /* One that will not go off: not armed. */
    ConnectedSim(&s, &t, MSGIRQ_MESSAGE_MSI);
    Put16(&s, 0x72, 0x8007, 0);
    CHECK(MsgIrqpArm(&io, &t, MsgIrqpAddress(1), 0x61) == MSGIRQ_STATUS_CONFIG_ACCESS);
    CHECK(!MsgIrqpDisarm(&io, &t));
}

#if MSI4NT_VERSION_NUM >= 10102
#define ANY 0xFFFFFFFFUL          /* no limit */
static ULONG At(ULONG tbl, ULONG bar, ULONG hi, USHORT ctl, ULONG max, ULONG *lo, ULONG *up)
{
    SIM s;
    MSGIRQP_IO io = SimIo(&s);

    SimInit(&s, 0, 1, 1);
    Put32(&s, 0x74, tbl, 0);
    Put32(&s, 0x10 + (tbl & 7) * 4, bar, 0);
    if ((tbl & 7) < 5) {
        Put32(&s, 0x14 + (tbl & 7) * 4, hi, 0);
    }
    *lo = *up = 0x55555555UL;
    return MsgIrqpTableAt(&io, 0x70, ctl, max, lo, up);
}

/* The table's address: 1.1.1 has it inside the mapping routine, without
 * the carry and the end check, so there is nothing to run there. */
static void TestTableAt(void)
{
    ULONG lo, up;

    CHECK(At(0x2000, 0xFEB00000UL, 0, 7, 0, &lo, &up) == MSGIRQ_STATUS_OK && lo == 0xFEB02000UL && up == 0);
    CHECK(At(0x3002, 0xFEB00008UL, 9, 7, ANY, &lo, &up) == MSGIRQ_STATUS_OK && lo == 0xFEB03000UL && up == 0);
    /* 64-bit: the offset carries into the high half */
    CHECK(At(0x20000000UL, 0xF0000004UL, 1, 7, ANY, &lo, &up) == MSGIRQ_STATUS_OK &&
          lo == 0x10000000UL && up == 2);
    CHECK(At(0x20000000UL, 0xF0000004UL, 0, 7, ANY, &lo, &up) == MSGIRQ_STATUS_OK &&
          lo == 0x10000000UL && up == 1);
    CHECK(At(0x20000000UL, 0xF0000004UL, 0, 7, 0, &lo, &up) == MSGIRQ_STATUS_NO_MSI_CAP);
    CHECK(At(0x2000, 0x00000004UL, 1, 7, ANY, &lo, &up) == MSGIRQ_STATUS_OK && lo == 0x2000 && up == 1);
    CHECK(At(0x2000, 0x00000004UL, 1, 7, 0, &lo, &up) == MSGIRQ_STATUS_NO_MSI_CAP);
    /* 32-bit: past 4 GB, by the offset or by the size, is no address */
    CHECK(At(0x20000000UL, 0xF0000000UL, 0, 7, ANY, &lo, &up) == MSGIRQ_STATUS_NO_MSI_CAP);
    CHECK(At(0xFF80, 0xFFFF0000UL, 0, 7, 0, &lo, &up) == MSGIRQ_STATUS_OK && lo == 0xFFFFFF80UL);
    CHECK(At(0xFF80, 0xFFFF0000UL, 0, 8, ANY, &lo, &up) == MSGIRQ_STATUS_NO_MSI_CAP);
    CHECK(At(0xFF80, 0xFFFF0004UL, 0, 8, ANY, &lo, &up) == MSGIRQ_STATUS_OK && lo == 0xFFFFFF80UL && up == 0);
    CHECK(At(0xFF80, 0xFFFF0004UL, 0, 8, 0, &lo, &up) == MSGIRQ_STATUS_NO_MSI_CAP);
    /* the system's own limit: for the first byte and for the last */
    CHECK(At(0x2000, 0x01100004UL, 0x60, 7, 0x7F, &lo, &up) == MSGIRQ_STATUS_OK && lo == 0x01102000UL && up == 0x60);
    CHECK(At(0x2000, 0x01100004UL, 0x60, 7, 0x60, &lo, &up) == MSGIRQ_STATUS_OK);
    CHECK(At(0x2000, 0x01100004UL, 0x60, 7, 0x3F, &lo, &up) == MSGIRQ_STATUS_NO_MSI_CAP);
    CHECK(At(0xFF80, 0xFFFF0004UL, 0x3F, 7, 0x3F, &lo, &up) == MSGIRQ_STATUS_OK && up == 0x3F);
    CHECK(At(0xFF80, 0xFFFF0004UL, 0x3F, 8, 0x3F, &lo, &up) == MSGIRQ_STATUS_NO_MSI_CAP);
    /* past the end of a 64-bit address: not back at 0 */
    CHECK(At(0x20000000UL, 0xF0000004UL, ANY, 7, ANY, &lo, &up) == MSGIRQ_STATUS_NO_MSI_CAP);
    CHECK(At(0xFF80, 0xFFFF0004UL, ANY, 8, ANY, &lo, &up) == MSGIRQ_STATUS_NO_MSI_CAP);
    /* no BAR, an I/O BAR, a 64-bit BAR in the last place, unassigned */
    CHECK(At(0x2006, 0, 0, 7, ANY, &lo, &up) == MSGIRQ_STATUS_NO_MSI_CAP);
    CHECK(At(0x2001, 0xE001, 0, 7, ANY, &lo, &up) == MSGIRQ_STATUS_NO_MSI_CAP);
    CHECK(At(0x2005, 0xFEB00004UL, 0, 7, ANY, &lo, &up) == MSGIRQ_STATUS_NO_MSI_CAP);
    CHECK(At(0x2000, 0, 0, 7, ANY, &lo, &up) == MSGIRQ_STATUS_NO_MSI_CAP);
}

#if defined(MSGIRQP_PHYS_BITS_PAE)
/* How much of an address's upper half an x86 system can map. */
static void TestHighMax(void)
{
    CHECK(MsgIrqpHighMax(FALSE, 0x80000008UL, 0x3027) == 0);
    CHECK(MsgIrqpHighMax(TRUE, 0x80000008UL, 0x3024) == 0x0F);          /* 36 bits */
    CHECK(MsgIrqpHighMax(TRUE, 0x80000008UL, 0x3027) == 0x7F);          /* 39 */
    CHECK(MsgIrqpHighMax(TRUE, 0x8000001EUL, 0x3030) == 0xFFFF);        /* 48 */
    CHECK(MsgIrqpHighMax(TRUE, 0x80000008UL, 0x3034) == 0xFFFFF);       /* 52, and never more */
    CHECK(MsgIrqpHighMax(TRUE, 0x80000008UL, 0x30FF) == 0xFFFFF);
    CHECK(MsgIrqpHighMax(TRUE, 0x80000008UL, 0x2020) == 0);             /* 32 */
    CHECK(MsgIrqpHighMax(TRUE, 0x80000008UL, 0) == 0);
    /* no such leaf: an older processor answers with another leaf's data */
    CHECK(MsgIrqpHighMax(TRUE, 0x80000004UL, 0) == 0x0F);
    CHECK(MsgIrqpHighMax(TRUE, 2, 0x3034) == 0x0F);
    CHECK(MsgIrqpHighMax(TRUE, 0xFFFFFFFFUL, 0x3034) == 0x0F);
}
#endif
#endif

int main(void)
{
    TestPnpRequest();
    TestNtAndHelper();
    TestClassicPe();
    TestClassicChoices();
    TestRoute();
    TestConnectRoutes();
    TestInitializeOwner();
    TestHostPlatform();
    TestIsaOwnerName();
    TestIsaLifecycle();
    TestUninit();
    TestThread();
    TestWalk();
    TestMsi32();
    TestReArm();
    TestAbsent();
    TestMsi64Pvm();
    TestMsiFailures();
    TestMsix();
    TestIntdAndCommand();
    TestDecisions();
    TestSystemClass();
    TestWdmUnchanged();
    TestClass4AsksNames();
    TestClass4NtNames();
    TestWin9x();
    TestClass4Publishes();
    TestClass4Usable();
    TestClass4OnProcessor();
    TestBrake();
    TestIsaPicker();
    TestPools();
    TestPub();
    TestHistory();
    TestResume();
#if MSI4NT_VERSION_NUM >= 10102
    TestTableAt();
#endif
#if defined(MSGIRQP_PHYS_BITS_PAE)
    TestHighMax();
#endif
    TestPower();
    TestAbsentOnly();
    TestPic();
    TestPicAllowed();
    printf("msi4nt host tests: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
