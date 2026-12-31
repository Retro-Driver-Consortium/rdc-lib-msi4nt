/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msgsmpl.c - the samples' driver, one source for its two builds (design
 * record 02, section 3):
 *
 * the WDM driver (design record 02, section 5; built by platform\wdm): a
 * function driver for one test device (QEMU's edu, an Intel 82574L) that
 * msginfo.exe, msgping.exe and msgsoak.exe talk to through \\.\MSGSMPL<n>
 * (built a second time with MSGSMPL_SECOND as msgsmp2.sys: \\.\MSGSMPB<n>);
 *
 * the classic NT driver, for NT 3.1 through 4.0 (MSGSMPL_CLASSIC_NT; design record 01,
 * sections 7, 7.7 and 9.1; built by platform\nt-legacy): the same control
 * calls, INFO and PING, at \\.\MSGSMPL0, so that msgping.exe runs
 * unchanged against it on a system without Plug and Play.
 *
 * What the two share is written once: the run (the device at rest and
 * masked, connect through msi4nt or, after a refusal that permits it, the
 * device's own line with IoConnectInterrupt, the triggers one at a time
 * from a thread bound to the processor the message targets, mask,
 * disconnect, and the checks after it), the trial protocol of design
 * record 02, section 2.3 (a token in a shared word, one trigger
 * outstanding, and after a loss a quiet window in which the device's cause
 * counts as late), the interrupt routine and the clock. What differs is
 * under MSGSMPL_CLASSIC_NT: how the device is found, how configuration
 * space is reached, which thread makes a run, and everything of a
 * lifecycle.
 *
 * The WDM driver keeps no connection of its own. A ping run
 * (IOCTL_MSGSMPL_PING) is one control call, pending while the device's own
 * system thread carries it out. Its lifetime, power and removal handling
 * is design record 02, section 5.1: its protocol (the three locks, the
 * device's thread and the claim thread, admission, the section, the
 * finished event, the cancel barrier, the remove lock, what a waiting
 * request waits for) and its table of states and events. The comments
 * below name that table's cells (P1 to P9, W1 to W4, Lp, R1 to R8, U1). A
 * run asked to keep its connection across a sleep (MSGSMPL_PING_KEEP)
 * does W1 itself between two trials, and its D0 IRP is held for its
 * re-arm: design record 02, section 6.2.
 *
 * The legacy driver follows the client flow of design record 01, section
 * 9.1: DriverEntry finds the test device by its own scan of PCI
 * configuration space (HalGetBusData, bus by bus and slot by slot), claims
 * its resources with a resolved HalAssignSlotResources (or, on NT 3.1,
 * the firmware's BAR and line through ports, nothing reported), maps BAR0
 * (HalTranslateBusAddress, MmMapIoSpace) and translates the interrupt with
 * HalGetInterruptVector from the bus-relative level and vector the claim
 * returned. msi4nt is given no device object: the legacy build reaches
 * configuration space through the HAL with the function's bus and slot. A
 * run is made by a system thread of the driver's own while the request
 * waits for it, bound with NtSetInformationThread as the classic build
 * binds its own thread. One run at a time; no stop, removal or power
 * transition exists there to end one early. It has no
 * unload routine: an msi4nt connection that could not be proven off is
 * quarantined, and an image a quarantined interrupt object points into
 * must stay (docs/using/integration.md, "Legacy NT drivers"). It stays
 * loaded until the restart.
 *
 * Times are time-stamp counter readings; the run is bracketed by two
 * calibrations against PIT channel 2 (ports 42h, 43h and the gate at
 * 61h), and the program turns counts into microseconds.
 */

#include <ntddk.h>

#if defined(MSGSMPL_LEGACY_NT) && !defined(MSGSMPL_CLASSIC_NT)
#define MSGSMPL_CLASSIC_NT
#endif
#if defined(MSGSMPL_CLASSIC_NT)
#if defined(MSGSMPL_SECOND) || defined(MSGSMPL_TRACE) || defined(M4NFLT_TEST_REQUIREMENTS)
#error "msgsmpl.c: these switches require the WDM build"
#endif
#define MSI4NT_CLASSIC_NT
#else
/* No published state and no registry copy of the history in this driver:
   their registry services would be on the path of a thread that a PnP
   request waits for (design record 02, section 5.1, "What a waiter waits
   for"). The test driver, the demo and the guide's example publish. */
#define MSI4NT_NO_PUBLISH
#endif
#define MSI4NT_IMPLEMENTATION
#include "msi4nt.h"

#if !defined(MSGSMPL_CLASSIC_NT) && defined(MSI4NT_X86)
#include "wdm/resolve.h"
#endif
#if MSGIRQP_HELPER
static BOOLEAN SmOn9x;
#else
#define SmOn9x FALSE
#endif

#include "msgsmpl.h"
#include "msgrule.h"
#if defined(MSGSMPL_CLASSIC_NT)
static BOOLEAN SmOldHal;
#define MSGCAP_ADMIT_ALL() SmOldHal
#endif
#include "msgcap.h"
#include "msgbe.h"

#if defined(MSGSMPL_CLASSIC_NT)
/* NT 3.5 and 3.51 export none of the compiler's 64-bit helpers and NT 3.5
   no InterlockedExchange (design record 11, section 8), so this build has
   its own: a locked exchange, and the three helpers the compiler calls,
   written from the arithmetic. The helpers take their two 64-bit
   operands on the stack, low half first, return the result in EDX:EAX
   and remove the operands, which is what a __stdcall routine of two
   ULONGLONG parameters does: each jumps to one. Their names are the
   compiler's, undecorated (__cdecl, since the build's default is
   __stdcall). The division works on 32-bit halves only, so that it calls
   no helper itself. */
#if defined(_MSC_VER)
static LONG SmXchg(volatile LONG *Target, LONG Value)
{
    LONG old;

    __asm {
        mov ecx, Target
        mov eax, Value
        xchg [ecx], eax
        mov old, eax
    }
    return old;
}
#else
#define SmXchg MsgIrqpXchg
#endif
#undef InterlockedExchange
#define InterlockedExchange(t, v) SmXchg((volatile LONG *)(t), (v))

/* All four kernels export IoCompleteRequest under this name. */
#undef IoCompleteRequest
__declspec(dllimport) VOID __stdcall IoCompleteRequest(PIRP Irp, CCHAR PriorityBoost);

/* Open Watcom and GCC have their own names for these routines and bring
   them in their static libraries (clib3s.lib, libgcc.a). */
#if defined(_MSC_VER)
static VOID SmDivide(ULARGE_INTEGER N, ULARGE_INTEGER D, ULARGE_INTEGER *Q, ULARGE_INTEGER *R)
{
    ULONG qlo = 0, qhi = 0, rlo = 0, rhi = 0, top, in;
    int i;

    for (i = 63; i >= 0; i--) {
        in = (i >= 32) ? (N.HighPart >> (i - 32)) & 1 : (N.LowPart >> i) & 1;
        top = rhi >> 31;
        rhi = (rhi << 1) | (rlo >> 31);
        rlo = (rlo << 1) | in;
        if ((D.LowPart | D.HighPart) != 0 &&
            (top != 0 || rhi > D.HighPart || (rhi == D.HighPart && rlo >= D.LowPart))) {
            rhi = rhi - D.HighPart - ((rlo < D.LowPart) ? 1 : 0);
            rlo = rlo - D.LowPart;
            if (i >= 32) {
                qhi |= 1UL << (i - 32);
            } else {
                qlo |= 1UL << i;
            }
        }
    }
    Q->LowPart = qlo;
    Q->HighPart = qhi;
    R->LowPart = rlo;
    R->HighPart = rhi;
}

static ULONGLONG __stdcall SmUDiv(ULARGE_INTEGER N, ULARGE_INTEGER D)
{
    ULARGE_INTEGER q, r;

    SmDivide(N, D, &q, &r);
    return q.QuadPart;
}

static ULONGLONG __stdcall SmURem(ULARGE_INTEGER N, ULARGE_INTEGER D)
{
    ULARGE_INTEGER q, r;

    SmDivide(N, D, &q, &r);
    return r.QuadPart;
}

__declspec(naked) void __cdecl _aulldiv(void)
{
    __asm jmp SmUDiv
}

__declspec(naked) void __cdecl _aullrem(void)
{
    __asm jmp SmURem
}

/* The low 64 bits of a product: a.lo * b.lo + ((a.hi * b.lo + a.lo * b.hi) << 32). */
__declspec(naked) void __cdecl _allmul(void)
{
    __asm {
        mov eax, [esp + 8]
        mov ecx, [esp + 16]
        or ecx, eax
        mov ecx, [esp + 12]
        jnz hard
        mov eax, [esp + 4]
        mul ecx
        ret 16
    hard:
        push ebx
        mul ecx
        mov ebx, eax
        mov eax, [esp + 8]
        mul dword ptr [esp + 20]
        add ebx, eax
        mov eax, [esp + 8]
        mul ecx
        add edx, ebx
        pop ebx
        ret 16
    }
}
#endif
#endif

#if defined(__GNUC__) && !defined(_MSC_VER)
static ULONGLONG SmTsc(VOID)
{
    ULONG lo, hi;

    __asm__ __volatile__("rdtsc" : "=a" (lo), "=d" (hi));
    return ((ULONGLONG)hi << 32) | lo;
}
#elif defined(__WATCOMC__)
static ULONGLONG SmTsc(VOID)
{
    ULARGE_INTEGER t;
    ULONG lo = 0, hi = 0;

    __asm {
        _emit 0x0F
        _emit 0x31                      /* RDTSC */
        mov lo, eax
        mov hi, edx
    }
    t.LowPart = lo;
    t.HighPart = hi;
    return t.QuadPart;
}
#elif defined(_AMD64_)
unsigned __int64 __rdtsc(void);
#pragma intrinsic(__rdtsc)
#define SmTsc() __rdtsc()
#else
#if !defined(MSGSMPL_CLASSIC_NT) && !defined(MSI4NT_X86)
/* The Windows 2000 DDK's headers do not declare this routine; Microsoft
   documents it as available from Windows 2000, and the declaration is
   written from that documentation (design record 02, section 5.1). */
VOID NTAPI KeSetSystemAffinityThread(KAFFINITY Affinity);
#endif
#pragma warning(disable: 4035)          /* the value is left in EDX:EAX */
static ULONGLONG SmTsc(VOID)
{
    __asm _emit 0x0F
    __asm _emit 0x31                    /* RDTSC */
}
#pragma warning(default: 4035)
#endif

#define SM_TAG 0x5367734DUL             /* 'SgsM': a number, since GCC warns of four characters */

/* The device names. msgsmp2.sys, the same source built with
   MSGSMPL_SECOND for msgsoak's two drivers (design record 02, section 6),
   names its devices otherwise, so that the two images, each with its own
   copy of the library, can drive two test devices at once. The legacy
   driver has one device, and names it whole. */
#if defined(MSGSMPL_CLASSIC_NT)
#define SM_NAME L"\\Device\\MsgSmpl0"
#define SM_LINK L"\\DosDevices\\MSGSMPL0"
#elif defined(MSGSMPL_SECOND)
#define SM_NAME L"\\Device\\MsgSmpB"
#define SM_LINK L"\\DosDevices\\MSGSMPB"
#else
#define SM_NAME L"\\Device\\MsgSmpl"
#define SM_LINK L"\\DosDevices\\MSGSMPL"
#endif

/* An opt-in trace, for a run in an emulator: built only when
   MSGSMPL_TRACE names an I/O port at which the emulator has a debug
   console (QEMU: -device isa-debugcon,iobase=0x403 with
   MSGSMPL_TRACE=0x403; docs/contributing/build-and-test.md). One line
   per event is written there a byte at a time, in hexadecimal: the
   time-stamp counter, the interrupt time in milliseconds, the processor,
   then a word and two values. A build without the macro has none of it
   and writes to no port. */
#if defined(MSGSMPL_TRACE)
static LONG SmTraceBusy;

static VOID SmTraceHex(char **At, ULONGLONG Value, ULONG Digits)
{
    while (Digits-- != 0)
        *(*At)++ = "0123456789abcdef"[(ULONG)(Value >> (Digits * 4)) & 0xF];
    *(*At)++ = ' ';
}

static VOID SmTrace(const char *What, ULONG A, ULONG B)
{
    char line[80], *at = line, *c;
    KIRQL irql;

    SmTraceHex(&at, SmTsc(), 16);
    SmTraceHex(&at, KeQueryInterruptTime() / 10000, 8);
    SmTraceHex(&at, SmOn9x ? 0 : MSGIRQP_KE_CPU(), 1);
    while (*What != 0 && at < line + 48)
        *at++ = *What++;
    *at++ = ' ';
    SmTraceHex(&at, A, 8);
    SmTraceHex(&at, B, 8);
    *at++ = '\n';
    KeRaiseIrql(HIGH_LEVEL, &irql);
    while (InterlockedExchange(&SmTraceBusy, 1) != 0)
        ;
    for (c = line; c < at; c++)
        WRITE_PORT_UCHAR((PUCHAR)MSGSMPL_TRACE, (UCHAR)*c);
    InterlockedExchange(&SmTraceBusy, 0);
    KeLowerIrql(irql);
}
#define SM_TRACE(what, a, b) SmTrace(what, (ULONG)(a), (ULONG)(b))
#else
#define SM_TRACE(what, a, b)
#endif

#define SM_NO_PROCESSOR 0xFFFFFFFFUL

#if !defined(MSGSMPL_CLASSIC_NT)
/* A test build of the unattended runs, and no sample build: only
   test/qemu/filter/build.cmd defines M4NFLT_TEST_REQUIREMENTS and names
   the directory of this file, which is test scaffolding of that
   directory (MPL-2.0, in no release). With it the driver changes
   its device's resource requirements when the test filter's program has
   asked for that (docs/contributing/build-and-test.md, "The test
   filter"). A build without the macro has none of it. */
#if defined(M4NFLT_TEST_REQUIREMENTS)
#include "m4nreq.h"
#endif

/* The PnP states of design record 02, section 5.1. */
#define SM_ADDED          0             /* no start yet, or a start that failed */
#define SM_STARTED        1
#define SM_STOP_PENDING   2
#define SM_STOPPED        3
#define SM_REMOVE_PENDING 4
#define SM_SURPRISE       5
#define SM_REMOVED        6

/* The standard bus interface's name, as Windows documents it. */
static const GUID SmBusInterface = {
    0x496B8280L, 0x6F25, 0x11D0, { 0xBE, 0xAF, 0x08, 0x00, 0x2B, 0xE2, 0x09, 0x2F }
};

typedef struct _SM_EXT {
    PDEVICE_OBJECT Self, Lower, Pdo;
#if defined(MSI4NT_X86)
    SF_REMOVE_LOCK RemoveLock;
#else
    IO_REMOVE_LOCK RemoveLock;          /* every request, from its dispatch to its completion */
#endif
    ULONG Index;                        /* the n of MSGSMPL<n> */
    BOOLEAN Linked;
    /* what a start records; a start or an INFO call at a time (Config) */
    KEVENT Config;
    BOOLEAN LineValid, Mapped;
    BOOLEAN Recorded, LocationKnown;    /* a start succeeded; PCI location may be unavailable */
    BOOLEAN IfHeld;                     /* the bus interface is referenced */
    BUS_INTERFACE_STANDARD If;          /* configuration space: direct calls, no IRP */
    MSGIRQ_CONFIG_ACCESS Access;        /* the same two routines, for msi4nt */
    ULONG Bus, Dev, Func, Id;
    MSGIRQ_LINE_RESOURCE Line;
    ULONG QueryStatus, MsiMessages, MsixMessages;
    MSGBE Be;
    /* the lifecycle, read and changed only under State */
    KSPIN_LOCK State;
    ULONG Pnp, Prior;                   /* SM_*; Prior: where a pending state came from */
    BOOLEAN HwD0;                       /* the hardware power: the function is in D0 */
    BOOLEAN Pending;                    /* a transition pending: a Dx IRP is held */
    BOOLEAN Quit;                       /* the order to the thread to end (P8) */
    PIRP RunIrp;                        /* the run slot: the request it is reserved for, or NULL */
    PFILE_OBJECT RunFile;               /* the file object it came through */
    MSGSMPL_PING_REQUEST RunIn;              /* checked, the defaults filled in */
    ULONGLONG RunStart;                 /* the interrupt time at admission */
    ULONG EndReason;                    /* MSGSMPL_END_*: the first request to end */
    LIST_ENTRY DxList;                  /* W1: device IRPs out of D0, held for the thread */
    BOOLEAN Kept;                       /* a run keeps its connection across a sleep: a D0 IRP
                                           is held for its re-arm (record 02, section 6.2) */
    PIRP WakeIrp;                       /* that D0 IRP, held, once the lower drivers completed it */
    KEVENT Woken;                       /* set: the D0 IRP has come back up (held or not) */
    KEVENT End;                         /* set: the run is asked to end */
    KEVENT Behind;                      /* set: a PnP or power request waits behind the run */
    KEVENT Finished;                    /* set: the slot is free, the run's last access made */
    /* the device's thread */
    KEVENT Work;                        /* wakes it: a run, a held IRP, the order to end */
    PVOID Thread;                       /* NT thread object or 9x exit event */
    KEVENT Started;                     /* set: Thread is there, the thread can be joined */
    KEVENT Exited;                      /* 9x cannot wait on a thread object */
    /* the section: three words, non-paged, naturally aligned, read anew each time */
    volatile LONG Gone;                 /* the removal flag: set once, under State */
    volatile LONG Asleep;               /* the driver is passing, or has passed, a Dx IRP down and no
                                           D0 has come back: set and cleared under State with HwD0 */
    volatile LONG Hw;                   /* sections in progress */
    /* the send section: two more words of the same kind */
    volatile LONG Closed;               /* set once, by P8: nothing more goes down */
    volatile LONG Out;                  /* calls into the lower drivers in progress */
    /* the run, between the worker and the interrupt routine */
    volatile BOOLEAN Open;              /* the gate: the routine may look at the device */
    ULONG RunProcessor;                 /* the processor the triggers come from */
    volatile ULONG Token;               /* the outstanding trial; 0: none */
    volatile ULONG Seen;                /* the last token the routine reported */
    volatile ULONGLONG SeenTsc;
    volatile ULONG Entries, Owned, Empty, Duplicates, Late, Other;
} SM_EXT;

static PDRIVER_OBJECT SmDriver;
static ULONG SmInit;
static LONG SmSlots;                    /* a bit per MSGSMPL<n> in use */
static KEVENT SmPit;                    /* signalled when PIT channel 2 is free */
static KSPIN_LOCK SmDrv;                /* the driver's lock: last in the order */
static LONG SmResident;                 /* the residency latch: never cleared */
static LONG SmQuarantined;              /* a quarantine in this boot: no further run */
static SM_EXT *SmRunner;                /* the run token: the device that has the driver's one run */
static MSGRULE_ARB SmArbRule;           /* the claim thread's record: who owns the call (msgrule.h) */
static BOOLEAN SmArbQuit;
static struct {
    MSGIRQ_CONNECT_PARAMS P;            /* the function's location, and nothing of a device */
    MSGIRQ_ISA_PARAMS Ip;
    ULONG Status;
} SmArb;
static KEVENT SmArbWork, SmArbDone;
static PVOID SmArbThread;
static KEVENT SmArbStarted, SmArbExited;

/* The device numbers: a bit per MSGSMPL<n>, taken and given back under the
   driver's lock, which is not held across the creation of an object. */
static ULONG SmSlotTake(VOID)
{
    KIRQL irql;
    ULONG index;

    KeAcquireSpinLock(&SmDrv, &irql);
    for (index = 0; index < MSGSMPL_MAX_DEVICES && (SmSlots & (1L << index)); index++)
        ;
    if (index < MSGSMPL_MAX_DEVICES)
        SmSlots |= 1L << index;
    KeReleaseSpinLock(&SmDrv, irql);
    return index;
}

static VOID SmSlotGive(ULONG Index)
{
    KIRQL irql;

    KeAcquireSpinLock(&SmDrv, &irql);
    SmSlots &= ~(1L << Index);
    KeReleaseSpinLock(&SmDrv, irql);
}

static VOID SmLock(SM_EXT *x)
{
    KeWaitForSingleObject(&x->Config, Executive, KernelMode, FALSE, NULL);
}

static VOID SmUnlock(SM_EXT *x)
{
    KeSetEvent(&x->Config, IO_NO_INCREMENT, FALSE);
}
#else
typedef struct _SM_EXT {
    ULONG Bus, Slot, Dev, Func, Id;
    BOOLEAN Found;                      /* the scan found a function of a back-end */
    BOOLEAN LineValid, Mapped;
    NTSTATUS AssignStatus;              /* HalAssignSlotResources */
    MSGIRQ_LINE_RESOURCE Line;
    ULONG QueryStatus, MsiMessages, MsixMessages;
    MSGBE Be;
    volatile LONG Busy;                 /* a run in progress */
    ULONG EndReason;                    /* MSGSMPL_END_*: a device not at rest, or none */
    /* the run, between the run's thread and the interrupt routine */
    volatile BOOLEAN Open;
    ULONG RunProcessor;
    volatile ULONG Token;
    volatile ULONG Seen;
    volatile ULONGLONG SeenTsc;
    volatile ULONG Entries, Owned, Empty, Duplicates, Late, Other;
} SM_EXT;

/* What the run thread is handed, and gives back. */
typedef struct _SM_RUN {
    SM_EXT *X;
    MSGSMPL_PING_REQUEST In;
    MSGSMPL_PING_OUT Out;
    KEVENT Done;
} SM_RUN;

static ULONG SmInit;
static PDRIVER_OBJECT SmDriver;
static LONG SmQuarantined;              /* a quarantine in this boot: no further run */
/* The run thread: made once, in DriverEntry (the system process, with no
   handle of any other process's), never ended; a request hands it one
   run at a time (Busy) and waits for it. */
static NTSTATUS SmRunThreadStatus;      /* its creation's status */
static KEVENT SmRunWork;                /* set: SmRunNext is a run to make */
static SM_RUN *SmRunNext;
#endif

static NTSTATUS SmComplete(PIRP Irp, NTSTATUS Status, ULONG_PTR Done)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = Done;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static VOID SmSleep(ULONG Ms)
{
    LARGE_INTEGER t;

    t.QuadPart = -10000 * (LONGLONG)Ms;
    KeDelayExecutionThread(KernelMode, FALSE, &t);
}

#if !defined(MSGSMPL_CLASSIC_NT)
static ULONGLONG SmNow(VOID)
{
    return KeQueryInterruptTime();              /* 100 ns units, forward only */
}

/* Something may point into this image for a time the driver does not
   control (a quarantine, a kept claim, a claim or a release the claim
   thread was left alone in): the driver stays loaded until the restart.
   Never undone. Quarantine: no further run in this boot either. */
static VOID SmStayLoaded(BOOLEAN Quarantine)
{
    KIRQL irql;

    KeAcquireSpinLock(&SmDrv, &irql);
    SmResident = 1;
    if (Quarantine)
        SmQuarantined = 1;
    SmDriver->DriverUnload = NULL;
    KeReleaseSpinLock(&SmDrv, irql);
}

/* ---- Threads ----------------------------------------------------------------- */

/* On NT the thread takes its own object reference. On 9x the creator
   joins by an exit event because the thread object cannot be waited on. */
static VOID SmThreadBegin(PVOID *Object, PKEVENT Started, PKEVENT Exited)
{
    if (SmOn9x) {
        KeInitializeEvent(Exited, NotificationEvent, FALSE);
        *Object = Exited;
    } else {
        *Object = PsGetCurrentThread();
        ObReferenceObject(*Object);
    }
    KeSetEvent(Started, IO_NO_INCREMENT, FALSE);
}

static VOID SmThreadEnd(PVOID Object)
{
#if MSGIRQP_HELPER
    if (SmOn9x) {
        ULONG_PTR signalEvent = (ULONG_PTR)KeSetEvent;
        ULONG_PTR terminateThread = (ULONG_PTR)PsTerminateSystemThread;

        /* Leave both stdcall frames on the stack. KeSetEvent returns into
           PsTerminateSystemThread so the waiter can unload the image as
           soon as the event is signalled. The current thread never returns. */
#if MSGIRQP_ASM_GNU
        __asm__ __volatile__("pushl $0\n\tpushl $0\n\tpushl $0\n\tpushl $0\n\t"
                             "pushl %0\n\tpushl %1\n\tjmp *%2"
                             : : "r" (Object), "r" (terminateThread), "r" (signalEvent) : "memory");
        __builtin_unreachable();
#else
        __asm {
            push 0                  /* PsTerminateSystemThread status */
            push 0                  /* PsTerminateSystemThread return slot */
            push 0                  /* KeSetEvent Wait */
            push 0                  /* KeSetEvent Increment */
            push Object
            push terminateThread
            mov eax, signalEvent
            jmp eax
        }
#endif
    }
#else
    UNREFERENCED_PARAMETER(Object);
#endif
    (VOID)PsTerminateSystemThread(STATUS_SUCCESS);
}

static NTSTATUS SmThread(PKSTART_ROUTINE Routine, PVOID Context, PKEVENT Started)
{
    OBJECT_ATTRIBUTES oa;
    HANDLE h;
    NTSTATUS st;

    KeInitializeEvent(Started, NotificationEvent, FALSE);
    InitializeObjectAttributes(&oa, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    st = PsCreateSystemThread(&h, THREAD_ALL_ACCESS, SmOn9x ? NULL : &oa,
                              NULL, NULL, Routine, Context);
    SM_TRACE("thread-create", st, 0);
    if (!NT_SUCCESS(st))
        return st;
    KeWaitForSingleObject(Started, Executive, KernelMode, FALSE, NULL);
    ZwClose(h);
    return STATUS_SUCCESS;
}

static VOID SmJoin(PVOID Object)
{
    KeWaitForSingleObject(Object, Executive, KernelMode, FALSE, NULL);
    if (!SmOn9x)
        ObDereferenceObject(Object);
}

/* ---- The claim thread --------------------------------------------------------
   MsgIrqIsaClaim and MsgIrqIsaRelease end in the PnP manager's arbitration,
   which nothing documents as independent of a PnP or power request in
   progress. They are made here, by a thread that no such request ever
   waits for; a worker waits for the answer only until a request waits
   behind its run. */

static VOID NTAPI SmArbMain(PVOID Context)
{
    KIRQL irql;
    BOOLEAN quit, call, release;
    int after;
    ULONG st;

    UNREFERENCED_PARAMETER(Context);
    SmThreadBegin(&SmArbThread, &SmArbStarted, &SmArbExited);
    for (;;) {
        KeWaitForSingleObject(&SmArbWork, Executive, KernelMode, FALSE, NULL);
        KeAcquireSpinLock(&SmDrv, &irql);
        quit = SmArbQuit;
        call = (BOOLEAN)MsgRuleArbTake(&SmArbRule);
        release = (BOOLEAN)SmArbRule.Release;
        KeReleaseSpinLock(&SmDrv, irql);
        if (call) {
            st = release ? MsgIrqIsaRelease(&SmArb.P) : MsgIrqIsaClaim(&SmArb.P, &SmArb.Ip, NULL);
            if (st == MSGIRQ_STATUS_CLAIM_KEPT)
                SmStayLoaded(FALSE);
            /* the answer is published, and done set, once, under the lock, and
               only while a worker still waits */
            KeAcquireSpinLock(&SmDrv, &irql);
            SmArb.Status = st;
            after = MsgRuleArbReturn(&SmArbRule, st == MSGIRQ_STATUS_OK);
            if (after == MSGRULE_ARB_ANSWER)
                KeSetEvent(&SmArbDone, IO_NO_INCREMENT, FALSE);
            KeReleaseSpinLock(&SmDrv, irql);
            if (after != MSGRULE_ARB_ANSWER) {
                /* this call was left: the record stays taken until the matter
                   is finished here; a claim nobody has is given back */
                if (after == MSGRULE_ARB_GIVE_BACK &&
                    MsgIrqIsaRelease(&SmArb.P) == MSGIRQ_STATUS_CLAIM_KEPT)
                    SmStayLoaded(FALSE);
                KeAcquireSpinLock(&SmDrv, &irql);
                MsgRuleArbFinish(&SmArbRule);
                KeReleaseSpinLock(&SmDrv, irql);
            }
            KeSetEvent(&SmArbWork, IO_NO_INCREMENT, FALSE);     /* the record and a quit are looked at again */
            continue;
        }
        if (quit)
            SmThreadEnd(SmArbThread);
    }
}

/* A claim or a release for the run's function, asked of the claim thread.
   TRUE: *Status holds the answer. FALSE:
   left to the claim thread, or not begun; the worker goes on without it.
   The wait ends on the answer or on the device's Behind event. */
static BOOLEAN SmArbCall(SM_EXT *x, BOOLEAN Release, const MSGSMPL_PING_REQUEST *Request,
                         ULONG *Status)
{
    PVOID wait[2];
    KIRQL irql;
    ULONG n;
    BOOLEAN answered = FALSE;

    KeAcquireSpinLock(&SmDrv, &irql);
    if (!MsgRuleArbPost(&SmArbRule, Release)) { /* the run token makes this impossible */
        KeReleaseSpinLock(&SmDrv, irql);
        return FALSE;
    }
    /* values only: the function's location and the driver object; nothing of
       a device, of this stack or of the run is reachable from the record */
    RtlZeroMemory(&SmArb, sizeof(SmArb));
    SmArb.P.Version = MSGIRQ_CONNECT_MESSAGE_BASED;
    SmArb.P.MessageBased.Bus = x->Bus;
    SmArb.P.MessageBased.Dev = x->Dev;
    SmArb.P.MessageBased.Func = x->Func;
    SmArb.Ip.Size = sizeof(SmArb.Ip);
    SmArb.Ip.DriverObject = SmDriver;
    if (Request != NULL && Request->CandidateCount != 0) {
        SmArb.Ip.Flags = MSGIRQ_ISA_FLAG_OVERRIDE;
        SmArb.Ip.CandidateCount = Request->CandidateCount;
        for (n = 0; n < Request->CandidateCount; n++)
            SmArb.Ip.Candidates[n] = Request->Candidates[n];
    }
    KeClearEvent(&SmArbDone);
    KeReleaseSpinLock(&SmDrv, irql);
    KeSetEvent(&SmArbWork, IO_NO_INCREMENT, FALSE);
    wait[0] = &SmArbDone;
    wait[1] = &x->Behind;
    KeWaitForMultipleObjects(2, wait, WaitAny, Executive, KernelMode, FALSE, NULL, NULL);
    KeAcquireSpinLock(&SmDrv, &irql);
    if (MsgRuleArbCollect(&SmArbRule)) {
        *Status = SmArb.Status;
        answered = TRUE;
    } else {                                    /* the call is the claim thread's alone now */
        SmResident = 1;
        SmDriver->DriverUnload = NULL;
    }
    KeReleaseSpinLock(&SmDrv, irql);
    if (!answered)
        KeSetEvent(&SmArbWork, IO_NO_INCREMENT, FALSE);
    return answered;
}

/* ---- Closing admission, and waiting for the run ---------------------------- */

/* The second half of "to close admission", called under State right after
   the change that closes it: a reserved run (with File: one reserved
   through that file object) is asked to end. The first reason is kept.
   System: the closer is a PnP or power request, which waits behind the
   run. */
static VOID SmAskEndLocked(SM_EXT *x, ULONG Reason, PFILE_OBJECT File, BOOLEAN System)
{
    if (x->RunIrp != NULL && (File == NULL || x->RunFile == File)) {
        if (x->EndReason == MSGSMPL_END_COMPLETE)
            x->EndReason = Reason;
        KeSetEvent(&x->End, IO_NO_INCREMENT, FALSE);
        if (System)
            KeSetEvent(&x->Behind, IO_NO_INCREMENT, FALSE);
    }
}

/* The run's own reasons (a cancel, the deadline, a device not at rest). */
static VOID SmAskEnd(SM_EXT *x, ULONG Reason)
{
    KIRQL irql;

    KeAcquireSpinLock(&x->State, &irql);
    SmAskEndLocked(x, Reason, NULL, FALSE);
    KeReleaseSpinLock(&x->State, irql);
}

/* The removal flag where a decision of the run's hangs on it. */
static BOOLEAN SmIsGone(SM_EXT *x)
{
    KIRQL irql;
    BOOLEAN gone;

    KeAcquireSpinLock(&x->State, &irql);
    gone = (BOOLEAN)(x->Gone != 0);
    KeReleaseSpinLock(&x->State, irql);
    return gone;
}

/* A step of the run that begins a claim or a connection: only while,
   under the state lock, the run has not been asked to end. */
static BOOLEAN SmMayBegin(SM_EXT *x)
{
    KIRQL irql;
    BOOLEAN may;

    KeAcquireSpinLock(&x->State, &irql);
    may = (BOOLEAN)(x->EndReason == MSGSMPL_END_COMPLETE && !x->Gone);
    KeReleaseSpinLock(&x->State, irql);
    return may;
}

/* Until the worker's finishing step: after it nothing of the run reads or
   writes the device, configuration space, msi4nt or the run's data. */
static VOID SmWaitRun(SM_EXT *x)
{
    KeWaitForSingleObject(&x->Finished, Executive, KernelMode, FALSE, NULL);
}

static ULONG SmReason(SM_EXT *x)
{
    KIRQL irql;
    ULONG reason;

    KeAcquireSpinLock(&x->State, &irql);
    reason = x->EndReason;
    KeReleaseSpinLock(&x->State, irql);
    return reason;
}

/* End is a notification event. EndReason is set before its signal and
   reset with its clear; State protects the flag on the optional path. */
static BOOLEAN SmEndRequested(SM_EXT *x)
{
#if defined(MSI4NT_X86)
    if (SmKeReadStateEvent == NULL)
        return (BOOLEAN)(SmReason(x) != MSGSMPL_END_COMPLETE);
#endif
    return (BOOLEAN)(KeReadStateEvent(&x->End) != 0);
}

/* A wait of the run's, in pieces of at most one poll interval: Ms, or
   until the run is asked to end, or until the run's deadline, which
   then is the reason. TRUE when the run is to end. */
static BOOLEAN SmPause(SM_EXT *x, ULONG Ms)
{
    ULONGLONG start = SmNow(), now, left, run;
    LARGE_INTEGER t;

    for (;;) {
        now = SmNow();
        run = MsgRuleLeft(x->RunStart, now, MsgRuleMs(MSGRULE_RUN_LIMIT_MS));
        if (run == 0)
            SmAskEnd(x, MSGSMPL_END_TIME);
        if (SmEndRequested(x))
            return TRUE;
        left = MsgRuleLeft(start, now, MsgRuleMs(Ms));
        if (left == 0)
            return FALSE;
        if (run < left)
            left = run;
        t.QuadPart = -10000 * (LONGLONG)MsgRuleWaitMs(left);
        if (KeWaitForSingleObject(&x->End, Executive, KernelMode, FALSE, &t) == STATUS_SUCCESS)
            return TRUE;
    }
}

/* ---- The section --------------------------------------------------------------- */

/* Every access to the registers is bracketed by SmHwEnter and SmHwLeave,
   in the worker, in a start and in the interrupt routine. A section is
   admitted only while the removal flag is clear and the function is in
   D0, two conditions kept apart: Asleep is set, under the state lock,
   before the driver passes a Dx IRP down, and cleared when a D0 IRP has
   come back up successfully (or a start has succeeded below). Once
   either word is set and SmHwDrain has returned, no section is in
   progress and none begins: the Dx IRP goes down only after that. The
   words are read through their volatile declaration each time. */
static BOOLEAN SmHwEnter(SM_EXT *x)
{
    InterlockedIncrement((PLONG)&x->Hw);
    if (x->Gone || x->Asleep) {
        InterlockedDecrement((PLONG)&x->Hw);
        return FALSE;
    }
    return TRUE;
}

/* The driver's request for a device power IRP (SmSysDone) is bracketed
   too, by this and SmHwLeave: it touches no register, so it is refused
   after a removal only, never for the power state (the request is what
   brings the function back to D0). */
static BOOLEAN SmReqEnter(SM_EXT *x)
{
    InterlockedIncrement((PLONG)&x->Hw);
    if (x->Gone) {
        InterlockedDecrement((PLONG)&x->Hw);
        return FALSE;
    }
    return TRUE;
}

static VOID SmHwLeave(SM_EXT *x)
{
    InterlockedDecrement((PLONG)&x->Hw);
}

/* After the removal flag, or Asleep, is set. A section is a few register
   accesses long and contains no wait. PASSIVE_LEVEL. */
static VOID SmHwDrain(SM_EXT *x)
{
    while (x->Hw != 0)
        SmSleep(1);
}

/* The send section: every call that hands a request to the lower drivers
   is made between these two, and the leave comes after the call has
   returned. P8 closes it and runs it down before the remove goes down:
   a request then goes down before the remove, or not at all. */
static BOOLEAN SmOutEnter(SM_EXT *x)
{
    InterlockedIncrement((PLONG)&x->Out);
    if (x->Closed) {
        InterlockedDecrement((PLONG)&x->Out);
        return FALSE;
    }
    return TRUE;
}

static VOID SmOutLeave(SM_EXT *x)
{
    InterlockedDecrement((PLONG)&x->Out);
}

static VOID SmOutDrain(SM_EXT *x)
{
    while (x->Out != 0)
        SmSleep(1);
}


#define SmActive() KeQueryActiveProcessors()
#else
/* 100 ns units. KeQueryInterruptTime is not in NT 4.0's kernel (design
   record 01, section 9.1); the system time serves for the run's limits. */
static ULONGLONG SmNow(VOID)
{
    LARGE_INTEGER t;

    KeQuerySystemTime(&t);
    return (ULONGLONG)t.QuadPart;
}

/* Nothing can ask a run to end here: a pause is a pause. */
static BOOLEAN SmPause(SM_EXT *x, ULONG Ms)
{
    UNREFERENCED_PARAMETER(x);
    if (Ms != 0)
        SmSleep(Ms);
    return FALSE;
}

/* The processors there are, from the count both kits declare as a pointer
   to a byte (design record 01, section 7.5, point 6). */
static KAFFINITY SmActive(VOID)
{
    ULONG c = (ULONG)MSGIRQP_PROCESSORS();

    if (c >= sizeof(KAFFINITY) * 8)
        return (KAFFINITY)~(KAFFINITY)0;
    return (((KAFFINITY)1) << c) - 1;
}

/* A quarantine: no further run in this boot. The image has no unload
   routine, so it stays in any case. */
static VOID SmStayLoaded(BOOLEAN Quarantine)
{
    if (Quarantine)
        InterlockedExchange(&SmQuarantined, 1);
}

/* No stop, removal or power transition: what the run asks of
   them has one answer here, and a register access needs no section. */
#define SmHwEnter(x)                    TRUE
#define SmHwLeave(x)
#define SmMayBegin(x)                   TRUE
#define SmIsGone(x)                     FALSE
#define SmMaskAtRemoval(x)              FALSE
#define SmKeepAcross(x, in, info, o)    FALSE
#define SmAskEnd(x, reason)             ((x)->EndReason = (reason))
#define SmReason(x)                     ((x)->EndReason)
#endif
/* The causes masked, and read back: TRUE only when they read quiet. */
static BOOLEAN SmHwMask(SM_EXT *x)
{
    BOOLEAN quiet = FALSE;

    if (SmHwEnter(x)) {
        MsgBeMask(&x->Be);
        quiet = MsgBeQuiet(&x->Be);
        SmHwLeave(x);
    }
    return quiet;
}

static VOID SmHwUnmask(SM_EXT *x)
{
    if (SmHwEnter(x)) {
        MsgBeUnmask(&x->Be);
        SmHwLeave(x);
    }
}

static BOOLEAN SmHwTrigger(SM_EXT *x)
{
    if (!SmHwEnter(x))
        return FALSE;
    MsgBeTrigger(&x->Be);
    SmHwLeave(x);
    return TRUE;
}

/* The device's own engines at rest and its causes masked, read back. */
static BOOLEAN SmHwRest(SM_EXT *x)
{
    BOOLEAN rest = FALSE;

    if (SmHwEnter(x)) {
        rest = (BOOLEAN)(MsgBeRest(&x->Be) && MsgBeQuiet(&x->Be));
        SmHwLeave(x);
    }
    return rest;
}

#if !defined(MSGSMPL_CLASSIC_NT)
/* ---- Configuration space ----------------------------------------------------
   NT uses the direct bus interface, including when a PnP request waits for
   the run thread. The 9x PCI stack uses configuration IRPs at PASSIVE_LEVEL
   and msi4nt has no MSI connection to tear down there. */

static NTSTATUS SmConfig9x(SM_EXT *x, BOOLEAN Read, ULONG Offset, PVOID Buffer, ULONG Length)
{
    KEVENT event;
    IO_STATUS_BLOCK io;
    PIRP irp;
    PIO_STACK_LOCATION sp;
    NTSTATUS st;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL || !SmOutEnter(x))
        return STATUS_INVALID_DEVICE_STATE;
    if (Read)
        RtlZeroMemory(Buffer, Length);
    irp = MsgIrqpAllocatePnpIrp(x->Pdo, (UCHAR)(Read ? IRP_MN_READ_CONFIG : IRP_MN_WRITE_CONFIG), &event);
    if (irp == NULL) {
        SmOutLeave(x);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    sp = IoGetNextIrpStackLocation(irp);
    sp->Parameters.ReadWriteConfig.WhichSpace = PCI_WHICHSPACE_CONFIG;
    sp->Parameters.ReadWriteConfig.Buffer = Buffer;
    sp->Parameters.ReadWriteConfig.Offset = Offset;
    sp->Parameters.ReadWriteConfig.Length = Length;
    st = IoCallDriver(x->Pdo, irp);
    SmOutLeave(x);
    MsgIrqpFinishPnpIrp(irp, st, &event, &io);
    SM_TRACE("config-9x", io.Status, io.Information);
    if (!NT_SUCCESS(io.Status))
        return io.Status;
    /* The 9x PCI PDO can complete a transfer without a byte count. */
    return io.Information == 0 || io.Information == Length ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

static NTSTATUS SmConfig(SM_EXT *x, BOOLEAN Read, ULONG Offset, PVOID Buffer, ULONG Length)
{
    ULONG done;

    if (SmOn9x)
        return SmConfig9x(x, Read, Offset, Buffer, Length);
    if (!x->IfHeld)
        return STATUS_NO_SUCH_DEVICE;
    if (Read)
        done = x->If.GetBusData(x->If.Context, PCI_WHICHSPACE_CONFIG, Buffer, Offset, Length);
    else
        done = x->If.SetBusData(x->If.Context, PCI_WHICHSPACE_CONFIG, Buffer, Offset, Length);
    return done == Length ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

static ULONG __stdcall SmCfgRead(PVOID Context, ULONG Offset, PVOID Buffer, ULONG Length)
{
    return NT_SUCCESS(SmConfig((SM_EXT *)Context, TRUE, Offset, Buffer, Length)) ? Length : 0;
}

static ULONG __stdcall SmCfgWrite(PVOID Context, ULONG Offset, PVOID Buffer, ULONG Length)
{
    return NT_SUCCESS(SmConfig((SM_EXT *)Context, FALSE, Offset, Buffer, Length)) ? Length : 0;
}
#else
/* ---- Configuration space, through the HAL with the bus and slot ---------- */

/* NT 3.1: no HAL routine writes configuration space or reads it at an
   offset, so the driver uses configuration mechanism 1 through the HAL's
   port routines, a byte at a time, at HIGH_LEVEL for each address and its
   data (one processor). */
static UCHAR SmPortByte(ULONG Bus, ULONG Dev, ULONG Func, ULONG Offset, BOOLEAN Read, UCHAR Value)
{
    KIRQL old;

    KeRaiseIrql(HIGH_LEVEL, &old);
    WRITE_PORT_ULONG((PULONG)0xCF8, 0x80000000UL | (Bus << 16) | (Dev << 11) | (Func << 8) | (Offset & 0xFC));
    if (Read)
        Value = READ_PORT_UCHAR((PUCHAR)(0xCFC + (Offset & 3)));
    else
        WRITE_PORT_UCHAR((PUCHAR)(0xCFC + (Offset & 3)), Value);
    KeLowerIrql(old);
    return Value;
}

static VOID SmPortRead(ULONG Bus, ULONG Dev, ULONG Func, ULONG Offset, PVOID Buffer, ULONG Length)
{
    ULONG i;

    for (i = 0; i < Length; i++)
        ((PUCHAR)Buffer)[i] = SmPortByte(Bus, Dev, Func, Offset + i, TRUE, 0);
}

typedef NTSTATUS (__stdcall *SM_ASSIGN)(PUNICODE_STRING, PUNICODE_STRING,
    PDRIVER_OBJECT, PDEVICE_OBJECT, INTERFACE_TYPE, ULONG, ULONG, PCM_RESOURCE_LIST *);
static SM_ASSIGN SmAssign;
static MSGIRQP_BUS_AT SmGet, SmSet;

static NTSTATUS SmConfig(SM_EXT *x, BOOLEAN Read, ULONG Offset, PVOID Buffer, ULONG Length)
{
    ULONG done;

    if (SmGet == NULL || SmSet == NULL) {
        if (MSGIRQP_PROCESSORS() != 1 || Offset > 256 || Length > 256 - Offset)
            return STATUS_UNSUCCESSFUL;
        if (Read) {
            SmPortRead(x->Bus, x->Dev, x->Func, Offset, Buffer, Length);
        } else {
            for (done = 0; done < Length; done++)
                (VOID)SmPortByte(x->Bus, x->Dev, x->Func, Offset + done, FALSE, ((PUCHAR)Buffer)[done]);
        }
        return STATUS_SUCCESS;
    }
    if (Read)
        done = SmGet(PCIConfiguration, x->Bus, x->Slot, Buffer, Offset, Length);
    else
        done = SmSet(PCIConfiguration, x->Bus, x->Slot, Buffer, Offset, Length);
    return done == Length ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}
#endif

static int SmReadOwn(void *Context, unsigned long Offset, void *Buffer, unsigned long Length)
{
    return NT_SUCCESS(SmConfig((SM_EXT *)Context, TRUE, Offset, Buffer, Length));
}

#if !defined(MSGSMPL_CLASSIC_NT)
/* The interface asked of the lower drivers: in a start's own dispatch
   context, the one place where the driver sends a PnP request of its own
   and waits for it. Under Config. */
static NTSTATUS SmIfGet(SM_EXT *x)
{
    KEVENT ev;
    IO_STATUS_BLOCK io;
    PIRP irp;
    PIO_STACK_LOCATION sp;
    NTSTATUS st;

    RtlZeroMemory(&x->If, sizeof(x->If));
    if (!SmOutEnter(x))
        return STATUS_DELETE_PENDING;
    irp = MsgIrqpAllocatePnpIrp(x->Lower, IRP_MN_QUERY_INTERFACE, &ev);
    if (irp == NULL) {
        SmOutLeave(x);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    sp = IoGetNextIrpStackLocation(irp);
    sp->Parameters.QueryInterface.InterfaceType = &SmBusInterface;
    sp->Parameters.QueryInterface.Size = sizeof(x->If);
    sp->Parameters.QueryInterface.Version = 1;
    sp->Parameters.QueryInterface.Interface = (PINTERFACE)&x->If;
    sp->Parameters.QueryInterface.InterfaceSpecificData = NULL;
    st = IoCallDriver(x->Lower, irp);
    SmOutLeave(x);
    MsgIrqpFinishPnpIrp(irp, st, &ev, &io);
    if (!NT_SUCCESS(io.Status))
        return io.Status;
    x->IfHeld = TRUE;                           /* the bus driver referenced it for us */
    if (x->If.GetBusData == NULL || x->If.SetBusData == NULL)
        return STATUS_NOT_SUPPORTED;            /* the caller gives it back */
    return STATUS_SUCCESS;
}
#endif

/* ---- The interrupt routine ---------------------------------------------- */

static BOOLEAN SmTake(SM_EXT *x)
{
    ULONGLONG now = SmTsc();
    ULONG token;
    BOOLEAN own;

    if (!x->Open || !SmHwEnter(x))
        return FALSE;                           /* not a register is read */
    own = MsgBeAck(&x->Be);
    SmHwLeave(x);
    MSGIRQP_COUNT(x->Entries);
    if (!own) {
        MSGIRQP_COUNT(x->Empty);                /* a shared line: another device's */
        SM_TRACE("isr-empty", x->Token, x->Be.Last);
        return FALSE;
    }
    MSGIRQP_COUNT(x->Owned);
    token = x->Token;
    if (token == 0) {
        MSGIRQP_COUNT(x->Late);
    } else if (token == x->Seen) {
        MSGIRQP_COUNT(x->Duplicates);
    } else {
        if ((SmOn9x ? 0 : MSGIRQP_KE_CPU()) != x->RunProcessor)
            MSGIRQP_COUNT(x->Other);            /* its time is another processor's counter */
        x->SeenTsc = now;
        x->Seen = token;
    }
    return TRUE;
}

static BOOLEAN __stdcall SmMessageIsr(PKINTERRUPT Interrupt, PVOID Context, ULONG MessageID)
{
    UNREFERENCED_PARAMETER(Interrupt);
    UNREFERENCED_PARAMETER(MessageID);
    return SmTake((SM_EXT *)Context);
}

static BOOLEAN NTAPI SmLineIsr(PKINTERRUPT Interrupt, PVOID Context)
{
    UNREFERENCED_PARAMETER(Interrupt);
    return SmTake((SM_EXT *)Context);
}

static BOOLEAN NTAPI SmOpenGate(PVOID Context)
{
    ((SM_EXT *)Context)->Open = TRUE;
    return TRUE;
}

static BOOLEAN NTAPI SmShutGate(PVOID Context)
{
    ((SM_EXT *)Context)->Open = FALSE;
    return TRUE;
}

/* ---- The clock ----------------------------------------------------------- */

static USHORT SmPitLatch(VOID)
{
    UCHAR lo, hi;

    WRITE_PORT_UCHAR((PUCHAR)0x43, 0x80);       /* latch channel 2 */
    lo = READ_PORT_UCHAR((PUCHAR)0x42);
    hi = READ_PORT_UCHAR((PUCHAR)0x42);
    return (USHORT)(lo | (hi << 8));
}

/* The time-stamp counter's advance over some 20 ms of PIT channel 2
   (1193182 Hz), at DISPATCH_LEVEL so that the thread is not switched
   away while the one-shot count runs (it lasts 54.9 ms). One calibration
   at a time in the whole driver: the channel and its gate are one for
   the machine. Only a run takes the lock and never nests it. Use a
   synchronization event because NT 3.1 enforces mutex levels. The
   legacy driver has one device and one run, and no lock. */
static VOID SmCalibrate(ULONG *Ticks, ULONG *TscLow, ULONG *TscHigh)
{
    KIRQL irql;
    UCHAR gate;
    USHORT c0, c1;
    ULONGLONG t0, t1;
    ULONG n;

#if !defined(MSGSMPL_CLASSIC_NT)
    KeWaitForSingleObject(&SmPit, Executive, KernelMode, FALSE, NULL);
#endif
    KeRaiseIrql(DISPATCH_LEVEL, &irql);
    gate = READ_PORT_UCHAR((PUCHAR)0x61);
    WRITE_PORT_UCHAR((PUCHAR)0x61, (UCHAR)((gate & 0xFC) | 1));     /* gate on, speaker off */
    WRITE_PORT_UCHAR((PUCHAR)0x43, 0xB0);       /* channel 2, low then high byte, mode 0 */
    WRITE_PORT_UCHAR((PUCHAR)0x42, 0xFF);
    WRITE_PORT_UCHAR((PUCHAR)0x42, 0xFF);
    KeStallExecutionProcessor(50);              /* the count is loaded on the next clock */
    c0 = SmPitLatch();
    t0 = SmTsc();
    for (n = 0; n < 400; n++)
        KeStallExecutionProcessor(50);
    c1 = SmPitLatch();
    t1 = SmTsc();
    WRITE_PORT_UCHAR((PUCHAR)0x61, gate);
    KeLowerIrql(irql);
#if !defined(MSGSMPL_CLASSIC_NT)
    KeSetEvent(&SmPit, IO_NO_INCREMENT, FALSE);
#endif
    t1 -= t0;
    *Ticks = (USHORT)(c0 - c1);
    *TscLow = (ULONG)t1;
    *TscHigh = (ULONG)(t1 >> 32);
}

/* ---- A run (R7) ------------------------------------------------------------- */

static BOOLEAN SmMayFallBack(ULONG st)
{
    switch (st) {
    case MSGIRQ_STATUS_VERSION:
    case MSGIRQ_STATUS_INVALID_PARAMETER:
    case MSGIRQ_STATUS_NOT_INITIALIZED:
    case MSGIRQ_STATUS_HAL_UNSUPPORTED:
    case MSGIRQ_STATUS_NO_MSI_CAP:
    case MSGIRQ_STATUS_UNSUPPORTED:
    case MSGIRQ_STATUS_NO_VECTORS:
    case MSGIRQ_STATUS_NO_MEMORY:
    case MSGIRQ_STATUS_NO_INPUTS:
    case MSGIRQ_STATUS_NO_THREAD:       /* before any device access (record 01, section 11.6) */
        return TRUE;
    default:
        return FALSE;
    }
}

/* The legacy driver gives no device object and no configuration routine:
   the legacy build reaches configuration space through the HAL with the
   bus and the slot (design record 01, section 9.1). */
static VOID SmParams(SM_EXT *x, MSGIRQ_CONNECT_PARAMS *p)
{
    RtlZeroMemory(p, sizeof(*p));
    p->Version = MSGIRQ_CONNECT_MESSAGE_BASED;
#if defined(MSGSMPL_CLASSIC_NT)
    p->MessageBased.PhysicalDeviceObject = NULL;
#else
    p->MessageBased.PhysicalDeviceObject = x->Pdo;
#endif
    p->MessageBased.Bus = x->Bus;
    p->MessageBased.Dev = x->Dev;
    p->MessageBased.Func = x->Func;
#if !defined(MSGSMPL_CLASSIC_NT)
    p->MessageBased.ConfigAccess = &x->Access;      /* configuration access owned by the sample */
#endif
    p->MessageBased.MessageType = MSGIRQ_MESSAGE_ANY;
    p->MessageBased.MessagesWanted = 1;
    p->MessageBased.MessageServiceRoutine = SmMessageIsr;     /* no SpinLock of the driver's own */
    p->MessageBased.ServiceContext = x;
}

/* The device's own engines at rest before a run connects: up to a second,
   FALSE when they are not, or when the run is asked to end meanwhile. */
static BOOLEAN SmRestForRun(SM_EXT *x)
{
    ULONG n;

    for (n = 0; n < 100; n++) {
        if (SmHwRest(x))
            return TRUE;
        if (SmPause(x, MSGRULE_POLL_MS))
            return FALSE;
    }
    return FALSE;
}

#if !defined(MSGSMPL_CLASSIC_NT)
/* ---- The keep-connection mode (design record 02, section 6.2) ------------------ */

static NTSTATUS NTAPI SmPowerDone(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Context);
static VOID SmPowerGone(SM_EXT *x, PIRP Irp);

/* The function's MSI capability (Message Control, the address's low 32
   bits, the data) and, with Command, its command register, as read now.
   Control is MSGSMPL_NOT_READ when the capability was not found or a read
   failed; Command when its read failed. */
static VOID SmReadMsi(SM_EXT *x, ULONG *Control, ULONG *Address, ULONG *Data, ULONG *Command)
{
    ULONG offset, control, address = 0;
    USHORT data = 0, cmd = 0;

    *Control = MSGSMPL_NOT_READ;
    *Address = *Data = 0;
    if (Command != NULL)
        *Command = NT_SUCCESS(SmConfig(x, TRUE, 4, &cmd, 2)) ? cmd : MSGSMPL_NOT_READ;
    if (MsgRuleCapFind(SmReadOwn, x, MSGRULE_CAP_MSI, &offset, &control) != MSGRULE_CAP_FOUND)
        return;
    if (!NT_SUCCESS(SmConfig(x, TRUE, offset + 4, &address, 4)) ||
        !NT_SUCCESS(SmConfig(x, TRUE, offset + ((control & 0x0080) ? 0x0C : 0x08), &data, 2)))
        return;
    *Control = control;
    *Address = address;
    *Data = data;
}

/* The D0 IRP held for the run's re-arm, completed by the run: D0
   reported (unless a removal was published meanwhile), the next power IRP
   let go, the IRP completed and its hold on the remove lock released. */
static VOID SmWakeComplete(SM_EXT *x, PIRP Irp)
{
    KIRQL irql;
    BOOLEAN d0;

    KeAcquireSpinLock(&x->State, &irql);
    d0 = (BOOLEAN)(x->HwD0 && !x->Gone);
    KeReleaseSpinLock(&x->State, irql);
    if (d0)
        PoSetPowerState(x->Self, DevicePowerState, IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.State);
    PoStartNextPowerIrp(Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    IoReleaseRemoveLock(&x->RemoveLock, Irp);
}

/* Between two trials of a run asked to keep its connection, the device's
   power request seen (its Dx IRP held by W1): the causes masked, the IRP
   passed down by the run itself with the connection kept, the wait for
   D0, the function's state read as the wake left it, MsgIrqReArm (once
   more if it fails), Info and the function read back, the causes
   unmasked, the D0 IRP completed. TRUE: re-armed, the trials go on.
   FALSE: the run ends; its reason is set (the run's own, or "power" for a
   device that did not come back to D0, or "re-arm"). */
static BOOLEAN SmKeepAcross(SM_EXT *x, const MSGSMPL_PING_IN *in, PMSGIRQ_MESSAGE_INFO info,
                            MSGSMPL_PING_OUT *o)
{
    PVOID wait[2];
    PLIST_ENTRY e;
    PIRP dx = NULL, wake;
    KIRQL irql;
    ULONG st;
    BOOLEAN first = (BOOLEAN)(o->Sleeps == 0);

    if (!(in->Flags & MSGSMPL_PING_KEEP) || info == NULL || o->Path != MSGSMPL_PATH_MSI ||
        SmReason(x) != MSGSMPL_END_POWER)
        return FALSE;
    /* quiet before the device leaves D0; the connection stays */
    if (!SmHwMask(x))
        return FALSE;                           /* ends as in the drop mode */
    /* W1, by the run: the held IRP taken in one step, the connection marked
       kept, the run's reason cleared so that a later request is seen */
    /* only in the started state: a stop or removal query that has closed
       admission meanwhile waits behind the run, and its request to end
       must not be cleared here; the run then ends in D0, as in the drop
       mode, and the Dx IRP stays held for the thread */
    KeAcquireSpinLock(&x->State, &irql);
    if (!x->Gone && !x->Quit && x->Pnp == SM_STARTED && x->EndReason == MSGSMPL_END_POWER &&
        !IsListEmpty(&x->DxList)) {
        e = RemoveHeadList(&x->DxList);
        dx = CONTAINING_RECORD(e, IRP, Tail.Overlay.ListEntry);
        x->HwD0 = FALSE;
        InterlockedExchange((PLONG)&x->Asleep, 1);      /* no register access from here */
        if (IsListEmpty(&x->DxList))
            x->Pending = FALSE;
        x->Kept = TRUE;
        x->WakeIrp = NULL;
        KeClearEvent(&x->Woken);
        x->EndReason = MSGSMPL_END_COMPLETE;
        KeClearEvent(&x->End);
        KeClearEvent(&x->Behind);
    }
    KeReleaseSpinLock(&x->State, irql);
    if (dx == NULL)
        return FALSE;
    if (first) {
        o->SentAtSleep = o->Sent;
        o->DeliveredAtSleep = o->Delivered;
    }
    SM_TRACE("keep-dx", o->Sent, o->Sleeps);
    SmHwDrain(x);                               /* the interrupt routine's last section is over */
    if (!SmOutEnter(x)) {                       /* the remove is on its way down: Lp */
        KeAcquireSpinLock(&x->State, &irql);
        x->Kept = FALSE;
        KeReleaseSpinLock(&x->State, irql);
        SmPowerGone(x, dx);
        return FALSE;
    }
    PoSetPowerState(x->Self, DevicePowerState, IoGetCurrentIrpStackLocation(dx)->Parameters.Power.State);
    IoCopyCurrentIrpStackLocationToNext(dx);
    IoSetCompletionRoutine(dx, SmPowerDone, x, TRUE, TRUE, TRUE);
    (VOID)PoCallDriver(x->Lower, dx);
    SmOutLeave(x);

    /* until the D0 IRP has come back up, or a system request waits behind
       the run: a removal, a stop without its query, a start on the
       started device or another Dx IRP (a stop or removal query is
       refused while the connection is kept asleep: SmClose). A cancel
       does not end the wait: the connection ends in D0. When the wait
       ends with no D0 IRP the function is still asleep, the sections
       stay shut, and the run's end touches no register: the connection
       is then ended without the mask's proof, by the removal's rules or
       by a quarantine (SmEndMsi) */
    wait[0] = &x->Woken;
    wait[1] = &x->Behind;
    (VOID)KeWaitForMultipleObjects(2, wait, WaitAny, Executive, KernelMode, FALSE, NULL, NULL);
    KeAcquireSpinLock(&x->State, &irql);
    x->Kept = FALSE;
    wake = x->WakeIrp;
    x->WakeIrp = NULL;
    KeReleaseSpinLock(&x->State, irql);
    SM_TRACE("keep-wake", wake != NULL, SmReason(x));
    if (wake == NULL) {
        SmAskEnd(x, MSGSMPL_END_POWER);         /* not back in D0 (a removal's reason, first, stays) */
        return FALSE;
    }
    if (SmIsGone(x)) {
        SmWakeComplete(x, wake);
        return FALSE;
    }

    /* in D0 again, the causes still masked */
    if (first)
        SmReadMsi(x, &o->WakeControl, &o->WakeAddress, &o->WakeData, &o->WakeCommand);
    st = MsgIrqReArm(info);
    if (st != MSGIRQ_STATUS_OK)
        st = MsgIrqReArm(info);
    o->ReArmStatus = st;
    o->Sleeps++;
    o->VectorAfter = info->MessageInfo[0].Vector;
    o->AddressAfter = info->MessageInfo[0].MessageAddress;
    o->DataAfter = info->MessageInfo[0].MessageData;
    SmReadMsi(x, &o->ArmedControl, &o->ArmedAddress, &o->ArmedData, NULL);
    SM_TRACE("rearm", st, o->ArmedControl);
    if (st == MSGIRQ_STATUS_OK)
        SmHwUnmask(x);
    SmWakeComplete(x, wake);                    /* the D0 IRP completes only now */
    if (st != MSGIRQ_STATUS_OK) {
        SmAskEnd(x, MSGSMPL_END_REARM);
        return FALSE;
    }
    return TRUE;
}

#endif

/* The triggers, one outstanding at a time; the thread is bound to the
   target processor. Ends at the first loss, after its quiet window; when
   the run is asked to end or reaches its deadline, before the next
   trigger or in the middle of a wait (that trial is then neither
   delivered nor lost); and when the hardware section refuses a trigger.
   In the keep mode a power request does not end the run: the trial in
   flight is waited for, and between trials SmKeepAcross keeps the
   connection across the sleep. */
static VOID SmTrials(SM_EXT *x, const MSGSMPL_PING_IN *in, PMSGIRQ_MESSAGE_INFO info,
                     MSGSMPL_PING_OUT *o)
{
    ULONGLONG t0, d, sum = 0, start, now;
    ULONGLONG limit = MsgRuleMs(in->TimeoutMs);
    ULONG token, spin;
    BOOLEAN asked;

    UNREFERENCED_PARAMETER(info);           /* but in the keep mode */
    o->MinTsc = 0xFFFFFFFFUL;
    for (token = 1; token <= in->Count; token++) {
        if (SmPause(x, 0) && !SmKeepAcross(x, in, info, o))
            break;
        x->Token = token;
        start = SmNow();
        t0 = SmTsc();
        if (!SmHwTrigger(x))
            break;
        o->Sent++;
        for (spin = 0; spin < 2000 && x->Seen != token; spin++)
            KeStallExecutionProcessor(1);
        asked = FALSE;
        while (x->Seen != token && !asked) {
            now = SmNow();
            if (MsgRuleExpired(start, now, limit))
                break;
            asked = SmPause(x, MsgRuleWaitMs(MsgRuleLeft(start, now, limit)));
            if (asked && (in->Flags & MSGSMPL_PING_KEEP) && SmReason(x) == MSGSMPL_END_POWER) {
                asked = FALSE;                  /* the keep mode: the trial is waited for */
                SmSleep(1);
            }
        }
        if (x->Seen != token) {
            x->Token = 0;                       /* the device's cause from here on is late */
            if (asked)
                break;
            o->Lost++;
            (VOID)SmHwMask(x);
            (VOID)SmPause(x, in->TimeoutMs);    /* the quiet window after a loss */
            break;
        }
        o->Delivered++;
        d = x->SeenTsc - t0;
        if (d > 0xFFFFFFFFUL)
            d = 0xFFFFFFFFUL;
        if ((ULONG)d < o->MinTsc)
            o->MinTsc = (ULONG)d;
        if ((ULONG)d > o->MaxTsc)
            o->MaxTsc = (ULONG)d;
        sum += d;
    }
    x->Token = 0;
    o->SumTscLow = (ULONG)sum;
    o->SumTscHigh = (ULONG)(sum >> 32);
}

#if !defined(MSGSMPL_CLASSIC_NT)
/* The removal end's condition for its one register access outside a
   section (design record 02, section 5.1, "Where the connection ends",
   step 2): the function answered three complete reads, 10 ms apart, each
   with the ID the start recorded; its memory decoding is on; the mapping
   is there; the hardware power is D0 (a Dx IRP held behind the run does
   not change it: this thread passes it down only after the run). Then
   the causes are masked and read back. TRUE: quiet. */
static BOOLEAN SmMaskAtRemoval(SM_EXT *x)
{
    ULONG id, n;
    USHORT cmd;
    KIRQL irql;
    BOOLEAN d0;

    KeAcquireSpinLock(&x->State, &irql);
    d0 = x->HwD0;
    KeReleaseSpinLock(&x->State, irql);
    if (!d0)
        return FALSE;

    for (n = 0; n < 3; n++) {
        if (n > 0)
            SmSleep(10);
        id = 0;
        if (!NT_SUCCESS(SmConfig(x, TRUE, 0, &id, 4)) || id != x->Id)
            return FALSE;
    }
    if (!NT_SUCCESS(SmConfig(x, TRUE, 4, &cmd, 2)) || !(cmd & 2) || !x->Mapped)
        return FALSE;
    MsgBeMask(&x->Be);                          /* the gate is shut: this thread alone */
    return MsgBeQuiet(&x->Be);
}

#endif

/* The end of a run's msi4nt connection, in the three steps of design
   record 02, section 5.1. The gate is shut and the thread unbound. This
   is the connection's final teardown whatever ended the run. */
static VOID SmEndMsi(SM_EXT *x, PMSGIRQ_MESSAGE_INFO info, MSGSMPL_PING_OUT *o)
{
    ULONG st = MSGIRQ_STATUS_CONFIG_ACCESS;
    USHORT cmd = 0;

    if (SmHwMask(x)) {                          /* 1: quiet, and no removal reported */
        st = MsgIrqDisconnect(info, 0);
        if (st == MSGIRQ_STATUS_CONFIG_ACCESS)
            st = MsgIrqDisconnect(info, 0);
    }
    if (st != MSGIRQ_STATUS_OK && SmIsGone(x)) {        /* 2: a removal Windows reported */
        if (SmMaskAtRemoval(x))
            st = MsgIrqDisconnect(info, MSGIRQ_DISCONNECT_ABSENT_OK);
        else
            st = MsgIrqDisconnect(info, MSGIRQ_DISCONNECT_ABSENT_ONLY);     /* reads only */
    }
    o->DisconnectStatus = st;
    if (st != MSGIRQ_STATUS_OK) {               /* 3: not proven off: the vector is held */
        if (NT_SUCCESS(SmConfig(x, TRUE, 4, &cmd, 2))) {
            cmd &= (USHORT)~4;
            (VOID)SmConfig(x, FALSE, 4, &cmd, 2);
        }
        (VOID)MsgIrqDisconnect(info, MSGIRQ_DISCONNECT_QUARANTINE);
        SmStayLoaded(TRUE);                     /* and no further run in this boot */
        o->Quarantined = 1;
    }
}

/* Interrupt Disable before the fallback connects the line: msi4nt leaves
   the bit set after a disconnect (docs/using/api.md, "Rules for
   clients"), and an earlier run may have connected, so a client that goes
   back to INTx clears it itself, with its causes masked. The result is
   what was read back: 0 clear, 1 still set, 2 not known. */
static ULONG SmLineEnable(SM_EXT *x)
{
    USHORT cmd = 0;

    if (!NT_SUCCESS(SmConfig(x, TRUE, 4, &cmd, 2)))
        return 2;
    if (!(cmd & 0x0400))
        return 0;
    cmd &= (USHORT)~0x0400;
    if (!NT_SUCCESS(SmConfig(x, FALSE, 4, &cmd, 2)))
        return 2;
    cmd = 0;
    if (!NT_SUCCESS(SmConfig(x, TRUE, 4, &cmd, 2)))
        return 2;
    return (cmd & 0x0400) ? 1 : 0;
}

/* One run, in the worker (the device's thread: PASSIVE_LEVEL, the system
   process). In the legacy driver the worker is the driver's one run
   thread, made in DriverEntry; it binds itself for a run's trials and
   is eligible on every processor again after them. */
static ULONG SmClaim(SM_EXT *x, const MSGIRQ_CONNECT_PARAMS *p,
                     const MSGSMPL_PING_REQUEST *Request)
{
    ULONG status;

#if defined(MSGSMPL_CLASSIC_NT)
    MSGIRQ_ISA_PARAMS options;
    ULONG n;

    RtlZeroMemory(&options, sizeof(options));
    options.Size = sizeof(options);
    options.DriverObject = SmDriver;
    if (Request->CandidateCount != 0)
        options.Flags = MSGIRQ_ISA_FLAG_OVERRIDE;
    options.CandidateCount = Request->CandidateCount;
    for (n = 0; n < Request->CandidateCount; n++)
        options.Candidates[n] = Request->Candidates[n];
    status = MsgIrqIsaClaim(p, &options, NULL);
    UNREFERENCED_PARAMETER(x);
#else
    UNREFERENCED_PARAMETER(p);
    status = MSGSMPL_STATUS_LEFT;
    (VOID)SmArbCall(x, FALSE, Request, &status);
#endif
    return status;
}

static VOID SmPing(SM_EXT *x, const MSGSMPL_PING_REQUEST *request, MSGSMPL_PING_OUT *o)
{
    const MSGSMPL_PING_IN *in = &request->In;
    MSGIRQ_CONNECT_PARAMS p;
    PMSGIRQ_MESSAGE_INFO info = NULL, second;
    PKINTERRUPT intx = NULL, object = NULL;
    KAFFINITY affinity = 0, bit;
    BOOLEAN claimed = FALSE, connect;
    BOOLEAN bound = FALSE;
    ULONG st = MSGSMPL_STATUS_NOT_CALLED, entries, owned, control[2], offset;
    USHORT cmd;
    NTSTATUS nt;

    RtlZeroMemory(o, sizeof(*o));
    o->Size = sizeof(*o);
    o->ClaimStatus = o->ConnectStatus = MSGSMPL_STATUS_NOT_CALLED;
    o->DisconnectStatus = o->ReleaseStatus = MSGSMPL_STATUS_NOT_CALLED;
    o->SecondStatus = MSGSMPL_STATUS_NOT_CALLED;
#if !defined(MSGSMPL_CLASSIC_NT)
    o->Keep = (in->Flags & MSGSMPL_PING_KEEP) ? 1 : 0;
    o->ReArmStatus = MSGSMPL_STATUS_NOT_CALLED;
    o->WakeControl = o->WakeCommand = o->ArmedControl = MSGSMPL_NOT_READ;
#else
    x->EndReason = MSGSMPL_END_COMPLETE;
#endif
    o->EnableAfter = MSGRULE_ENABLE_UNKNOWN;
    o->MsiWalk = o->MsixWalk = MSGRULE_CAP_READ_FAILED;
    o->BusMaster = o->IntxDisable = 2;
    x->Open = FALSE;
    x->RunProcessor = SM_NO_PROCESSOR;
    x->Seen = 0;
    x->Token = 0;
    x->Other = 0;
    x->Late = 0;
    x->Duplicates = 0;
    x->Empty = 0;
    x->Owned = 0;
    x->Entries = 0;

    /* the device at rest and quiet while the connection is made */
    connect = SmRestForRun(x);
    if (!connect && !SmPause(x, 0))
        SmAskEnd(x, MSGSMPL_END_NOT_IDLE);
    if (connect && !SmMayBegin(x))
        connect = FALSE;                        /* asked to end: nothing is begun */

    if (connect) {
        SmParams(x, &p);
        p.MessageBased.MessagesWanted = in->Wanted;
        if (x->LineValid)
            p.MessageBased.LineInterrupt = x->Line;
        if (in->Source == MSGSMPL_SOURCE_OWN)
            p.MessageBased.Flags = MSGIRQ_CONNECT_FLAG_PIN_PRIVATE;
        else if (in->Source == MSGSMPL_SOURCE_ISA)
            p.MessageBased.Flags = MSGIRQ_CONNECT_FLAG_ISA_LINE;
        if (in->Flags & MSGSMPL_PING_NO_ISA)
            p.MessageBased.Flags |= MSGIRQ_CONNECT_FLAG_NO_ISA;

        if (request->CandidateCount != 0 && MsgIrqGetMode() == MSGIRQ_MODE_FAKE_IRQ) {
            st = SmClaim(x, &p, request);
            o->ClaimStatus = st;
            claimed = (BOOLEAN)(st == MSGIRQ_STATUS_OK);
        }
        if ((request->CandidateCount == 0 || claimed || MsgIrqGetMode() != MSGIRQ_MODE_FAKE_IRQ) &&
            SmMayBegin(x)) {
#if !defined(MSGSMPL_CLASSIC_NT)
            if (!claimed && MsgIrqGetMode() == MSGIRQ_MODE_FAKE_IRQ &&
                !(in->Flags & MSGSMPL_PING_NO_ISA)) {
                /* Arbitration may wait behind PnP. Try the own line here;
                   make and withdraw the fallback claim on SmArbMain,
                   which a PnP request never waits for. */
                if (in->Source == MSGSMPL_SOURCE_ISA) {
                    st = MSGIRQ_STATUS_NO_VECTORS;
                } else {
                    p.MessageBased.Flags |= MSGIRQ_CONNECT_FLAG_NO_ISA;
                    st = MsgIrqConnect(&p, &info);
                    o->ConnectStatus = st;
                }
                if (info == NULL && MsgIrqpTryIsa(0, st) && SmMayBegin(x)) {
                    st = SmClaim(x, &p, request);
                    o->ClaimStatus = st;
                    claimed = (BOOLEAN)(st == MSGIRQ_STATUS_OK);
                    if (claimed && SmMayBegin(x)) {
                        p.MessageBased.Flags = MSGIRQ_CONNECT_FLAG_ISA_LINE;
                        st = MsgIrqConnect(&p, &info);
                        o->ConnectStatus = st;
                    }
                }
            } else
#endif
            {
                st = MsgIrqConnect(&p, &info);
                o->ConnectStatus = st;
#if defined(MSGSMPL_CLASSIC_NT)
                if (!claimed && st == MSGIRQ_STATUS_CLAIM_KEPT)
                    o->ClaimStatus = st;
#endif
            }
            if (st != MSGIRQ_STATUS_OK && info != NULL) {   /* CONFIG_ACCESS: still to be ended */
                SmEndMsi(x, info, o);
                info = NULL;
            }
        }
    }

    if (info != NULL) {
        MSGIRQP_CONN *connection;

        /* The sample compiles the implementation in this file. Read the
           selected IRQ from the live connection without extending ISA_STATE. */
        MsgIrqpLock();
        connection = MsgIrqpFind(info);
        if (connection != NULL && connection->Isa != NULL) {
            o->ClaimIrq = connection->Isa->Irq;
            o->ClaimStatus = MSGIRQ_STATUS_OK;
        }
        MsgIrqpUnlock();
        o->Path = MSGSMPL_PATH_MSI;
        o->Granted = info->MessageCount;
        o->Vector = info->MessageInfo[0].Vector;
        o->Irql = info->MessageInfo[0].Irql;
        o->Address = info->MessageInfo[0].MessageAddress;
        o->Data = info->MessageInfo[0].MessageData;
        affinity = info->MessageInfo[0].Affinity;
        object = info->MessageInfo[0].InterruptObject;
        if ((in->Flags & MSGSMPL_PING_SECOND) && SmMayBegin(x)) {
            /* msgsoak's check of one connection per function (design record
               02, section 6): the same function connected again while this
               connection lives, the causes still masked. IN_USE is the one
               right answer, and nothing is changed by it. A connection it
               made all the same is ended at once, and the run fails. */
            second = NULL;
            o->SecondStatus = MsgIrqConnect(&p, &second);
            if (second != NULL) {
                if (MsgIrqDisconnect(second, 0) != MSGIRQ_STATUS_OK) {
                    (VOID)MsgIrqDisconnect(second, MSGIRQ_DISCONNECT_QUARANTINE);
                    SmStayLoaded(TRUE);
                    o->Quarantined = 1;
                }
            }
        }
    } else if (connect && SmMayFallBack(st) && x->LineValid && !(in->Flags & MSGSMPL_PING_NO_FALLBACK) &&
               SmMayBegin(x)) {
        /* MSI is off and msi4nt has written nothing: the device's own line */
        o->IntxDisable = SmLineEnable(x);
        if (o->IntxDisable != 0) {
            o->FallbackNtStatus = (ULONG)STATUS_IO_DEVICE_ERROR;    /* no INTx could arrive */
        } else {
            nt = IoConnectInterrupt(&intx, SmLineIsr, x, NULL, x->Line.Vector, x->Line.Irql,
                                    x->Line.Irql, x->Line.Mode,
                                    (BOOLEAN)(x->Line.ShareDisposition == CmResourceShareShared),
                                    x->Line.Affinity, FALSE);
            o->FallbackNtStatus = (ULONG)nt;
            if (NT_SUCCESS(nt)) {
                o->Path = MSGSMPL_PATH_INTX;
                o->Vector = x->Line.Vector;
                o->Irql = x->Line.Irql;
                affinity = x->Line.Affinity;
                object = intx;
            }
        }
    }

    if (o->Path != MSGSMPL_PATH_NONE) {
        o->Affinity = (ULONG)affinity;
        affinity &= SmActive();
        for (bit = 1; bit != 0 && !(affinity & bit); bit <<= 1)
            o->Processor++;
#if defined(MSGSMPL_CLASSIC_NT)
        /* as the legacy build binds its own thread (design record 01, section 7.5) */
        if (bit != 0 && (MSGIRQP_PROCESSORS() == 1 ||
            NT_SUCCESS(NtSetInformationThread(NtCurrentThread(), ThreadAffinityMask, &bit, sizeof(bit))))) {
            x->RunProcessor = o->Processor;     /* the trigger and the routine on one processor */
            bound = TRUE;
        }
#else
        if (bit != 0) {
            KeSetSystemAffinityThread(bit);     /* the trigger and the routine on one processor */
            x->RunProcessor = o->Processor;
            bound = TRUE;
        }
#endif
        /* read whatever the run's reason: a device power request that came
           before the first trial is held until the run hands it on, so the
           function is still in D0 here (design record 02, section 6.4: a
           sleep before the first trial left Bus Master unread, and the run
           kept and passed was judged FAIL) */
        if (!SmIsGone(x) && NT_SUCCESS(SmConfig(x, TRUE, 4, &cmd, 2)))
            o->BusMaster = (cmd & 4) ? 1 : 0;
        SmCalibrate(&o->CalTicks[0], &o->CalTscLow[0], &o->CalTscHigh[0]);
        (VOID)KeSynchronizeExecution(object, SmOpenGate, x);
        SmHwUnmask(x);
        SM_TRACE("trials", o->Path, o->Processor);
        SmTrials(x, in, info, o);
        SM_TRACE("trials-end", o->Sent, x->EndReason);
        (VOID)SmHwMask(x);
        /* the window before the disconnect: masked, nothing of the device's
           own may arrive now; what a shared line brings is only counted */
        entries = x->Entries;
        owned = x->Owned;
        (VOID)SmPause(x, 100);
        o->QuietEntries = x->Entries - entries;
        o->QuietOwned = x->Owned - owned;
        (VOID)KeSynchronizeExecution(object, SmShutGate, x);
        o->End = SmReason(x);
        if (o->End == MSGSMPL_END_COMPLETE)
            SmCalibrate(&o->CalTicks[1], &o->CalTscLow[1], &o->CalTscHigh[1]);
#if !defined(MSGSMPL_CLASSIC_NT)
        if (bound)
            KeSetSystemAffinityThread(KeQueryActiveProcessors());   /* eligible on all active processors
                                                   again (not a revert: the thread is the
                                                   driver's own, with no other affinity) */
#else
        if (bound) {                            /* the same, as the thread was bound: it serves
                                                   the next run too */
            bit = SmActive();
            if (MSGIRQP_PROCESSORS() > 1)
                (VOID)NtSetInformationThread(NtCurrentThread(), ThreadAffinityMask, &bit, sizeof(bit));
        }
#endif
        o->Entries = x->Entries;
        o->Owned = x->Owned;
        o->Late = x->Late;
        o->OtherProcessor = x->Other;
        if (o->Path == MSGSMPL_PATH_MSI && !MsgBeRepeats(x->Be.Kind)) {
            o->Duplicates = x->Duplicates + x->Empty;   /* its vector is its own, and the
                                                   device sends one message for a trigger */
        } else {
            o->Duplicates = x->Duplicates;
            o->Empty = x->Empty;                /* on the MSI path: not told apart from a second
                                                   entry for one message; the run is qualified */
        }
        o->TimeValid = (bound && x->Other == 0 && o->End == MSGSMPL_END_COMPLETE) ? 1 : 0;
    } else {
        o->End = SmReason(x);
    }

    /* the connection ends here, and nowhere else */
    if (info != NULL)
        SmEndMsi(x, info, o);
    if (intx != NULL) {
        if (!SmHwMask(x) && SmIsGone(x))
            (VOID)SmMaskAtRemoval(x);
        IoDisconnectInterrupt(intx);
    }
    SM_TRACE("disconnected", o->DisconnectStatus, o->Path);
    if (claimed) {
#if defined(MSGSMPL_CLASSIC_NT)
        st = MsgIrqIsaRelease(&p);
#else
        /* A request behind the run leaves the withdrawal to SmArbMain. */
        st = MSGSMPL_STATUS_LEFT;
        (VOID)SmArbCall(x, TRUE, NULL, &st);
#endif
        o->ReleaseStatus = st;
    }
#if defined(MSGSMPL_CLASSIC_NT)
    else if (o->ClaimIrq != 0 && o->DisconnectStatus == MSGIRQ_STATUS_OK && !o->Quarantined) {
        /* A completed disconnect withdraws the library's automatic claim. */
        MsgIrqpLock();
        o->ReleaseStatus = MsgIrqpIsaFind(x->Bus, x->Dev, x->Func) == NULL
                               ? MSGIRQ_STATUS_OK : MSGIRQ_STATUS_CLAIM_KEPT;
        MsgIrqpUnlock();
    }
#endif

    /* what the function says after it: a walk that did not end says nothing */
    control[0] = control[1] = 0;
    if (!SmIsGone(x)) {                         /* after a removal nothing more is read */
        o->MsiWalk = MsgRuleCapFind(SmReadOwn, x, MSGRULE_CAP_MSI, &offset, &control[0]);
        o->MsixWalk = MsgRuleCapFind(SmReadOwn, x, MSGRULE_CAP_MSIX, &offset, &control[1]);
    }
    o->EnableAfter = MsgRuleEnable(o->MsiWalk, control[0], o->MsixWalk, control[1]);
    o->Repeats = MsgBeRepeats(x->Be.Kind) ? 1 : 0;
    o->Pass = MsgRuleVerdict(o, in->Count);
}

#if !defined(MSGSMPL_CLASSIC_NT)
/* R6. The program ended or cancelled the call: admission is closed with
   the reason "cancel", and the worker completes the request. No request
   of the system's waits behind a cancel, so Behind is not set. All of it
   under the cancel spin lock, whose release is this routine's last
   access to the request or the device (the cancel barrier). */
static VOID NTAPI SmCancel(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    KIRQL irql = Irp->CancelIrql;

    SmAskEnd((SM_EXT *)Fdo->DeviceExtension, MSGSMPL_END_CANCEL);
    IoReleaseCancelSpinLock(irql);
}

/* R7. The run's one owner: the device's thread at work on the run. */
static VOID SmRunOne(SM_EXT *x)
{
    MSGSMPL_PING_OUT out;
    PIRP irp;
    KIRQL irql;
    ULONG reason;

    SM_TRACE("run", x->RunIn.In.Count, x->RunIn.In.Source);
    SmPing(x, &x->RunIn, &out);
    SM_TRACE("run-end", out.Sent, out.End);
    irp = x->RunIrp;
    /* the cancel barrier */
    if (IoSetCancelRoutine(irp, NULL) == NULL) {
        IoAcquireCancelSpinLock(&irql);
        IoReleaseCancelSpinLock(irql);
    }
    /* the finishing step: the last access to the run's data; the slot and
       the driver's token go back in the one step that sets the event */
    KeAcquireSpinLock(&x->State, &irql);
    reason = x->EndReason;
    x->RunIrp = NULL;
    x->RunFile = NULL;
    KeAcquireSpinLockAtDpcLevel(&SmDrv);
    if (SmRunner == x)
        SmRunner = NULL;
    KeReleaseSpinLockFromDpcLevel(&SmDrv);
    KeSetEvent(&x->Finished, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&x->State, irql);
    /* from here only the request and its hold on the remove lock */
    if (reason == MSGSMPL_END_CANCEL) {
        irp->IoStatus.Status = STATUS_CANCELLED;
        irp->IoStatus.Information = 0;
    } else {
        RtlCopyMemory(irp->AssociatedIrp.SystemBuffer, &out, sizeof(out));
        irp->IoStatus.Status = STATUS_SUCCESS;
        irp->IoStatus.Information = sizeof(out);
    }
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    SM_TRACE("run-completed", reason, 0);
    IoReleaseRemoveLock(&x->RemoveLock, irp);
}

/* ---- Requests ---------------------------------------------------------------- */

/* R4. Answered from what the start recorded and from the states: no
   register, no configuration space, nothing of msi4nt but the mode. */
static NTSTATUS SmInfo(SM_EXT *x, MSGSMPL_INFO *i)
{
    KIRQL irql;
    ULONG pnp, resident, quarantined;

    KeAcquireSpinLock(&x->State, &irql);
    pnp = x->Pnp;
    KeAcquireSpinLockAtDpcLevel(&SmDrv);
    resident = (ULONG)SmResident;
    quarantined = (ULONG)SmQuarantined;
    KeReleaseSpinLockFromDpcLevel(&SmDrv);
    KeReleaseSpinLock(&x->State, irql);
    if (pnp == SM_SURPRISE || pnp == SM_REMOVED)
        return STATUS_NO_SUCH_DEVICE;
    RtlZeroMemory(i, sizeof(*i));
    i->Size = sizeof(*i);
    i->LibraryVersion = MSI4NT_VERSION;
    i->InitStatus = SmInit;
    i->Mode = MsgIrqGetMode();
    i->Processors = (ULONG)KeQueryActiveProcessors();
    i->Resident = resident;
    i->Quarantined = quarantined;
    i->QueryStatus = MSGSMPL_STATUS_NOT_CALLED;
    i->Location = 0xFFFFFFFFUL;
    if (!x->Recorded)
        return STATUS_SUCCESS;                  /* no start has succeeded: nothing recorded */
    i->Backend = x->Be.Kind;
    i->Repeats = MsgBeRepeats(x->Be.Kind) ? 1 : 0;
    if (x->LocationKnown)
        i->Location = (x->Bus << 8) | (x->Dev << 3) | x->Func;
    i->Id = x->Id;
    i->LineValid = x->LineValid;
    i->LineVector = x->Line.Vector;
    i->LineIrql = x->Line.Irql;
    i->LineShare = x->Line.ShareDisposition;
    i->LineLatched = x->Line.Mode == Latched;
    i->QueryStatus = x->QueryStatus;
    i->MsiMessages = x->MsiMessages;
    i->MsixMessages = x->MsixMessages;
    return STATUS_SUCCESS;
}

/* R5: admission, one step under the cancel spin lock, the state lock and,
   for the driver's facts, the driver's lock. */
static NTSTATUS SmAdmit(SM_EXT *x, PIRP Irp, const MSGSMPL_PING_REQUEST *Run)
{
    PFILE_OBJECT file = IoGetCurrentIrpStackLocation(Irp)->FileObject;
    KIRQL irql;
    NTSTATUS st;

    IoAcquireCancelSpinLock(&irql);
    KeAcquireSpinLockAtDpcLevel(&x->State);
    KeAcquireSpinLockAtDpcLevel(&SmDrv);
    if (Irp->Cancel) {
        st = STATUS_CANCELLED;
    } else if (file == NULL || file->FsContext != x) {
        st = STATUS_FILE_CLOSED;                /* not opened here, or cleaned up */
    } else if (x->Gone) {
        st = STATUS_NO_SUCH_DEVICE;
    } else if (x->Pnp != SM_STARTED) {
        st = STATUS_DEVICE_NOT_READY;
    } else if (x->Be.Kind == MSGSMPL_BACKEND_NONE) {
        st = STATUS_NOT_SUPPORTED;
    } else if (SmQuarantined) {
        st = STATUS_UNSUCCESSFUL;               /* INFO says why */
    } else if (!x->HwD0 || x->Pending) {
        st = STATUS_DEVICE_POWERED_OFF;
    } else if (x->RunIrp != NULL || SmRunner != NULL || SmArbRule.State != MSGRULE_ARB_FREE) {
        st = STATUS_DEVICE_BUSY;                /* the slot, the driver's one run, the claim thread */
    } else {
        st = STATUS_PENDING;
        SmRunner = x;
        x->RunIrp = Irp;
        x->RunFile = file;
        x->RunIn = *Run;
        x->RunStart = SmNow();
        x->EndReason = MSGSMPL_END_COMPLETE;
        KeClearEvent(&x->End);
        KeClearEvent(&x->Behind);
        KeClearEvent(&x->Finished);
        IoMarkIrpPending(Irp);
        IoSetCancelRoutine(Irp, SmCancel);
    }
    KeReleaseSpinLockFromDpcLevel(&SmDrv);
    KeReleaseSpinLockFromDpcLevel(&x->State);
    IoReleaseCancelSpinLock(irql);
    return st;
}

static NTSTATUS NTAPI SmControl(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    SM_EXT *x = (SM_EXT *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    PVOID buf = Irp->AssociatedIrp.SystemBuffer;
    ULONG inLen = sp->Parameters.DeviceIoControl.InputBufferLength;
    ULONG outLen = sp->Parameters.DeviceIoControl.OutputBufferLength;
    NTSTATUS st;
    ULONG done = 0;
    MSGSMPL_PING_REQUEST run;

    st = IoAcquireRemoveLock(&x->RemoveLock, Irp);
    if (!NT_SUCCESS(st))
        return SmComplete(Irp, st, 0);
    st = STATUS_INVALID_DEVICE_REQUEST;
    switch (sp->Parameters.DeviceIoControl.IoControlCode) {
    case IOCTL_MSGSMPL_INFO:
        if (outLen < sizeof(MSGSMPL_INFO)) {
            st = STATUS_BUFFER_TOO_SMALL;
            break;
        }
        if (KeGetCurrentIrql() != PASSIVE_LEVEL)
            break;                              /* R4: INFO waits its turn, so only where a wait is allowed */
        SmLock(x);
        st = SmInfo(x, (MSGSMPL_INFO *)buf);
        SmUnlock(x);
        if (NT_SUCCESS(st))
            done = sizeof(MSGSMPL_INFO);
        break;
    case IOCTL_MSGSMPL_PING:
        if (inLen < sizeof(MSGSMPL_PING_IN) || outLen < sizeof(MSGSMPL_PING_OUT)) {
            st = STATUS_BUFFER_TOO_SMALL;
            break;
        }
        if (!MsgRuleCheckPingRequest((const MSGSMPL_PING_IN *)buf, inLen, &run)) {
            st = STATUS_INVALID_PARAMETER;
            break;
        }
        st = SmAdmit(x, Irp, &run);
        SM_TRACE("ping", st, run.In.Count);
        if (st != STATUS_PENDING)
            break;
        /* the request is the thread's from here: it keeps the remove lock */
        KeSetEvent(&x->Work, IO_NO_INCREMENT, FALSE);
        return STATUS_PENDING;
    }
    (VOID)SmComplete(Irp, st, done);
    IoReleaseRemoveLock(&x->RemoveLock, Irp);
    return st;
}

/* R1, R2, R3: create, cleanup and close. Only a caller that holds the
   load-driver privilege, enabled, may open the device (design record 02,
   section 5): such a caller can load any driver already. A file object
   this driver opened carries the device in FsContext until its cleanup. */
static NTSTATUS NTAPI SmCreateClose(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    SM_EXT *x = (SM_EXT *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    KIRQL irql;
    NTSTATUS st;

    st = IoAcquireRemoveLock(&x->RemoveLock, Irp);
    SM_TRACE("file", sp->MajorFunction, st);
    if (!NT_SUCCESS(st))                        /* L; Lc: cleanup and close do not fail */
        return SmComplete(Irp, sp->MajorFunction == IRP_MJ_CREATE ? st : STATUS_SUCCESS, 0);
    st = STATUS_SUCCESS;
    if (sp->MajorFunction == IRP_MJ_CREATE) {
        if (!MsgCapMayOpen(Irp)) {
            st = STATUS_ACCESS_DENIED;
        } else {
            KeAcquireSpinLock(&x->State, &irql);
            if (x->Pnp == SM_SURPRISE || x->Pnp == SM_REMOVED)
                st = STATUS_NO_SUCH_DEVICE;
            else if (x->Pnp == SM_REMOVE_PENDING)
                st = STATUS_DELETE_PENDING;     /* R1x: no new handle after an answered query */
            else if (sp->FileObject != NULL)
                sp->FileObject->FsContext = x;
            KeReleaseSpinLock(&x->State, irql);
        }
    } else if (sp->MajorFunction == IRP_MJ_CLEANUP && sp->FileObject != NULL) {
        KeAcquireSpinLock(&x->State, &irql);
        sp->FileObject->FsContext = NULL;       /* no admission through it from here */
        SmAskEndLocked(x, MSGSMPL_END_CANCEL, sp->FileObject, FALSE);
        KeReleaseSpinLock(&x->State, irql);
    }
    (VOID)SmComplete(Irp, st, 0);
    IoReleaseRemoveLock(&x->RemoveLock, Irp);
    return st;
}

/* ---- Plug and Play ------------------------------------------------------------ */

static NTSTATUS NTAPI SmDone(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Context)
{
    UNREFERENCED_PARAMETER(Fdo);
    UNREFERENCED_PARAMETER(Irp);
    KeSetEvent((PKEVENT)Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS SmForwardWait(SM_EXT *x, PIRP Irp)
{
    KEVENT ev;
    NTSTATUS st;

    if (!SmOutEnter(x))
        return STATUS_DELETE_PENDING;           /* L: the caller completes it */
    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, SmDone, &ev, TRUE, TRUE, TRUE);
    st = IoCallDriver(x->Lower, Irp);
    SmOutLeave(x);
    if (st == STATUS_PENDING)
        KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
    return Irp->IoStatus.Status;
}

/* A request passed down keeps its hold on the remove lock until the lower
   drivers have completed it. */
static NTSTATUS NTAPI SmPassDone(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Context)
{
    UNREFERENCED_PARAMETER(Fdo);
    if (Irp->PendingReturned)
        IoMarkIrpPending(Irp);
    IoReleaseRemoveLock(&((SM_EXT *)Context)->RemoveLock, Irp);
    return STATUS_SUCCESS;
}

/* P0, R8. */
static NTSTATUS SmPassDown(SM_EXT *x, PIRP Irp)
{
    NTSTATUS st;

    if (!SmOutEnter(x)) {                       /* L */
        (VOID)SmComplete(Irp, STATUS_DELETE_PENDING, 0);
        IoReleaseRemoveLock(&x->RemoveLock, Irp);
        return STATUS_DELETE_PENDING;
    }
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, SmPassDone, x, TRUE, TRUE, TRUE);
    st = IoCallDriver(x->Lower, Irp);
    SmOutLeave(x);
    return st;
}

/* Admission closed by a PnP state (at a removal with the removal flag, at
   the remove with the order to the thread to end), in one step; then, at
   a removal, the sections waited out; then the run waited for. From is
   the state the change applies in, or SM_ANY. FALSE when the device was
   not in From: nothing changed.

   A query (To a pending state) is not answered while a run keeps its
   connection across a sleep (Kept): that connection can be ended in
   order only in D0, with its causes masked and MSI proven off, and the
   run cannot get there while the query waits behind it. Nothing is
   changed, the run is not asked to end, and *Asleep says so: the caller
   refuses the query, and Windows cancels it. Decided under the lock the
   run takes Kept under, so the query is either refused or closes
   admission before the run could keep its connection (SmKeepAcross). */
#define SM_ANY 0xFFFFFFFFUL
static BOOLEAN SmClose(SM_EXT *x, ULONG From, ULONG To, BOOLEAN Gone, BOOLEAN Quit, ULONG Reason,
                       BOOLEAN *Asleep)
{
    KIRQL irql;
    BOOLEAN changed = FALSE;

    if (Asleep != NULL)
        *Asleep = FALSE;
    KeAcquireSpinLock(&x->State, &irql);
    if (Asleep != NULL && (From == SM_ANY || x->Pnp == From) && x->Kept) {
        *Asleep = TRUE;
    } else if (From == SM_ANY || x->Pnp == From) {
        if (To == SM_STOP_PENDING || To == SM_REMOVE_PENDING)
            x->Prior = x->Pnp;
        x->Pnp = To;
        if (Gone)
            InterlockedExchange((PLONG)&x->Gone, 1);
        if (Quit) {
            x->Quit = TRUE;
            InterlockedExchange((PLONG)&x->Closed, 1);
        }
        SmAskEndLocked(x, Reason, NULL, TRUE);
        changed = TRUE;
    }
    KeReleaseSpinLock(&x->State, irql);
    if (changed) {
        if (Quit)
            SmOutDrain(x);                      /* no call into the lower drivers from here */
        if (Gone) {
            SmHwDrain(x);
            /* the thread completes the Dx IRPs it holds; at the remove it ends */
            KeSetEvent(&x->Work, IO_NO_INCREMENT, FALSE);
        }
        SM_TRACE("closed", To, Reason);
        SmWaitRun(x);
        SM_TRACE("waited", To, Reason);
    }
    return changed;
}

/* The pending state To back to the state it came from: the matching
   cancel only (P3, P6). */
static VOID SmRestore(SM_EXT *x, ULONG Pending)
{
    KIRQL irql;

    KeAcquireSpinLock(&x->State, &irql);
    if (x->Pnp == Pending)
        x->Pnp = x->Prior;
    KeReleaseSpinLock(&x->State, irql);
}

/* The mapping and the bus interface given back. No register is written:
   outside a run the causes are masked already, and after a removal the
   registers are not to be touched at all. The caller has waited for the
   run. */
static VOID SmGiveBack(SM_EXT *x)
{
    SmLock(x);
    if (x->Mapped)
        MmUnmapIoSpace(x->Be.Reg, MsgBeSpan(x->Be.Kind));
    x->Be.Reg = NULL;
    x->Mapped = FALSE;
    if (x->IfHeld) {
        x->IfHeld = FALSE;
        if (x->If.InterfaceDereference != NULL)
            x->If.InterfaceDereference(x->If.Context);
    }
    SmUnlock(x);
}

/* P1, under Config. A failure leaves nothing mapped and no back-end. */
static NTSTATUS SmStart(SM_EXT *x, PIRP Irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    PCM_RESOURCE_LIST list = sp->Parameters.StartDevice.AllocatedResourcesTranslated;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR d;
    PCM_PARTIAL_RESOURCE_LIST part;
    MSGIRQ_CONNECT_PARAMS p;
    MSGIRQ_CAPABILITIES caps;
    PHYSICAL_ADDRESS phys;
    BOOLEAN memory = FALSE, rest = FALSE;
    ULONG n, got, value, length = 0, kind;

    x->Recorded = FALSE;
    x->LocationKnown = FALSE;
    x->LineValid = FALSE;
    x->Be.Kind = MSGSMPL_BACKEND_NONE;
    x->QueryStatus = MSGSMPL_STATUS_NOT_CALLED;
    x->MsiMessages = x->MsixMessages = 0;
    phys.QuadPart = 0;
    if (list == NULL || list->Count == 0)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    /* through a pointer of its own: GCC takes List[0]'s one-element array for its
       whole length and would end this loop after the first descriptor */
    part = &list->List[0].PartialResourceList;
    for (n = 0; n < part->Count; n++) {
        d = &part->PartialDescriptors[n];
        if (d->Type == CmResourceTypeMemory && !memory) {
            phys = d->u.Memory.Start;
            length = d->u.Memory.Length;
            memory = TRUE;
        } else if (d->Type == CmResourceTypeInterrupt && !x->LineValid) {
            x->Line.Vector = d->u.Interrupt.Vector;
            x->Line.Irql = (KIRQL)d->u.Interrupt.Level;
            x->Line.Affinity = d->u.Interrupt.Affinity;
            x->Line.Mode = (d->Flags & CM_RESOURCE_INTERRUPT_LATCHED) ? Latched : LevelSensitive;
            x->Line.ShareDisposition = d->ShareDisposition;
            x->LineValid = TRUE;
        }
    }
    if (!SmOn9x) {
        if (!NT_SUCCESS(IoGetDeviceProperty(x->Pdo, DevicePropertyBusNumber, sizeof(value), &value,
                                            &got)))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        x->Bus = value;
        if (!NT_SUCCESS(IoGetDeviceProperty(x->Pdo, DevicePropertyAddress, sizeof(value), &value,
                                            &got)))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        x->Dev = value >> 16;
        x->Func = value & 0xFFFF;
        x->LocationKnown = TRUE;
    }
    if (!NT_SUCCESS(SmConfig(x, TRUE, 0, &x->Id, 4)))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    kind = MsgBeProbe(x->Id);
    if (kind != MSGSMPL_BACKEND_NONE) {
        if (!memory || length < MsgBeSpan(kind))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        x->Be.Reg = (PUCHAR)MmMapIoSpace(phys, MsgBeSpan(kind), MmNonCached);
        if (x->Be.Reg == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        x->Be.Kind = kind;
        x->Mapped = TRUE;
        /* the device taken over: whatever a previous owner left running is
           brought to rest, for up to a second, and the causes are masked */
        for (n = 0; n < 100 && !rest; n++) {
            rest = SmHwRest(x);
            if (!rest)
                SmSleep(MSGRULE_POLL_MS);
        }
        if (!rest) {
            MmUnmapIoSpace(x->Be.Reg, MsgBeSpan(kind));
            x->Be.Reg = NULL;
            x->Mapped = FALSE;
            x->Be.Kind = MSGSMPL_BACKEND_NONE;
            return STATUS_DEVICE_NOT_READY;
        }
    }
    /* what INFO reports of the function's capabilities, asked once, here */
    SmParams(x, &p);
    RtlZeroMemory(&caps, sizeof(caps));
    x->QueryStatus = MsgIrqQuery(&p, &caps);
    x->MsiMessages = caps.MsiMessages;
    x->MsixMessages = caps.MsixMessages;
    x->Recorded = TRUE;
    return STATUS_SUCCESS;
}

static VOID SmLinkName(ULONG Index, WCHAR *b, PCWSTR prefix)
{
    ULONG n = 0;

    while (prefix[n] != 0) {
        b[n] = prefix[n];
        n++;
    }
    b[n++] = (WCHAR)(L'0' + Index);
    b[n] = 0;
}

static NTSTATUS NTAPI SmPnp(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    SM_EXT *x = (SM_EXT *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    UNICODE_STRING link;
    POWER_STATE ps;
    WCHAR name[32];
    ULONG index;
    KIRQL irql;
    BOOLEAN asleep;
    NTSTATUS st;

    st = IoAcquireRemoveLock(&x->RemoveLock, Irp);
    SM_TRACE("pnp", sp->MinorFunction, st);
    if (!NT_SUCCESS(st))
        return SmComplete(Irp, st, 0);          /* L */
    switch (sp->MinorFunction) {
    case IRP_MN_START_DEVICE:
        if (x->Gone) {                          /* P1x */
            (VOID)SmComplete(Irp, STATUS_NO_SUCH_DEVICE, 0);
            IoReleaseRemoveLock(&x->RemoveLock, Irp);
            return STATUS_NO_SUCH_DEVICE;
        }
        /* P1r: Windows starts a started device too. What there is ends first,
           before the lower drivers see the start: admission closed, the run
           waited for, the mapping and the interface given back. If they then
           fail the start, the restart has failed and the state stays added. */
        (VOID)SmClose(x, SM_STARTED, SM_ADDED, FALSE, FALSE, MSGSMPL_END_STOP, NULL);
        (VOID)SmClose(x, SM_STOP_PENDING, SM_ADDED, FALSE, FALSE, MSGSMPL_END_STOP, NULL);
        (VOID)SmClose(x, SM_REMOVE_PENDING, SM_ADDED, FALSE, FALSE, MSGSMPL_END_STOP, NULL);
        SmGiveBack(x);
        st = SmForwardWait(x, Irp);
        SM_TRACE("start-lower", st, 0);
        if (NT_SUCCESS(st)) {
            /* the bus driver succeeds a start with the function in D0: the
               start's own register accesses are admitted */
            KeAcquireSpinLock(&x->State, &irql);
            InterlockedExchange((PLONG)&x->Asleep, 0);
            KeReleaseSpinLock(&x->State, irql);
            SmLock(x);
            st = SmOn9x ? STATUS_SUCCESS : SmIfGet(x); /* P1 */
            SM_TRACE("start-interface", st, 0);
            if (NT_SUCCESS(st))
                st = SmStart(x, Irp);
            SmUnlock(x);
            SM_TRACE("start-own", st, 0);
            if (!NT_SUCCESS(st))
                SmGiveBack(x);                  /* a start that fails leaves nothing behind */
            KeAcquireSpinLock(&x->State, &irql);
            if (x->Pnp == SM_ADDED || x->Pnp == SM_STOPPED) {
                x->Pnp = NT_SUCCESS(st) ? SM_STARTED : SM_ADDED;
                if (NT_SUCCESS(st))
                    x->HwD0 = TRUE;             /* a device is started in D0 */
            }
            KeReleaseSpinLock(&x->State, irql);
            if (NT_SUCCESS(st)) {
                ps.DeviceState = PowerDeviceD0;
                PoSetPowerState(Fdo, DevicePowerState, ps);
            }
        }
        (VOID)SmComplete(Irp, st, Irp->IoStatus.Information);
        IoReleaseRemoveLock(&x->RemoveLock, Irp);
        return st;
    case IRP_MN_QUERY_STOP_DEVICE:              /* P2, P2s; elsewhere P0 */
        (VOID)SmClose(x, SM_STARTED, SM_STOP_PENDING, FALSE, FALSE, MSGSMPL_END_STOP, &asleep);
        if (asleep)
            goto refuse;
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;
    case IRP_MN_QUERY_REMOVE_DEVICE:            /* P5, P5s; in a pending or removed state P0 */
        if (!SmClose(x, SM_STARTED, SM_REMOVE_PENDING, FALSE, FALSE, MSGSMPL_END_STOP, &asleep)) {
            if (asleep)
                goto refuse;
            if (!SmClose(x, SM_ADDED, SM_REMOVE_PENDING, FALSE, FALSE, MSGSMPL_END_STOP, NULL))
                (VOID)SmClose(x, SM_STOPPED, SM_REMOVE_PENDING, FALSE, FALSE, MSGSMPL_END_STOP, NULL);
        }
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;
    case IRP_MN_CANCEL_STOP_DEVICE:             /* P3, P3n */
    case IRP_MN_CANCEL_REMOVE_DEVICE:           /* P6, P6n */
        (VOID)SmForwardWait(x, Irp);
        SmRestore(x, sp->MinorFunction == IRP_MN_CANCEL_STOP_DEVICE ? SM_STOP_PENDING : SM_REMOVE_PENDING);
        (VOID)SmComplete(Irp, STATUS_SUCCESS, Irp->IoStatus.Information);   /* a cancel always succeeds */
        IoReleaseRemoveLock(&x->RemoveLock, Irp);
        return STATUS_SUCCESS;
    case IRP_MN_STOP_DEVICE:                    /* P4; elsewhere P0 */
        if (SmClose(x, SM_STOP_PENDING, SM_STOPPED, FALSE, FALSE, MSGSMPL_END_STOP, NULL) ||
            SmClose(x, SM_STARTED, SM_STOPPED, FALSE, FALSE, MSGSMPL_END_STOP, NULL))
            SmGiveBack(x);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;
    case IRP_MN_SURPRISE_REMOVAL:               /* P7: the thread stays until the remove */
        (VOID)SmClose(x, SM_ANY, SM_SURPRISE, TRUE, FALSE, MSGSMPL_END_REMOVAL, NULL);
        SmGiveBack(x);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;
    case IRP_MN_REMOVE_DEVICE:                  /* P8 */
        (VOID)SmClose(x, SM_ANY, SM_REMOVED, TRUE, TRUE, MSGSMPL_END_REMOVAL, NULL);
        /* the join: the run is completed, every held Dx IRP resolved, and the
           thread has left the image; nothing of the driver begins a request now */
        SmJoin(x->Thread);
        x->Thread = NULL;
        SmGiveBack(x);
        if (x->Linked) {
            SmLinkName(x->Index, name, SM_LINK);
            RtlInitUnicodeString(&link, name);
            IoDeleteSymbolicLink(&link);
        }
        /* down first: a lower driver may hold requests until it sees this.
           Then this request's own hold goes, and every other is waited for:
           requests below, and system power IRPs kept for their callbacks. */
        Irp->IoStatus.Status = STATUS_SUCCESS;
        IoSkipCurrentIrpStackLocation(Irp);
        st = IoCallDriver(x->Lower, Irp);
        IoReleaseRemoveLockAndWait(&x->RemoveLock, Irp);
        SM_TRACE("removed", st, 0);
        index = x->Index;
        IoDetachDevice(x->Lower);
        IoDeleteDevice(Fdo);
        SmSlotGive(index);                      /* the name is free again */
        return st;
#if defined(M4NFLT_TEST_REQUIREMENTS)
    case IRP_MN_FILTER_RESOURCE_REQUIREMENTS:   /* the test build only; elsewhere P0 */
        st = SmForwardWait(x, Irp);
        st = M4nReqAfter(Irp, sp->Parameters.FilterResourceRequirements.IoResourceRequirementList, st, "msgsmpl");
        (VOID)SmComplete(Irp, st, Irp->IoStatus.Information);
        IoReleaseRemoveLock(&x->RemoveLock, Irp);
        return st;
#endif
    case IRP_MN_DEVICE_USAGE_NOTIFICATION:      /* P9: no paging, hibernation or dump file here */
        (VOID)SmComplete(Irp, STATUS_UNSUCCESSFUL, 0);
        IoReleaseRemoveLock(&x->RemoveLock, Irp);
        return STATUS_UNSUCCESSFUL;
    }
    return SmPassDown(x, Irp);

refuse:
    /* P2s, P5s: a stop or removal query while a run keeps its connection
       across a sleep. Refused here, not passed down, nothing changed;
       Windows sends the matching cancel, which finds no pending state. */
    SM_TRACE("query-refused-asleep", sp->MinorFunction, 0);
    (VOID)SmComplete(Irp, STATUS_UNSUCCESSFUL, 0);
    IoReleaseRemoveLock(&x->RemoveLock, Irp);
    return STATUS_UNSUCCESSFUL;
}

/* ---- Power, for Windows 2000 and XP (W1 to W4, Lp) -------------------------------
   Every power IRP passed down goes with PoCallDriver, and
   PoStartNextPowerIrp is called once for each one received, by whoever
   owns the IRP last: the dispatch routine at Lp, a completion routine,
   the device's thread for a held Dx IRP it completes itself, the callback
   for a kept system IRP. Nothing here waits except the device's thread.
   Once the removal flag is set no power IRP is passed down. */

/* Lp, by whoever owns the IRP: the dispatch routine or the thread. */
static VOID SmPowerGone(SM_EXT *x, PIRP Irp)
{
    PoStartNextPowerIrp(Irp);
    (VOID)SmComplete(Irp, STATUS_DELETE_PENDING, 0);
    IoReleaseRemoveLock(&x->RemoveLock, Irp);
}

/* W4, and W2's end: the IRP on its way back up. */
static NTSTATUS NTAPI SmPowerDone(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Context)
{
    SM_EXT *x = (SM_EXT *)Context;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    BOOLEAN d0 = FALSE;
    KIRQL irql;

    UNREFERENCED_PARAMETER(Fdo);
    if (Irp->PendingReturned)
        IoMarkIrpPending(Irp);
    if (sp->MinorFunction == IRP_MN_SET_POWER && sp->Parameters.Power.Type == DevicePowerState &&
        sp->Parameters.Power.State.DeviceState == PowerDeviceD0 && NT_SUCCESS(Irp->IoStatus.Status)) {
        /* W2. Nothing is re-armed: no connection was kept (a run that keeps
           one holds its D0 IRP: SmWakeDone). After a removal nothing is
           recorded and nothing reported. */
        KeAcquireSpinLock(&x->State, &irql);
        if (!x->Gone) {
            x->HwD0 = d0 = TRUE;
            InterlockedExchange((PLONG)&x->Asleep, 0);
        }
        KeReleaseSpinLock(&x->State, irql);
        if (d0)
            PoSetPowerState(x->Self, DevicePowerState, sp->Parameters.Power.State);
    }
    PoStartNextPowerIrp(Irp);
    IoReleaseRemoveLock(&x->RemoveLock, Irp);
    return STATUS_SUCCESS;
}

/* W2 while a run keeps its connection across a sleep (design record 02,
   section 6.2): on success, with the removal flag clear and the run still
   waiting, the hardware power becomes D0 and the IRP is kept for the run,
   which re-arms, unmasks and completes it (the contract's passive
   continuation is the run's own thread). Otherwise W2, and the run's wait
   ends all the same. */
static NTSTATUS NTAPI SmWakeDone(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Context)
{
    SM_EXT *x = (SM_EXT *)Context;
    KIRQL irql;
    BOOLEAN held = FALSE;

    if (NT_SUCCESS(Irp->IoStatus.Status)) {
        KeAcquireSpinLock(&x->State, &irql);
        if (!x->Gone && x->Kept && x->WakeIrp == NULL) {
            x->HwD0 = TRUE;
            InterlockedExchange((PLONG)&x->Asleep, 0);
            x->WakeIrp = Irp;
            held = TRUE;
        }
        KeReleaseSpinLock(&x->State, irql);
    }
    SM_TRACE("wake-done", Irp->IoStatus.Status, held);
    if (held) {
        KeSetEvent(&x->Woken, IO_NO_INCREMENT, FALSE);
        return STATUS_MORE_PROCESSING_REQUIRED;     /* SmKeepAcross completes it */
    }
    KeSetEvent(&x->Woken, IO_NO_INCREMENT, FALSE);   /* before the hold on the remove lock goes */
    return SmPowerDone(Fdo, Irp, Context);
}

/* W3, W3q: the callback of the device IRP the driver asked for. It, and
   nobody else, owns the kept system IRP, which gets the device IRP's
   status. It starts nothing, and may run after the device's thread has
   ended: the system IRP's hold on the remove lock is what P8 waits for. */
static VOID NTAPI SmDevDone(PDEVICE_OBJECT Fdo, UCHAR Minor, POWER_STATE State, PVOID Context,
                            PIO_STATUS_BLOCK Io)
{
    PIRP s = (PIRP)Context;
    SM_EXT *x = (SM_EXT *)s->Tail.Overlay.DriverContext[0];

    UNREFERENCED_PARAMETER(Fdo);
    UNREFERENCED_PARAMETER(Minor);
    UNREFERENCED_PARAMETER(State);
    s->IoStatus.Status = Io->Status;
    PoStartNextPowerIrp(s);
    IoCompleteRequest(s, IO_NO_INCREMENT);
    IoReleaseRemoveLock(&x->RemoveLock, s);
}

/* W3, W3q: the system IRP on its way back up. The driver is its device's
   power policy owner: D0 for the working state, D3 for any other, as a
   set or as a query. The device IRP is asked for inside a section: after
   a removal none is asked for, and the removal goes on only when the
   call has been made or will not be. */
static NTSTATUS NTAPI SmSysDone(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Context)
{
    SM_EXT *x = (SM_EXT *)Context;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    POWER_STATE ps;
    NTSTATUS st;

    UNREFERENCED_PARAMETER(Fdo);
    if (NT_SUCCESS(Irp->IoStatus.Status) && SmReqEnter(x)) {
        ps.DeviceState = sp->Parameters.Power.State.SystemState == PowerSystemWorking ? PowerDeviceD0
                                                                                      : PowerDeviceD3;
        Irp->Tail.Overlay.DriverContext[0] = x;     /* for SmDevDone */
        st = PoRequestPowerIrp(x->Pdo, sp->MinorFunction, ps, SmDevDone, Irp, NULL);
        SmHwLeave(x);
        if (NT_SUCCESS(st))
            return STATUS_MORE_PROCESSING_REQUIRED; /* kept: SmDevDone completes it */
        Irp->IoStatus.Status = st;                  /* no device IRP could be asked for */
    }
    /* failed below, or the removal has won (the lower drivers' status stays) */
    PoStartNextPowerIrp(Irp);
    IoReleaseRemoveLock(&x->RemoveLock, Irp);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI SmPower(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    SM_EXT *x = (SM_EXT *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    BOOLEAN sys = (BOOLEAN)(sp->Parameters.Power.Type == SystemPowerState);
    BOOLEAN dx, gone, kept;
    KIRQL irql;
    NTSTATUS st;

    st = IoAcquireRemoveLock(&x->RemoveLock, Irp);
    SM_TRACE("power", (sp->MinorFunction << 8) | (sys ? 1 : 0), sp->Parameters.Power.State.DeviceState);
    if (!NT_SUCCESS(st)) {                      /* Lp */
        PoStartNextPowerIrp(Irp);
        return SmComplete(Irp, st, 0);
    }
    dx = (BOOLEAN)(sp->MinorFunction == IRP_MN_SET_POWER && !sys &&
                   sp->Parameters.Power.State.DeviceState != PowerDeviceD0);
    /* the removal flag decides, under the state lock, for every power IRP */
    KeAcquireSpinLock(&x->State, &irql);
    gone = (BOOLEAN)(x->Gone != 0);
    if (!gone && dx) {
        /* W1: admission closed, the IRP held for the thread */
        x->Pending = TRUE;
        SmAskEndLocked(x, MSGSMPL_END_POWER, NULL, TRUE);
        IoMarkIrpPending(Irp);
        InsertTailList(&x->DxList, &Irp->Tail.Overlay.ListEntry);
    }
    KeReleaseSpinLock(&x->State, irql);
    if (gone) {                                 /* Lp: never passed down */
        SmPowerGone(x, Irp);
        return STATUS_DELETE_PENDING;
    }
    if (dx) {
        KeSetEvent(&x->Work, IO_NO_INCREMENT, FALSE);
        return STATUS_PENDING;                  /* this routine does not wait */
    }
    if (!SmOutEnter(x)) {                       /* Lp: the remove is on its way down */
        SmPowerGone(x, Irp);
        return STATUS_DELETE_PENDING;
    }
    if (!sys && sp->MinorFunction == IRP_MN_SET_POWER &&
        sp->Parameters.Power.State.DeviceState == PowerDeviceD0) {
        KeAcquireSpinLock(&x->State, &irql);
        kept = x->Kept;
        KeReleaseSpinLock(&x->State, irql);
        if (kept) {                             /* W2, a connection kept: held for the re-arm */
            IoMarkIrpPending(Irp);
            IoCopyCurrentIrpStackLocationToNext(Irp);
            IoSetCompletionRoutine(Irp, SmWakeDone, x, TRUE, TRUE, TRUE);
            (VOID)PoCallDriver(x->Lower, Irp);
            SmOutLeave(x);
            return STATUS_PENDING;
        }
    }
    if (sys && (sp->MinorFunction == IRP_MN_SET_POWER || sp->MinorFunction == IRP_MN_QUERY_POWER)) {
        IoMarkIrpPending(Irp);                  /* W3, W3q */
        IoCopyCurrentIrpStackLocationToNext(Irp);
        IoSetCompletionRoutine(Irp, SmSysDone, x, TRUE, TRUE, TRUE);
        (VOID)PoCallDriver(x->Lower, Irp);
        SmOutLeave(x);
        return STATUS_PENDING;
    }
    IoCopyCurrentIrpStackLocationToNext(Irp);   /* W2, W4 */
    IoSetCompletionRoutine(Irp, SmPowerDone, x, TRUE, TRUE, TRUE);
    st = PoCallDriver(x->Lower, Irp);
    SmOutLeave(x);
    return st;
}

/* ---- The device's thread ------------------------------------------------------
   One thing at a time, in a fixed order: a reserved run, to its completed
   request; then the oldest held Dx IRP; then, told to end and with
   nothing left, the end. */
static VOID NTAPI SmMain(PVOID Context)
{
    SM_EXT *x = (SM_EXT *)Context;
    PLIST_ENTRY e;
    PIRP dx;
    KIRQL irql;
    BOOLEAN run, quit, local;

    SmThreadBegin(&x->Thread, &x->Started, &x->Exited);
    for (;;) {
        KeWaitForSingleObject(&x->Work, Executive, KernelMode, FALSE, NULL);
        for (;;) {
            dx = NULL;
            local = FALSE;
            KeAcquireSpinLock(&x->State, &irql);
            run = (BOOLEAN)(x->RunIrp != NULL);
            if (!run && !IsListEmpty(&x->DxList)) {
                e = RemoveHeadList(&x->DxList);
                dx = CONTAINING_RECORD(e, IRP, Tail.Overlay.ListEntry);
                /* the decision, under the lock: after a removal, or told to
                   end, the IRP is this thread's to complete */
                local = (BOOLEAN)(x->Gone || x->Quit);
                if (!local) {
                    x->HwD0 = FALSE;
                    InterlockedExchange((PLONG)&x->Asleep, 1);
                }
                if (IsListEmpty(&x->DxList))
                    x->Pending = FALSE;
            }
            quit = x->Quit;
            KeReleaseSpinLock(&x->State, irql);
            if (run) {
                SmRunOne(x);
            } else if (dx != NULL && (local || !SmOutEnter(x))) {
                SmPowerGone(x, dx);
            } else if (dx != NULL) {
                /* W1's continuation: the run, if there was one, has masked,
                   disconnected and made its last read in D0; no section is
                   in progress when the IRP goes down */
                SmHwDrain(x);
                PoSetPowerState(x->Self, DevicePowerState,
                                IoGetCurrentIrpStackLocation(dx)->Parameters.Power.State);
                IoCopyCurrentIrpStackLocationToNext(dx);
                IoSetCompletionRoutine(dx, SmPowerDone, x, TRUE, TRUE, TRUE);
                (VOID)PoCallDriver(x->Lower, dx);
                SmOutLeave(x);
            } else if (quit) {
                SmThreadEnd(x->Thread);                     /* does not return */
            } else {
                break;
            }
        }
    }
}

/* R8. */
static NTSTATUS NTAPI SmPass(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    SM_EXT *x = (SM_EXT *)Fdo->DeviceExtension;
    NTSTATUS st;

    st = IoAcquireRemoveLock(&x->RemoveLock, Irp);
    if (!NT_SUCCESS(st))
        return SmComplete(Irp, st, 0);
    return SmPassDown(x, Irp);
}

static NTSTATUS NTAPI SmAdd(PDRIVER_OBJECT Driver, PDEVICE_OBJECT Pdo)
{
    PDEVICE_OBJECT fdo;
    SM_EXT *x;
    UNICODE_STRING name, link;
    WCHAR nameBuf[32], linkBuf[32];
    ULONG index;
    NTSTATUS st;

#if defined(MSI4NT_X86)
    if (!SmServicesReady)
        return STATUS_NOT_SUPPORTED;
#endif
    SM_TRACE("add-device", 0, 0);
    index = SmSlotTake();                       /* reserved before anything is created */
    if (index == MSGSMPL_MAX_DEVICES)
        return STATUS_INSUFFICIENT_RESOURCES;
    SmLinkName(index, nameBuf, SM_NAME);
    RtlInitUnicodeString(&name, nameBuf);
    st = IoCreateDevice(Driver, sizeof(SM_EXT), &name, FILE_DEVICE_UNKNOWN,
                        FILE_DEVICE_SECURE_OPEN, FALSE, &fdo);
    if (!NT_SUCCESS(st)) {
        SmSlotGive(index);
        return st;
    }
    /* everything the thread reads, before there is a thread */
    x = (SM_EXT *)fdo->DeviceExtension;
    RtlZeroMemory(x, sizeof(*x));
    x->Self = fdo;
    x->Pdo = Pdo;
    x->Index = index;
    x->Pnp = x->Prior = SM_ADDED;
    x->Access.Read = SmCfgRead;
    x->Access.Write = SmCfgWrite;
    x->Access.ConfigContext = x;
    IoInitializeRemoveLock(&x->RemoveLock, SM_TAG, 0, 0);
    KeInitializeSpinLock(&x->State);
    InitializeListHead(&x->DxList);
    KeInitializeEvent(&x->Config, SynchronizationEvent, TRUE);
    KeInitializeEvent(&x->End, NotificationEvent, FALSE);
    KeInitializeEvent(&x->Behind, NotificationEvent, FALSE);
    KeInitializeEvent(&x->Finished, NotificationEvent, TRUE);
    KeInitializeEvent(&x->Work, SynchronizationEvent, FALSE);
    KeInitializeEvent(&x->Woken, NotificationEvent, FALSE);
    x->Lower = IoAttachDeviceToDeviceStack(fdo, Pdo);
    if (x->Lower == NULL) {
        IoDeleteDevice(fdo);
        SmSlotGive(index);
        return STATUS_NO_SUCH_DEVICE;
    }
    SmLinkName(index, linkBuf, SM_LINK);
    RtlInitUnicodeString(&link, linkBuf);
    x->Linked = (BOOLEAN)NT_SUCCESS(IoCreateSymbolicLink(&link, &name));
    /* the power flag of the device object below, never set above a driver
       that has it clear; P9 keeps it true for good */
    fdo->Flags |= DO_BUFFERED_IO | (x->Lower->Flags & DO_POWER_PAGABLE);
    /* the thread last: the one step left that can fail, and then there is
       no thread; after it nothing fails, and the thread can be joined */
    st = SmThread(SmMain, x, &x->Started);
    if (!NT_SUCCESS(st)) {
        if (x->Linked)
            IoDeleteSymbolicLink(&link);
        IoDetachDevice(x->Lower);
        IoDeleteDevice(fdo);
        SmSlotGive(index);
        return st;
    }
    fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

/* U1. Called only when every device has been removed and the residency
   latch is clear: no device thread, request, callback or connection is
   left, and the claim thread was never left alone in a call, so it is
   idle and its join waits for nothing but its own last steps. Then the
   library's last call gives its mapping back. */
static VOID NTAPI SmUnload(PDRIVER_OBJECT Driver)
{
    KIRQL irql;

    UNREFERENCED_PARAMETER(Driver);
    if (SmArbThread != NULL) {
        KeAcquireSpinLock(&SmDrv, &irql);
        SmArbQuit = TRUE;
        KeReleaseSpinLock(&SmDrv, irql);
        KeSetEvent(&SmArbWork, IO_NO_INCREMENT, FALSE);
        SmJoin(SmArbThread);
        SmArbThread = NULL;
    }
    (VOID)MsgIrqUninitialize();
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path)
{
    NTSTATUS st;
    ULONG n;

    UNREFERENCED_PARAMETER(Path);
    SmDriver = Driver;
    KeInitializeEvent(&SmPit, SynchronizationEvent, TRUE);
    KeInitializeSpinLock(&SmDrv);
    KeInitializeEvent(&SmArbWork, SynchronizationEvent, FALSE);
    KeInitializeEvent(&SmArbDone, NotificationEvent, FALSE);
    SmInit = MsgIrqInitializeForDriver(NULL, Driver);            /* a refusal is reported, not fatal */
#if MSGIRQP_HELPER
    SmOn9x = (BOOLEAN)(MsgIrqpG.HelperState == MSGIRQP_HELPER_NOT_NT);
#endif
#if defined(MSI4NT_X86)
    SmServicesReady = SmServices();
#endif
    SM_TRACE("driver-entry", SmInit, 0);
    for (n = 0; n <= IRP_MJ_MAXIMUM_FUNCTION; n++)
        Driver->MajorFunction[n] = SmPass;
    Driver->MajorFunction[IRP_MJ_CREATE] = SmCreateClose;
    Driver->MajorFunction[IRP_MJ_CLEANUP] = SmCreateClose;
    Driver->MajorFunction[IRP_MJ_CLOSE] = SmCreateClose;
    Driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = SmControl;
    Driver->MajorFunction[IRP_MJ_PNP] = SmPnp;
    Driver->MajorFunction[IRP_MJ_POWER] = SmPower;
    Driver->DriverExtension->AddDevice = SmAdd;
    Driver->DriverUnload = SmUnload;
    /* the claim thread last: the one step that can fail after the library's
       initialisation, and then there is no thread to leave behind */
    st = SmThread(SmArbMain, NULL, &SmArbStarted);
    if (!NT_SUCCESS(st)) {
        (VOID)MsgIrqUninitialize();
        return st;
    }
    return STATUS_SUCCESS;
}

#else
/* ---- The legacy driver's run, requests and start -------------------------- */

/* The run thread. A run is a request's until its Done event is set: the
   thread's last access to it. The image is never unloaded, and the
   thread never ends. */
static VOID NTAPI SmRunThread(PVOID Context)
{
    SM_RUN *r;

    UNREFERENCED_PARAMETER(Context);
    for (;;) {
        (VOID)KeWaitForSingleObject(&SmRunWork, Executive, KernelMode, FALSE, NULL);
        r = SmRunNext;
        SmRunNext = NULL;
        if (r == NULL)
            continue;
        SmPing(r->X, &r->In, &r->Out);
        KeSetEvent(&r->Done, IO_NO_INCREMENT, FALSE);
    }
}

static VOID SmInfo(SM_EXT *x, MSGSMPL_INFO *i)
{
    RtlZeroMemory(i, sizeof(*i));
    i->Size = sizeof(*i);
    i->LibraryVersion = MSI4NT_VERSION;
    i->InitStatus = SmInit;
    i->Mode = MsgIrqGetMode();
    i->Processors = (ULONG)SmActive();
    i->Resident = (ULONG)SmQuarantined;         /* something may point into the image: a quarantine */
    i->Quarantined = (ULONG)SmQuarantined;
    i->QueryStatus = MSGSMPL_STATUS_NOT_CALLED;
    i->Location = 0xFFFFFFFFUL;
    if (!x->Found)
        return;
    i->Backend = x->Be.Kind;
    i->Repeats = MsgBeRepeats(x->Be.Kind) ? 1 : 0;
    i->Location = (x->Bus << 8) | (x->Dev << 3) | x->Func;
    i->Id = x->Id;
    i->LineValid = x->LineValid;
    i->LineVector = x->Line.Vector;
    i->LineIrql = x->Line.Irql;
    i->LineShare = x->Line.ShareDisposition;
    i->LineLatched = x->Line.Mode == Latched;
    i->QueryStatus = x->QueryStatus;
    i->MsiMessages = x->MsiMessages;
    i->MsixMessages = x->MsixMessages;
}

/* A run is made by the driver's run thread, never by a thread created
   here: this routine runs in the calling program's process, where a
   thread's creation would put its handle into that process's handle
   table (NT 4.0 has no kernel handle), and Windows 2000 asks for the
   creation to be made in the system process. */
static NTSTATUS SmPingRequest(SM_EXT *x, PIRP Irp, ULONG InLength, ULONG OutLength)
{
    SM_RUN *r;

    if (!NT_SUCCESS(SmRunThreadStatus))
        return SmComplete(Irp, SmRunThreadStatus, 0);           /* no run thread: no run */
    if (OutLength < sizeof(MSGSMPL_PING_OUT))
        return SmComplete(Irp, STATUS_BUFFER_TOO_SMALL, 0);
    if (x->Be.Kind == MSGSMPL_BACKEND_NONE || !x->Mapped)
        return SmComplete(Irp, STATUS_NOT_SUPPORTED, 0);
    if (SmQuarantined)
        return SmComplete(Irp, STATUS_UNSUCCESSFUL, 0);         /* INFO says why */
    r = (SM_RUN *)ExAllocatePool(NonPagedPool, sizeof(*r));   /* NT 3.1: no tagged pool */
    if (r == NULL)
        return SmComplete(Irp, STATUS_INSUFFICIENT_RESOURCES, 0);
    if (!MsgRuleCheckPingRequest((const MSGSMPL_PING_IN *)Irp->AssociatedIrp.SystemBuffer, InLength, &r->In)) {
        ExFreePool(r);
        return SmComplete(Irp, STATUS_INVALID_PARAMETER, 0);
    }
    if (InterlockedExchange((PLONG)&x->Busy, 1) != 0) {
        ExFreePool(r);
        return SmComplete(Irp, STATUS_DEVICE_BUSY, 0);
    }
    r->X = x;
    KeInitializeEvent(&r->Done, NotificationEvent, FALSE);
    /* Busy is held: the one run the thread is handed. Its last access to
       r is the event. */
    SmRunNext = r;
    KeSetEvent(&SmRunWork, IO_NO_INCREMENT, FALSE);
    (VOID)KeWaitForSingleObject(&r->Done, Executive, KernelMode, FALSE, NULL);
    RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, &r->Out, sizeof(r->Out));
    InterlockedExchange((PLONG)&x->Busy, 0);
    ExFreePool(r);
    return SmComplete(Irp, STATUS_SUCCESS, sizeof(MSGSMPL_PING_OUT));
}

static NTSTATUS NTAPI SmControl(PDEVICE_OBJECT Dev, PIRP Irp)
{
    SM_EXT *x = (SM_EXT *)Dev->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    ULONG in = sp->Parameters.DeviceIoControl.InputBufferLength;
    ULONG out = sp->Parameters.DeviceIoControl.OutputBufferLength;

    switch (sp->Parameters.DeviceIoControl.IoControlCode) {
    case IOCTL_MSGSMPL_INFO:
        if (out < sizeof(MSGSMPL_INFO))
            return SmComplete(Irp, STATUS_BUFFER_TOO_SMALL, 0);
        SmInfo(x, (MSGSMPL_INFO *)Irp->AssociatedIrp.SystemBuffer);
        return SmComplete(Irp, STATUS_SUCCESS, sizeof(MSGSMPL_INFO));
    case IOCTL_MSGSMPL_PING:
        return SmPingRequest(x, Irp, in, out);
    default:
        return SmComplete(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
}

static NTSTATUS NTAPI SmCreateClose(PDEVICE_OBJECT Dev, PIRP Irp)
{
    UNREFERENCED_PARAMETER(Dev);
    if (IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_CREATE && !MsgCapMayOpen(Irp))
        return SmComplete(Irp, STATUS_ACCESS_DENIED, 0);
    return SmComplete(Irp, STATUS_SUCCESS, 0);
}

/* ---- The start: the scan, the claim, the translation --------------------- */

/* The first function of a back-end on any bus, by HalGetBusData on
   PCIConfiguration: a bus that answers 0 bytes is past the last. */
static BOOLEAN SmScan(SM_EXT *x)
{
    PCI_SLOT_NUMBER s;
    ULONG bus, dev, fn, id, got;
    UCHAR header;

    if (SmAssign == NULL) {
        if (MSGIRQP_PROCESSORS() != 1)
            return FALSE;
        /* NT 3.1: every bus, slot and function through the ports; an absent
           one answers all ones. */
        for (bus = 0; bus < 256; bus++) {
            for (dev = 0; dev < 32; dev++) {
                for (fn = 0; fn < 8; fn++) {
                    id = 0xFFFFFFFFUL;
                    SmPortRead(bus, dev, fn, 0, &id, 4);
                    if ((id & 0xFFFF) == 0xFFFF) {
                        if (fn == 0)
                            break;
                        continue;
                    }
                    if (MsgBeProbe(id) != MSGSMPL_BACKEND_NONE) {
                        s.u.AsULONG = 0;
                        s.u.bits.DeviceNumber = dev;
                        s.u.bits.FunctionNumber = fn;
                        x->Bus = bus;
                        x->Slot = s.u.AsULONG;
                        x->Dev = dev;
                        x->Func = fn;
                        x->Id = id;
                        return TRUE;
                    }
                    if (fn == 0) {
                        header = 0;
                        SmPortRead(bus, dev, fn, 0x0E, &header, 1);
                        if (!(header & 0x80))
                            break;
                    }
                }
            }
        }
        return FALSE;
    }
    for (bus = 0; bus < 256; bus++) {
        for (dev = 0; dev < 32; dev++) {
            for (fn = 0; fn < 8; fn++) {
                s.u.AsULONG = 0;
                s.u.bits.DeviceNumber = dev;
                s.u.bits.FunctionNumber = fn;
                id = 0xFFFFFFFFUL;
                got = HalGetBusData(PCIConfiguration, bus, s.u.AsULONG, &id, 4);
                if (got == 0)
                    return FALSE;               /* no such bus: the scan is over */
                if (got != 4 || (id & 0xFFFF) == 0xFFFF) {
                    if (fn == 0)
                        break;                  /* no device in this slot */
                    continue;
                }
                if (MsgBeProbe(id) != MSGSMPL_BACKEND_NONE) {
                    x->Bus = bus;
                    x->Slot = s.u.AsULONG;
                    x->Dev = dev;
                    x->Func = fn;
                    x->Id = id;
                    return TRUE;
                }
                if (fn == 0) {
                    header = 0;
                    if (SmGet != NULL)
                        (VOID)SmGet(PCIConfiguration, bus, s.u.AsULONG, &header, 0x0E, 1);
                    if (!(header & 0x80))
                        break;                  /* a single-function device */
                }
            }
        }
    }
    return FALSE;
}

static VOID SmStart(SM_EXT *x, PDRIVER_OBJECT Driver, PUNICODE_STRING Path, PDEVICE_OBJECT Dev)
{
    PCM_RESOURCE_LIST list = NULL;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR d;
    PCM_PARTIAL_RESOURCE_LIST part;
    MSGIRQ_CONNECT_PARAMS p;
    MSGIRQ_CAPABILITIES caps;
    PHYSICAL_ADDRESS bar, phys;
    ULONG n, space, kind, length = 0, level = 0, vector = 0;
    BOOLEAN memory = FALSE, wired = FALSE, rest = FALSE;
    UCHAR share = CmResourceShareUndetermined;
    USHORT flags = 0;
    KIRQL irql;
    KAFFINITY affinity;

    x->QueryStatus = MSGSMPL_STATUS_NOT_CALLED;
    x->Be.Kind = MSGSMPL_BACKEND_NONE;
    if (!SmScan(x))
        return;
    x->Found = TRUE;
    kind = MsgBeProbe(x->Id);
    if (SmAssign == NULL) {
        /* NT 3.1 has no HalAssignSlotResources: BAR0 and the interrupt line as
           the firmware assigned them, read from the function, the line taken
           as an ISA level of the 8259s (which is what it is on the Standard PC
           HAL). */
        {
            ULONG bar0 = 0;
            UCHAR line = 0xFF;

            SmPortRead(x->Bus, x->Dev, x->Func, 0x10, &bar0, 4);
            SmPortRead(x->Bus, x->Dev, x->Func, 0x3C, &line, 1);
            x->AssignStatus = STATUS_SUCCESS;
            if ((bar0 & 1) == 0 && (bar0 & 0xFFFFFFF0UL) != 0) {
                bar.LowPart = bar0 & 0xFFFFFFF0UL;
                bar.HighPart = 0;
                length = MsgBeSpan(kind);
                memory = TRUE;
            }
            if (line != 0 && line < 16) {
                level = vector = line;
                share = CmResourceShareShared;
                flags = CM_RESOURCE_INTERRUPT_LEVEL_SENSITIVE;
                wired = TRUE;
            }
        }
        if (!memory || !wired) {
            x->AssignStatus = STATUS_UNSUCCESSFUL;
            return;
        }
        /* Nothing is reported to the system, as the NT 3.1 build did when it
           was read (a test driver; design record 11, section 11). */
    } else {
        x->AssignStatus = SmAssign(Path, NULL, Driver, Dev, PCIBus, x->Bus, x->Slot, &list);
        if (!NT_SUCCESS(x->AssignStatus) || list == NULL)
            return;
        part = &list->List[0].PartialResourceList;      /* as in the WDM driver's SmStart */
        for (n = 0; list->Count != 0 && n < part->Count; n++) {
            d = &part->PartialDescriptors[n];
            if (d->Type == CmResourceTypeMemory && !memory) {
                bar = d->u.Memory.Start;
                length = d->u.Memory.Length;
                memory = TRUE;
            } else if (d->Type == CmResourceTypeInterrupt && !wired) {
                level = d->u.Interrupt.Level;
                vector = d->u.Interrupt.Vector;
                share = d->ShareDisposition;
                flags = d->Flags;
                wired = TRUE;
            }
        }
        ExFreePool(list);
    }
    if (wired) {
        x->Line.Vector = HalGetInterruptVector(SmAssign == NULL ? Isa : PCIBus,
            SmAssign == NULL ? 0 : x->Bus, level, vector, &irql, &affinity);
        x->Line.Irql = irql;
        x->Line.Affinity = affinity;
        x->Line.Mode = (flags & CM_RESOURCE_INTERRUPT_LATCHED) ? Latched : LevelSensitive;
        x->Line.ShareDisposition = share;
        x->LineValid = (BOOLEAN)(x->Line.Vector != 0 && affinity != 0);
    }
    if (memory && length >= MsgBeSpan(kind)) {
        space = 0;                              /* memory */
        if (HalTranslateBusAddress(SmAssign == NULL ? Isa : PCIBus,
            SmAssign == NULL ? 0 : x->Bus, bar, &space, &phys) && space == 0) {
            x->Be.Reg = (PUCHAR)MmMapIoSpace(phys, MsgBeSpan(kind), MmNonCached);
            if (x->Be.Reg != NULL) {
                x->Be.Kind = kind;
                x->Mapped = TRUE;
                for (n = 0; n < 100 && !rest; n++) {
                    rest = SmHwRest(x);
                    if (!rest)
                        SmSleep(MSGRULE_POLL_MS);
                }
                if (!rest) {
                    MmUnmapIoSpace(x->Be.Reg, MsgBeSpan(kind));
                    x->Be.Reg = NULL;
                    x->Mapped = FALSE;
                    x->Be.Kind = MSGSMPL_BACKEND_NONE;
                }
            }
        }
    }
    SmParams(x, &p);
    if (x->LineValid)
        p.MessageBased.LineInterrupt = x->Line;
    RtlZeroMemory(&caps, sizeof(caps));
    x->QueryStatus = MsgIrqQuery(&p, &caps);
    x->MsiMessages = caps.MsiMessages;
    x->MsixMessages = caps.MsixMessages;
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path)
{
    UNICODE_STRING name, link;
    PDEVICE_OBJECT dev;
    SM_EXT *x;
    HANDLE h;
    NTSTATUS st;

    RtlInitUnicodeString(&name, SM_NAME);
    RtlInitUnicodeString(&link, SM_LINK);
    st = IoCreateDevice(Driver, sizeof(SM_EXT), &name, FILE_DEVICE_UNKNOWN, 0, FALSE, &dev);
    if (!NT_SUCCESS(st))
        return st;
    st = IoCreateSymbolicLink(&link, &name);
    if (!NT_SUCCESS(st)) {
        IoDeleteDevice(dev);
        return st;
    }
    x = (SM_EXT *)dev->DeviceExtension;
    RtlZeroMemory(x, sizeof(*x));
    SmDriver = Driver;
    SmInit = MsgIrqInitializeForDriver(NULL, Driver);
    SmAssign = (SM_ASSIGN)MsgIrqpClassicFind(MSGIRQP_MOD_HAL, "HalAssignSlotResources");
    SmGet = (MSGIRQP_BUS_AT)MsgIrqpClassicFind(MSGIRQP_MOD_HAL, "HalGetBusDataByOffset");
    SmSet = (MSGIRQP_BUS_AT)MsgIrqpClassicFind(MSGIRQP_MOD_HAL, "HalSetBusDataByOffset");
    SmOldHal = (BOOLEAN)(SmGet == NULL);
    SmStart(x, Driver, Path, dev);
    /* the run thread, here and nowhere else: DriverEntry runs in the
       system process, as the library's own thread's creation needs; a
       failure is reported by every run request and is not fatal */
    KeInitializeEvent(&SmRunWork, SynchronizationEvent, FALSE);
    SmRunThreadStatus = PsCreateSystemThread(&h, THREAD_ALL_ACCESS, NULL, NULL, NULL, SmRunThread, NULL);
    if (NT_SUCCESS(SmRunThreadStatus))
        ZwClose(h);
    Driver->MajorFunction[IRP_MJ_CREATE] = SmCreateClose;
    Driver->MajorFunction[IRP_MJ_CLOSE] = SmCreateClose;
    Driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = SmControl;
    dev->Flags |= DO_BUFFERED_IO;
    dev->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}
#endif
