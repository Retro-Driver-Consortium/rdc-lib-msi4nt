/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msgtest.c - the roadmap Phase 2 test driver: a WDM function driver for
 * QEMU's edu device (1234:11E8) that runs the library's connect, delivery,
 * refusal, fallback, re-arm and teardown checks at IRP_MN_START_DEVICE and
 * writes each result to the debug console (port E9h) and DbgPrint.
 *
 * Built twice from this file: the default build, and with MSGTEST_HOSTED
 * the hosted build of design record 03, which hands the library a host
 * table and this driver's own IRP_MN_READ_CONFIG / IRP_MN_WRITE_CONFIG
 * routine, as xHCI98 does.
 *
 * With the registry value Isa (DWORD, the driver key; msgtestr.inf sets
 * it) both builds run the ISA-claim strategy of design
 * record 05, section 2, instead of the device's own line: MsgIrqIsaClaim
 * at IRP_MN_START_DEVICE (IsaOrder, REG_BINARY, the candidate IRQs in
 * order, absent for the library's order; IsaOverride 1 marks them as the
 * user's choice; IsaShare 1 makes the claim joinable and lets it join
 * another when no IRQ of its own is left (record 05, section 2.8);
 * IsaQuiet, DWORD, the listen in milliseconds; IsaBrake, DWORD, the
 * brake's threshold; IsaExclude, DWORD, a bit per IRQ the client rules
 * out; IsaMaxMembers, DWORD, the member cap of a joinable claim;
 * IsaJoinFirst 1 adds MSGIRQ_ISA_FLAG_JOIN_FIRST, shared line first,
 * section 2.12, also without IsaShare to see it refused), a
 * connection with MSGIRQ_CONNECT_FLAG_ISA_LINE, and
 * MsgIrqIsaRelease at stop and removal. The second pool of the record's
 * section 2.9 (IOAPIC inputs above 23) through IsaPools (DWORD: 1 the ISA
 * IRQs, 2 the upper inputs, 3 both), IsaHighFirst and IsaHighLast (DWORD,
 * the range), IsaHighIoApics (DWORD, a bit per I/O APIC entry of the
 * MADT), IsaHighExclude (REG_BINARY, pairs of first and last) and
 * numbers from 24 up in IsaOrder; IsaV1 makes the claim with the
 * structures of the header before the second pool, as an earlier client
 * would (bit 0: the options; bit 1: the result). IsaQuarantine 1 quarantines the
 * connection at the final teardown instead of disconnecting it, so that
 * the claim is kept for the boot. A start on a started device keeps the
 * connection.
 * IsaAuto (DWORD 1, driver key) runs the automatic claim lifecycle on
 * its own, with the default flags and an ineligible own line.
 *
 * The stop path is the integration guide's (docs/using/integration.md,
 * "WDM drivers"): IRP_MN_QUERY_STOP_DEVICE disconnects, and fails the
 * query when the library cannot prove MSI off (the connection then stays
 * live and is re-armed); IRP_MN_CANCEL_STOP_DEVICE connects again on the
 * same line or claim; IRP_MN_STOP_DEVICE has nothing left to disconnect
 * and releases the claim; removal disconnects, retries once, and only
 * then clears Bus Master Enable and quarantines. SelfQuery 1 runs the
 * query-stop and cancel-stop handlers' work once at the end of each
 * start, since a guest gives no easy way to make the PnP manager send
 * them; FailStop 1 (hosted build only: it works through this driver's
 * own configuration routine) makes configuration access fail during that
 * query's disconnect, so the refusal and the re-arm are run too.
 *
 * The legs of the roadmap's questions Q3, Q15, Q16 and Q14, each off
 * unless its value is set: HeldLeg 1 holds a message on the target
 * processor with IRQL at the line's and at HIGH_LEVEL, ten times each,
 * and checks that it is pending in the local APIC, delivered once when
 * IRQL drops with the routine at the line's IRQL, accepted as an edge and
 * no longer in service after it (the APIC's registers are read through
 * the library's mapping, never written), and connects once with the
 * other interrupt mode than the line's; RollLeg 1 and EoiLeg 1
 * (msgtestq.sys only, MSGTEST_Q3_LEGS) make a connect fail at each step
 * and read what it leaves, and send a thousand messages for the
 * emulator's count of EOI writes; IdtLeg 1 reads which IDT gates
 * lead into the connection's interrupt object (x86) and checks that the
 * IDT vector is the system vector's low byte; GoneLeg 1 reads the
 * function's first dword through IRP_MN_READ_CONFIG and through
 * HalGetBusDataByOffset at the surprise removal and the removal, and says
 * how the final teardown ended and whether the vector is free or held
 * after it (with GoneLate 1 as well, the final teardown is not made at a
 * surprise removal but at the removal that follows it); RemoveQuarantine
 * 1 has the final teardown quarantine without
 * trying a disconnect, as a client that cannot silence its device must;
 * with KeepByDevice 1 a quarantine keeps the image by a device object of
 * the driver's own instead of a NULL DriverUnload. After a quarantine
 * made with GoneLeg or RemoveQuarantine a thread of the image waits for
 * the last function device object to go, and five seconds more, then
 * checks that the vector is still held and says that it ran.
 *
 * Test stimuli, emulator only: Rebalance (DWORD, a count) asks the PnP
 * manager for that many resource rebalances of the device after a
 * start (PNP_DEVICE_RESOURCE_REQUIREMENTS_CHANGED); LatePing (DWORD, seconds)
 * pings a live connection again that long after the start; DriveIrq
 * (DWORD, an ISA IRQ) toggles that IRQ through QEMU's pc-testdev (port
 * 2000h plus the IRQ: hw/misc/pc-testdev.c) every 10 ms, during the claim
 * (DriveWhen bit 0: the listen must hear it) or for a second after the
 * first pings (bit 1: with IsaBrake low the brake must trip). With two
 * functions on a shared claim, SharedRace 1 pings both at once from two
 * threads (every ping must arrive and the brake must not trip) and
 * SharedShrink 1 drives the claimed
 * input until the run lies between the one-member and the two-member
 * threshold, takes the other member off the claim and drives one more
 * edge (the brake must trip). ExpectPic 1 says the guest runs a PIC-mode
 * HAL: every claim and connect must be refused with HAL_UNSUPPORTED.
 * ExpectClaim (DWORD, a status) is the status the claim must fail with
 * (an override onto a configured IRQ: 4, NO_VECTORS); ExpectFull 1 adds
 * that some IRQ's reason must be FULL (a third function on a claim);
 * ExpectMembers (DWORD) is the member count a successful claim must
 * report (1: an IRQ of its own; 2: joined, and the IRQ's reason must be
 * JOINED). ExpectIrq (DWORD) is the IRQ or input a claim must give,
 * ExpectPools the pools it must report as scanned, ExpectEnd the highest
 * upper input found (FFFFFFFFh: none) and ExpectHigh (REG_BINARY, pairs
 * of an input and a reason) what the result must say about upper inputs.
 * IsaHighBudget (DWORD) is the claim's HighBudget; ExpectNew and
 * ExpectSpent (DWORD) what the result's HighNew and HighSpent must be.
 * Exhaust (DWORD, a count; a disposable guest only) makes this driver
 * itself translate that many upper inputs from 24 up, as a driver that
 * translates wholesale would: before the claim (ExhaustWhen 0) or between
 * the claim and its connect (ExhaustWhen 1); ExpectConnect (DWORD, a
 * status) is what that connect must then return, with the claim released
 * after it.
 * HostDrive (DWORD, milliseconds) opens a window after the first pings in
 * which the host drives the claimed input through the emulator (a test
 * line of the machine; the driver only waits and counts): ExpectStray is
 * the exact number of unclaimed entries the window must show (a held
 * line: 1), ExpectBrake 1 says the brake must have tripped by its end.
 * SharedLate 1 has each member in turn raise its own interrupt
 * from inside its routine when it is entered for the other member's
 * message, just before it returns FALSE: every such late event must
 * still be delivered. Race (DWORD, rounds; RacePeriod, RaceStep and
 * RaceHold in milliseconds) replaces the sequence by claims and connects
 * made at instants of the system clock, for a second driver with its own
 * copy of the library doing the same at the same moment; build.cmd builds
 * that second driver, msgtes2.sys, from this file. A
 * system resume re-arms a live connection from the D0 path and pings it.
 *
 * Built with MSGTEST_THREAD_LEGS (msgtesta.sys from the default build and
 * msgtestb.sys from the hosted one; installed under the names and with the
 * INFs of msgtest.sys and msgtesth.sys) the start also runs the legs of
 * design record 01, section 11.10, through the header's two test hooks:
 * a connection whose processor is the highest of the line's affinity,
 * made, re-armed, run and ended by a caller bound to the lowest; a drain
 * that is made not to count, at a disconnect and (hosted build) in the
 * unwind of a connect whose arm fails after its enable, on the function's
 * own line and on a claimed one; and the refusals of a caller that the
 * copy takes for its own thread.
 *
 * The edu device's registers are from its specification, docs/specs/edu.rst
 * in the QEMU tree (https://www.qemu.org/docs/master/specs/edu.html): BAR0
 * MMIO, 00h identification, 24h interrupt status, 60h interrupt raise (the
 * value written is ORed into the status), 64h interrupt acknowledge (the
 * bits written are cleared; the INTx line drops when none is left). It has
 * a one-vector MSI capability.
 *
 * It also drives QEMU's rocker device (1B36:0006) as a function with no
 * INTx pin at all: MSI-X only, and a write of a vector number to its
 * register 20h (TEST_IRQ, hw/net/rocker/rocker_hw.h) raises that vector.
 * Such a device has no line for design record 01 to borrow, which is
 * the case design record 05's ISA claim is meant for.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <ntddk.h>
#include <stdarg.h>

#if defined(MSGTEST_HOSTED)
#define MSI4NT_LOADS_ON_9X
#define MSI4NT_NO_NATIVE
#endif
#define MSI4NT_TRACE(args) MtTrace args
#if defined(MSGTEST_LEGACY)
/* The legacy build (MSI4NT_CLASSIC_NT; design record 01, section 7.5,
 * point 9): the library's legacy build in this WDM driver, for the legs
 * of its thread on 2000 and XP (msgtestl.sys). The claim-specific legs,
 * settings and stimuli remain in the WDM test image. */
#define MSI4NT_CLASSIC_NT
#define MT_ISA 0
#else
#define MT_ISA 1
#endif
#define MT_OWN_FLAGS (MSGIRQ_CONNECT_FLAG_PIN_PRIVATE | MSGIRQ_CONNECT_FLAG_NO_ISA)
#define MSI4NT_IMPLEMENTATION

static VOID MtTrace(const char *Format, ...);

#if defined(MSGTEST_THREAD_LEGS)
/* The header's test hooks (design record 01, section 11.10): which
 * processor a connect takes, and whether a drain counts. */
#define MSI4NT_TEST_BUILD
static ULONG MtTargetHighest;           /* non-zero: the highest processor of the line's affinity */
static ULONG MtDrainReject;             /* non-zero: a drain does not count */
static ULONG MtDrainSeen;               /* drains asked for */
static ULONG MtDrainRejected;           /* drains made not to count */
static ULONG MtDrainHook(VOID);
#define MSI4NT_TEST_TARGET_HIGHEST (MtTargetHighest != 0)
#define MSI4NT_TEST_DRAIN_REJECT MtDrainHook()
static volatile ULONG MtIsrCpus;        /* a bit for each processor the message routine ran on */
#endif
#if defined(MSGTEST_Q3_LEGS)
/* The two readings of roadmap Q3 that close Phase 2 (design record 01,
 * section 2, "The roll-back and the EOI, read"): msgtestq.sys, the hosted
 * build, so that the pool and the configuration access are this
 * driver's and can be made to fail. The header's hook makes the IDT
 * confirmation fail (x86). */
#if !defined(MSGTEST_HOSTED) || defined(MSGTEST_THREAD_LEGS) || defined(MSGTEST_BENCH)
#error "msgtest.c: MSGTEST_Q3_LEGS is for the hosted build, without the thread's legs"
#endif
#define MSI4NT_TEST_BUILD
#if defined(_X86_)
static ULONG MtIdtReject;               /* non-zero: the IDT confirmation counts as failed */
#define MSI4NT_TEST_IDT_REJECT (MtIdtReject != 0)
#endif
static ULONG MtAllocFail;               /* n: the n-th allocation from now fails, once */
static LONG MtAllocLive;                /* blocks the library holds */
#endif

/* This WDM driver makes PnP requests even when its library uses a
 * hosted or classic configuration route. */
#define MSGIRQP_SAMPLE_PNP
#include "msi4nt.h"

#define MT_TAG 'tsMm'

/* A test build of the unattended runs, and no build of this directory:
 * only test/qemu/filter/build.cmd defines M4NFLT_TEST_REQUIREMENTS and
 * names the directory of this file, which is test scaffolding of that
 * directory (MPL-2.0, in no release). With it the driver changes
 * its device's resource requirements when the test filter's program has
 * asked for that (docs/contributing/build-and-test.md, "The test
 * filter"). A build without the macro has none of it. */
#if defined(M4NFLT_TEST_REQUIREMENTS)
#include "m4nreq.h"
#endif

/* Exported by every NT kernel; the 2000 DDK's ntddk.h does not declare it. */
NTSYSAPI NTSTATUS NTAPI ZwWaitForSingleObject(HANDLE Handle, BOOLEAN Alertable, PLARGE_INTEGER Timeout);

/* The second debug console's port: a second copy of this driver, built
 * under another name for the legs with several drivers (record 05,
 * section 2.10), writes to a port of its own so that the two logs do not
 * mix. */
#ifndef MSGTEST_PORT
#define MSGTEST_PORT 0x402
#endif

#if defined(_X86_)
/* Exported by 2000's kernel; the 2000 DDK's ntddk.h does not declare them. */
NTKERNELAPI VOID NTAPI KeSetSystemAffinityThread(KAFFINITY Affinity);
NTKERNELAPI VOID NTAPI KeRevertToUserAffinityThread(VOID);
#if defined(MSI4NT_X86) && !defined(MSGTEST_LEGACY)
#include "resolve.h"
#endif

#endif

#define EDU_ID          0x00
#define EDU_IRQ_STATUS  0x24
#define EDU_IRQ_RAISE   0x60
#define EDU_IRQ_ACK     0x64

#define ROCKER_ID       0x00061B36UL     /* vendor 1B36, device 0006 */
#define ROCKER_TEST_IRQ 0x20

#define MT_PINGS        1000
#define MT_SHORT_PINGS  100
#define MT_CYCLES       20

typedef struct _MT_DEV {
    PDEVICE_OBJECT Fdo;
    PDEVICE_OBJECT Lower;
    PDEVICE_OBJECT Pdo;
    PUCHAR Bar;
    ULONG BarBytes;
    MSGIRQ_LINE_RESOURCE Line;
    BOOLEAN HaveLine;
    ULONG Bus, Dev, Func;
    MSGIRQ_CONFIG_ACCESS Access;
    PMSGIRQ_MESSAGE_INFO Info;
    PKINTERRUPT LineObject;
    KDPC Dpc;
    KEVENT Event;
    volatile LONG IsrCount;
    volatile LONG LineCount;
    volatile LONG DpcPending;           /* queued or running DPCs (the rundown) */
    volatile LONG DpcCount;
    volatile LONG NoStatus;             /* message ISR calls with no edu status */
    volatile LONG QuietCount;
    ULONG Fails;
    BOOLEAN Rocker;                     /* the pinless MSI-X device */
    volatile LONG Expected;             /* rocker: raised and not yet taken */
    volatile LONG SharedRefs;           /* other functions' shared tests using this one */
    BOOLEAN Stopping;
    /* The ISA claim (design record 05, section 2) */
    ULONG Isa;
#if MT_ISA
    ULONG IsaAuto;
    UCHAR IsaOrder[MSGIRQ_ISA_MAX_CANDIDATES];
#endif
    ULONG IsaOrderCount;
    ULONG IsaQuiet;
    ULONG IsaQuarantine;
    ULONG IsaOverride;
    ULONG IsaShare;
    ULONG IsaBrake;
    ULONG IsaExclude, IsaMaxMembers, IsaJoinFirst;
    ULONG IsaPools, IsaHighFirst, IsaHighLast, IsaHighIoApics, IsaV1;
#if MT_ISA
    UCHAR IsaHighExclude[2 * MSGIRQ_HIGH_MAX_EXCLUDES];
#endif
    ULONG IsaHighExcludeBytes;
    ULONG ExpectIrq, ExpectPools, ExpectEnd, ExpectStray, ExpectBrake, HostDrive;
    ULONG IsaHighBudget, ExpectNew, ExpectSpent, Exhaust, ExhaustWhen, ExpectConnect;
    UCHAR ExpectHigh[32];
    ULONG ExpectHighBytes;
#if MT_ISA
    MSGIRQ_ISA_RESULT IsaResult;        /* the start's claim, as the library filled it */
#endif
    ULONG IsaStatus;
    ULONG IsaIrq;
    ULONG IsaDriveReason;               /* the claim's reason for DriveIrq */
    ULONG SharedRace, SharedShrink, ExpectPic, ExpectClaim;
    ULONG SharedLate, ExpectFull, ExpectMembers;
    ULONG IsaMembers;                   /* the claim's result */
    BOOLEAN IsaSawFull, IsaSawJoined;
    volatile LONG LateRaise;            /* raises still to make from the routine (SharedLate) */
    BOOLEAN IsaClaimed;
    BOOLEAN Quarantined;                /* not started again this boot */
    ULONG QueryState;                   /* 0, 1: the query released the connection, 2: it refused */
    ULONG SelfQuery, FailStop;
    BOOLEAN FailConfig;                 /* configuration access fails (hosted build's route) */
    BOOLEAN Failed;                     /* delivery could not be restored: PNP_DEVICE_FAILED */
    BOOLEAN LateWas;                    /* the late ping was pending when the function was quiesced */
    /* Stimuli */
    ULONG DriveIrq, DriveWhen;
    KTIMER DriveTimer;
    KDPC DriveDpc;
    BOOLEAN Driving;
    volatile LONG DriveLevel;
    volatile LONG DriveEdges;
    ULONG Rebalance;
    BOOLEAN RebalanceAsk;
    ULONG LatePing;
    BOOLEAN LateRunning;
    KEVENT LateStop;
    KEVENT LateDone;
    PIO_WORKITEM ResumeItem;
    volatile LONG ResumeQueued;         /* a D0 work item is queued or running */
    volatile LONG ResumeClosed;         /* the stop has begun: queue no more */
    ULONG Resumes;
    PIRP ResumeIrp;                     /* the D0 IRP the work item holds, and completes */
    volatile LONG PowerRefs;            /* power IRPs between their dispatch and the last use of this
                                           extension by their completion routine, callback or work item */
    volatile LONG OutOfD0;              /* a set-power out of D0 has gone down, and no D0 has come back */
    volatile LONG ResumesAsked;         /* D0 IRPs kept for the work item */
    LONG DxSeen;                        /* ResumesAsked at the last set-power out of D0 */
    ULONG Race, RacePeriod, RaceStep, RaceHold;
    ULONG EnumDump;
    ULONG BenchStripAll;                /* bench: XP takes 2000's route (a start with no line, for a test) */
    PVOID RaceThread;                   /* the thread object, referenced; NULL: none */
    KEVENT RaceStop;
    ULONG PmLeg;                        /* the power-state and absent-only legs (records 04 s7, 01 s2) */
    BOOLEAN FakeAbsent;                 /* hosted build: the route answers all ones (a simulated removal) */
    ULONG FailAfterEnable;              /* hosted build: 1 armed, 2 the next read fails (the thread's legs) */
    ULONG MsiCap;                       /* the MSI capability's offset, for FailAfterEnable */
    /* The legs of roadmap Q3, Q15, Q16 and Q14, each off unless its value is set */
    ULONG HeldLeg;                      /* Q3: messages held while IRQL is raised; the other mode */
    ULONG RollLeg;                      /* Q3: a connect made to fail at each step, and what it leaves */
    ULONG EoiLeg;                       /* Q3: one EOI for a message (with the emulator's trace) */
    ULONG CfgCount, CfgFailAt;          /* RollLeg: configuration accesses counted; the one that fails */
    volatile LONG EoiOn;                /* EoiLeg: the routine reads the in-service bit and queues no DPC */
    ULONG EoiVector;
    volatile LONG EoiInService;         /* EoiLeg: entries of the routine with the vector in service */
    ULONG IdtLeg;                       /* Q15: the IDT gate of the connection */
    ULONG GoneLeg;                      /* Q16: the configuration routes at a removal, and its end */
    ULONG GoneLate;                     /* Q16: the final teardown at the removal, not the surprise removal */
    ULONG RemoveQuarantine;             /* Q14: quarantine at the removal, no disconnect tried */
    ULONG KeepByDevice;                 /* Q14: the image kept by a device object, DriverUnload left */
    volatile LONG IsrIrql;              /* the IRQL the message routine last ran at */
    ULONG GoneStatus;                   /* the final teardown's last disconnect status */
    BOOLEAN GoneQuarantined;            /* the final teardown quarantined */
} MT_DEV;

static BOOLEAN MtQueryStop(MT_DEV *d);
static VOID MtCancelStop(MT_DEV *d);
#if MT_ISA
static VOID MtPoolChecks(MT_DEV *d);
#endif
static VOID MtReadSettings(MT_DEV *d);

#define MT_MAX_DEVS 4
/* Started functions, for the shared tests. A function found here is held
 * by its SharedRefs until the test is done; its stop marks it Stopping
 * under MtDevsLock and waits for the references to drain before it
 * disconnects, unmaps or is deleted. */
static MT_DEV *MtDevs[MT_MAX_DEVS];
static KEVENT MtDevsLock;
/* One function's shared tests at a time. */
static KEVENT MtSharedLock;
/* The driver's RegistryPath, copied in DriverEntry. */
static WCHAR MtRegPathText[256];
static UNICODE_STRING MtRegPath;

/* ------------------------------------------------------------------ */
/* Output: the debug console at port E9h, and DbgPrint                 */
/* ------------------------------------------------------------------ */

#if defined(MSGTEST_BENCH)
/* The bench build (msgbench.sys, for real machines) writes no port of its
 * own: a port that is a debug console in the emulator can be a chipset
 * register on a board (the library's claim still reads the ELCR, as in any
 * client). Lines go to a buffer instead, which MtFlush
 * appends to \SystemRoot\MSGBENCH.LOG at PASSIVE_LEVEL. Any IRQL may
 * append: the space is reserved with one interlocked add, and what does
 * not fit is counted and dropped. */
#define MT_LOG_BYTES 65536
static char MtLog[MT_LOG_BYTES];
static volatile LONG MtLogUsed;         /* bytes reserved, may pass MT_LOG_BYTES */
static ULONG MtLogFlushed;              /* bytes in the file (under MtLogLock) */
static BOOLEAN MtLogFullNoted;
static KEVENT MtLogLock;

static VOID MtPuts(const char *s)
{
    LONG n = 0;
    LONG at;
    LONG i;

    for (i = 0; s[i] != 0; i++) {
        n += (s[i] == '\n') ? 2 : 1;            /* CR LF, for Notepad */
    }
    if (n == 0) {
        return;
    }
    at = InterlockedExchangeAdd((PLONG)&MtLogUsed, n);
    for (i = 0; *s != 0 && at < MT_LOG_BYTES; s++) {
        if (*s == '\n') {
            MtLog[at++] = '\r';
            if (at >= MT_LOG_BYTES) {
                break;
            }
        }
        MtLog[at++] = *s;
    }
}

/* The buffer's new bytes, appended to the log file. PASSIVE_LEVEL only;
 * a failure leaves them for the next call. */
static VOID MtFlush(VOID)
{
    static const char full[] = "\r\nMB: log buffer full: later lines of this load are lost\r\n";
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK iosb;
    LARGE_INTEGER end;
    HANDLE h;
    ULONG used;
    BOOLEAN wasFull;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) {
        return;
    }
    KeWaitForSingleObject(&MtLogLock, Executive, KernelMode, FALSE, NULL);
    used = (ULONG)MtLogUsed;
    wasFull = (BOOLEAN)(used > MT_LOG_BYTES);
    if (wasFull) {
        used = MT_LOG_BYTES;
    }
    {
        /* Only the completed prefix: every logged byte is non-zero and
         * the buffer starts zeroed, so the first zero byte is a
         * reservation still being written (by any CPU, at any IRQL). */
        ULONG k;

        for (k = MtLogFlushed; k < used && MtLog[k] != 0; k++) {
        }
        if (k < used) {
            used = k;
            wasFull = FALSE;
        }
    }
    if (used > MtLogFlushed || (wasFull && !MtLogFullNoted)) {
        RtlInitUnicodeString(&name, L"\\SystemRoot\\MSGBENCH.LOG");
        InitializeObjectAttributes(&oa, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        if (NT_SUCCESS(ZwCreateFile(&h, FILE_APPEND_DATA | SYNCHRONIZE, &oa, &iosb, NULL, FILE_ATTRIBUTE_NORMAL,
                                    FILE_SHARE_READ, FILE_OPEN_IF,
                                    FILE_SYNCHRONOUS_IO_NONALERT | FILE_WRITE_THROUGH | FILE_NON_DIRECTORY_FILE,
                                    NULL, 0))) {
            end.HighPart = -1;
            end.LowPart = FILE_WRITE_TO_END_OF_FILE;
            if (used > MtLogFlushed &&
                NT_SUCCESS(ZwWriteFile(h, NULL, NULL, NULL, &iosb, &MtLog[MtLogFlushed], used - MtLogFlushed,
                                       &end, NULL))) {
                MtLogFlushed = used;
            }
            if (wasFull && !MtLogFullNoted && MtLogFlushed == used &&
                NT_SUCCESS(ZwWriteFile(h, NULL, NULL, NULL, &iosb, (PVOID)full, sizeof(full) - 1, &end, NULL))) {
                MtLogFullNoted = TRUE;
            }
            ZwClose(h);
        }
    }
    KeSetEvent(&MtLogLock, 0, FALSE);
}
#else
/* Port E9h, and 402h for a guest with QEMU's pc-testdev, whose ports
 * E8h-EBh shadow a debug console at E9h (emulator only). */
static VOID MtPuts(const char *s)
{
    while (*s != 0) {
        WRITE_PORT_UCHAR((PUCHAR)0xE9, (UCHAR)*s);
        WRITE_PORT_UCHAR((PUCHAR)MSGTEST_PORT, (UCHAR)*s);
        s++;
    }
}

#define MtFlush()
#endif

static VOID MtPutHex(ULONG v, ULONG digits)
{
    char buf[9];
    ULONG i;

    if (digits > 8) {
        digits = 8;
    }
    for (i = 0; i < digits; i++) {
        buf[digits - 1 - i] = "0123456789abcdef"[v & 0xF];
        v >>= 4;
    }
    buf[digits] = 0;
    MtPuts(buf);
}

static VOID MtPutDec(ULONG v)
{
    char buf[11];
    ULONG i = 10;

    buf[10] = 0;
    do {
        buf[--i] = (char)('0' + v % 10);
        v /= 10;
    } while (v != 0 && i > 0);
    MtPuts(&buf[i]);
}

/* A small formatter for the library's trace and this driver's lines:
 * %s, %lu/%u (decimal), %lx/%x (hex), %02lx/%08lx (hex, width). */
static VOID MtVPrint(const char *f, va_list ap)
{
    ULONG width;

    for (; *f != 0; f++) {
        if (*f != '%') {
            char c[2];
            c[0] = *f;
            c[1] = 0;
            MtPuts(c);
            continue;
        }
        f++;
        width = 0;
        while (*f >= '0' && *f <= '9') {
            width = width * 10 + (ULONG)(*f - '0');
            f++;
        }
        if (*f == 'l') {
            f++;
        }
        if (*f == 's') {
            MtPuts(va_arg(ap, const char *));
        } else if (*f == 'u' || *f == 'd') {
            MtPutDec(va_arg(ap, ULONG));
        } else if (*f == 'x') {
            MtPutHex(va_arg(ap, ULONG), width ? width : 8);
        } else if (*f == 0) {
            break;
        }
    }
}

static VOID MtTrace(const char *Format, ...)
{
    va_list ap;

    va_start(ap, Format);
    MtVPrint(Format, ap);
    va_end(ap);
}

static VOID MtResult(MT_DEV *d, const char *Name, BOOLEAN Pass, ULONG Detail)
{
    MtTrace("MT: %s %s %08lx\n", Name, Pass ? "PASS" : "FAIL", Detail);
    if (!Pass && d != NULL) {
        d->Fails++;
    }
    MtFlush();
}

/* ------------------------------------------------------------------ */
/* The library's event history (design record 08)                      */
/* ------------------------------------------------------------------ */

/* Read at DISPATCH_LEVEL into this image's data (non-paged), so the read
 * at a raised IRQL is exercised; printed at PASSIVE_LEVEL. */
static MSGIRQ_EVENT MtHistBuf[64];
static ULONG MtHistLast;                /* the last sequence number printed */
static ULONG MtHistSeen;                /* the kinds seen, a bit each (1 << kind) */
static KEVENT MtHistLock;               /* one reader of the above at a time (passive) */

static const char *MtEventName(ULONG Kind)
{
    static const char *n[] = { "?", "INIT", "CONNECT", "DISCONNECT", "REARM", "CLAIM", "CLAIM_WHY",
                               "CLAIM_HIGH", "RELEASE", "REFUSED", "KEPT", "BRAKE", "STRAY", "SWALLOWED",
                               "PUBFAIL", "CLIENT", "CLAIM_STOP" };
    if (Kind == MSGIRQ_EVENT_ABSENT_ONLY) {
        return "ABSENT_ONLY";                   /* msi4nt's own range (record 08) */
    }
    if (Kind == MSGIRQ_EVENT_UNINIT) {
        return "UNINIT";
    }
    return (Kind < sizeof(n) / sizeof(n[0])) ? n[Kind] : "?";
}

/* The history's time unit: the interrupt time, except in the legacy
 * build, whose history has no time stamps (KeQueryInterruptTime is not
 * in NT 4.0's kernel; docs/using/integration.md, "Imports"). */
#if defined(MSI4NT_CLASSIC_NT)
#define MT_HIST_UNIT MSGIRQ_TIME_NONE
#else
#define MT_HIST_UNIT MSGIRQ_TIME_NT
#endif

/* The new events since the last call, printed, with their checks: each
 * number after the one before, a known kind, the read's own counts. */
static VOID MtHistory(MT_DEV *d, const char *When)
{
    MSGIRQ_HISTORY h;
    ULONG st;
    ULONG k;
    ULONG rounds = 0;
    BOOLEAN ok = TRUE;
    KIRQL old;

    KeWaitForSingleObject(&MtHistLock, Executive, KernelMode, FALSE, NULL);
    RtlZeroMemory(&h, sizeof(h));
    for (;;) {
        h.Size = sizeof(h);
        KeRaiseIrql(DISPATCH_LEVEL, &old);
        st = MsgIrqReadHistory(MtHistLast, MtHistBuf, 64, &h);
        KeLowerIrql(old);
        if (st != MSGIRQ_STATUS_OK) {
            ok = FALSE;
            break;
        }
        for (k = 0; k < h.Count; k++) {
            const MSGIRQ_EVENT *e = &MtHistBuf[k];
            ULONG kind = MSGIRQ_EVENT_KIND(e->Kind);

            MtTrace("MT: hist #%lu t %08lx:%08lx %s%s %lu:%lu.%lu %08lx %08lx %08lx %08lx\n", e->Sequence,
                    e->TimeHigh, e->TimeLow, MtEventName(kind), (e->Kind & MSGIRQ_EVENT_COPY) ? " (copy)" : "",
                    (ULONG)(e->Location >> 8), (ULONG)((e->Location >> 3) & 31), (ULONG)(e->Location & 7),
                    e->Arg[0], e->Arg[1], e->Arg[2], e->Arg[3]);
            if ((MtHistLast != 0 && (LONG)(e->Sequence - MtHistLast) <= 0) || kind == 0 ||
                (kind > 16 && kind != MSGIRQ_EVENT_ABSENT_ONLY && kind != MSGIRQ_EVENT_UNINIT) ||
                (e->Kind & 0x7F00) != 0) {
                ok = FALSE;
            }
            MtHistLast = e->Sequence;
            if (kind < 32) {
                MtHistSeen |= 1UL << kind;
            }
        }
        if (h.Count < 64 || ++rounds > 8) {
            break;
        }
    }
    /* Newest is the read's own snapshot; a fold after it may give the
     * newest record copied a later number. */
    if (ok && (h.Capacity != 64 || h.TimeUnit != MT_HIST_UNIT || (LONG)(MtHistLast - h.Newest) < 0)) {
        ok = FALSE;
    }
    MtTrace("MT: history %s: newest %lu skipped %lu overwritten %lu written %lu unit %lu seen %08lx\n", When,
            h.Newest, h.Skipped, h.Overwritten, h.Written, h.TimeUnit, MtHistSeen);
    /* A passive read with no buffer: the poll, and a calm point that
     * copies the history into the registry. */
    h.Size = sizeof(h);
    st = MsgIrqReadHistory(0, NULL, 0, &h);
    KeSetEvent(&MtHistLock, 0, FALSE);
    MtResult(d, "history-read", (BOOLEAN)(ok && st == MSGIRQ_STATUS_OK && h.Count == 0), MtHistLast);
}

/* Two refusals the history must show as the copy's own (record 08): a
 * re-arm of nothing, and a query above its IRQL. */
static VOID MtHistRefusals(MT_DEV *d)
{
    MSGIRQ_CONNECT_PARAMS p;
    MSGIRQ_CAPABILITIES caps;
    MSGIRQ_HISTORY h;
    ULONG a;
    ULONG b;
    ULONG k;
    ULONG found = 0;
    KIRQL old;

    RtlZeroMemory(&p, sizeof(p));
    p.Version = MSGIRQ_CONNECT_MESSAGE_BASED;
    p.MessageBased.Bus = d->Bus;
    p.MessageBased.Dev = d->Dev;
    p.MessageBased.Func = d->Func;
    KeWaitForSingleObject(&MtHistLock, Executive, KernelMode, FALSE, NULL);
    a = MsgIrqReArm(NULL);
    KeRaiseIrql(DISPATCH_LEVEL, &old);
    b = MsgIrqQuery(&p, &caps);
    h.Size = sizeof(h);
    (VOID)MsgIrqReadHistory(MtHistLast, MtHistBuf, 64, &h);
    KeLowerIrql(old);
    for (k = 0; k < h.Count; k++) {
        const MSGIRQ_EVENT *e = &MtHistBuf[k];

        if (e->Kind == (MSGIRQ_EVENT_REFUSED | MSGIRQ_EVENT_COPY) && e->Location == 0 &&
            (e->Arg[0] & 0xFFFF) == MSGIRQ_STATUS_INVALID_PARAMETER) {
            if (e->Arg[1] == MSGIRQ_CALL_REARM && e->Arg[2] == 0) {
                found |= 1;
            } else if (e->Arg[1] == MSGIRQ_CALL_QUERY && e->Arg[2] == MSGIRQ_DETAIL_IRQL &&
                       e->Arg[3] == DISPATCH_LEVEL) {
                found |= 2;
            }
        }
    }
    KeSetEvent(&MtHistLock, 0, FALSE);                  /* MtHistory prints them next */
    MtResult(d, "history-refusals",
             (BOOLEAN)(a == MSGIRQ_STATUS_INVALID_PARAMETER && b == MSGIRQ_STATUS_INVALID_PARAMETER && found == 3),
             found);
}

/* ------------------------------------------------------------------ */
/* Configuration access through the PDO stack (the hosted build's       */
/* ConfigAccess, and this driver's own checks)                          */
/* ------------------------------------------------------------------ */

static ULONG MtConfigEx(MT_DEV *d, BOOLEAN Read, ULONG Offset, PVOID Buffer, ULONG Length, NTSTATUS *Status);

static ULONG MtConfig(MT_DEV *d, BOOLEAN Read, ULONG Offset, PVOID Buffer, ULONG Length)
{
    NTSTATUS status;

    return MtConfigEx(d, Read, Offset, Buffer, Length, &status);
}

/* The same, with the request's status (the removal leg's record). */
static ULONG MtConfigEx(MT_DEV *d, BOOLEAN Read, ULONG Offset, PVOID Buffer, ULONG Length, NTSTATUS *Status)
{
    IO_STATUS_BLOCK io;

    MsgIrqpPnpConfigRequest(d->Pdo, Read, Offset, Buffer, Length, &io);
    *Status = io.Status;
    return NT_SUCCESS(io.Status) ? (ULONG)io.Information : 0;
}

static ULONG __stdcall MtConfigRead(PVOID Context, ULONG Offset, PVOID Buffer, ULONG Length)
{
    if (++((MT_DEV *)Context)->CfgCount == ((MT_DEV *)Context)->CfgFailAt) {
        return 0;                               /* the RollLeg's one failing access */
    }
    if (((MT_DEV *)Context)->FailConfig) {
        return 0;                               /* the FailStop stimulus */
    }
    if (((MT_DEV *)Context)->FailAfterEnable == 2) {
        ((MT_DEV *)Context)->FailAfterEnable = 0;
        return 0;                               /* the first read after MSI Enable was written, once */
    }
    if (((MT_DEV *)Context)->FakeAbsent) {
        RtlFillMemory(Buffer, Length, 0xFF);    /* the PmLeg's simulated removal */
        return Length;
    }
    return MtConfig((MT_DEV *)Context, TRUE, Offset, Buffer, Length);
}

static ULONG __stdcall MtConfigWrite(PVOID Context, ULONG Offset, PVOID Buffer, ULONG Length)
{
    if (++((MT_DEV *)Context)->CfgCount == ((MT_DEV *)Context)->CfgFailAt) {
        return 0;                               /* the RollLeg's one failing access */
    }
    if (((MT_DEV *)Context)->FailConfig) {
        return 0;
    }
    if (((MT_DEV *)Context)->FailAfterEnable == 1 && Length == 2 &&
        Offset == ((MT_DEV *)Context)->MsiCap + 2 && (*(USHORT *)Buffer & 1) != 0) {
        ((MT_DEV *)Context)->FailAfterEnable = 2;       /* this write is made; the read after it fails */
    }
    return MtConfig((MT_DEV *)Context, FALSE, Offset, Buffer, Length);
}

#if defined(MSGTEST_HOSTED) && defined(MSI4NT_X86)
static PVOID (NTAPI *MtFind)(PUNICODE_STRING Name);

static VOID MtFindLookup(VOID)
{
    UNICODE_STRING name;
    PFILE_OBJECT file;
    PDEVICE_OBJECT device;
    KEVENT event;
    IO_STATUS_BLOCK iosb;
    MSI4HLPR_QUERY q;
    MSI4HLPR_REPLY r;
    PIRP irp;
    NTSTATUS st;

    MtFind = NULL;
    /* Apply the WDM floor before probing for the test driver's resolver. */
    if (!IoIsWdmVersionAvailable(1, 0x10))
        return;
    RtlInitUnicodeString(&name, MSI4HLPR_DEVICE_NAME);
    st = IoGetDeviceObjectPointer(&name, FILE_READ_DATA, &file, &device);
    if (!NT_SUCCESS(st))
        return;
    RtlZeroMemory(&q, sizeof(q));
    RtlZeroMemory(&r, sizeof(r));
    q.Size = sizeof(q);
    q.Magic = MSI4HLPR_MAGIC;
    q.Version = MSI4HLPR_VERSION;
    KeInitializeEvent(&event, NotificationEvent, FALSE);
    iosb.Status = STATUS_UNSUCCESSFUL;
    iosb.Information = 0;
    irp = IoBuildDeviceIoControlRequest(MSI4HLPR_IOCTL_QUERY, device, &q, sizeof(q),
                                       &r, sizeof(r), TRUE, &event, &iosb);
    if (irp != NULL) {
        st = IoCallDriver(device, irp);
        if (st == STATUS_PENDING) {
            (VOID)KeWaitForSingleObject(&event, Executive, KernelMode, FALSE, NULL);
            st = iosb.Status;
        }
        if (NT_SUCCESS(st) && iosb.Information == sizeof(r) &&
            r.Size == sizeof(r) && r.Magic == MSI4HLPR_MAGIC &&
            r.Version == MSI4HLPR_VERSION && r.Reserved == 0 && r.FindRoutine != NULL)
            MtFind = (PVOID (NTAPI *)(PUNICODE_STRING))r.FindRoutine;
    }
    ObDereferenceObject(file);
}
#endif

static PVOID MtSystemRoutine(PUNICODE_STRING Name)
{
#if defined(MSGTEST_LEGACY)
    PVOID p = MsgIrqpClassicFind(MSGIRQP_MOD_KERNEL, (const char *)"MmGetSystemRoutineAddress");
    return p != NULL ? ((PVOID (NTAPI *)(PUNICODE_STRING))p)(Name) : NULL;
#else
    return MsgIrqpResolve(Name->Buffer);
#endif
}

#if defined(MSGTEST_HOSTED)
static PVOID __stdcall MtResolve(PVOID HostContext, PCWSTR Name)
{
    UNICODE_STRING s;

    UNREFERENCED_PARAMETER(HostContext);
    RtlInitUnicodeString(&s, Name);
    #if defined(MSI4NT_X86)
    return MtFind != NULL ? MtFind(&s) : NULL;
#else
    return MmGetSystemRoutineAddress(&s);
#endif
}

static PVOID __stdcall MtAllocate(PVOID HostContext, ULONG Bytes)
{
    UNREFERENCED_PARAMETER(HostContext);
#if defined(MSGTEST_Q3_LEGS)
    if (MtAllocFail != 0 && --MtAllocFail == 0) {
        return NULL;                            /* the RollLeg's one failing allocation */
    }
    InterlockedIncrement(&MtAllocLive);
#endif
    return ExAllocatePoolWithTag(NonPagedPool, Bytes, MT_TAG);
}

static VOID __stdcall MtFree(PVOID HostContext, PVOID Block)
{
    UNREFERENCED_PARAMETER(HostContext);
#if defined(MSGTEST_Q3_LEGS)
    InterlockedDecrement(&MtAllocLive);
#endif
    ExFreePool(Block);
}
#endif

/* The MSI (or, without one, MSI-X) capability's Message Control, its
 * Enable bit normalised to bit 0, and the command register, for the
 * checks after connect and disconnect. */
static BOOLEAN MtMsiState(MT_DEV *d, USHORT *Control, USHORT *Command)
{
    UCHAR ptr;
    UCHAR id;
    ULONG n;

    *Control = 0;
    if (MtConfig(d, TRUE, 0x04, Command, 2) != 2 || MtConfig(d, TRUE, 0x34, &ptr, 1) != 1) {
        return FALSE;
    }
    for (n = 0; n < 48 && ptr >= 0x40; n++) {
        ptr &= 0xFC;
        if (MtConfig(d, TRUE, ptr, &id, 1) != 1) {
            return FALSE;
        }
        if (id == 0x05 || (id == 0x11 && d->Rocker)) {
            if (MtConfig(d, TRUE, ptr + 2UL, Control, 2) != 2) {
                return FALSE;
            }
            if (id == 0x11) {
                *Control = (USHORT)((*Control & 0x8000) ? (*Control | 1) : (*Control & ~1));
            }
            return TRUE;
        }
        if (MtConfig(d, TRUE, ptr + 1UL, &ptr, 1) != 1) {
            return FALSE;
        }
    }
    return FALSE;
}

/* Interrupt Disable cleared, as a client does before it connects INTx
 * after a disconnect: the library's teardown leaves the bit set. */
static BOOLEAN MtClearIntd(MT_DEV *d)
{
    USHORT cmd;

    if (MtConfig(d, TRUE, 0x04, &cmd, 2) != 2) {
        return FALSE;
    }
    cmd &= (USHORT)~0x0400;
    return (MtConfig(d, FALSE, 0x04, &cmd, 2) == 2) ? TRUE : FALSE;
}

/* ------------------------------------------------------------------ */
/* The edu device: ISRs and the ping loop                              */
/* ------------------------------------------------------------------ */

#if defined(MSGTEST_BENCH)
/* The bench build never maps or touches the function's registers. */
static ULONG MtRead(MT_DEV *d, ULONG Off)
{
    UNREFERENCED_PARAMETER(d);
    UNREFERENCED_PARAMETER(Off);
    return 0xFFFFFFFFUL;
}

static VOID MtWrite(MT_DEV *d, ULONG Off, ULONG V)
{
    UNREFERENCED_PARAMETER(d);
    UNREFERENCED_PARAMETER(Off);
    UNREFERENCED_PARAMETER(V);
}
#else
static ULONG MtRead(MT_DEV *d, ULONG Off)
{
    return READ_REGISTER_ULONG((PULONG)(d->Bar + Off));
}

static VOID MtWrite(MT_DEV *d, ULONG Off, ULONG V)
{
    WRITE_REGISTER_ULONG((PULONG)(d->Bar + Off), V);
}
#endif

/* From the ISRs: count the DPC before it can run. */
static VOID MtQueueDpc(MT_DEV *d)
{
    InterlockedIncrement((PLONG)&d->DpcPending);
    if (!KeInsertQueueDpc(&d->Dpc, NULL, NULL)) {
        InterlockedDecrement((PLONG)&d->DpcPending);
    }
}

/* Raises one interrupt on the device. */
static VOID MtRaise(MT_DEV *d)
{
    if (d->Rocker) {
        InterlockedIncrement((PLONG)&d->Expected);
        MtWrite(d, ROCKER_TEST_IRQ, 0);         /* MSI-X vector 0 */
    } else {
        MtWrite(d, EDU_IRQ_RAISE, 1);
    }
}

/* SharedLate: entered with nothing of its own (the other member's
 * message), the routine makes its own device raise just before it
 * returns FALSE. */
static VOID MtLateRaise(MT_DEV *d)
{
    LONG n;

    do {
        n = d->LateRaise;
        if (n <= 0) {
            return;
        }
    } while (InterlockedCompareExchange((PLONG)&d->LateRaise, n - 1, n) != n);
    MtRaise(d);
}

static BOOLEAN __stdcall MtMsgIsr(PKINTERRUPT Interrupt, PVOID Context, ULONG MessageID)
{
    MT_DEV *d = (MT_DEV *)Context;
#if !defined(MSGTEST_BENCH)
    ULONG st;
#endif

    UNREFERENCED_PARAMETER(Interrupt);
    UNREFERENCED_PARAMETER(MessageID);
#if defined(MSGTEST_BENCH)
    /* A real function: nothing of it is read, and nothing is ever ours
     * (the bench raises nothing). Counted, and left to the brake. */
    InterlockedIncrement((PLONG)&d->NoStatus);
    return FALSE;
#else
    if (d->Rocker) {
        /* No status register: a message is ours only while one this driver
         * raised is outstanding (record 05: the client decides from its
         * own events; a stray entry returns FALSE for the brake). */
        LONG e;

        do {
            e = d->Expected;
            if (e <= 0) {
                InterlockedIncrement((PLONG)&d->NoStatus);
                MtLateRaise(d);
                return FALSE;
            }
        } while (InterlockedCompareExchange((PLONG)&d->Expected, e - 1, e) != e);
        InterlockedIncrement((PLONG)&d->IsrCount);
        MtQueueDpc(d);
        return TRUE;
    }
    st = MtRead(d, EDU_IRQ_STATUS);
    if (st == 0xFFFFFFFFUL) {
        /* The function is gone (record 05, section 2.8: a status that
         * reads all ones is nothing of this function's). */
        InterlockedIncrement((PLONG)&d->NoStatus);
        return FALSE;
    }
    if (st == 0) {
        InterlockedIncrement((PLONG)&d->NoStatus);
        MtLateRaise(d);
        return FALSE;
    }
    MtWrite(d, EDU_IRQ_ACK, st);
#if defined(MSGTEST_THREAD_LEGS)
    MtIsrCpus |= 1UL << KeGetCurrentProcessorNumber();
#endif
    d->IsrIrql = (LONG)KeGetCurrentIrql();
    if (d->EoiOn) {
        /* The EoiLeg: the vector in service while its routine runs; no
         * DPC, so that nothing but the message is dismissed for it. */
        if (((*(volatile ULONG *)((PUCHAR)MsgIrqpG.ApicVa + 0x100 + (d->EoiVector >> 5) * 0x10)) >>
             (d->EoiVector & 31)) & 1) {
            InterlockedIncrement((PLONG)&d->EoiInService);
        }
        InterlockedIncrement((PLONG)&d->IsrCount);
        return TRUE;
    }
    InterlockedIncrement((PLONG)&d->IsrCount);
    MtQueueDpc(d);
    return TRUE;
#endif
}

static BOOLEAN __stdcall MtLineIsr(PKINTERRUPT Interrupt, PVOID Context)
{
    MT_DEV *d = (MT_DEV *)Context;
    ULONG st;

    UNREFERENCED_PARAMETER(Interrupt);
    st = MtRead(d, EDU_IRQ_STATUS);
    if (st == 0) {
        return FALSE;
    }
    MtWrite(d, EDU_IRQ_ACK, st);
    InterlockedIncrement((PLONG)&d->LineCount);
    MtQueueDpc(d);
    return TRUE;
}

static VOID MtDpc(PKDPC Dpc, PVOID Context, PVOID A1, PVOID A2)
{
    MT_DEV *d = (MT_DEV *)Context;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(A1);
    UNREFERENCED_PARAMETER(A2);
    InterlockedIncrement((PLONG)&d->DpcCount);
    KeSetEvent(&d->Event, 0, FALSE);
    InterlockedDecrement((PLONG)&d->DpcPending);
}

/* After interrupt delivery has stopped: no DPC of ours is queued or
 * running once this returns (Windows 2000 has no KeFlushQueuedDpcs). */
static VOID MtDpcRundown(MT_DEV *d)
{
    LARGE_INTEGER t;

    if (KeRemoveQueueDpc(&d->Dpc)) {
        InterlockedDecrement((PLONG)&d->DpcPending);
    }
    while (d->DpcPending > 0) {
        t.QuadPart = -100000;                   /* 10 ms */
        KeDelayExecutionThread(KernelMode, FALSE, &t);
    }
}

#if defined(_X86_)
/* Diagnostic only: which IDT gates point into an interrupt object (read
 * with SIDT; nothing is written). */
static VOID MtIdtFor(PKINTERRUPT Obj)
{
    UCHAR idtr[6];
    PUCHAR base;
    ULONG i;
    ULONG target;
    ULONG o = (ULONG)(ULONG_PTR)Obj;

    __asm { sidt idtr }
    base = (PUCHAR)(ULONG_PTR)(*(ULONG *)&idtr[2]);
    for (i = 0; i < 256; i++) {
        target = *(USHORT *)(base + i * 8) | ((ULONG)*(USHORT *)(base + i * 8 + 6) << 16);
        if (target >= o && target < o + 0x400) {
            MtTrace("MT: idt gate %02lx -> object+%lx\n", i, target - o);
        }
    }
}
#endif

/* Triggers Count interrupts one at a time; returns how many arrived
 * within a second each. */
static ULONG MtPing(MT_DEV *d, ULONG Count)
{
    LARGE_INTEGER timeout;
    ULONG i;
    ULONG got = 0;

#if defined(MSGTEST_BENCH)
    /* Nothing can be raised on a real function: no ping, no wait. */
    if (Count != 0) {
        return 0;
    }
#endif
    for (i = 0; i < Count; i++) {
        KeClearEvent(&d->Event);
        MtRaise(d);
        timeout.QuadPart = -10000000;           /* 1 s */
        if (KeWaitForSingleObject(&d->Event, Executive, KernelMode, FALSE, &timeout) ==
            STATUS_SUCCESS) {
            got++;
        }
    }
    return got;
}

/* The stop and resume paths' delivery checks: the bench build can raise
 * nothing on a real function, so it reports the count asked for and says so. */
static ULONG MtPingOrSkip(MT_DEV *d, ULONG Count)
{
#if defined(MSGTEST_BENCH)
    UNREFERENCED_PARAMETER(d);
    MtTrace("MB: (a real function: %lu pings not made, delivery not checked)\n", Count);
    return Count;
#else
    return MtPing(d, Count);
#endif
}

static VOID MtParams(MT_DEV *d, MSGIRQ_CONNECT_PARAMS *p, ULONG Flags)
{
    RtlZeroMemory(p, sizeof(*p));
    p->Version = MSGIRQ_CONNECT_MESSAGE_BASED;
    p->MessageBased.PhysicalDeviceObject = d->Pdo;
#if MT_ISA
    if ((Flags & MSGIRQ_CONNECT_FLAG_ISA_LINE) == 0) {
        p->MessageBased.LineInterrupt = d->Line;  /* the claimed line is the library's */
    }
#else
    p->MessageBased.LineInterrupt = d->Line;
#endif
    p->MessageBased.Bus = d->Bus;
    p->MessageBased.Dev = d->Dev;
    p->MessageBased.Func = d->Func;
#if defined(MSGTEST_HOSTED)
    p->MessageBased.ConfigAccess = &d->Access;
#endif
#if defined(MSGTEST_BENCH)
    /* MSI only: MSI-X would have the library write the table in the
     * device's memory, and the bench touches configuration space only. */
    p->MessageBased.MessageType = MSGIRQ_MESSAGE_MSI;
#else
    p->MessageBased.MessageType = MSGIRQ_MESSAGE_ANY;
#endif
    p->MessageBased.MessagesWanted = 1;
    p->MessageBased.Flags = Flags;
    p->MessageBased.MessageServiceRoutine = MtMsgIsr;
    p->MessageBased.ServiceContext = d;
}

static VOID MtDelay(ULONG Ms)
{
    LARGE_INTEGER t;

    t.QuadPart = -10000 * (LONGLONG)Ms;
    KeDelayExecutionThread(KernelMode, FALSE, &t);
}

/* A message sent while the target CPU is at the line's IRQL is held and
 * delivered once when IRQL drops (roadmap Q3). Returns the ISR counts
 * before, while held and after, packed. */
static ULONG MtHeld(MT_DEV *d, PMSGIRQ_MESSAGE_INFO Info, BOOLEAN *Pass)
{
    KIRQL old;
    LONG before, held, after;
    ULONG i;

    KeSetSystemAffinityThread(Info->MessageInfo[0].Affinity);
    KeRaiseIrql(Info->UnifiedIrql, &old);
    before = d->IsrCount;
    MtRaise(d);
    for (i = 0; i < 20; i++) {
        KeStallExecutionProcessor(1000);
    }
    held = d->IsrCount;
    KeLowerIrql(old);
    after = d->IsrCount;
    KeRevertToUserAffinityThread();
    MtDelay(50);
    *Pass = (BOOLEAN)(held == before && after == before + 1 && d->IsrCount == before + 1);
    return ((ULONG)(held - before) << 16) | (ULONG)(after - before);
}

/* One bit of the local APIC's 256-bit registers (ISR 100h, TMR 180h, IRR
 * 200h) for a vector, read on the processor the caller runs on through the
 * library's mapping of the page; nothing is written. 2: no mapping. */
static ULONG MtLapicBit(ULONG Base, ULONG Vector)
{
    PUCHAR va = (PUCHAR)MsgIrqpG.ApicVa;

    if (va == NULL) {
        return 2;
    }
    return (*(volatile ULONG *)(va + Base + (Vector >> 5) * 0x10) >> (Vector & 31)) & 1;
}

#define MT_HELD_ROUNDS 10

/* Roadmap Q3, HeldLeg: a message sent while the target processor's IRQL
 * is at the line's, and then at HIGH_LEVEL, must stay pending (the local
 * APIC's request bit set, the routine not entered) for the 20 ms it is
 * held, be delivered exactly once when IRQL drops, with the routine at the
 * line's IRQL, leave the in-service bit clear behind it (the EOI was
 * issued), and have been accepted as an edge (trigger-mode bit clear: no
 * EOI goes to the I/O APIC, whose pin for the line stays as the HAL set
 * it). Every message after it must still be delivered. Ten rounds at each
 * level. The routine's IRQL is read in the routine (IsrIrql). */
static VOID MtHeldLeg(MT_DEV *d, PMSGIRQ_MESSAGE_INFO Info)
{
    ULONG v = Info->MessageInfo[0].MessageData & 0xFF;
    KIRQL level[2];
    ULONG k, r, i, got;
    ULONG once, irr, tmr, isr, irql;
    KIRQL old;
    LONG before, held, after;
    ULONG bi, bt, ba;

    level[0] = Info->UnifiedIrql;
    level[1] = HIGH_LEVEL;
    for (k = 0; k < 2; k++) {
        once = irr = tmr = isr = irql = 0;
        for (r = 0; r < MT_HELD_ROUNDS; r++) {
            KeSetSystemAffinityThread(Info->MessageInfo[0].Affinity);
            KeRaiseIrql(level[k], &old);
            before = d->IsrCount;
            d->IsrIrql = -1;
            MtRaise(d);
            for (i = 0; i < 20; i++) {
                KeStallExecutionProcessor(1000);
            }
            held = d->IsrCount;
            bi = MtLapicBit(0x200, v);
            bt = MtLapicBit(0x180, v);
            KeLowerIrql(old);
            after = d->IsrCount;
            ba = MtLapicBit(0x100, v);
            KeRevertToUserAffinityThread();
            MtDelay(20);
            once += (held == before && after == before + 1 && d->IsrCount == before + 1) ? 1 : 0;
            irr += (bi == 1) ? 1 : 0;
            tmr += (bt == 0) ? 1 : 0;
            isr += (ba == 0) ? 1 : 0;
            irql += (d->IsrIrql == (LONG)Info->MessageInfo[0].Irql) ? 1 : 0;
        }
        MtTrace("MT: held at irql %lu (line %lu) vector %02lx on processor mask %08lx: delivered once %lu, "
                "request bit set while held %lu, trigger-mode bit clear %lu, in-service bit clear after %lu, "
                "routine at the line's irql %lu, of %lu\n", (ULONG)level[k], (ULONG)Info->MessageInfo[0].Irql, v,
                (ULONG)Info->MessageInfo[0].Affinity, once, irr, tmr, isr, irql, (ULONG)MT_HELD_ROUNDS);
        MtResult(d, k ? "held-above-line-irql-delivered-once" : "held-at-line-irql-delivered-once",
                 (BOOLEAN)(once == MT_HELD_ROUNDS), once);
        MtResult(d, k ? "held-above-line-irql-pending-in-irr" : "held-at-line-irql-pending-in-irr",
                 (BOOLEAN)(irr == MT_HELD_ROUNDS), irr);
        MtResult(d, k ? "held-above-line-irql-accepted-as-edge" : "held-at-line-irql-accepted-as-edge",
                 (BOOLEAN)(tmr == MT_HELD_ROUNDS), tmr);
        MtResult(d, k ? "held-above-line-irql-in-service-cleared" : "held-at-line-irql-in-service-cleared",
                 (BOOLEAN)(isr == MT_HELD_ROUNDS), isr);
        MtResult(d, k ? "held-above-line-irql-routine-at-line-irql" : "held-at-line-irql-routine-at-line-irql",
                 (BOOLEAN)(irql == MT_HELD_ROUNDS), irql);
    }
    d->IsrCount = 0;
    got = MtPing(d, MT_SHORT_PINGS);
    MtResult(d, "held-then-ping", (BOOLEAN)(got == MT_SHORT_PINGS && d->IsrCount == MT_SHORT_PINGS),
             (got << 16) | (ULONG)d->IsrCount);
}

/* Roadmap Q3, HeldLeg: the line connected with the other interrupt mode
 * than the translated resource's (Latched for a level-sensitive line, and
 * the reverse), the rest as at the leg's connect: it must connect, take
 * 100 of 100 messages and disconnect. */
static VOID MtModeLeg(MT_DEV *d, MSGIRQ_CONNECT_PARAMS *p)
{
    MSGIRQ_CONNECT_PARAMS q = *p;
    PMSGIRQ_MESSAGE_INFO info = NULL;
    ULONG st, st2, got = 0;

    q.MessageBased.LineInterrupt.Mode = (d->Line.Mode == Latched) ? LevelSensitive : Latched;
    d->IsrCount = 0;
    st = MsgIrqConnect(&q, &info);
    if (info != NULL) {
        d->Info = info;
    }
    if (st == MSGIRQ_STATUS_OK) {
        got = MtPing(d, MT_SHORT_PINGS);
    }
    st2 = (info != NULL) ? MsgIrqDisconnect(info, 0) : MSGIRQ_STATUS_OK;
    if (st2 == MSGIRQ_STATUS_OK) {
        d->Info = NULL;
    }
    MtTrace("MT: mode leg: line %s, connected %s: connect %lu, %lu of %lu, disconnect %lu\n",
            d->Line.Mode == Latched ? "latched" : "level", d->Line.Mode == Latched ? "level" : "latched", st, got,
            (ULONG)MT_SHORT_PINGS, st2);
    MtResult(d, "other-mode-connect-ping-disconnect",
             (BOOLEAN)(st == MSGIRQ_STATUS_OK && got == MT_SHORT_PINGS && d->IsrCount == MT_SHORT_PINGS &&
                       st2 == MSGIRQ_STATUS_OK), (st << 24) | (st2 << 16) | got);
}

/* Roadmap Q15, IdtLeg: the IDT vector is the system vector's low byte. On
 * x86 every gate of the target processor's IDT is read (with SIDT; nothing
 * is written): exactly one must lead into the window of the interrupt
 * object the connection holds, and it must be the low byte, which is also
 * the message's data. On amd64 the kernel's gates do not lead into the
 * object (design record 01, section 2), so what is checked there is that
 * the data is the low byte; the deliveries of the leg's connection are its
 * evidence. The verdict's name says whether the system vector was above
 * FFh, so that a change of that between starts is seen. */
static VOID MtIdtLeg(MT_DEV *d, PMSGIRQ_MESSAGE_INFO Info)
{
    ULONG vec = Info->MessageInfo[0].Vector;
    ULONG low = vec & 0xFF;
    ULONG data = Info->MessageInfo[0].MessageData & 0xFF;
    ULONG count = 0;
    ULONG first = 0xFFFFFFFFUL;
    BOOLEAN pass;
#if defined(_X86_)
    UCHAR idtr[6];
    PUCHAR base;
    ULONG i, limit, target;
    ULONG o = (ULONG)(ULONG_PTR)Info->MessageInfo[0].InterruptObject;
    KIRQL old;

    KeSetSystemAffinityThread(Info->MessageInfo[0].Affinity);
    KeRaiseIrql(DISPATCH_LEVEL, &old);
    __asm { sidt idtr }
    limit = *(USHORT *)&idtr[0];
    base = (PUCHAR)(ULONG_PTR)(*(ULONG *)&idtr[2]);
    for (i = 0; i < 256 && i * 8 + 7 <= limit; i++) {
        target = *(USHORT *)(base + i * 8) | ((ULONG)*(USHORT *)(base + i * 8 + 6) << 16);
        if (target >= o && target < o + 0x400) {
            if (count++ == 0) {
                first = i;
            }
        }
    }
    KeLowerIrql(old);
    KeRevertToUserAffinityThread();
    pass = (BOOLEAN)(count == 1 && first == low && data == low);
#else
    pass = (BOOLEAN)(data == low);
#endif
    MtTrace("MT: idt leg: system vector %lx, low byte %02lx, message data %02lx, irql %lu, processor mask %08lx, "
            "gates into the object %lu (first %lx)\n", vec, low, data, (ULONG)Info->MessageInfo[0].Irql,
            (ULONG)Info->MessageInfo[0].Affinity, count, first);
    MtResult(d, vec > 0xFF ? "idt-vector-is-low-byte-system-vector-above-ffh" :
                             "idt-vector-is-low-byte-system-vector-below-100h", pass, vec);
}

/* Pings from a CPU other than the message's target. */
static ULONG MtPingFromOther(MT_DEV *d, PMSGIRQ_MESSAGE_INFO Info, ULONG Count)
{
    KAFFINITY other = KeQueryActiveProcessors() & ~Info->MessageInfo[0].Affinity;
    KAFFINITY one;
    ULONG got;

    if (other == 0) {
        return 0xFFFFFFFF;
    }
    one = other & (~other + 1);                 /* its lowest CPU */
    KeSetSystemAffinityThread(one);
    got = MtPing(d, Count);
    KeRevertToUserAffinityThread();
    return got;
}

/* ------------------------------------------------------------------ */
/* Stimulus: an ISA IRQ toggled through QEMU's pc-testdev (port 2000h   */
/* plus the IRQ sets that ISA input's level). Emulator only.            */
/* ------------------------------------------------------------------ */

#define MT_TESTDEV_IRQ_PORT 0x2000

static VOID MtDriveDpc(PKDPC Dpc, PVOID Context, PVOID A1, PVOID A2)
{
    MT_DEV *d = (MT_DEV *)Context;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(A1);
    UNREFERENCED_PARAMETER(A2);
    d->DriveLevel ^= 1;
    if (d->DriveLevel) {
        d->DriveEdges++;
    }
#if !defined(MSGTEST_BENCH)                     /* never a port on a real machine */
    WRITE_PORT_UCHAR((PUCHAR)(ULONG_PTR)(MT_TESTDEV_IRQ_PORT + d->DriveIrq), (UCHAR)d->DriveLevel);
#endif
}

static VOID MtDriveStart(MT_DEV *d)
{
    LARGE_INTEGER due;

    if (d->DriveIrq == 0 || d->Driving) {
        return;
    }
    d->DriveLevel = 0;
    d->DriveEdges = 0;
    due.QuadPart = -100000;                     /* 10 ms */
    KeSetTimerEx(&d->DriveTimer, due, 10, &d->DriveDpc);
    d->Driving = TRUE;
    MtTrace("MT: drive irq %lu on\n", d->DriveIrq);
}

static VOID MtDriveStop(MT_DEV *d)
{
    LARGE_INTEGER t;

    if (!d->Driving) {
        return;
    }
    KeCancelTimer(&d->DriveTimer);
    (VOID)KeRemoveQueueDpc(&d->DriveDpc);
    t.QuadPart = -200000;                       /* 20 ms: a running DPC has finished */
    KeDelayExecutionThread(KernelMode, FALSE, &t);
#if !defined(MSGTEST_BENCH)                     /* never a port on a real machine */
    WRITE_PORT_UCHAR((PUCHAR)(ULONG_PTR)(MT_TESTDEV_IRQ_PORT + d->DriveIrq), 0);
#endif
    d->Driving = FALSE;
    MtTrace("MT: drive irq %lu off, %lu edges\n", d->DriveIrq, (ULONG)d->DriveEdges);
}

#if MT_ISA
static VOID MtIsaOptions(MT_DEV *d, MSGIRQ_ISA_PARAMS *o)
{
    ULONG i;

    RtlZeroMemory(o, sizeof(*o));
    o->Size = sizeof(*o);
    o->DriverObject = d->Fdo->DriverObject;
    o->Flags = (d->IsaOverride ? MSGIRQ_ISA_FLAG_OVERRIDE : 0) |
               (d->IsaShare ? MSGIRQ_ISA_FLAG_SHARE : 0) |
               (d->IsaJoinFirst ? MSGIRQ_ISA_FLAG_JOIN_FIRST : 0);
    o->BrakeEntries = d->IsaBrake;
    o->CandidateCount = d->IsaOrderCount;
    for (i = 0; i < d->IsaOrderCount && i < MSGIRQ_ISA_MAX_CANDIDATES; i++) {
        o->Candidates[i] = d->IsaOrder[i];
    }
    o->QuietMilliseconds = d->IsaQuiet;
    o->Exclude = d->IsaExclude;
    o->MaxMembers = d->IsaMaxMembers;
    if (d->IsaV1 & 1) {
        /* An earlier client: its structure ends before Pools, and what
         * lies behind it is not the library's to read. */
        RtlFillMemory((PUCHAR)o + MSGIRQ_ISA_PARAMS_V1_SIZE, sizeof(*o) - MSGIRQ_ISA_PARAMS_V1_SIZE, 0xA5);
        o->Size = MSGIRQ_ISA_PARAMS_V1_SIZE;
        return;
    }
    o->Pools = d->IsaPools;
    o->HighFirst = d->IsaHighFirst;
    o->HighLast = d->IsaHighLast;
    o->HighIoApics = d->IsaHighIoApics;
    o->HighExcludeCount = d->IsaHighExcludeBytes / 2;
    for (i = 0; i < d->IsaHighExcludeBytes / 2 && i < MSGIRQ_HIGH_MAX_EXCLUDES; i++) {
        o->HighExclude[i].First = d->IsaHighExclude[2 * i];
        o->HighExclude[i].Last = d->IsaHighExclude[2 * i + 1];
    }
    if (d->IsaPools & MSGIRQ_POOL_HIGH) {
        /* The upper pool keeps the driver's charges under its service
         * name for the boot (record 05, section 2.9). */
        o->HighBudget = d->IsaHighBudget;
        o->RegistryPath = &MtRegPath;
    }
}

/* Exhaust: this driver translates upper inputs itself, many of them, as
 * a driver that translates wholesale would (record 05, section 7). It
 * is the test driver's own act, never the library's. */
static VOID MtExhaust(MT_DEV *d)
{
    typedef ULONG (NTAPI *MT_GET_VECTOR)(INTERFACE_TYPE, ULONG, ULONG, ULONG, PKIRQL, PKAFFINITY);
    UNICODE_STRING s;
    MT_GET_VECTOR get;
    KIRQL irql;
    KAFFINITY affinity;
    ULONG vector;
    ULONG n;
    ULONG given = 0;

    RtlInitUnicodeString(&s, L"HalGetInterruptVector");
    get = (MT_GET_VECTOR)MtSystemRoutine(&s);
    if (get == NULL) {
        MtTrace("MT: exhaust: no HalGetInterruptVector\n");
        return;
    }
    for (n = 24; n < 24 + d->Exhaust && n < 256; n++) {
        irql = 0;
        affinity = 0;
        vector = get(PCIBus, 0, n, n, &irql, &affinity);
        if (vector != 0) {
            given++;
        }
        if (n < 27 || n + 3 >= 24 + d->Exhaust || (n % 16) == 0) {
            MtTrace("MT: exhaust input %lu vector %lx irql %lu\n", n, vector, (ULONG)irql);
        }
    }
    MtTrace("MT: exhaust done: %lu inputs asked, %lu given a vector\n", d->Exhaust, given);
}

/* The teardown after a trip of the brake (record 05, section 2.7): the
 * re-arm refused, the client no longer called, the disconnect. */
static VOID MtBrakedTeardown(MT_DEV *d, PMSGIRQ_MESSAGE_INFO Info)
{
    ULONG st;
    ULONG got;
    LONG before;

    st = MsgIrqReArm(Info);
    MtResult(d, "isa-brake-rearm-braked", (BOOLEAN)(st == MSGIRQ_STATUS_BRAKED), st);
    before = d->IsrCount;
    got = MtPing(d, 10);
    MtResult(d, "isa-brake-client-not-called", (BOOLEAN)(got == 0 && d->IsrCount == before), got);
    /* The client's teardown: its causes masked (nothing to mask on
     * these devices), disconnect, release, and no MSI after. */
    st = MsgIrqDisconnect(Info, 0);
    MtResult(d, "isa-brake-disconnect", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
    if (st == MSGIRQ_STATUS_OK) {
        d->Info = NULL;
    }
}

/* The shared vector (record 05, section 2.8): another function of this
 * driver connected on the same claim, held by its SharedRefs until the
 * caller drops the reference; NULL when there is none yet. */
static MT_DEV *MtSharedPeer(MT_DEV *d)
{
    MT_DEV *other = NULL;
    ULONG k;

    KeWaitForSingleObject(&MtDevsLock, Executive, KernelMode, FALSE, NULL);
    for (k = 0; k < MT_MAX_DEVS; k++) {
        if (MtDevs[k] != NULL && MtDevs[k] != d && !MtDevs[k]->Stopping &&
            MtDevs[k]->Info != NULL && MtDevs[k]->IsaShare && MtDevs[k]->IsaIrq == d->IsaIrq) {
            other = MtDevs[k];
        }
    }
    if (other != NULL) {
        InterlockedIncrement((PLONG)&other->SharedRefs);
    }
    KeSetEvent(&MtDevsLock, 0, FALSE);
    return other;
}

/* Every ping of either member must enter both members' routines. The
 * chained dispatch of a latched vector calls every routine and repeats
 * the pass until one claims nothing, so a ping makes at least two entries
 * and at least one unclaimed (four and three with two members on XP,
 * measured 2026-11-10), and the member that did not send it sees every
 * ping as an entry with no event of its own. Pings each function in turn;
 * each order of the chain is covered because one of the two is first. */
static VOID MtSharedChain(MT_DEV *d, PMSGIRQ_MESSAGE_INFO Info, MT_DEV *other)
{
    MSGIRQ_ISA_STATE a;
    MSGIRQ_ISA_STATE b;
    MT_DEV *who;
    MT_DEV *idle;
    ULONG pass;
    ULONG got;
    ULONG sa;
    ULONG sb;
    LONG seen;

    for (pass = 0; pass < 2; pass++) {
        who = pass ? other : d;
        idle = pass ? d : other;
        a.Size = sizeof(a);
        b.Size = sizeof(b);
        sa = MsgIrqIsaQuery(Info, &a);
        seen = idle->NoStatus;
        got = MtPing(who, MT_SHORT_PINGS);
        MtDelay(50);
        sb = MsgIrqIsaQuery(Info, &b);
        seen = idle->NoStatus - seen;
        MtTrace("MT: isa shared ping of %lu:%lu.%lu: got %lu entries +%lu stray +%lu, the other "
                "member entered %lu times\n", who->Bus, who->Dev, who->Func, got,
                b.Entries - a.Entries, b.Stray - a.Stray, (ULONG)seen);
        MtResult(d, pass ? "isa-shared-chain-other" : "isa-shared-chain-self",
                 (BOOLEAN)(sa == MSGIRQ_STATUS_OK && sb == MSGIRQ_STATUS_OK && got == MT_SHORT_PINGS &&
                           b.Entries - a.Entries >= 2 * MT_SHORT_PINGS &&
                           b.Stray - a.Stray >= MT_SHORT_PINGS && seen >= MT_SHORT_PINGS &&
                           b.Braked == 0),
                 ((b.Entries - a.Entries) << 16) | (b.Stray - a.Stray));
    }
}

/* isa-shared-pings-at-once (record 05, section 7): both members pinged at
 * once from two threads, on two CPUs where there are two. Every ping must
 * arrive and the brake must not trip. Both members' messages go to the
 * same CPU (the lowest of the claim's affinity), so this interleaves the
 * two members' entries but does not put two trampolines on two CPUs at
 * once; the compare-exchange ordering for that case is a host test. */
typedef struct _MT_RACE {
    MT_DEV *Dev;
    KAFFINITY Cpu;
    ULONG Got;
    KEVENT Done;
} MT_RACE;

static VOID MtRaceThread(PVOID Context)
{
    MT_RACE *r = (MT_RACE *)Context;

    if (r->Cpu != 0) {
        KeSetSystemAffinityThread(r->Cpu);
    }
    r->Got = MtPing(r->Dev, MT_PINGS);
    if (r->Cpu != 0) {
        KeRevertToUserAffinityThread();
    }
    KeSetEvent(&r->Done, 0, FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID MtSharedRace(MT_DEV *d, PMSGIRQ_MESSAGE_INFO Info, MT_DEV *other)
{
    MSGIRQ_ISA_STATE a;
    MSGIRQ_ISA_STATE b;
    MT_RACE r;
    HANDLE h;
    KAFFINITY all = KeQueryActiveProcessors();
    KAFFINITY mine = all & (~all + 1);              /* the lowest CPU */
    ULONG got;

    r.Dev = other;
    r.Cpu = all & ~mine;
    r.Cpu = r.Cpu & (~r.Cpu + 1);                   /* the next one, or 0 */
    r.Got = 0;
    KeInitializeEvent(&r.Done, NotificationEvent, FALSE);
    a.Size = sizeof(a);
    b.Size = sizeof(b);
    (VOID)MsgIrqIsaQuery(Info, &a);
    if (!NT_SUCCESS(PsCreateSystemThread(&h, THREAD_ALL_ACCESS, NULL, NULL, NULL, MtRaceThread, &r))) {
        MtResult(d, "isa-shared-pings-at-once", FALSE, 0xFFFFFFFF);
        return;
    }
    ZwClose(h);
    KeSetSystemAffinityThread(mine);
    got = MtPing(d, MT_PINGS);
    KeRevertToUserAffinityThread();
    KeWaitForSingleObject(&r.Done, Executive, KernelMode, FALSE, NULL);
    MtDelay(50);
    (VOID)MsgIrqIsaQuery(Info, &b);
    MtTrace("MT: isa shared race cpus %lx/%lx: got %lu and %lu, entries +%lu stray +%lu run %lu "
            "braked %lu\n", (ULONG)mine, (ULONG)r.Cpu, got, r.Got, b.Entries - a.Entries,
            b.Stray - a.Stray, b.Run, b.Braked);
    MtResult(d, "isa-shared-pings-at-once",
             (BOOLEAN)(got == MT_PINGS && r.Got == MT_PINGS && b.Braked == 0 &&
                       b.Entries - a.Entries >= 4 * MT_PINGS),
             (got << 16) | r.Got);
}

/* isa-shared-late-event (record 05, section 7): while Sender is pinged,
 * Late raises its own interrupt from inside its routine each time it is
 * entered with nothing of its own. Every one of those must be served. */
static VOID MtSharedLate(MT_DEV *d, MT_DEV *Late, MT_DEV *Sender, const char *Name)
{
    LONG before;
    ULONG served = 0;
    ULONG raised = 0;
    ULONG got = 0;
    ULONG i;
    ULONG w;

    /* One sender ping at a time: its late event must be served on its
     * own, before any further ping could pick up a lost edge. */
    for (i = 0; i < MT_SHORT_PINGS; i++) {
        before = Late->IsrCount;
        InterlockedExchange((PLONG)&Late->LateRaise, 1);
        got += MtPing(Sender, 1);
        for (w = 0; w < 5000 && Late->IsrCount == before; w++) {
            KeStallExecutionProcessor(100);     /* up to half a second */
        }
        if (InterlockedExchange((PLONG)&Late->LateRaise, 0) == 0) {
            raised++;
        }
        if (Late->IsrCount == before + 1) {
            served++;
        }
    }
    MtDelay(50);
    MtTrace("MT: isa shared late: sender got %lu, late member raised %lu and was served %lu\n", got,
            raised, served);
    MtResult(d, Name, (BOOLEAN)(got == MT_SHORT_PINGS && raised == MT_SHORT_PINGS &&
                                served == MT_SHORT_PINGS), (raised << 16) | served);
}

/* One rising edge on an ISA input through QEMU's pc-testdev. */
static VOID MtEdge(ULONG Irq)
{
#if !defined(MSGTEST_BENCH)                     /* never a port on a real machine */
    WRITE_PORT_UCHAR((PUCHAR)(ULONG_PTR)(MT_TESTDEV_IRQ_PORT + Irq), 1);
#endif
    MtDelay(2);
#if !defined(MSGTEST_BENCH)                     /* never a port on a real machine */
    WRITE_PORT_UCHAR((PUCHAR)(ULONG_PTR)(MT_TESTDEV_IRQ_PORT + Irq), 0);
#endif
    MtDelay(2);
}

static VOID MtParams(MT_DEV *d, MSGIRQ_CONNECT_PARAMS *p, ULONG Flags);

/* isa-shared-brake-shrink (record 05, section 7): the claimed input is
 * driven until the run of unclaimed entries lies between the one-member
 * and the two-member threshold; the other member then leaves the claim,
 * which lowers the threshold below the run without tripping anything, and
 * the next unclaimed entry must trip the brake. Returns TRUE once the
 * other member has been taken off (this connection is then braked, or the
 * test failed). */
static BOOLEAN MtSharedShrink(MT_DEV *d, PMSGIRQ_MESSAGE_INFO Info, MT_DEV *other)
{
    MSGIRQ_CONNECT_PARAMS p;
    MSGIRQ_ISA_STATE q;
    ULONG one = d->IsaBrake;
    ULONG k;
    ULONG st;
    ULONG st2;

    q.Size = sizeof(q);
    q.Run = 0;
    q.Braked = 0;
    if (one < 16 || one > 1000 || d->IsaIrq == 0) {
        MtResult(d, "isa-shared-brake-shrink-setup", FALSE, one);
        return FALSE;
    }
    for (k = 0; k < 4 * one; k++) {
        (VOID)MsgIrqIsaQuery(Info, &q);
        if (q.Braked || q.Run >= one + 2) {
            break;
        }
        MtEdge(d->IsaIrq);
    }
    MtTrace("MT: isa shrink: %lu edges, run %lu braked %lu (thresholds %lu and %lu)\n", k, q.Run,
            q.Braked, one, 2 * one);
    if (q.Braked || q.Run < one + 2 || q.Run >= 2 * one) {
        MtResult(d, "isa-shared-brake-shrink-setup", FALSE, q.Run);
        return FALSE;
    }
    /* The other member leaves. Its start is done and its stop waits for
     * SharedRefs; MtSharedLock keeps other shared tests away; a late-ping
     * thread on it is refused, and its D0 work is closed and drained
     * first, so nothing else uses its connection from here on. */
    if (other->LatePing != 0 || other->LateRunning) {
        MtResult(d, "isa-shared-brake-shrink-setup", FALSE, 0xFFFFFFFE);
        return FALSE;
    }
    InterlockedExchange((PLONG)&other->ResumeClosed, 1);
    while (other->ResumeQueued != 0) {
        MtDelay(10);
    }
    st = MsgIrqDisconnect(other->Info, 0);
    if (st == MSGIRQ_STATUS_OK) {
        other->Info = NULL;
    }
    MtParams(other, &p, 0);
    st2 = MsgIrqIsaRelease(&p);
    if (st2 == MSGIRQ_STATUS_OK) {
        other->IsaClaimed = FALSE;
        other->IsaIrq = 0;
    }
    (VOID)MsgIrqIsaQuery(Info, &q);
    MtTrace("MT: isa shrink: member left (%lu, %lu): run %lu braked %lu\n", st, st2, q.Run, q.Braked);
    MtResult(d, "isa-shared-brake-shrink-store-trips-nothing",
             (BOOLEAN)(st == MSGIRQ_STATUS_OK && st2 == MSGIRQ_STATUS_OK && q.Braked == 0 &&
                       q.Run >= one), q.Run);
    MtEdge(d->IsaIrq);
    MtDelay(20);
    (VOID)MsgIrqIsaQuery(Info, &q);
    MtTrace("MT: isa shrink: one more edge: run %lu braked %lu\n", q.Run, q.Braked);
    MtResult(d, "isa-shared-brake-shrink", (BOOLEAN)(q.Braked == 1), q.Run);
    return TRUE;
}

#if MT_ISA && !defined(MSGTEST_BENCH)
/* Connect reads config with the lock held, before and after its claim. */
static ULONG __stdcall MtAutoIsaRejectRead(PVOID Context, ULONG Offset, PVOID Buffer, ULONG Length)
{
    MT_DEV *d = (MT_DEV *)Context;
    MSGIRQP_ISA *claim = MsgIrqpIsaFind(d->Bus, d->Dev, d->Func);

    if (claim != NULL && claim->Automatic) {
        d->IsaIrq = claim->Irq;
    }
    if (!d->FailConfig && claim == NULL) {
        return MtConfig(d, TRUE, Offset, Buffer, Length);
    }
    return 0;
}

/* Check both lists while the test's function holds a claim or after its
 * teardown. A claim used by this test has exactly one member. */
static BOOLEAN MtAutoIsaLists(MT_DEV *d, ULONG Irq, BOOLEAN Automatic)
{
    MSGIRQP_ISA *claim;
    MSGIRQP_ISA_MEMBER *member;
    BOOLEAN ok = FALSE;

    MsgIrqpLock();
    member = MsgIrqpIsaMember(d->Bus, d->Dev, d->Func);
    for (claim = MsgIrqpG.IsaList; claim != NULL && claim->Irq != Irq; claim = claim->Next) {
    }
    if (Irq == 0) {
        ok = (BOOLEAN)(member == NULL && MsgIrqpG.IsaList == NULL && MsgIrqpG.IsaMembers == NULL);
    } else if (member != NULL && claim == member->Claim && claim != NULL) {
        ok = (BOOLEAN)(claim->Members == 1 && claim->State == MSGIRQP_ISA_HELD &&
                       claim->Automatic == Automatic);
    }
    MsgIrqpUnlock();
    return ok;
}

static VOID MtRunAutoIsa(MT_DEV *d)
{
    MSGIRQ_CONNECT_PARAMS p;
    MSGIRQ_CONFIG_ACCESS fault;
    MSGIRQ_ISA_PARAMS o;
    MSGIRQP_CONN *conn;
    ULONG irq = 0;
    ULONG st;
    BOOLEAN ok;

    MtParams(d, &p, MSGIRQ_CONNECT_FLAG_NO_ISA);
    p.MessageBased.LineInterrupt.ShareDisposition = CmResourceShareShared;
    p.MessageBased.Func = 8;
    st = MsgIrqConnect(&p, &d->Info);
    MtResult(d, "isa-auto-invalid-location",
             (BOOLEAN)(st == MSGIRQ_STATUS_INVALID_PARAMETER && d->Info == NULL), st);

    MtParams(d, &p, 0);
    p.MessageBased.LineInterrupt.ShareDisposition = CmResourceShareShared;
    st = MsgIrqConnect(&p, &d->Info);
    if (st == MSGIRQ_STATUS_OK && d->Info != NULL) {
        MsgIrqpLock();
        conn = MsgIrqpFind(d->Info);
        if (conn != NULL && conn->Isa != NULL) {
            irq = conn->Isa->Irq;
        }
        MsgIrqpUnlock();
    }
    ok = (BOOLEAN)(irq != 0 && MtAutoIsaLists(d, irq, TRUE));
    MtResult(d, "isa-auto-connect", ok, (st << 16) | irq);
    if (d->Info != NULL) {
        st = MsgIrqDisconnect(d->Info, 0);
        if (st == MSGIRQ_STATUS_OK) {
            d->Info = NULL;
        }
    }
    ok = (BOOLEAN)(ok && st == MSGIRQ_STATUS_OK && MtAutoIsaLists(d, 0, FALSE));
    MtResult(d, "isa-auto-disconnect-releases", ok, st);
    if (!ok) {
        if (!MtAutoIsaLists(d, 0, FALSE)) {
            d->Fdo->DriverObject->DriverUnload = NULL;
        }
        return;
    }

    fault.Read = MtAutoIsaRejectRead;
    fault.Write = MtConfigWrite;
    fault.ConfigContext = d;
    p.MessageBased.ConfigAccess = &fault;
    d->IsaIrq = 0;
    d->FailConfig = TRUE;
    st = MsgIrqConnect(&p, &d->Info);
    d->FailConfig = FALSE;
    ok = (BOOLEAN)(st == MSGIRQ_STATUS_CONFIG_ACCESS && d->Info == NULL &&
                   d->IsaIrq == 0 && MtAutoIsaLists(d, 0, FALSE));
    MtResult(d, "isa-auto-config-refused-before-claim", ok, (st << 16) | d->IsaIrq);
    if (ok) {
        st = MsgIrqConnect(&p, &d->Info);
        ok = (BOOLEAN)(st == MSGIRQ_STATUS_CONFIG_ACCESS && d->Info == NULL &&
                       d->IsaIrq != 0 && MtAutoIsaLists(d, 0, FALSE));
        MtResult(d, "isa-auto-failed-connect-releases", ok, (st << 16) | d->IsaIrq);
    }
    d->IsaIrq = 0;
    if (!ok) {
        if (!MtAutoIsaLists(d, 0, FALSE)) {
            d->Fdo->DriverObject->DriverUnload = NULL;
        }
        return;
    }

    /* Claim that IRQ with an explicit one-element candidate list. */
    MtParams(d, &p, 0);
    p.MessageBased.LineInterrupt.ShareDisposition = CmResourceShareShared;
    RtlZeroMemory(&o, sizeof(o));
    o.Size = sizeof(o);
    o.DriverObject = d->Fdo->DriverObject;
    o.Flags = MSGIRQ_ISA_FLAG_OVERRIDE;
    o.CandidateCount = 1;
    o.Candidates[0] = (UCHAR)irq;
    st = MsgIrqIsaClaim(&p, &o, NULL);
    d->IsaClaimed = (BOOLEAN)(st == MSGIRQ_STATUS_OK);
    MtResult(d, "isa-auto-reclaim-same-irq", d->IsaClaimed, st);
    if (!d->IsaClaimed) {
        if (st == MSGIRQ_STATUS_CLAIM_KEPT) {
            d->Fdo->DriverObject->DriverUnload = NULL;
        }
        return;
    }
    st = MsgIrqConnect(&p, &d->Info);
    ok = FALSE;
    if (st == MSGIRQ_STATUS_OK && d->Info != NULL) {
        MsgIrqpLock();
        conn = MsgIrqpFind(d->Info);
        ok = (BOOLEAN)(conn != NULL && conn->Isa == MsgIrqpIsaFind(d->Bus, d->Dev, d->Func));
        MsgIrqpUnlock();
    }
    MtResult(d, "isa-auto-reuses-explicit-claim", (BOOLEAN)(ok && MtAutoIsaLists(d, irq, FALSE)), st);
    if (d->Info != NULL) {
        st = MsgIrqDisconnect(d->Info, 0);
        if (st != MSGIRQ_STATUS_OK) {
            MtResult(d, "isa-auto-explicit-claim-retained", FALSE, st);
            return;                            /* the stop path still owns Info and the claim */
        }
        d->Info = NULL;
    }
    MtResult(d, "isa-auto-explicit-claim-retained", (BOOLEAN)(ok && MtAutoIsaLists(d, irq, FALSE)), st);
    st = MsgIrqIsaRelease(&p);
    d->IsaClaimed = (BOOLEAN)(st != MSGIRQ_STATUS_OK && st != MSGIRQ_STATUS_CLAIM_KEPT);
    MtResult(d, "isa-auto-explicit-release", (BOOLEAN)(st == MSGIRQ_STATUS_OK &&
                                                       MtAutoIsaLists(d, 0, FALSE)), st);
    if (st == MSGIRQ_STATUS_CLAIM_KEPT) {
        d->Fdo->DriverObject->DriverUnload = NULL;
    }
}
#endif

/* The ISA-claim sequence (design record 05, section 2), after the
 * claim made at the start. */
static VOID MtRunIsa(MT_DEV *d)
{
    MSGIRQ_CONNECT_PARAMS p;
    MSGIRQ_ISA_PARAMS o;
    MSGIRQ_ISA_RESULT r;
    MSGIRQ_ISA_STATE q;
    PMSGIRQ_MESSAGE_INFO info;
    PMSGIRQ_MESSAGE_INFO info2;
    MT_DEV *other;
    ULONG st;
    ULONG got;
    ULONG i;
    LONG before;
    USHORT ctl;
    USHORT cmd;
    BOOLEAN pass;
    BOOLEAN shrunk = FALSE;

    MtTrace("MT: isa claimed irq %lu\n", d->IsaIrq);

    /* Refusals: nothing claimed, connected or written. */
    MtIsaOptions(d, &o);
    MtParams(d, &p, 0);
    r.Size = sizeof(r);
    st = MsgIrqIsaClaim(&p, &o, &r);
    MtResult(d, "isa-second-claim-in-use", (BOOLEAN)(st == MSGIRQ_STATUS_IN_USE && r.Irq == 0), st);
    o.CandidateCount = 1;
    o.Candidates[0] = 9;                        /* the SCI: never a candidate */
    st = MsgIrqIsaClaim(&p, &o, &r);
    MtResult(d, "isa-never-candidate-refused", (BOOLEAN)(st == MSGIRQ_STATUS_INVALID_PARAMETER), st);
    /* The second pool's refusals (section 2.9): an upper candidate, or a
     * range, in a call that did not choose the upper pool; a number in
     * 16..23, which is in no pool. */
    RtlZeroMemory(&o, sizeof(o));
    o.Size = sizeof(o);
    o.DriverObject = d->Fdo->DriverObject;
    o.Pools = MSGIRQ_POOL_ISA;
    o.CandidateCount = 1;
    o.Candidates[0] = 26;
    st = MsgIrqIsaClaim(&p, &o, &r);
    MtResult(d, "isa-upper-candidate-without-pool", (BOOLEAN)(st == MSGIRQ_STATUS_INVALID_PARAMETER), st);
    o.CandidateCount = 0;
    o.Pools = 0;
    o.HighFirst = 24;
    o.HighLast = 255;
    st = MsgIrqIsaClaim(&p, &o, &r);
    MtResult(d, "isa-range-without-pool", (BOOLEAN)(st == MSGIRQ_STATUS_INVALID_PARAMETER), st);
    o.Pools = MSGIRQ_POOL_ISA | MSGIRQ_POOL_HIGH;
    o.HighFirst = 40;
    o.HighLast = 30;
    st = MsgIrqIsaClaim(&p, &o, &r);
    MtResult(d, "isa-range-inverted", (BOOLEAN)(st == MSGIRQ_STATUS_INVALID_PARAMETER), st);
    o.HighFirst = 0;
    o.HighLast = 0;
    o.CandidateCount = 1;
    o.Candidates[0] = 20;
    st = MsgIrqIsaClaim(&p, &o, &r);
    MtResult(d, "isa-candidate-16-23-refused", (BOOLEAN)(st == MSGIRQ_STATUS_INVALID_PARAMETER), st);
    {
        /* An earlier client's structures: accepted, and nothing written
         * past the result it has. */
        MSGIRQ_ISA_RESULT r1;
        ULONG k;

        RtlFillMemory(&r1, sizeof(r1), 0xA5);
        r1.Size = MSGIRQ_ISA_RESULT_V1_SIZE;
        RtlZeroMemory(&o, sizeof(o));
        o.DriverObject = d->Fdo->DriverObject;
        RtlFillMemory((PUCHAR)&o + MSGIRQ_ISA_PARAMS_V1_SIZE, sizeof(o) - MSGIRQ_ISA_PARAMS_V1_SIZE, 0xA5);
        o.Size = MSGIRQ_ISA_PARAMS_V1_SIZE;
        st = MsgIrqIsaClaim(&p, &o, &r1);
        for (k = MSGIRQ_ISA_RESULT_V1_SIZE; k < sizeof(r1) && ((PUCHAR)&r1)[k] == 0xA5; k++) {
        }
        MtResult(d, "isa-second-claim-v1", (BOOLEAN)(st == MSGIRQ_STATUS_IN_USE && r1.Irq == 0 &&
                                                     k == sizeof(r1)), (st << 16) | k);
        /* The two structures' sizes are judged each on its own: a size
         * between the earlier one and the present one is no released
         * layout and is refused, the result untouched (record 05, section
         * 2.9, "Structure versions"); and a full result is filled in for
         * an earlier client's options. */
        RtlFillMemory(&r1, sizeof(r1), 0xA5);
        r1.Size = MSGIRQ_ISA_RESULT_V1_SIZE + 8;
        MtIsaOptions(d, &o);
        o.Size = sizeof(o);
        if (d->IsaV1 & 1) {
            RtlZeroMemory((PUCHAR)&o + MSGIRQ_ISA_PARAMS_V1_SIZE, sizeof(o) - MSGIRQ_ISA_PARAMS_V1_SIZE);
        }
        st = MsgIrqIsaClaim(&p, &o, &r1);
        for (k = 4; k < sizeof(r1) && ((PUCHAR)&r1)[k] == 0xA5; k++) {
        }
        MtResult(d, "isa-result-between-sizes", (BOOLEAN)(st == MSGIRQ_STATUS_INVALID_PARAMETER &&
                                                          k == sizeof(r1) &&
                                                          r1.Size == MSGIRQ_ISA_RESULT_V1_SIZE + 8),
                 (st << 16) | k);
        RtlFillMemory(&r1, sizeof(r1), 0xA5);
        r1.Size = sizeof(r1);
        MtIsaOptions(d, &o);
        o.Size = MSGIRQ_ISA_PARAMS_V1_SIZE + 4;
        st = MsgIrqIsaClaim(&p, &o, &r1);
        for (k = 4; k < sizeof(r1) && ((PUCHAR)&r1)[k] == 0xA5; k++) {
        }
        MtResult(d, "isa-options-between-sizes", (BOOLEAN)(st == MSGIRQ_STATUS_INVALID_PARAMETER &&
                                                           k == sizeof(r1) && r1.Size == sizeof(r1)),
                 (st << 16) | k);
        RtlFillMemory(&r1, sizeof(r1), 0xA5);
        r1.Size = sizeof(r1);
        RtlFillMemory((PUCHAR)&o + MSGIRQ_ISA_PARAMS_V1_SIZE, sizeof(o) - MSGIRQ_ISA_PARAMS_V1_SIZE, 0xA5);
        o.Size = MSGIRQ_ISA_PARAMS_V1_SIZE;
        o.CandidateCount = 0;               /* an earlier client's list holds ISA IRQs only */
        st = MsgIrqIsaClaim(&p, &o, &r1);
        MtResult(d, "isa-v1-options-full-result",
                 (BOOLEAN)(st == MSGIRQ_STATUS_IN_USE && r1.Irq == 0 && r1.PoolsScanned == 0 &&
                           r1.HighEnd == 0xFFFFFFFFUL && r1.HighReason[255] == MSGIRQ_ISA_NOT_TRIED &&
                           r1.HighFirst == 0), (st << 16) | r1.PoolsScanned);
    }
    MtParams(d, &p, MSGIRQ_CONNECT_FLAG_ISA_LINE | MSGIRQ_CONNECT_FLAG_PIN_PRIVATE);
    st = MsgIrqConnect(&p, &info);
    MtResult(d, "isa-with-pin-private", (BOOLEAN)(st == MSGIRQ_STATUS_INVALID_PARAMETER && info == NULL), st);
    MtParams(d, &p, MSGIRQ_CONNECT_FLAG_ISA_LINE | MSGIRQ_CONNECT_FLAG_NO_ISA);
    st = MsgIrqConnect(&p, &info);
    MtResult(d, "isa-with-no-isa", (BOOLEAN)(st == MSGIRQ_STATUS_INVALID_PARAMETER && info == NULL), st);

    /* The MSI connection on the claimed vector. */
    if (d->Exhaust != 0 && d->ExhaustWhen == 1) {
        MtExhaust(d);
    }
    MtParams(d, &p, MSGIRQ_CONNECT_FLAG_ISA_LINE);
    p.MessageBased.LineInterrupt.Vector = 0x51;  /* ISA-only ignores the own descriptor. */
    d->IsrCount = 0;
    d->DpcCount = 0;
    d->NoStatus = 0;
    st = MsgIrqConnect(&p, &info);
    if (d->ExpectConnect != 0) {
        /* The connect must be refused with nothing written to the device
         * (record 05, section 2.4), and the claim then released. */
        MtResult(d, "isa-connect-refused",
                 (BOOLEAN)(st == d->ExpectConnect && info == NULL &&
                           MtMsiState(d, &ctl, &cmd) && (ctl & 1) == 0), st);
        if (info == NULL) {
            MtParams(d, &p, 0);
            st = MsgIrqIsaRelease(&p);
            MtResult(d, "isa-release-after-refusal", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
            if (st == MSGIRQ_STATUS_OK) {
                d->IsaClaimed = FALSE;
            }
        }
        d->Info = info;
        return;
    }
    MtResult(d, "connect", (BOOLEAN)(st == MSGIRQ_STATUS_OK && info != NULL), st);
    d->Info = info;
    if (st != MSGIRQ_STATUS_OK) {
        return;                                 /* a live Info is ended by MtStop */
    }
    MtTrace("MT: info count %lu irql %lu vector %lx addr %08lx data %04lx affinity %08lx object %08lx\n",
            info->MessageCount, (ULONG)info->UnifiedIrql, info->MessageInfo[0].Vector,
            info->MessageInfo[0].MessageAddress, info->MessageInfo[0].MessageData,
            (ULONG)info->MessageInfo[0].Affinity, (ULONG)(ULONG_PTR)info->MessageInfo[0].InterruptObject);
#if defined(_X86_)
    MtIdtFor(info->MessageInfo[0].InterruptObject);
#endif
    MtResult(d, "msi-enabled", (BOOLEAN)(MtMsiState(d, &ctl, &cmd) && (ctl & 1) && (cmd & 0x4)),
             ((ULONG)ctl << 16) | cmd);
    got = MtPing(d, MT_PINGS);
    MtDelay(50);
    MtResult(d, "msi-ping", (BOOLEAN)(got == MT_PINGS && d->IsrCount == MT_PINGS && d->DpcCount == MT_PINGS),
             (got << 16) | (ULONG)d->IsrCount);
    q.Size = sizeof(q);
    st = MsgIrqIsaQuery(info, &q);
    MtTrace("MT: isa query %lu braked %lu entries %lu stray %lu run %lu member %lu/%lu\n", st,
            q.Braked, q.Entries, q.Stray, q.Run, q.MemberEntries, q.MemberStray);
    MtResult(d, "isa-query", (BOOLEAN)(st == MSGIRQ_STATUS_OK && q.Braked == 0 &&
                                       q.Entries >= MT_PINGS && (d->IsaShare || q.Stray == 0)),
             q.Stray);
    /* The connection's own counters are this routine's entries since the
     * connect; and a caller built with the shorter structure gets the
     * claim's counters and nothing written past them. */
    MtResult(d, "isa-query-member",
             (BOOLEAN)(q.MemberEntries == (ULONG)(d->IsrCount + d->NoStatus) &&
                       q.MemberStray == (ULONG)d->NoStatus && q.MemberEntries >= MT_PINGS),
             (q.MemberEntries << 16) | q.MemberStray);
    {
        MSGIRQ_ISA_STATE q1;

        RtlFillMemory(&q1, sizeof(q1), 0xA5);
        q1.Size = MSGIRQ_ISA_STATE_V1_SIZE;
        st = MsgIrqIsaQuery(info, &q1);
        MtResult(d, "isa-query-short", (BOOLEAN)(st == MSGIRQ_STATUS_OK && q1.Entries >= MT_PINGS &&
                                                 q1.MemberEntries == 0xA5A5A5A5UL &&
                                                 q1.MemberStray == 0xA5A5A5A5UL), st);
    }
    if (d->DriveWhen & 2) {
        /* The claimed input driven by something else: each edge enters the
         * trampoline; the client returns FALSE (no event), and a run of
         * IsaBrake such entries trips the brake (record 05, section 2.7). */
        before = d->NoStatus;
        MtDriveStart(d);
        MtDelay(1000);
        MtDriveStop(d);
        MtDelay(50);
        st = MsgIrqIsaQuery(info, &q);
        MtTrace("MT: driven-input %lu edges: client called %lu times with no event; query braked %lu "
                "entries %lu stray %lu run %lu\n", (ULONG)d->DriveEdges,
                (ULONG)(d->NoStatus - before), q.Braked, q.Entries, q.Stray, q.Run);
        if (!d->IsaShare && d->IsaBrake != 0 && d->IsaBrake != MSGIRQ_ISA_BRAKE_OFF &&
            (ULONG)d->DriveEdges >= d->IsaBrake) {
            /* Enough edges for the threshold: the brake must have tripped. */
            MtResult(d, "isa-brake-tripped", (BOOLEAN)(st == MSGIRQ_STATUS_OK && q.Braked == 1),
                     q.Run);
        }
        if (q.Braked) {
            MtBrakedTeardown(d, info);
            return;
        }
        d->IsrCount = 0;
        got = MtPing(d, MT_SHORT_PINGS);
        MtResult(d, "ping-after-driven", (BOOLEAN)(got == MT_SHORT_PINGS), (got << 16) | (ULONG)d->IsrCount);
    }
    if (d->HostDrive != 0) {
        /* The claimed input driven from outside the guest (the emulator's
         * test line, which the host moves and pulses or holds while this
         * waits): what each edge does is counted as above. */
        before = d->NoStatus;
        MtTrace("MT: host-drive open input %lu for %lu ms\n", d->IsaIrq, d->HostDrive);
        MtDelay(d->HostDrive);
        st = MsgIrqIsaQuery(info, &q);
        MtTrace("MT: host-drive closed: client called %lu times with no event; query braked %lu "
                "entries %lu stray %lu run %lu\n", (ULONG)(d->NoStatus - before), q.Braked,
                q.Entries, q.Stray, q.Run);
        if (d->ExpectStray != 0) {
            MtResult(d, "isa-host-stray", (BOOLEAN)(st == MSGIRQ_STATUS_OK && q.Braked == 0 &&
                                                    (ULONG)(d->NoStatus - before) == d->ExpectStray &&
                                                    q.Stray == d->ExpectStray),
                     (ULONG)(d->NoStatus - before));
        }
        if (d->ExpectBrake) {
            MtResult(d, "isa-brake-tripped", (BOOLEAN)(st == MSGIRQ_STATUS_OK && q.Braked == 1), q.Run);
        }
        if (q.Braked) {
            MtBrakedTeardown(d, info);
            return;
        }
        d->IsrCount = 0;
        d->NoStatus = 0;
        got = MtPing(d, MT_SHORT_PINGS);
        MtResult(d, "ping-after-driven", (BOOLEAN)(got == MT_SHORT_PINGS), (got << 16) | (ULONG)d->IsrCount);
    }
    if (d->IsaShare) {
        KeWaitForSingleObject(&MtSharedLock, Executive, KernelMode, FALSE, NULL);
        other = MtSharedPeer(d);
        if (other == NULL) {
            MtTrace("MT: isa-shared-chain SKIP (no other member connected yet)\n");
            if (d->SharedRace || d->SharedShrink || d->SharedLate) {
                /* A shared test was asked for and there is no peer on
                 * this claim: that is a failure, not a skip. */
                MtResult(d, "isa-shared-peer", FALSE, d->IsaIrq);
            }
        } else {
            MtSharedChain(d, info, other);
            if (d->SharedRace) {
                MtSharedRace(d, info, other);
            }
            if (d->SharedLate) {
                MtSharedLate(d, d, other, "isa-shared-late-event-self");
                MtSharedLate(d, other, d, "isa-shared-late-event-other");
            }
            if (d->SharedShrink) {
                shrunk = MtSharedShrink(d, info, other);
            }
            InterlockedDecrement((PLONG)&other->SharedRefs);
        }
        KeSetEvent(&MtSharedLock, 0, FALSE);
        d->NoStatus = 0;                        /* the other member's pings entered here too */
        if (shrunk) {
            /* The braked connection's teardown, as after any trip. */
            st = MsgIrqReArm(info);
            MtResult(d, "isa-brake-rearm-braked", (BOOLEAN)(st == MSGIRQ_STATUS_BRAKED), st);
            st = MsgIrqDisconnect(info, 0);
            MtResult(d, "isa-brake-disconnect", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
            if (st == MSGIRQ_STATUS_OK) {
                d->Info = NULL;
            }
            return;
        }
    }
    st = MtHeld(d, info, &pass);
    MtResult(d, "msi-held-at-dirql", pass, st);
    d->IsrCount = 0;
    got = MtPingFromOther(d, info, MT_SHORT_PINGS);
    if (got == 0xFFFFFFFF) {
        MtTrace("MT: msi-ping-other-cpu SKIP (one CPU)\n");
    } else {
        MtResult(d, "msi-ping-other-cpu", (BOOLEAN)(got == MT_SHORT_PINGS && d->IsrCount == MT_SHORT_PINGS),
                 (got << 16) | (ULONG)d->IsrCount);
    }
    if (d->IsaShare) {
        /* The chain enters this routine again after it claims: not stray. */
        MtTrace("MT: no-stray SKIP (shared vector: %lu unclaimed entries)\n", (ULONG)d->NoStatus);
    } else {
        MtResult(d, "no-stray", (BOOLEAN)(d->NoStatus == 0), (ULONG)d->NoStatus);
    }

    st = MsgIrqConnect(&p, &info2);
    MtResult(d, "second-connect-in-use", (BOOLEAN)(st == MSGIRQ_STATUS_IN_USE && info2 == NULL), st);
    st = MsgIrqIsaRelease(&p);
    MtResult(d, "isa-release-while-connected", (BOOLEAN)(st == MSGIRQ_STATUS_IN_USE), st);

    st = MsgIrqReArm(info);
    d->IsrCount = 0;
    got = MtPing(d, MT_SHORT_PINGS);
    MtResult(d, "rearm", (BOOLEAN)(st == MSGIRQ_STATUS_OK && got == MT_SHORT_PINGS), (st << 16) | got);

    st = MsgIrqDisconnect(info, 0);
    MtResult(d, "disconnect", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
    if (st != MSGIRQ_STATUS_OK) {
        return;
    }
    d->Info = NULL;
    /* MSI off, Interrupt Disable kept set (owner, 2026-11-10). */
    MtResult(d, "msi-disabled", (BOOLEAN)(MtMsiState(d, &ctl, &cmd) && (ctl & 1) == 0 && (cmd & 0x400) != 0),
             ((ULONG)ctl << 16) | cmd);
    if (!d->Rocker) {
        before = d->IsrCount;
        MtWrite(d, EDU_IRQ_RAISE, 1);
        MtDelay(100);
        MtResult(d, "no-isr-after-disconnect", (BOOLEAN)(d->IsrCount == before),
                 (ULONG)(d->IsrCount - before));
        MtWrite(d, EDU_IRQ_ACK, MtRead(d, EDU_IRQ_STATUS));
    }

    for (i = 0; i < MT_CYCLES; i++) {
        st = MsgIrqConnect(&p, &info);
        if (info != NULL) {
            d->Info = info;
        }
        if (st != MSGIRQ_STATUS_OK) {
            break;
        }
        got = MtPing(d, 10);
        st = MsgIrqDisconnect(info, 0);
        if (st != MSGIRQ_STATUS_OK) {
            break;
        }
        d->Info = NULL;
        if (got != 10) {
            break;
        }
    }
    MtResult(d, "cycles", (BOOLEAN)(i == MT_CYCLES), (i << 16) | st);
    if (d->Info != NULL) {
        return;
    }
    st = MsgIrqConnect(&p, &d->Info);
    MtResult(d, "connect-for-remove", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
}

/* ------------------------------------------------------------------ */
/* The test sequence                                                   */
/* ------------------------------------------------------------------ */

#endif

#if defined(MSGTEST_THREAD_LEGS)
static VOID MtThreadLegs(MT_DEV *d);
#endif
#if defined(MSGTEST_Q3_LEGS)
static VOID MtRollLeg(MT_DEV *d);
static VOID MtEoiLeg(MT_DEV *d);
#endif

static VOID MtRun(MT_DEV *d)
{
    MSGIRQ_CONNECT_PARAMS p;
    MSGIRQ_CAPABILITIES caps;
    PMSGIRQ_MESSAGE_INFO info;
    PMSGIRQ_MESSAGE_INFO info2;
    ULONG st;
    ULONG got;
    ULONG mode;
    ULONG i;
    LONG before;
    USHORT ctl;
    USHORT cmd;
    NTSTATUS ns;

    mode = MsgIrqGetMode();
    MtTrace("MT: build %s mode %lu device %lu:%lu.%lu id %08lx vector %08lx irql %lu affinity %08lx share %lu\n",
#if defined(MSGTEST_HOSTED)
            "hosted",
#else
            "default",
#endif
            mode, d->Bus, d->Dev, d->Func, MtRead(d, EDU_ID), d->Line.Vector,
            (ULONG)d->Line.Irql, (ULONG)d->Line.Affinity, (ULONG)d->Line.ShareDisposition);

    MtParams(d, &p, 0);
    st = MsgIrqQuery(&p, &caps);
    MtResult(d, "query", (BOOLEAN)(st == MSGIRQ_STATUS_OK && (caps.Flags & (MSGIRQ_CAP_MSI | MSGIRQ_CAP_MSIX))),
             (st << 16) | caps.Flags);

    /* Parameter checks: nothing written. */
    p.Version = 2;
    st = MsgIrqConnect(&p, &info);
    MtResult(d, "bad-version", (BOOLEAN)(st == MSGIRQ_STATUS_VERSION && info == NULL), st);
    MtParams(d, &p, 0);
    p.MessageBased.MessagesWanted = 0;
    st = MsgIrqConnect(&p, &info);
    MtResult(d, "bad-count", (BOOLEAN)(st == MSGIRQ_STATUS_INVALID_PARAMETER), st);
    st = MsgIrqDisconnect((PMSGIRQ_MESSAGE_INFO)&caps, 0);
    MtResult(d, "bad-info", (BOOLEAN)(st == MSGIRQ_STATUS_INVALID_PARAMETER), st);

#if MT_ISA
    if (d->Isa) {
        MtPoolChecks(d);
        if (d->IsaClaimed) {
            /* A claim that should have been refused fails the run, and
             * the claimed line is then exercised and torn down as usual. */
            if (d->ExpectPic) {
                MtResult(d, "isa-claim-refused", FALSE, d->IsaStatus);
            }
            if ((d->DriveWhen & 1) && d->DriveIrq != 0) {
                MtResult(d, "isa-listen-heard", FALSE, d->IsaIrq);
            }
            if (d->ExpectClaim != 0) {
                MtResult(d, "isa-claim-status-expected", FALSE, d->IsaStatus);
            }
            if (d->ExpectMembers != 0) {
                /* 1: an IRQ of its own; 2: joined another claim. */
                MtResult(d, d->ExpectMembers > 1 ? "isa-joined" : "isa-own-irq",
                         (BOOLEAN)(d->IsaMembers == d->ExpectMembers &&
                                   d->IsaSawJoined == (BOOLEAN)(d->ExpectMembers > 1)), d->IsaMembers);
            }
            MtRunIsa(d);
            return;
        }
        {
            /* The claim failed. Each expectation the leg set is checked on
             * its own, whatever the mode; a failure nothing expected
             * fails the run. */
            BOOLEAN expected = FALSE;

            if (d->ExpectClaim != 0) {
                MtResult(d, "isa-claim-status-expected", (BOOLEAN)(d->IsaStatus == d->ExpectClaim),
                         d->IsaStatus);
                if (d->ExpectFull) {
                    MtResult(d, "isa-claim-full", d->IsaSawFull, d->IsaStatus);
                }
                expected = TRUE;
            }
            if ((d->DriveWhen & 1) && d->DriveIrq != 0) {
                /* The driven candidate must be heard and nothing claimed. */
                MtResult(d, "isa-listen-heard",
                         (BOOLEAN)(d->IsaStatus == MSGIRQ_STATUS_NO_VECTORS &&
                                   d->IsaDriveReason == MSGIRQ_ISA_HEARD), d->IsaDriveReason);
                expected = TRUE;
            }
            if (d->ExpectPic || (!expected && mode != MSGIRQ_MODE_FAKE_IRQ)) {
                /* A PIC-mode HAL refuses the claim before reporting
                 * anything: at initialisation (the mode), or, where the
                 * processor's local APIC is enabled all the same, by the
                 * translation (record 05, section 2.2, step 2). */
                MtResult(d, "isa-claim-refused",
                         (BOOLEAN)(d->IsaStatus == MSGIRQ_STATUS_HAL_UNSUPPORTED ||
                                   (!d->ExpectPic && d->IsaStatus == MSGIRQ_STATUS_UNSUPPORTED)),
                         d->IsaStatus);
                expected = TRUE;
            }
            if (!expected) {
                MtResult(d, "isa-claim", FALSE, d->IsaStatus);
            }
        }
    }
#endif

    if (!d->HaveLine && mode == MSGIRQ_MODE_FAKE_IRQ) {
        /* No INTx line: record 01 has nothing to borrow. */
        MtParams(d, &p, MT_OWN_FLAGS);
        st = MsgIrqConnect(&p, &info);
        MtResult(d, "no-line-refused", (BOOLEAN)(st == MSGIRQ_STATUS_NO_VECTORS && info == NULL), st);
        return;
    }

    if (mode != MSGIRQ_MODE_FAKE_IRQ) {
        /* A PIC-mode HAL (or an unclassifiable one): the refusal and the
         * INTx fallback are the whole test. */
        MtParams(d, &p, MT_OWN_FLAGS);
        st = MsgIrqConnect(&p, &info);
        MtResult(d, "refused",
                 (BOOLEAN)(info == NULL && (st == MSGIRQ_STATUS_HAL_UNSUPPORTED ||
                                            (!d->ExpectPic && st == MSGIRQ_STATUS_UNSUPPORTED))), st);
    } else {
        /* A line marked shared is refused without the assertion. */
        MtParams(d, &p, MSGIRQ_CONNECT_FLAG_NO_ISA);
        st = MsgIrqConnect(&p, &info);
        if (info != NULL) {
            d->Info = info;                     /* live: MtStop owns it from here */
        }
        if (d->Line.ShareDisposition == CmResourceShareDeviceExclusive) {
            MtResult(d, "pin-exclusive", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
            if (info != NULL) {
                st = MsgIrqDisconnect(info, 0);
                if (st != MSGIRQ_STATUS_OK) {
                    MtResult(d, "pin-exclusive-disconnect", FALSE, st);
                    return;
                }
                d->Info = NULL;
                MtResult(d, "pin-exclusive-intd-cleared", MtClearIntd(d), 0);
            }
        } else {
            MtResult(d, "pin-shared-refused", (BOOLEAN)(st == MSGIRQ_STATUS_NO_VECTORS && info == NULL), st);
        }
    }

    /* INTx fallback, as a client does after a fallback status. Interrupt
     * Disable stays set after any disconnect (docs/using/api.md), also one
     * made by another driver that held this function earlier in the boot,
     * so a client that wants INTx clears it first. */
    if (d->HaveLine) {
        (VOID)MtClearIntd(d);
        d->LineCount = 0;
        ns = IoConnectInterrupt(&d->LineObject, MtLineIsr, d, NULL, d->Line.Vector,
                                d->Line.Irql, d->Line.Irql, d->Line.Mode,
                                (BOOLEAN)(d->Line.ShareDisposition == CmResourceShareShared),
                                d->Line.Affinity, FALSE);
        if (NT_SUCCESS(ns)) {
#if defined(_X86_)
            MtIdtFor(d->LineObject);
#endif
            got = MtPing(d, MT_SHORT_PINGS);
            IoDisconnectInterrupt(d->LineObject);
            d->LineObject = NULL;
            MtResult(d, "intx-fallback", (BOOLEAN)(got == MT_SHORT_PINGS && d->LineCount == MT_SHORT_PINGS),
                     (got << 16) | (ULONG)d->LineCount);
        } else {
            MtResult(d, "intx-fallback", FALSE, (ULONG)ns);
        }
    }

    if (mode != MSGIRQ_MODE_FAKE_IRQ) {
        return;
    }

    /* The MSI connection. */
    MtParams(d, &p, MT_OWN_FLAGS);
    d->IsrCount = 0;
    st = MsgIrqConnect(&p, &info);
    if (d->ExpectPic) {
        /* A PIC-mode HAL whose processor has its local APIC enabled: the
         * line's vector is refused (record 01, section 1). */
        MtResult(d, "connect-refused-pic-line",
                 (BOOLEAN)(st == MSGIRQ_STATUS_HAL_UNSUPPORTED && info == NULL), st);
        d->Info = info;
        return;
    }
    MtResult(d, "connect", (BOOLEAN)(st == MSGIRQ_STATUS_OK && info != NULL), st);
    if (st != MSGIRQ_STATUS_OK) {
        /* A failed connect that returned Info is a live connection: the
         * removal path ends it (MtStop). */
        d->Info = info;
        return;
    }
    d->Info = info;
    MtTrace("MT: info count %lu irql %lu vector %lx addr %08lx data %04lx affinity %08lx object %08lx\n",
            info->MessageCount, (ULONG)info->UnifiedIrql, info->MessageInfo[0].Vector,
            info->MessageInfo[0].MessageAddress, info->MessageInfo[0].MessageData,
            (ULONG)info->MessageInfo[0].Affinity, (ULONG)(ULONG_PTR)info->MessageInfo[0].InterruptObject);
    MtResult(d, "msi-enabled", (BOOLEAN)(MtMsiState(d, &ctl, &cmd) && (ctl & 1) && (cmd & 0x4)),
             ((ULONG)ctl << 16) | cmd);
    got = MtPing(d, MT_PINGS);
    MtResult(d, "msi-ping", (BOOLEAN)(got == MT_PINGS && d->IsrCount == MT_PINGS),
             (got << 16) | (ULONG)d->IsrCount);
    if (d->IdtLeg) {
        MtIdtLeg(d, info);
    }
    if (d->HeldLeg) {
        MtHeldLeg(d, info);
    }

    st = MsgIrqConnect(&p, &info2);
    MtResult(d, "second-connect-in-use", (BOOLEAN)(st == MSGIRQ_STATUS_IN_USE && info2 == NULL), st);

    /* Record 01, section 10: the copy is not ended while it holds a
     * connection, and the refusal changes nothing (the pings below). */
    st = MsgIrqUninitialize();
    MtResult(d, "uninit-while-connected-in-use",
             (BOOLEAN)(st == MSGIRQ_STATUS_IN_USE && MsgIrqGetMode() == MSGIRQ_MODE_FAKE_IRQ), st);

    st = MsgIrqReArm(info);
    d->IsrCount = 0;
    got = MtPing(d, MT_SHORT_PINGS);
    MtResult(d, "rearm", (BOOLEAN)(st == MSGIRQ_STATUS_OK && got == MT_SHORT_PINGS), (st << 16) | got);

    st = MsgIrqDisconnect(info, 0);
    MtResult(d, "disconnect", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
    if (st != MSGIRQ_STATUS_OK) {
        return;                                 /* d->Info stays live for MtStop */
    }
    d->Info = NULL;
    /* MSI off, Interrupt Disable kept set (owner, 2026-11-10). */
    MtResult(d, "msi-disabled", (BOOLEAN)(MtMsiState(d, &ctl, &cmd) && (ctl & 1) == 0 && (cmd & 0x400) != 0),
             ((ULONG)ctl << 16) | cmd);
    /* After the disconnect a raise reaches no ISR of ours. */
    before = d->IsrCount;
    MtWrite(d, EDU_IRQ_RAISE, 1);
    {
        LARGE_INTEGER t;
        t.QuadPart = -1000000;                  /* 100 ms */
        KeDelayExecutionThread(KernelMode, FALSE, &t);
    }
    MtResult(d, "no-isr-after-disconnect", (BOOLEAN)(d->IsrCount == before), (ULONG)(d->IsrCount - before));
    MtWrite(d, EDU_IRQ_ACK, MtRead(d, EDU_IRQ_STATUS));
    if (d->HeldLeg) {
        MtModeLeg(d, &p);
        if (d->Info != NULL) {
            return;                             /* not disconnected: MtStop's */
        }
    }

    /* Connect and disconnect cycles. */
    for (i = 0; i < MT_CYCLES; i++) {
        d->IsrCount = 0;
        st = MsgIrqConnect(&p, &info);
        if (info != NULL) {
            d->Info = info;
        }
        if (st != MSGIRQ_STATUS_OK) {
            break;
        }
        got = MtPing(d, 10);
        st = MsgIrqDisconnect(info, 0);
        if (st != MSGIRQ_STATUS_OK) {
            break;                              /* d->Info stays live */
        }
        d->Info = NULL;
        if (got != 10) {
            break;
        }
    }
    MtResult(d, "cycles", (BOOLEAN)(i == MT_CYCLES), (i << 16) | st);
    if (d->Info != NULL) {
        return;
    }

#if defined(MSGTEST_THREAD_LEGS)
    MtThreadLegs(d);
    if (d->Info != NULL) {
        return;                                 /* a leg left its connection live: MtStop's */
    }
#endif
#if defined(MSGTEST_Q3_LEGS)
    if (d->RollLeg && !d->Rocker && !d->Isa) {
        MtRollLeg(d);
        if (d->Info != NULL) {
            return;
        }
    }
    if (d->EoiLeg && !d->Rocker && !d->Isa) {
        MtEoiLeg(d);
        if (d->Info != NULL) {
            return;
        }
    }
#endif

    /* Leave a live connection for the removal path. */
    st = MsgIrqConnect(&p, &d->Info);
    MtResult(d, "connect-for-remove", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
}

/* ------------------------------------------------------------------ */
/* WDM plumbing                                                        */
/* ------------------------------------------------------------------ */

static NTSTATUS MtComplete(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Context)
{
    UNREFERENCED_PARAMETER(Fdo);
    if (Irp->PendingReturned) {
        KeSetEvent((PKEVENT)Context, 0, FALSE);
    }
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS MtForwardWait(MT_DEV *d, PIRP Irp)
{
    KEVENT event;
    NTSTATUS status;

    KeInitializeEvent(&event, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, MtComplete, &event, TRUE, TRUE, TRUE);
    status = IoCallDriver(d->Lower, Irp);
    if (status == STATUS_PENDING) {
        KeWaitForSingleObject(&event, Executive, KernelMode, FALSE, NULL);
        status = Irp->IoStatus.Status;
    }
    return status;
}

/* ------------------------------------------------------------------ */
/* Diagnostic: EnumDump 1 lists, before the claim, every device instance */
/* key under Enum whose configurations name an ISA IRQ, with the IRQs of  */
/* its boot, allocated and possible configuration as masks and whether    */
/* the key has a Control subkey: which devnode it is that makes the       */
/* picker exclude an IRQ (record 05, section 2.3). It walks the keys with */
/* the library's own readers, which this file has compiled in.            */
/* ------------------------------------------------------------------ */

#if MT_ISA
static VOID MtPutName(const UCHAR *Info)
{
    const KEY_BASIC_INFORMATION *b = (const KEY_BASIC_INFORMATION *)Info;
    char c[2];
    ULONG k;

    c[1] = 0;
    for (k = 0; k < b->NameLength / sizeof(WCHAR); k++) {
        c[0] = (b->Name[k] >= 0x20 && b->Name[k] < 0x7F) ? (char)b->Name[k] : '?';
        MtPuts(c);
    }
}

static VOID MtEnumDump(VOID)
{
    static const WCHAR enumPath[] = L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Enum";
    PUCHAR n[3];
    PUCHAR buf;
    HANDLE root, k1, k2, k3, sub;
    ULONG i, j, m, boot, alloc, basic, ctl;
    NTSTATUS ns;

    if (MsgIrqpG.IsaOpenKey == NULL || MsgIrqpG.IsaEnumKey == NULL || MsgIrqpG.IsaQueryValue == NULL ||
        MsgIrqpG.IsaClose == NULL) {
        MtTrace("MT: enum dump: the registry routines are not resolved\n");
        return;
    }
    buf = (PUCHAR)ExAllocatePoolWithTag(PagedPool, 3 * MSGIRQP_REG_NAME_BYTES + MSGIRQP_REG_VALUE_BYTES,
                                        MT_TAG);
    if (buf == NULL) {
        return;
    }
    n[0] = buf + MSGIRQP_REG_VALUE_BYTES;
    n[1] = n[0] + MSGIRQP_REG_NAME_BYTES;
    n[2] = n[1] + MSGIRQP_REG_NAME_BYTES;
    if (!NT_SUCCESS(MsgIrqpRegOpen(NULL, enumPath, MsgIrqpWideBytes(enumPath), &root))) {
        ExFreePool(buf);
        return;
    }
    for (i = 0; i < MSGIRQP_REG_MAX_KEYS; i++) {
        ns = MsgIrqpRegChild(root, i, n[0], &k1);
        if (ns == STATUS_NO_MORE_ENTRIES) {
            break;
        }
        if (!NT_SUCCESS(ns)) {
            continue;
        }
        for (j = 0; j < MSGIRQP_REG_MAX_KEYS; j++) {
            ns = MsgIrqpRegChild(k1, j, n[1], &k2);
            if (ns == STATUS_NO_MORE_ENTRIES) {
                break;
            }
            if (!NT_SUCCESS(ns)) {
                continue;
            }
            for (m = 0; m < MSGIRQP_REG_MAX_KEYS; m++) {
                ns = MsgIrqpRegChild(k2, m, n[2], &k3);
                if (ns == STATUS_NO_MORE_ENTRIES) {
                    break;
                }
                if (!NT_SUCCESS(ns)) {
                    continue;
                }
                boot = alloc = basic = ctl = 0;
                if (NT_SUCCESS(MsgIrqpRegOpen(k3, L"LogConf", 14, &sub))) {
                    MsgIrqpRegMark(sub, L"BootConfig", REG_RESOURCE_LIST, buf, &boot, NULL);
                    MsgIrqpRegMark(sub, L"BasicConfigVector", REG_RESOURCE_REQUIREMENTS_LIST, buf, &basic,
                                   NULL);
                    ZwClose(sub);
                }
                if (NT_SUCCESS(MsgIrqpRegOpen(k3, L"Control", 14, &sub))) {
                    ctl = 1;
                    MsgIrqpRegMark(sub, L"AllocConfig", REG_RESOURCE_LIST, buf, &alloc, NULL);
                    ZwClose(sub);
                }
                if ((boot | alloc | basic) != 0) {
                    MtTrace("MT: enum ");
                    MtPutName(n[0]);
                    MtPuts("\\");
                    MtPutName(n[1]);
                    MtPuts("\\");
                    MtPutName(n[2]);
                    MtTrace(" control %lu boot %04lx alloc %04lx possible %04lx\n", ctl, boot, alloc, basic);
                }
                ZwClose(k3);
            }
            ZwClose(k2);
        }
        ZwClose(k1);
    }
    ZwClose(root);
    ExFreePool(buf);
}

/* ------------------------------------------------------------------ */
/* Diagnostic: EnumDump 2 makes the same walk and prints every interrupt  */
/* descriptor of every device instance key raw, whatever its number: the  */
/* interface type, the bus, the share disposition, the flags, and level,  */
/* vector and affinity (a resource list) or the range (a requirement), so */
/* that what Windows records for an interrupt above 15 can be read. It    */
/* reads each value as the library's scan does (the same routines, the    */
/* same buffer) and says when the scan would not see a value: absent, of  */
/* another type, larger than the buffer, or unreadable. EnumDump 3 also   */
/* lists the keys that have no interrupt descriptor at all.               */
/* ------------------------------------------------------------------ */

#define MT_RAW_ABSENT 0
#define MT_RAW_OK     1
#define MT_RAW_TYPE   2
#define MT_RAW_LARGE  3
#define MT_RAW_ERROR  4

static const char *const MtRawWord[5] = { "absent", "ok", "other-type", "too-large", "error" };

/* One value into Buf; *Bytes its data length when MT_RAW_OK. */
static ULONG MtRawRead(HANDLE Key, PCWSTR Name, ULONG Type, PUCHAR Buf, ULONG *Bytes)
{
    PKEY_VALUE_PARTIAL_INFORMATION v = (PKEY_VALUE_PARTIAL_INFORMATION)Buf;
    UNICODE_STRING u;
    ULONG got = 0;
    ULONG room = MSGIRQP_REG_VALUE_BYTES - FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data);
    NTSTATUS ns;

    *Bytes = 0;
    u.Buffer = (PWSTR)Name;
    u.Length = (USHORT)MsgIrqpWideBytes(Name);
    u.MaximumLength = u.Length;
    ns = MsgIrqpG.IsaQueryValue(Key, &u, KeyValuePartialInformation, v, MSGIRQP_REG_VALUE_BYTES, &got);
    if (ns == STATUS_OBJECT_NAME_NOT_FOUND) {
        return MT_RAW_ABSENT;
    }
    if (ns == STATUS_BUFFER_OVERFLOW || ns == STATUS_BUFFER_TOO_SMALL) {
        return MT_RAW_LARGE;
    }
    if (!NT_SUCCESS(ns)) {
        return MT_RAW_ERROR;
    }
    if (v->Type != Type) {
        return MT_RAW_TYPE;
    }
    if (v->DataLength > room) {
        return MT_RAW_LARGE;
    }
    *Bytes = v->DataLength;
    return MT_RAW_OK;
}

/* The interrupt descriptors of a CM_RESOURCE_LIST: counted, and printed
 * when Tag is not NULL. The walk is MsgIrqpMarkCm's. */
static ULONG MtRawCm(const UCHAR *Data, ULONG Bytes, const char *Tag)
{
    const CM_FULL_RESOURCE_DESCRIPTOR *f;
    const CM_PARTIAL_RESOURCE_DESCRIPTOR *d;
    ULONG head = (ULONG)FIELD_OFFSET(CM_FULL_RESOURCE_DESCRIPTOR, PartialResourceList.PartialDescriptors);
    ULONG count, off, n, k, j, ds;
    ULONG found = 0;

    if (Bytes < 4) {
        return 0;
    }
    count = MsgIrqpLe32(Data);
    off = 4;
    for (k = 0; k < count; k++) {
        if (Bytes - off < head) {
            return found;
        }
        f = (const CM_FULL_RESOURCE_DESCRIPTOR *)(Data + off);
        n = f->PartialResourceList.Count;
        off += head;
        for (j = 0; j < n; j++) {
            if (Bytes - off < sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)) {
                return found;
            }
            d = (const CM_PARTIAL_RESOURCE_DESCRIPTOR *)(Data + off);
            off += sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR);
            if (d->Type == CmResourceTypeInterrupt) {
                found++;
                if (Tag != NULL) {
                    MtTrace("MT: enum2   %s iface %lu bus %lu share %lu flags %lx level %lx vector %lx "
                            "affinity %lx:%08lx\n", Tag, (ULONG)f->InterfaceType, f->BusNumber,
                            (ULONG)d->ShareDisposition, (ULONG)d->Flags, d->u.Interrupt.Level,
                            d->u.Interrupt.Vector, (ULONG)((ULONGLONG)d->u.Interrupt.Affinity >> 32),
                            (ULONG)d->u.Interrupt.Affinity);
                }
            } else if (d->Type == CmResourceTypeDeviceSpecific) {
                ds = d->u.DeviceSpecificData.DataSize;
                if (ds > Bytes - off) {
                    return found;
                }
                off += ds;
            }
        }
    }
    return found;
}

/* The interrupt descriptors of an IO_RESOURCE_REQUIREMENTS_LIST, the same
 * way. The walk is MsgIrqpMarkIo's. */
static ULONG MtRawIo(const UCHAR *Data, ULONG Bytes, const char *Tag)
{
    const IO_RESOURCE_REQUIREMENTS_LIST *r = (const IO_RESOURCE_REQUIREMENTS_LIST *)Data;
    const IO_RESOURCE_DESCRIPTOR *d;
    ULONG head = (ULONG)FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List);
    ULONG lhead = (ULONG)FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors);
    ULONG off, n, k, j;
    ULONG found = 0;

    if (Bytes < head) {
        return 0;
    }
    off = head;
    for (k = 0; k < r->AlternativeLists; k++) {
        if (Bytes - off < lhead) {
            return found;
        }
        n = ((const IO_RESOURCE_LIST *)(Data + off))->Count;
        off += lhead;
        for (j = 0; j < n; j++) {
            if (Bytes - off < sizeof(IO_RESOURCE_DESCRIPTOR)) {
                return found;
            }
            d = (const IO_RESOURCE_DESCRIPTOR *)(Data + off);
            off += sizeof(IO_RESOURCE_DESCRIPTOR);
            if (d->Type == CmResourceTypeInterrupt) {
                found++;
                if (Tag != NULL) {
                    MtTrace("MT: enum2   %s iface %lu bus %lu list %lu option %lu share %lu flags %lx "
                            "min %lx max %lx\n", Tag, (ULONG)r->InterfaceType, r->BusNumber, k,
                            (ULONG)d->Option, (ULONG)d->ShareDisposition, (ULONG)d->Flags,
                            d->u.Interrupt.MinimumVector, d->u.Interrupt.MaximumVector);
                }
            }
        }
    }
    return found;
}

/* One value of Key: its state in *State, its interrupt descriptors
 * counted and, with a Tag, printed. */
static ULONG MtRawValue(HANDLE Key, PCWSTR Name, ULONG Type, PUCHAR Buf, const char *Tag, ULONG *State)
{
    PKEY_VALUE_PARTIAL_INFORMATION v = (PKEY_VALUE_PARTIAL_INFORMATION)Buf;
    ULONG bytes;

    *State = MtRawRead(Key, Name, Type, Buf, &bytes);
    if (*State != MT_RAW_OK) {
        return 0;
    }
    return (Type == REG_RESOURCE_LIST) ? MtRawCm(v->Data, bytes, Tag) : MtRawIo(v->Data, bytes, Tag);
}

static VOID MtEnumDumpRaw(BOOLEAN All)
{
    static const WCHAR enumPath[] = L"\\Registry\\Machine\\SYSTEM\\CurrentControlSet\\Enum";
    PUCHAR n[3];
    PUCHAR buf;
    HANDLE root, k1, k2, k3, log, ctlkey;
    ULONG i, j, m, pass, found;
    ULONG st[3];
    NTSTATUS ns;

    if (MsgIrqpG.IsaOpenKey == NULL || MsgIrqpG.IsaEnumKey == NULL || MsgIrqpG.IsaQueryValue == NULL ||
        MsgIrqpG.IsaClose == NULL) {
        MtTrace("MT: enum2: the registry routines are not resolved\n");
        return;
    }
    buf = (PUCHAR)ExAllocatePoolWithTag(PagedPool, 3 * MSGIRQP_REG_NAME_BYTES + MSGIRQP_REG_VALUE_BYTES,
                                        MT_TAG);
    if (buf == NULL) {
        return;
    }
    n[0] = buf + MSGIRQP_REG_VALUE_BYTES;
    n[1] = n[0] + MSGIRQP_REG_NAME_BYTES;
    n[2] = n[1] + MSGIRQP_REG_NAME_BYTES;
    if (!NT_SUCCESS(MsgIrqpRegOpen(NULL, enumPath, MsgIrqpWideBytes(enumPath), &root))) {
        ExFreePool(buf);
        return;
    }
    MtTrace("MT: enum2 begin\n");
    for (i = 0; i < MSGIRQP_REG_MAX_KEYS; i++) {
        ns = MsgIrqpRegChild(root, i, n[0], &k1);
        if (ns == STATUS_NO_MORE_ENTRIES) {
            break;
        }
        if (!NT_SUCCESS(ns)) {
            continue;
        }
        for (j = 0; j < MSGIRQP_REG_MAX_KEYS; j++) {
            ns = MsgIrqpRegChild(k1, j, n[1], &k2);
            if (ns == STATUS_NO_MORE_ENTRIES) {
                break;
            }
            if (!NT_SUCCESS(ns)) {
                continue;
            }
            for (m = 0; m < MSGIRQP_REG_MAX_KEYS; m++) {
                ns = MsgIrqpRegChild(k2, m, n[2], &k3);
                if (ns == STATUS_NO_MORE_ENTRIES) {
                    break;
                }
                if (!NT_SUCCESS(ns)) {
                    continue;
                }
                log = NULL;
                ctlkey = NULL;
                MsgIrqpRegOpen(k3, L"LogConf", 14, &log);
                MsgIrqpRegOpen(k3, L"Control", 14, &ctlkey);
                /* Pass 0 counts; pass 1 prints the key and its descriptors. */
                for (pass = 0; pass < 2; pass++) {
                    found = 0;
                    st[0] = st[1] = st[2] = MT_RAW_ABSENT;
                    if (pass == 1) {
                        MtTrace("MT: enum2 ");
                        MtPutName(n[0]);
                        MtPuts("\\");
                        MtPutName(n[1]);
                        MtPuts("\\");
                        MtPutName(n[2]);
                        MtTrace(" logconf %lu control %lu\n", (ULONG)(log != NULL), (ULONG)(ctlkey != NULL));
                    }
                    if (log != NULL) {
                        found += MtRawValue(log, L"BootConfig", REG_RESOURCE_LIST, buf,
                                            pass ? "boot" : NULL, &st[0]);
                        found += MtRawValue(log, L"BasicConfigVector", REG_RESOURCE_REQUIREMENTS_LIST, buf,
                                            pass ? "possible" : NULL, &st[1]);
                    }
                    if (ctlkey != NULL) {
                        found += MtRawValue(ctlkey, L"AllocConfig", REG_RESOURCE_LIST, buf,
                                            pass ? "alloc" : NULL, &st[2]);
                    }
                    if (pass == 1) {
                        MtTrace("MT: enum2   values boot %s possible %s alloc %s interrupts %lu\n",
                                MtRawWord[st[0]], MtRawWord[st[1]], MtRawWord[st[2]], found);
                    } else if (found == 0 && !All) {
                        break;
                    }
                }
                if (log != NULL) {
                    ZwClose(log);
                }
                if (ctlkey != NULL) {
                    ZwClose(ctlkey);
                }
                ZwClose(k3);
            }
            ZwClose(k2);
        }
        ZwClose(k1);
    }
    ZwClose(root);
    ExFreePool(buf);
    MtTrace("MT: enum2 end\n");
}

/* The claim at IRP_MN_START_DEVICE (design record 05, section 2.5). */
static VOID MtIsaClaim(MT_DEV *d)
{
    MSGIRQ_CONNECT_PARAMS p;
    MSGIRQ_ISA_PARAMS o;
    MSGIRQ_ISA_RESULT *r = &d->IsaResult;
    ULONG k;
    ULONG a;

    MtIsaOptions(d, &o);
    MtParams(d, &p, 0);
    if (d->IsaV1 & 2) {
        /* An earlier client's result: nothing may be written past it. */
        RtlFillMemory(r, sizeof(*r), 0xA5);
        r->Size = MSGIRQ_ISA_RESULT_V1_SIZE;
    } else {
        RtlZeroMemory(r, sizeof(*r));
        r->Size = sizeof(*r);
    }
    MtTrace("MT: claim begin pools %lu range %lu-%lu ioapics %lx excludes %lu candidates %lu v1 %lu\n",
            d->IsaPools, d->IsaHighFirst, d->IsaHighLast, d->IsaHighIoApics, d->IsaHighExcludeBytes / 2,
            d->IsaOrderCount, d->IsaV1);
    if (d->Exhaust != 0 && d->ExhaustWhen == 0) {
        MtExhaust(d);
    }
    if (d->DriveWhen & 1) {
        MtDriveStart(d);
    }
    d->IsaStatus = MsgIrqIsaClaim(&p, &o, r);
    if (d->DriveWhen & 1) {
        MtDriveStop(d);
    }
    d->IsaIrq = r->Irq;
    d->IsaDriveReason = r->Reason[d->DriveIrq & 0xF];
    d->IsaMembers = r->Members;
    d->IsaSawFull = FALSE;
    d->IsaSawJoined = FALSE;
    for (k = 0; k < 16; k++) {
        if (r->Reason[k] == MSGIRQ_ISA_FULL) {
            d->IsaSawFull = TRUE;
        }
        if (r->Reason[k] == MSGIRQ_ISA_JOINED && k == r->Irq) {
            d->IsaSawJoined = TRUE;
        }
    }
    d->IsaClaimed = (BOOLEAN)(d->IsaStatus == MSGIRQ_STATUS_OK);
    MtTrace("MT: isa claim status %lu irq %lu sci %lx sources %lx members %lu\n", d->IsaStatus,
            r->Irq, r->Sci, r->Sources, r->Members);
    for (k = 0; k < 16; k++) {
        MtTrace("MT: isa irq %lu reason %lu detail %lx\n", k, (ULONG)r->Reason[k], r->Detail[k]);
    }
    if (d->IsaV1 & 2) {
        for (k = MSGIRQ_ISA_RESULT_V1_SIZE; k < sizeof(*r) && ((PUCHAR)r)[k] == 0xA5; k++) {
        }
        MtResult(d, "isa-v1-result-untouched", (BOOLEAN)(k == sizeof(*r)), k);
        /* The checks below read the newer fields as an earlier client
         * would have them: absent. */
        RtlZeroMemory((PUCHAR)r + MSGIRQ_ISA_RESULT_V1_SIZE, sizeof(*r) - MSGIRQ_ISA_RESULT_V1_SIZE);
        r->HighEnd = 0xFFFFFFFFUL;
        return;
    }
    /* The second pool's part of the result (section 2.9): the pools
     * scanned, the range used, where it ended, and each upper input's
     * reason, as runs of inputs with the same reason. */
    MtTrace("MT: isa pools scanned %lu range %lu-%lu ioapics %lx of %lu end %lx last %lu detail %lx\n",
            r->PoolsScanned, r->HighFirst, r->HighLast, r->HighIoApics, r->HighIoApicCount, r->HighEnd,
            r->HighLastInput, r->HighDetail);
    if (r->PoolsScanned & MSGIRQ_POOL_HIGH) {
        MtTrace("MT: isa high budget %lu new %lu spent %lu\n", r->HighBudget, r->HighNew, r->HighSpent);
        MtTrace("MT: isa high");
        for (a = 24; a < 256; a = k) {
            for (k = a + 1; k < 256 && r->HighReason[k] == r->HighReason[a]; k++) {
            }
            if (k == a + 1) {
                MtTrace(" %lu:%lu", a, (ULONG)r->HighReason[a]);
            } else {
                MtTrace(" %lu-%lu:%lu", a, k - 1, (ULONG)r->HighReason[a]);
            }
        }
        MtTrace("\n");
    }
}

/* What a leg expects of the claim's result beyond its status. */
static VOID MtPoolChecks(MT_DEV *d)
{
    const MSGIRQ_ISA_RESULT *r = &d->IsaResult;
    ULONG k;

    if (d->ExpectIrq != 0) {
        MtResult(d, "isa-irq-expected", (BOOLEAN)(d->IsaClaimed && d->IsaIrq == d->ExpectIrq), d->IsaIrq);
    }
    if (d->ExpectPools != 0) {
        MtResult(d, "isa-pools-scanned", (BOOLEAN)(r->PoolsScanned == d->ExpectPools), r->PoolsScanned);
    }
    if (d->ExpectEnd != 0) {
        MtResult(d, "isa-high-end", (BOOLEAN)(r->HighEnd == d->ExpectEnd), r->HighEnd);
    }
    if (d->ExpectNew != 0xFFFFFFFFUL) {
        MtResult(d, "isa-high-new", (BOOLEAN)(r->HighNew == d->ExpectNew), r->HighNew);
    }
    if (d->ExpectSpent != 0xFFFFFFFFUL) {
        MtResult(d, "isa-high-spent", (BOOLEAN)(r->HighSpent == d->ExpectSpent), r->HighSpent);
    }
    for (k = 0; k + 1 < d->ExpectHighBytes; k += 2) {
        MtResult(d, "isa-high-reason", (BOOLEAN)(r->HighReason[d->ExpectHigh[k]] == d->ExpectHigh[k + 1]),
                 ((ULONG)d->ExpectHigh[k] << 16) | r->HighReason[d->ExpectHigh[k]]);
    }
    if (d->IsaClaimed && d->IsaIrq >= MSGIRQ_HIGH_MIN && (d->IsaV1 & 2) == 0) {
        /* A claim on an upper input is the function's alone, whatever
         * flags it was made with, and says so in the result. */
        MtResult(d, "isa-high-exclusive",
                 (BOOLEAN)(d->IsaMembers == 1 && r->HighReason[d->IsaIrq] == MSGIRQ_ISA_CHOSEN &&
                           r->HighLastInput == d->IsaIrq && (r->PoolsScanned & MSGIRQ_POOL_HIGH) != 0),
                 d->IsaMembers);
    }
}

/* ------------------------------------------------------------------ */
/* Stimulus: a ping of the live connection some seconds after the start */
/* (across a rebalance of another device, for instance).                */
/* ------------------------------------------------------------------ */

#endif

static VOID MtLateThread(PVOID Context)
{
    MT_DEV *d = (MT_DEV *)Context;
    LARGE_INTEGER t;
    ULONG got;
    LONG before;
    ULONG fails = d->Fails;

    t.QuadPart = -(LONGLONG)(d->LatePing * 10000000UL);     /* LatePing <= 400 */
    if (KeWaitForSingleObject(&d->LateStop, Executive, KernelMode, FALSE, &t) == STATUS_TIMEOUT &&
        d->Info != NULL) {
        before = d->IsrCount;
        got = MtPing(d, MT_SHORT_PINGS);
        MtResult(d, "late-ping", (BOOLEAN)(got == MT_SHORT_PINGS && d->IsrCount - before == MT_SHORT_PINGS),
                 (got << 16) | (ULONG)(d->IsrCount - before));
        MtTrace("MT: RESULT late %s\n", d->Fails == fails ? "PASS" : "FAIL");
    }
    KeSetEvent(&d->LateDone, 0, FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID MtLateStart(MT_DEV *d)
{
    HANDLE h;

    if (d->LatePing == 0 || d->Info == NULL || d->LateRunning) {
        return;
    }
    KeClearEvent(&d->LateStop);
    KeClearEvent(&d->LateDone);
    if (NT_SUCCESS(PsCreateSystemThread(&h, THREAD_ALL_ACCESS, NULL, NULL, NULL, MtLateThread, d))) {
        ZwClose(h);
        d->LateRunning = TRUE;
    } else {
        KeSetEvent(&d->LateDone, 0, FALSE);
    }
}

static VOID MtLateStop(MT_DEV *d)
{
    if (!d->LateRunning) {
        return;
    }
    KeSetEvent(&d->LateStop, 0, FALSE);
    KeWaitForSingleObject(&d->LateDone, Executive, KernelMode, FALSE, NULL);
    d->LateRunning = FALSE;
}

/* ------------------------------------------------------------------ */
/* Stimulus: Race (DWORD, a count of rounds). Instead of the sequence,  */
/* a system thread claims (with Isa) and connects at instants taken     */
/* from the system clock, so that a second driver with its own copy of  */
/* the library, started with the same values, does the same at the same */
/* moment (record 05, section 2.10). Each round: wait for the next      */
/* multiple of RacePeriod milliseconds (plus RaceStep times the round's */
/* number modulo 8, to slide one driver's claim across the other's),    */
/* claim, connect, ping, hold RaceHold milliseconds, ping, disconnect,  */
/* release, and write one line with the statuses and the times.         */
/* ------------------------------------------------------------------ */

/* The performance counter in units of 100 microseconds: the same clock
 * in every driver of the machine. */
#if MT_ISA
static ULONG MtStamp(VOID)
{
    LARGE_INTEGER f;
    LARGE_INTEGER c;

    c = KeQueryPerformanceCounter(&f);
    if (f.QuadPart == 0) {
        return 0;
    }
    return (ULONG)((c.QuadPart * 10000) / f.QuadPart);
}

static VOID MtRaceRounds(PVOID Context)
{
    MT_DEV *d = (MT_DEV *)Context;
    MSGIRQ_CONNECT_PARAMS p;
    MSGIRQ_ISA_PARAMS o;
    MSGIRQ_ISA_RESULT r;
    PMSGIRQ_MESSAGE_INFO info;
    PKINTERRUPT line;
    LARGE_INTEGER now;
    LARGE_INTEGER due;
    LONGLONG period = (LONGLONG)d->RacePeriod * 10000;
    char reasons[17];
    ULONG n;
    ULONG k;
    ULONG t0, t1, t2, t3, t4;
    ULONG cs, st, ds, rs, got, intx;
    ULONG won = 0, lost = 0, other = 0, seen = 0;

    for (n = 0; n < d->Race; n++) {
        KeQuerySystemTime(&now);
        due.QuadPart = (now.QuadPart / period + 1) * period +
                       (LONGLONG)((n % 8) * d->RaceStep) * 10000;
        if (KeWaitForSingleObject(&d->RaceStop, Executive, KernelMode, FALSE, &due) != STATUS_TIMEOUT) {
            break;
        }
        cs = st = ds = rs = 0xFF;
        got = 0;
        intx = 0;
        info = NULL;
        RtlZeroMemory(&r, sizeof(r));
        r.Size = sizeof(r);
        for (k = 0; k < 16; k++) {
            reasons[k] = '-';
        }
        reasons[16] = 0;
        t0 = t1 = t2 = t3 = t4 = MtStamp();
        if (d->Isa) {
            MtIsaOptions(d, &o);
            MtParams(d, &p, 0);
            cs = MsgIrqIsaClaim(&p, &o, &r);
            if (cs == MSGIRQ_STATUS_OK) {
                d->IsaClaimed = TRUE;           /* the stop path releases what a round leaves */
                d->IsaIrq = r.Irq;
            }
            for (k = 0; k < 16; k++) {
                reasons[k] = "0123456789abcdef"[r.Reason[k] & 0xF];
                seen |= 1UL << (r.Reason[k] & 0xF);
            }
            t1 = t2 = t3 = t4 = MtStamp();
        }
        if (!d->Isa || cs == MSGIRQ_STATUS_OK) {
            MtParams(d, &p, d->Isa ? MSGIRQ_CONNECT_FLAG_ISA_LINE : MT_OWN_FLAGS);
            d->IsrCount = 0;
            st = MsgIrqConnect(&p, &info);
            t2 = t3 = t4 = MtStamp();
            if (info != NULL) {
                d->Info = info;
            }
            if (st == MSGIRQ_STATUS_OK) {
                got = MtPing(d, 5);
                MtDelay(d->RaceHold);
                got += MtPing(d, 5);
                ds = MsgIrqDisconnect(info, 0);
                if (ds == MSGIRQ_STATUS_OK) {
                    d->Info = NULL;
                    MtDpcRundown(d);
                }
                t3 = t4 = MtStamp();
            } else if (!d->Isa && info == NULL && d->HaveLine) {
                /* The client's INTx fallback after a refusal: it must fail
                 * too while another driver holds the line exclusively. */
                intx = (ULONG)IoConnectInterrupt(&line, MtLineIsr, d, NULL, d->Line.Vector, d->Line.Irql,
                                                 d->Line.Irql, d->Line.Mode,
                                                 (BOOLEAN)(d->Line.ShareDisposition == CmResourceShareShared),
                                                 d->Line.Affinity, FALSE);
                if (NT_SUCCESS((NTSTATUS)intx)) {
                    IoDisconnectInterrupt(line);
                }
                t3 = t4 = MtStamp();
            }
        }
        if (d->Isa && cs == MSGIRQ_STATUS_OK && d->Info == NULL) {
            MtParams(d, &p, 0);
            rs = MsgIrqIsaRelease(&p);
            if (rs == MSGIRQ_STATUS_OK) {
                d->IsaClaimed = FALSE;
                d->IsaIrq = 0;
            }
            t4 = MtStamp();
        }
        if (st == MSGIRQ_STATUS_OK && got == 10 && ds == MSGIRQ_STATUS_OK &&
            (!d->Isa || rs == MSGIRQ_STATUS_OK)) {
            won++;
        } else if ((d->Isa && cs == MSGIRQ_STATUS_NO_VECTORS) ||
                   (!d->Isa && st == MSGIRQ_STATUS_NO_VECTORS && info == NULL)) {
            lost++;
        } else {
            other++;
        }
        MtTrace("MT: race %lu claim %lu irq %lu members %lu reasons %s connect %lu got %lu disconnect %lu "
                "release %lu intx %08lx t %lu %lu %lu %lu %lu\n", n, cs, r.Irq, r.Members, reasons, st,
                got, ds, rs, intx, t0, t1, t2, t3, t4);
        if (d->Info != NULL || d->IsaClaimed) {
            break;                              /* something is still held: the stop path ends it */
        }
    }
    MtTrace("MT: RESULT race %s rounds %lu won %lu refused %lu other %lu reasons %04lx\n",
            other == 0 ? "PASS" : "FAIL", n, won, lost, other, seen);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID MtRaceStart(MT_DEV *d)
{
    HANDLE h;

    if (d->RaceThread != NULL) {
        return;                                 /* a start on a started device: one thread only */
    }
    if (d->RacePeriod < 200) {
        d->RacePeriod = 2000;
    }
    KeClearEvent(&d->RaceStop);
    if (!NT_SUCCESS(PsCreateSystemThread(&h, THREAD_ALL_ACCESS, NULL, NULL, NULL, MtRaceRounds, d))) {
        MtResult(d, "race-thread", FALSE, 0);
        return;
    }
    /* The thread object, so that the stop waits for the thread itself to
     * have left this image, not for a signal it sends before it ends. The
     * handle is the system process's and was opened in kernel mode. */
    if (!NT_SUCCESS(ObReferenceObjectByHandle(h, THREAD_ALL_ACCESS, NULL, KernelMode, &d->RaceThread,
                                              NULL))) {
        /* No object to wait on later: the thread is told to end and is
         * waited for here, through the handle, before the handle goes. */
        d->RaceThread = NULL;
        KeSetEvent(&d->RaceStop, 0, FALSE);
        (VOID)ZwWaitForSingleObject(h, FALSE, NULL);
    }
    ZwClose(h);
}

static VOID MtRaceStop(MT_DEV *d)
{
    if (d->RaceThread == NULL) {
        return;
    }
    KeSetEvent(&d->RaceStop, 0, FALSE);
    KeWaitForSingleObject(d->RaceThread, Executive, KernelMode, FALSE, NULL);
    ObDereferenceObject(d->RaceThread);
    d->RaceThread = NULL;
}

/* ------------------------------------------------------------------ */
/* Power: S-IRPs become D-IRPs; a live connection is re-armed from the  */
/* D0 path (record 01: the device loses its MSI state across D3, S3     */
/* and S4).                                                             */
/* ------------------------------------------------------------------ */

#endif

/* The power IRPs' hold on the device (the integration guide's removal
 * row): taken in the dispatch routine for every power IRP that comes back
 * to a completion routine, a callback or the work item here, and given
 * back as the last use of the extension on that path. The removal waits
 * for the count to fall to zero, after the remove has gone down, before
 * the work item is freed and the device detached and deleted: a D0 IRP
 * still pending below, or kept for its work item, keeps the extension. */
static VOID MtPowerHold(MT_DEV *d)
{
    InterlockedIncrement((PLONG)&d->PowerRefs);
}

static VOID MtPowerLetGo(MT_DEV *d)
{
    InterlockedDecrement((PLONG)&d->PowerRefs);
}

/* The D0 IRP's continuation, at PASSIVE_LEVEL (the integration guide's
 * set-power-to-D0 row): the completion routine kept the IRP, so the
 * function stays in D0 and no other device power IRP is sent until this
 * has re-armed the connection, made its deliveries and completed the IRP. */
static VOID MtResumeWork(PDEVICE_OBJECT Fdo, PVOID Context)
{
    MT_DEV *d = (MT_DEV *)Context;
    PIRP irp = d->ResumeIrp;
    ULONG st;
    ULONG got;
    ULONG fails = d->Fails;
    USHORT ctl;
    USHORT cmd;

    UNREFERENCED_PARAMETER(Fdo);
    d->Resumes++;
    MtTrace("MT: resume %lu, connection %s\n", d->Resumes, d->Info != NULL ? "live" : "none");
    if (d->Info != NULL) {
        (VOID)MtMsiState(d, &ctl, &cmd);
        MtTrace("MT: resume before rearm: control %04lx command %04lx\n", (ULONG)ctl, (ULONG)cmd);
        d->IsrCount = 0;
        got = MtPingOrSkip(d, 3);
        MtTrace("MT: resume before rearm: %lu of 3 delivered\n", got);
        st = MsgIrqReArm(d->Info);
        d->IsrCount = 0;
        got = MtPingOrSkip(d, MT_SHORT_PINGS);
#if defined(MSGTEST_BENCH)
        d->IsrCount = (LONG)got;                /* delivery is not checked on a real function */
#endif
        /* and all of it with the function in D0: no set-power out of D0
         * was passed down while this ran */
        MtResult(d, "resume-rearm", (BOOLEAN)(st == MSGIRQ_STATUS_OK && got == MT_SHORT_PINGS &&
                                              d->IsrCount == MT_SHORT_PINGS && d->OutOfD0 == 0),
                 (st << 16) | got);
        MtTrace("MT: RESULT resume %s\n", d->Fails == fails ? "PASS" : "FAIL");
    }
    /* Only now may the next power IRP start, and the D0 IRP complete. */
    d->ResumeIrp = NULL;
    InterlockedExchange((PLONG)&d->ResumeQueued, 0);
    PoStartNextPowerIrp(irp);
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    MtPowerLetGo(d);
}

static NTSTATUS MtD0Done(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Context)
{
    MT_DEV *d = (MT_DEV *)Context;

    UNREFERENCED_PARAMETER(Fdo);
    /* The dispatch routine marked the IRP pending and returned
     * STATUS_PENDING, whatever happens here. */
    if (NT_SUCCESS(Irp->IoStatus.Status)) {
        InterlockedExchange((PLONG)&d->OutOfD0, 0);
    }
    if (NT_SUCCESS(Irp->IoStatus.Status) && d->Info != NULL &&
        InterlockedExchange((PLONG)&d->ResumeQueued, 1) == 0) {
        /* The stop closes the gate first and then waits for ResumeQueued
         * to clear, so either it sees this item or this sees the gate. */
        if (d->ResumeClosed) {
            InterlockedExchange((PLONG)&d->ResumeQueued, 0);
        } else {
            /* Kept: the work item re-arms at PASSIVE_LEVEL, and only then
             * lets the next power IRP start and completes this one. */
            d->ResumeIrp = Irp;
            InterlockedIncrement((PLONG)&d->ResumesAsked);
            IoQueueWorkItem(d->ResumeItem, MtResumeWork, DelayedWorkQueue, d);
            return STATUS_MORE_PROCESSING_REQUIRED;
        }
    }
    PoStartNextPowerIrp(Irp);
    MtPowerLetGo(d);
    return STATUS_SUCCESS;
}

static VOID MtDevReqDone(PDEVICE_OBJECT Dev, UCHAR Minor, POWER_STATE State, PVOID Context,
                         PIO_STATUS_BLOCK Io)
{
    PIRP s = (PIRP)Context;
    MT_DEV *d = (MT_DEV *)s->Tail.Overlay.DriverContext[0];

    UNREFERENCED_PARAMETER(Dev);
    UNREFERENCED_PARAMETER(Minor);
    UNREFERENCED_PARAMETER(State);
    UNREFERENCED_PARAMETER(Io);
    PoStartNextPowerIrp(s);
    IoCompleteRequest(s, IO_NO_INCREMENT);
    MtPowerLetGo(d);
}

static NTSTATUS MtSysDone(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Context)
{
    MT_DEV *d = (MT_DEV *)Context;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    POWER_STATE ps;

    UNREFERENCED_PARAMETER(Fdo);
    if (!NT_SUCCESS(Irp->IoStatus.Status)) {
        PoStartNextPowerIrp(Irp);
        MtPowerLetGo(d);
        return STATUS_SUCCESS;
    }
    ps.DeviceState = (sp->Parameters.Power.State.SystemState == PowerSystemWorking) ? PowerDeviceD0
                                                                                  : PowerDeviceD3;
    Irp->Tail.Overlay.DriverContext[0] = d;     /* for MtDevReqDone */
    if (!NT_SUCCESS(PoRequestPowerIrp(d->Pdo, IRP_MN_SET_POWER, ps, MtDevReqDone, Irp, NULL))) {
        PoStartNextPowerIrp(Irp);
        MtPowerLetGo(d);
        return STATUS_SUCCESS;
    }
    return STATUS_MORE_PROCESSING_REQUIRED;     /* MtDevReqDone completes it, and lets go */
}

static NTSTATUS MtPower(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    MT_DEV *d = (MT_DEV *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);

    if (sp->MinorFunction == IRP_MN_SET_POWER && sp->Parameters.Power.Type == SystemPowerState) {
        MtTrace("MT: power S%lu\n", (ULONG)sp->Parameters.Power.State.SystemState - 1);
        MtPowerHold(d);                         /* until MtSysDone or MtDevReqDone has let go */
        IoMarkIrpPending(Irp);
        IoCopyCurrentIrpStackLocationToNext(Irp);
        IoSetCompletionRoutine(Irp, MtSysDone, d, TRUE, TRUE, TRUE);
        (VOID)PoCallDriver(d->Lower, Irp);
        return STATUS_PENDING;
    }
    if (sp->MinorFunction == IRP_MN_SET_POWER && sp->Parameters.Power.Type == DevicePowerState) {
        MtTrace("MT: power D%lu\n", (ULONG)sp->Parameters.Power.State.DeviceState - 1);
        if (sp->Parameters.Power.State.DeviceState == PowerDeviceD0) {
            MtPowerHold(d);                     /* until MtD0Done or MtResumeWork has let go */
            IoMarkIrpPending(Irp);              /* the completion routine may keep it */
            IoCopyCurrentIrpStackLocationToNext(Irp);
            IoSetCompletionRoutine(Irp, MtD0Done, d, TRUE, TRUE, TRUE);
            (VOID)PoCallDriver(d->Lower, Irp);
            return STATUS_PENDING;
        }
        /* Out of D0 (the integration guide's row): the device's causes
         * masked and the connection kept, before the IRP goes down. These
         * test devices raise nothing unasked, so nothing is written for
         * the mask; what must hold is that nothing of the driver is still
         * at the function's registers: the D0 IRP before this one was kept
         * until its work item had finished, so that work is over. The
         * first set-power out of D0 after each kept D0 says so. */
        if (d->DxSeen != d->ResumesAsked) {
            d->DxSeen = d->ResumesAsked;
            MtResult(d, "dx-after-d0-continuation-finished", (BOOLEAN)(d->ResumeQueued == 0),
                     (ULONG)d->ResumeQueued);
        }
        InterlockedExchange((PLONG)&d->OutOfD0, 1);
    }
    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(d->Lower, Irp);
}

#if defined(MSGTEST_BENCH)
/* ------------------------------------------------------------------ */
/* The bench sequence (msgbench.sys): what can be shown on a real       */
/* function that this driver cannot make interrupt - the mode, the      */
/* claim and its listen, the vector the HAL gave and its IRQL, MSI      */
/* armed and disarmed in configuration space, a window in which nothing */
/* may arrive, the release and a claim of the same IRQ after it. Every  */
/* line is meant to be read without the source.                         */
/* ------------------------------------------------------------------ */

static const char *MtStatusName(ULONG St)
{
    static const char *n[] = { "OK", "VERSION", "NO_MSI_CAP", "HAL_UNSUPPORTED", "NO_VECTORS", "UNSUPPORTED",
                               "IN_USE", "NOT_INITIALIZED", "NO_MEMORY", "INVALID_PARAMETER", "CONFIG_ACCESS",
                               "(11)", "CLAIM_KEPT", "BRAKED", "NO_INPUTS", "NO_THREAD" };

    return (St < sizeof(n) / sizeof(n[0])) ? n[St] : "(unknown)";
}

static const char *MtReasonName(ULONG R)
{
    static const char *n[] = { "not tried", "CHOSEN", "never a candidate", "the SCI", "source override",
                               "level-triggered (ELCR)", "configured to a device", "possible for a device",
                               "routed PCI interrupt (PIRQ)", "in use (arbiter conflict)", "HAL gave no usable vector",
                               "held by another connection", "HEARD during the listen", "JOINED",
                               "claim full", "excluded by the client", "budget spent" };

    return (R < sizeof(n) / sizeof(n[0])) ? n[R] : "(unknown)";
}

static VOID MtInfo(const char *Name, const char *Text, ULONG Detail)
{
    MtTrace("MT: %s INFO %08lx %s\n", Name, Detail, Text);
    MtFlush();
}

/* MSI and MSI-X enable bits, Bus Master Enable and Interrupt Disable, as
 * configuration space has them: bit 0 MSI on, 1 MSI-X on, 2 BME, 3 INTD,
 * 4 an MSI capability, 5 an MSI-X capability. */
static ULONG MtBenchCfg(MT_DEV *d, const char *What)
{
    USHORT cmd = 0;
    USHORT ctl;
    UCHAR ptr = 0;
    UCHAR id;
    ULONG n;
    ULONG f = 0;

    if (MtConfig(d, TRUE, 0x04, &cmd, 2) != 2 || MtConfig(d, TRUE, 0x34, &ptr, 1) != 1) {
        MtTrace("MB: %s: configuration space not readable\n", What);
        return 0;
    }
    for (n = 0; n < 48 && ptr >= 0x40; n++) {
        ptr &= 0xFC;
        if (MtConfig(d, TRUE, ptr, &id, 1) != 1) {
            break;
        }
        if ((id == 0x05 || id == 0x11) && MtConfig(d, TRUE, ptr + 2UL, &ctl, 2) == 2) {
            if (id == 0x05) {
                f |= 0x10 | ((ctl & 1) ? 1 : 0);
            } else {
                f |= 0x20 | ((ctl & 0x8000) ? 2 : 0);
            }
        }
        if (MtConfig(d, TRUE, ptr + 1UL, &ptr, 1) != 1) {
            break;
        }
    }
    f |= ((cmd & 0x0004) ? 4 : 0) | ((cmd & 0x0400) ? 8 : 0);
    MtTrace("MB: %s: command %04lx; MSI %s; MSI-X %s; bus master %s; INTx disable %s\n", What, (ULONG)cmd,
            (f & 0x10) ? ((f & 1) ? "present, ON" : "present, off") : "absent",
            (f & 0x20) ? ((f & 2) ? "present, ON" : "present, off") : "absent",
            (f & 4) ? "on" : "off", (f & 8) ? "set" : "clear");
    return f;
}

/* The IRQ the last claim of an IRQ of its own got, for UseLastIrq (the
 * shared test), in the service's Parameters key. */
static VOID MtBenchSetLastIrq(ULONG Irq)
{
    WCHAR path[300];
    UNICODE_STRING s;
    UNICODE_STRING v;
    OBJECT_ATTRIBUTES oa;
    HANDLE key;

    s.Buffer = path;
    s.Length = 0;
    s.MaximumLength = sizeof(path);
    if (!NT_SUCCESS(RtlAppendUnicodeStringToString(&s, &MtRegPath)) ||
        !NT_SUCCESS(RtlAppendUnicodeToString(&s, L"\\Parameters"))) {
        return;
    }
    InitializeObjectAttributes(&oa, &s, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwOpenKey(&key, KEY_SET_VALUE, &oa))) {
        RtlInitUnicodeString(&v, L"LastIrq");
        (VOID)ZwSetValueKey(key, &v, 0, REG_DWORD, &Irq, sizeof(Irq));
        ZwClose(key);
    }
}

/* What a live connection shows without a message: the vector and IRQL
 * and whether they agree, MSI armed, the window in which nothing may
 * arrive, the refusals while it is live, the disconnect and MSI off.
 * Returns TRUE when the connection was disconnected. */
static BOOLEAN MtBenchConnected(MT_DEV *d, PMSGIRQ_MESSAGE_INFO Info, BOOLEAN Isa)
{
    MSGIRQ_CONNECT_PARAMS p;
    PMSGIRQ_MESSAGE_INFO info2;
    MSGIRQ_ISA_STATE q;
    ULONG idt;
    ULONG irql;
    ULONG want;
    ULONG f;
    ULONG st;
    LONG before;
    BOOLEAN agree;

    d->Info = Info;
    idt = MsgIrqpIdtVector(Info->MessageInfo[0].Vector);
    irql = (ULONG)Info->UnifiedIrql;
#if defined(MSI4NT_AMD64)
    want = idt >> 4;
    agree = MsgIrqpHighAgrees(idt, irql, TRUE);
#else
    want = (idt >> 4) - 1;
    agree = MsgIrqpHighAgrees(idt, irql, FALSE);
#endif
    MtTrace("MB: connected: system vector %lx (IDT vector %02lx), IRQL %lu, CPUs %08lx, MSI address %08lx "
            "data %04lx\n", Info->MessageInfo[0].Vector, idt, irql, (ULONG)Info->MessageInfo[0].Affinity,
            Info->MessageInfo[0].MessageAddress, Info->MessageInfo[0].MessageData);
    MtTrace("MB: vector/IRQL agreement: IDT vector %02lx is priority class %lu; the HALs measured give IRQL %lu "
            "for it; this HAL gave %lu: %s\n", idt, idt >> 4, want, irql, agree ? "AGREE" : "DO NOT AGREE");
    MtResult(d, "vector-irql-agree", agree, (idt << 8) | irql);
    f = MtBenchCfg(d, "after connect");
    MtResult(d, "msi-enabled", (BOOLEAN)((f & 3) != 0 && (f & 4) != 0 && (f & 8) != 0), f);

    /* Nothing is raised, so nothing may arrive. */
    before = d->NoStatus;
    q.Size = sizeof(q);
    MtTrace("MB: listening on the connection for 2 seconds (nothing should arrive)\n");
    MtFlush();
    MtDelay(2000);
    if (Isa) {
        st = MsgIrqIsaQuery(Info, &q);
        MtTrace("MB: claim counters: status %s, entries %lu, unclaimed %lu, braked %lu\n", MtStatusName(st),
                q.Entries, q.Stray, q.Braked);
    }
    MtTrace("MB: the routine was entered %lu times in the window\n", (ULONG)(d->NoStatus - before));
    MtResult(d, "silent-window", (BOOLEAN)(d->NoStatus == before), (ULONG)(d->NoStatus - before));

    MtParams(d, &p, Isa ? MSGIRQ_CONNECT_FLAG_ISA_LINE : MSGIRQ_CONNECT_FLAG_NO_ISA);
    st = MsgIrqConnect(&p, &info2);
    MtResult(d, "second-connect-in-use", (BOOLEAN)(st == MSGIRQ_STATUS_IN_USE && info2 == NULL), st);
    if (Isa) {
        st = MsgIrqIsaRelease(&p);
        MtResult(d, "release-while-connected-refused", (BOOLEAN)(st == MSGIRQ_STATUS_IN_USE), st);
    }
    st = MsgIrqReArm(Info);
    MtResult(d, "rearm", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
    st = MsgIrqDisconnect(Info, 0);
    MtTrace("MB: disconnect: %s\n", MtStatusName(st));
    MtResult(d, "disconnect", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
    if (st != MSGIRQ_STATUS_OK) {
        return FALSE;                           /* live: MtStop ends it */
    }
    d->Info = NULL;
    MtDpcRundown(d);
    f = MtBenchCfg(d, "after disconnect");
    MtResult(d, "msi-disabled", (BOOLEAN)((f & 3) == 0 && (f & 8) != 0), f);
    return TRUE;
}

static VOID MtBench(MT_DEV *d)
{
    MSGIRQ_CONNECT_PARAMS p;
    MSGIRQ_CAPABILITIES caps;
    MSGIRQ_ISA_PARAMS o;
    MSGIRQ_ISA_RESULT r;
    PMSGIRQ_MESSAGE_INFO info;
    ULONG id = 0xFFFFFFFFUL;
    ULONG cls = 0xFFFFFFFFUL;
    ULONG mode;
    ULONG st;
    ULONG k;
    ULONG irq;
    ULONG members;

    mode = MsgIrqGetMode();
    (VOID)MtConfig(d, TRUE, 0, &id, 4);
    (VOID)MtConfig(d, TRUE, 8, &cls, 4);
    MtTrace("MB: ----- start of device %lu:%lu.%lu (bus:device.function), vendor %04lx device %04lx class %06lx\n",
            d->Bus, d->Dev, d->Func, id & 0xFFFF, id >> 16, cls >> 8);
    MtTrace("MB: library mode %lu: %s\n", mode,
            mode == MSGIRQ_MODE_FAKE_IRQ ? "APIC-mode HAL, MSI through a HAL vector (the 2000/XP path)" :
            mode == MSGIRQ_MODE_NATIVE ? "native (Vista or later)" : "NONE: a PIC-mode HAL or no MSI support");
    if (d->HaveLine) {
        MtTrace("MB: the device's own INTx: system vector %lx, IRQL %lu, CPUs %08lx, %s, %s\n", d->Line.Vector,
                (ULONG)d->Line.Irql, (ULONG)d->Line.Affinity, d->Line.Mode == Latched ? "edge" : "level",
                d->Line.ShareDisposition == CmResourceShareDeviceExclusive ? "exclusive" : "shared");
    } else {
        MtTrace("MB: the device has no INTx line in its resources\n");
    }
    MtTrace("MB: settings: Isa %lu IsaShare %lu IsaQuiet %lu IsaPools %lu range %lu-%lu budget %lu candidates "
            "%lu (1: the last claim's IRQ) exclude %04lx\n", d->Isa, d->IsaShare, d->IsaQuiet, d->IsaPools, d->IsaHighFirst,
            d->IsaHighLast, d->IsaHighBudget, d->IsaOrderCount, d->IsaExclude);
    (VOID)MtBenchCfg(d, "before");

    MtParams(d, &p, 0);
    RtlZeroMemory(&caps, sizeof(caps));
    st = MsgIrqQuery(&p, &caps);
    if (st == MSGIRQ_STATUS_NO_MSI_CAP) {
        MtInfo("query", "no MSI or MSI-X capability: nothing more to do on this device", st);
        return;
    }
    if (st != MSGIRQ_STATUS_OK) {
        /* Configuration space could not be read as the library needs it:
         * a failure, not an absent capability. */
        MtTrace("MB: query: %s\n", MtStatusName(st));
        MtResult(d, "query", FALSE, st);
        return;
    }
    MtTrace("MB: query: OK, flags %lx\n", caps.Flags);
    if ((caps.Flags & MSGIRQ_CAP_MSI) == 0) {
        MtInfo("query", "no MSI capability (an MSI-X-only function is not used by the bench build: it would "
               "write the MSI-X table in the device's memory): nothing more to do on this device", st);
        return;
    }
    p.Version = 2;
    st = MsgIrqConnect(&p, &info);
    MtResult(d, "bad-version", (BOOLEAN)(st == MSGIRQ_STATUS_VERSION && info == NULL), st);
    MtParams(d, &p, 0);
    p.MessageBased.MessagesWanted = 0;
    st = MsgIrqConnect(&p, &info);
    MtResult(d, "bad-count", (BOOLEAN)(st == MSGIRQ_STATUS_INVALID_PARAMETER && info == NULL), st);
    st = MsgIrqDisconnect((PMSGIRQ_MESSAGE_INFO)&caps, 0);
    MtResult(d, "bad-info", (BOOLEAN)(st == MSGIRQ_STATUS_INVALID_PARAMETER), st);

    if (!d->Isa) {
        /* The record 01 path: the device's own line, never asserted
         * private (a real PCI line is reported shared and may be). */
        if (!d->HaveLine) {
            MtInfo("own-line", "no INTx line: the own-line path has nothing to borrow", 0);
            return;
        }
        if (d->Line.ShareDisposition == CmResourceShareDeviceExclusive) {
            /* A PCI line is level-triggered, and this driver's routine
             * claims nothing: a line the device held asserted before MSI
             * is armed would keep entering it. Not connected here. */
            MtInfo("own-line", "the line is reported exclusive; the bench does not connect it (a level line "
                   "with a routine that claims nothing)", (ULONG)d->Line.ShareDisposition);
            return;
        }
        /* A shared line is refused before anything is connected or
         * written (the share disposition is checked first). */
        MtParams(d, &p, MSGIRQ_CONNECT_FLAG_NO_ISA);
        st = MsgIrqConnect(&p, &info);
        MtTrace("MB: connect on the device's own line (reported shared): %s\n", MtStatusName(st));
        MtResult(d, "own-line-shared-refused", (BOOLEAN)(info == NULL && st != MSGIRQ_STATUS_OK), st);
        if (info != NULL) {
            d->Info = info;                     /* not expected; MtStop ends it */
        }
        return;
    }

    /* The claim (record 05): the listen, then the reasons per IRQ. */
    MtTrace("MB: claiming an interrupt%s; the listen is %lu ms per candidate\n",
            (d->IsaPools & MSGIRQ_POOL_HIGH) ? " (the SECOND POOL, IOAPIC inputs above 23, is ON)" : " (ISA IRQs only)",
            d->IsaQuiet ? d->IsaQuiet : 500);
    MtFlush();
    MtIsaClaim(d);
    MtTrace("MB: claim: %s; IRQ %lu; members %lu; the FADT's SCI %lx; sources %lx (1 FADT, 2 MADT, 4 ELCR, 8 PIRQ, "
            "10 registry)\n", MtStatusName(d->IsaStatus), d->IsaIrq, d->IsaMembers, d->IsaResult.Sci,
            d->IsaResult.Sources);
    for (k = 0; k < 16; k++) {
        MtTrace("MB: ISA IRQ %2lu: %s (detail %lx)\n", k, MtReasonName(d->IsaResult.Reason[k]),
                d->IsaResult.Detail[k]);
    }
    if (d->IsaResult.PoolsScanned & MSGIRQ_POOL_HIGH) {
        MtTrace("MB: second pool: %lu IOAPIC(s) in the MADT, range %lu-%lu, highest input the HAL translated %lx "
                "(FFFFFFFF: none); budget %lu, new %lu, spent %lu\n", d->IsaResult.HighIoApicCount,
                d->IsaResult.HighFirst, d->IsaResult.HighLast, d->IsaResult.HighEnd, d->IsaResult.HighBudget,
                d->IsaResult.HighNew, d->IsaResult.HighSpent);
        /* One line per run of inputs with the same reason. */
        for (k = 24; k < 256; k = irq) {
            for (irq = k + 1; irq < 256 && d->IsaResult.HighReason[irq] == d->IsaResult.HighReason[k]; irq++) {
            }
            if (d->IsaResult.HighReason[k] != MSGIRQ_ISA_NOT_TRIED) {
                MtTrace("MB: input %lu-%lu: %s\n", k, irq - 1, MtReasonName(d->IsaResult.HighReason[k]));
            }
        }
    }
    MtFlush();
    if (d->IsaStatus == MSGIRQ_STATUS_CLAIM_KEPT || d->Quarantined) {
        return;                                 /* MtStart refuses the start */
    }
    if (!d->IsaClaimed) {
        if (mode != MSGIRQ_MODE_FAKE_IRQ) {
            MtResult(d, "claim-refused-not-apic", (BOOLEAN)(d->IsaStatus == MSGIRQ_STATUS_HAL_UNSUPPORTED ||
                                                            d->IsaStatus == MSGIRQ_STATUS_UNSUPPORTED),
                     d->IsaStatus);
        } else {
            MtInfo("claim", "no interrupt could be claimed (the reasons are above)", d->IsaStatus);
        }
        return;
    }
    irq = d->IsaIrq;
    members = d->IsaMembers;
    MtTrace("MB: claimed %s %lu, %s\n", irq >= MSGIRQ_HIGH_MIN ? "IOAPIC input" : "ISA IRQ", irq,
            members > 1 ? "JOINED another device's claim" : "an interrupt of its own");
    if (members == 1 && irq < 16) {
        MtBenchSetLastIrq(irq);
    }
    MtIsaOptions(d, &o);
    MtParams(d, &p, 0);
    r.Size = sizeof(r);
    st = MsgIrqIsaClaim(&p, &o, &r);
    MtResult(d, "second-claim-in-use", (BOOLEAN)(st == MSGIRQ_STATUS_IN_USE && r.Irq == 0), st);
    o.CandidateCount = 1;
    o.Candidates[0] = 9;
    st = MsgIrqIsaClaim(&p, &o, &r);
    MtResult(d, "never-candidate-9-refused", (BOOLEAN)(st == MSGIRQ_STATUS_INVALID_PARAMETER), st);

    MtParams(d, &p, MSGIRQ_CONNECT_FLAG_ISA_LINE);
    st = MsgIrqConnect(&p, &info);
    MtTrace("MB: connect on the claim: %s\n", MtStatusName(st));
    MtResult(d, "connect", (BOOLEAN)(st == MSGIRQ_STATUS_OK && info != NULL), st);
    if (info == NULL) {
        return;                                 /* MtStop releases the claim */
    }
    if (st != MSGIRQ_STATUS_OK) {
        d->Info = info;
        return;
    }
    if (!MtBenchConnected(d, info, TRUE)) {
        return;
    }
    MtParams(d, &p, 0);
    st = MsgIrqIsaRelease(&p);
    MtTrace("MB: release: %s\n", MtStatusName(st));
    MtResult(d, "release", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
    if (st != MSGIRQ_STATUS_OK) {
        return;
    }
    d->IsaClaimed = FALSE;
    d->IsaIrq = 0;
    /* The release left the interrupt free: the same one, as the only
     * candidate, is claimed (or joined) again. */
    MtIsaOptions(d, &o);
    o.CandidateCount = 1;
    o.Candidates[0] = (UCHAR)irq;
    RtlZeroMemory(&r, sizeof(r));
    r.Size = sizeof(r);
    st = MsgIrqIsaClaim(&p, &o, &r);
    MtTrace("MB: claim again with only %lu as candidate: %s, got %lu, members %lu\n", irq, MtStatusName(st), r.Irq,
            r.Members);
    MtResult(d, "reclaim-after-release", (BOOLEAN)(st == MSGIRQ_STATUS_OK && r.Irq == irq && r.Members == members),
             (st << 16) | r.Irq);
    if (st == MSGIRQ_STATUS_CLAIM_KEPT) {
        /* The library keeps a claim for the boot: its owner stays, so
         * the image does, and the start is refused (MtStart). */
        d->IsaStatus = MSGIRQ_STATUS_CLAIM_KEPT;
        d->Fdo->DriverObject->DriverUnload = NULL;
        return;
    }
    if (st != MSGIRQ_STATUS_OK) {
        return;
    }
    d->IsaClaimed = TRUE;
    d->IsaIrq = r.Irq;
    MtParams(d, &p, MSGIRQ_CONNECT_FLAG_ISA_LINE);
    st = MsgIrqConnect(&p, &d->Info);
    MtResult(d, "connect-for-remove", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
    MtTrace("MB: the connection stays until the device is stopped or removed\n");
}
#endif

/* ------------------------------------------------------------------ */
/* PnP                                                                 */
/* ------------------------------------------------------------------ */

/* ------------------------------------------------------------------ */
/* PmLeg 1: the power-state guard (design record 04, section 7) and      */
/* MSGIRQ_DISCONNECT_ABSENT_ONLY (record 01, section 2) on an MSI-X      */
/* function with a PM capability (QEMU's nvme); no interrupt is raised.  */
/* ------------------------------------------------------------------ */

static ULONG MtFindCap(MT_DEV *d, UCHAR Id)
{
    UCHAR ptr = 0;
    UCHAR id = 0;
    ULONG n;

    if (MtConfig(d, TRUE, 0x34, &ptr, 1) != 1) {
        return 0;
    }
    for (n = 0; n < 48 && ptr >= 0x40; n++) {
        ptr &= 0xFC;
        if (MtConfig(d, TRUE, ptr, &id, 1) != 1) {
            return 0;
        }
        if (id == Id) {
            return ptr;
        }
        if (MtConfig(d, TRUE, ptr + 1UL, &ptr, 1) != 1) {
            return 0;
        }
    }
    return 0;
}

static VOID MtSetD(MT_DEV *d, ULONG Pm, USHORT State)
{
    USHORT v = 0;

    (VOID)MtConfig(d, TRUE, Pm + 4, &v, 2);
    v = (USHORT)((v & ~3) | State);
    (VOID)MtConfig(d, FALSE, Pm + 4, &v, 2);
    MtDelay(10);                                /* the D3 transition time, PCI PM 1.2 */
}

static BOOLEAN MtMsixEnabled(MT_DEV *d, ULONG Msix)
{
    USHORT ctl = 0;

    (VOID)MtConfig(d, TRUE, Msix + 2, &ctl, 2);
    return (BOOLEAN)((ctl & 0x8000) != 0);
}

static ULONG MtPmConnect(MT_DEV *d)
{
    MSGIRQ_CONNECT_PARAMS p;

    MtParams(d, &p, MT_OWN_FLAGS);
    p.MessageBased.MessageType = MSGIRQ_MESSAGE_MSIX;
    return MsgIrqConnect(&p, &d->Info);
}

/* A disconnect of the leg's connection; on any failure the connection
 * stays in d->Info for MtStop and the leg ends (FALSE). */
static BOOLEAN MtPmEnd(MT_DEV *d, const char *Name, ULONG Flags, ULONG Want, BOOLEAN Pass)
{
    ULONG st = MsgIrqDisconnect(d->Info, Flags);

    if (st == MSGIRQ_STATUS_OK) {
        d->Info = NULL;
    }
    MtResult(d, Name, (BOOLEAN)(Pass && st == Want), st);
    return (BOOLEAN)(d->Info == NULL);
}

/* A connect that must succeed; a failure that left a live Info keeps it
 * for MtStop, and the leg ends (FALSE). */
static BOOLEAN MtPmUp(MT_DEV *d, const char *Name, ULONG Msix)
{
    ULONG st = MtPmConnect(d);

    MtResult(d, Name, (BOOLEAN)(st == MSGIRQ_STATUS_OK && MtMsixEnabled(d, Msix)), st);
    return (BOOLEAN)(st == MSGIRQ_STATUS_OK);
}

static VOID MtPmLeg(MT_DEV *d)
{
    ULONG pm = MtFindCap(d, 0x01);
    ULONG msix = MtFindCap(d, 0x11);
    ULONG st;
    USHORT cmd = 0;
    USHORT off;

    MtTrace("MT: pm-leg pm cap %lx msix cap %lx line %lx\n", pm, msix, d->Line.Vector);
    MtResult(d, "pm-leg-caps", (BOOLEAN)(pm != 0 && msix != 0 && d->HaveLine && d->Info == NULL),
             (pm << 16) | msix);
    if (pm == 0 || msix == 0 || !d->HaveLine || d->Info != NULL) {
        return;
    }
    /* 1. Connected in D0, a disconnect in D3: OK, MSI-X Enable off through
     * configuration space, the table not touched (the library's trace,
     * "MSI-X table not reachable", says so). */
    if (!MtPmUp(d, "pm-d0-connect", msix)) {
        return;
    }
    MtSetD(d, pm, 3);
    MtTrace("MT: pm-leg D3, disconnect\n");
    if (!MtPmEnd(d, "pm-d3-disconnect", 0, MSGIRQ_STATUS_OK, TRUE)) {
        return;
    }
    MtResult(d, "pm-d3-disconnect-msix-off", (BOOLEAN)!MtMsixEnabled(d, msix), 0);
    /* 2. A connect in D3: CONFIG_ACCESS before any write, not NO_MSI_CAP;
     * and again with Memory Space Enable off (the D0 check comes first). */
    st = MtPmConnect(d);
    MtResult(d, "pm-d3-connect-refused", (BOOLEAN)(st == MSGIRQ_STATUS_CONFIG_ACCESS && d->Info == NULL &&
                                                   !MtMsixEnabled(d, msix)), st);
    if (d->Info != NULL) {
        return;
    }
    (VOID)MtConfig(d, TRUE, 0x04, &cmd, 2);
    off = (USHORT)(cmd & ~2);
    (VOID)MtConfig(d, FALSE, 0x04, &off, 2);
    st = MtPmConnect(d);
    (VOID)MtConfig(d, FALSE, 0x04, &cmd, 2);
    MtResult(d, "pm-d3-mse-off-connect-refused", (BOOLEAN)(st == MSGIRQ_STATUS_CONFIG_ACCESS && d->Info == NULL), st);
    if (d->Info != NULL) {
        return;
    }
    MtSetD(d, pm, 0);
    /* 3. Connected in D0, a re-arm in D3: refused before any write and not
     * disarmed (MSI-X Enable still set), then a disconnect in D3. */
    if (!MtPmUp(d, "pm-d0-connect-2", msix)) {
        return;
    }
    MtSetD(d, pm, 3);
    st = MsgIrqReArm(d->Info);
    MtResult(d, "pm-d3-rearm-refused", (BOOLEAN)(st == MSGIRQ_STATUS_CONFIG_ACCESS && MtMsixEnabled(d, msix)), st);
    if (!MtPmEnd(d, "pm-d3-disconnect-2", 0, MSGIRQ_STATUS_OK, TRUE)) {
        return;
    }
    MtSetD(d, pm, 0);
    /* 4. ABSENT_ONLY on a present function: CONFIG_ACCESS, nothing written
     * (MSI-X Enable still set), the connection kept; then an ordinary
     * disconnect. */
    if (!MtPmUp(d, "pm-d0-connect-3", msix)) {
        return;
    }
    st = MsgIrqDisconnect(d->Info, MSGIRQ_DISCONNECT_ABSENT_ONLY);
    if (st == MSGIRQ_STATUS_OK) {
        d->Info = NULL;
    }
    MtResult(d, "absent-only-present", (BOOLEAN)(st == MSGIRQ_STATUS_CONFIG_ACCESS && d->Info != NULL &&
                                                 MtMsixEnabled(d, msix)), st);
    if (d->Info != NULL && !MtPmEnd(d, "absent-only-present-then-disconnect", 0, MSGIRQ_STATUS_OK, TRUE)) {
        return;
    }
#if defined(MSGTEST_HOSTED)
    /* 5. ABSENT_ONLY on a function the route reports removed (the hosted
     * build's own configuration routine answering all ones: a simulated
     * removal): proven absent, released. Then MSI-X switched off by hand,
     * since the real function is still there. */
    if (d->Info != NULL || !MtPmUp(d, "pm-d0-connect-4", msix)) {
        return;
    }
    d->FakeAbsent = TRUE;
    st = MsgIrqDisconnect(d->Info, MSGIRQ_DISCONNECT_ABSENT_ONLY);
    d->FakeAbsent = FALSE;
    if (st == MSGIRQ_STATUS_OK) {
        d->Info = NULL;
    }
    MtResult(d, "absent-only-removed", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
    if (d->Info == NULL) {
        USHORT ctl = 0;

        (VOID)MtConfig(d, TRUE, msix + 2, &ctl, 2);
        ctl = (USHORT)(ctl & ~0x8000);
        (VOID)MtConfig(d, FALSE, msix + 2, &ctl, 2);
    }
#else
    MtTrace("MT: absent-only-removed: the hosted build only (its route simulates the removal)\n");
#endif
}

#if defined(MSGTEST_THREAD_LEGS)
/* ------------------------------------------------------------------ */
/* The legs of the library's thread (design record 01, section 11.10):  */
/* only in a build with MSGTEST_THREAD_LEGS. Each check is one line,    */
/* "MT: <leg>-<check> PASS|FAIL <detail>".                              */
/* ------------------------------------------------------------------ */

static ULONG MtInitialize(PDRIVER_OBJECT Driver);

static ULONG MtDrainHook(VOID)
{
    MtDrainSeen++;
    if (MtDrainReject == 0) {
        return 0;
    }
    MtDrainRejected++;
    return 1;
}

static VOID MtLegResult(MT_DEV *d, const char *Leg, const char *Name, BOOLEAN Pass, ULONG Detail)
{
    MtTrace("MT: %s-%s %s %08lx\n", Leg, Name, Pass ? "PASS" : "FAIL", Detail);
    if (!Pass) {
        d->Fails++;
    }
    MtFlush();
}

/* The probe of the caller's affinity. No routine the kits declare reads a
 * thread's affinity, so it is established by what the thread can do: a
 * thread of this driver's, bound to one processor and above the caller's
 * priority, keeps that processor for MT_HOG_MS; the caller meanwhile
 * sleeps a tenth of that. A caller that may run elsewhere is back while
 * the other thread still runs; a caller bound to that processor is back
 * only when it has ended. For the length of the probe the caller has an
 * ordinary priority, whatever it came with (a start at system start-up
 * runs above the other thread's). */
#define MT_HOG_MS 400

typedef struct _MT_HOG {
    KEVENT Started;
    KAFFINITY Cpu;
    volatile LONG Done;
} MT_HOG;

static VOID MtHogThread(PVOID Context)
{
    MT_HOG *h = (MT_HOG *)Context;
    LARGE_INTEGER t0;
    LARGE_INTEGER t;

    KeSetSystemAffinityThread(h->Cpu);
    (VOID)KeSetPriorityThread(KeGetCurrentThread(), LOW_REALTIME_PRIORITY);
    KeQuerySystemTime(&t0);
    KeSetEvent(&h->Started, 0, FALSE);
    do {
        KeQuerySystemTime(&t);
    } while (t.QuadPart - t0.QuadPart < (LONGLONG)MT_HOG_MS * 10000);
    h->Done = 1;
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* *Cpu: the processor the caller was on when it came back; *Late: 1 when
 * the other thread had ended by then. FALSE: the thread was not made. */
static BOOLEAN MtAffinityProbe(KAFFINITY Hogged, const char *When, ULONG *Cpu, ULONG *Late)
{
    MT_HOG hog;
    HANDLE h;
    KPRIORITY old;

    *Cpu = 0xFFFFFFFFUL;
    *Late = 0xFFFFFFFFUL;
    KeInitializeEvent(&hog.Started, NotificationEvent, FALSE);
    hog.Cpu = Hogged;
    hog.Done = 0;
    if (!NT_SUCCESS(PsCreateSystemThread(&h, THREAD_ALL_ACCESS, NULL, NULL, NULL, MtHogThread, &hog))) {
        MtTrace("MT: affinity probe (%s): no thread\n", When);
        return FALSE;
    }
    old = KeSetPriorityThread(KeGetCurrentThread(), LOW_REALTIME_PRIORITY / 2);
    KeWaitForSingleObject(&hog.Started, Executive, KernelMode, FALSE, NULL);
    MtDelay(MT_HOG_MS / 10);
    *Late = (ULONG)hog.Done;
    *Cpu = KeGetCurrentProcessorNumber();
    (VOID)KeSetPriorityThread(KeGetCurrentThread(), old);
    (VOID)ZwWaitForSingleObject(h, FALSE, NULL);
    ZwClose(h);
    MtTrace("MT: affinity probe (%s): processors %08lx kept busy; the caller came back on processor %lu, %s\n",
            When, (ULONG)Hogged, *Cpu, *Late ? "only after that ended (bound there)" : "while that went on (free to run elsewhere)");
    return TRUE;
}

/* A connection on the highest processor of the line's affinity, made,
 * re-armed, run and ended by a caller bound to the lowest. */
static VOID MtTargetLeg(MT_DEV *d)
{
    static const char leg[] = "target";
    MSGIRQ_CONNECT_PARAMS p;
    PMSGIRQ_MESSAGE_INFO info = NULL;
    KAFFINITY all = KeQueryActiveProcessors() & d->Line.Affinity;
    KAFFINITY lowBit = all & (~all + 1);
    ULONG low = 0;
    ULONG high = 0;
    ULONG i;
    ULONG st;
    ULONG got;
    ULONG seen;
    ULONG cpu[6];
    ULONG late[4];
    BOOLEAN ok;

    for (i = 0; i < sizeof(KAFFINITY) * 8; i++) {
        if (all & (((KAFFINITY)1) << i)) {
            high = i;
        }
        if (lowBit == (((KAFFINITY)1) << i)) {
            low = i;
        }
    }
    MtTrace("MT: target: active %08lx line affinity %08lx lowest %lu highest %lu\n",
            (ULONG)KeQueryActiveProcessors(), (ULONG)d->Line.Affinity, low, high);
    if (all == 0 || high == low) {
        MtTrace("MT: target: not run, the line has one processor\n");
        return;
    }

    ok = MtAffinityProbe(lowBit, "the caller as it came", &cpu[0], &late[0]);
    MtLegResult(d, leg, "probe-tells-unbound", (BOOLEAN)(ok && late[0] == 0), (cpu[0] << 16) | (late[0] & 0xFFFF));

    KeSetSystemAffinityThread(lowBit);
    cpu[1] = KeGetCurrentProcessorNumber();
    ok = MtAffinityProbe(lowBit, "the caller bound, before the calls", &cpu[2], &late[1]);
    MtLegResult(d, leg, "caller-bound-before",
                (BOOLEAN)(ok && cpu[1] == low && cpu[2] == low && late[1] == 1), (cpu[1] << 16) | cpu[2]);

    MtParams(d, &p, MT_OWN_FLAGS);
    d->IsrCount = 0;
    MtIsrCpus = 0;
    MtTargetHighest = 1;
    st = MsgIrqConnect(&p, &info);
    MtTargetHighest = 0;
    cpu[3] = KeGetCurrentProcessorNumber();
    if (info != NULL) {
        d->Info = info;
    }
    MtTrace("MT: target: connect %lu, the caller on processor %lu", st, cpu[3]);
    if (info != NULL) {
        MtTrace(", affinity %08lx address %08lx", (ULONG)info->MessageInfo[0].Affinity,
                info->MessageInfo[0].MessageAddress);
    }
    MtTrace("\n");
    MtLegResult(d, leg, "connect-on-highest",
                (BOOLEAN)(st == MSGIRQ_STATUS_OK && info != NULL &&
                          info->MessageInfo[0].Affinity == (((KAFFINITY)1) << high) && cpu[3] == low), st);
    if (st == MSGIRQ_STATUS_OK && info != NULL) {
        got = MtPing(d, MT_SHORT_PINGS);
        seen = MtIsrCpus;
        MtLegResult(d, leg, "delivered-on-highest",
                    (BOOLEAN)(got == MT_SHORT_PINGS && d->IsrCount == MT_SHORT_PINGS && seen == (1UL << high)),
                    (got << 16) | seen);
        st = MsgIrqReArm(info);
        d->IsrCount = 0;
        got = MtPing(d, MT_SHORT_PINGS);
        MtLegResult(d, leg, "rearm",
                    (BOOLEAN)(st == MSGIRQ_STATUS_OK && got == MT_SHORT_PINGS &&
                              KeGetCurrentProcessorNumber() == low), (st << 16) | got);
        d->IsrCount = 0;
        MtIsrCpus = 0;
        got = MtPing(d, MT_PINGS);
        seen = MtIsrCpus;
        MtLegResult(d, leg, "run",
                    (BOOLEAN)(got == MT_PINGS && d->IsrCount == MT_PINGS && seen == (1UL << high) &&
                              KeGetCurrentProcessorNumber() == low), (got << 16) | seen);
        st = MsgIrqDisconnect(info, 0);
        if (st == MSGIRQ_STATUS_OK) {
            d->Info = NULL;
        }
        MtLegResult(d, leg, "disconnect",
                    (BOOLEAN)(st == MSGIRQ_STATUS_OK && KeGetCurrentProcessorNumber() == low), st);
    }
    cpu[4] = KeGetCurrentProcessorNumber();
    ok = MtAffinityProbe(lowBit, "the caller bound, after the calls", &cpu[5], &late[2]);
    MtLegResult(d, leg, "caller-affinity-unchanged",
                (BOOLEAN)(ok && cpu[4] == low && cpu[5] == low && late[2] == 1), (cpu[4] << 16) | cpu[5]);
    KeRevertToUserAffinityThread();
    ok = MtAffinityProbe(lowBit, "the caller reverted by this driver", &cpu[0], &late[3]);
    MtLegResult(d, leg, "probe-tells-reverted", (BOOLEAN)(ok && late[3] == 0),
                (cpu[0] << 16) | (late[3] & 0xFFFF));

    /* What the library's thread is for: the kernel's own connect and
     * disconnect of an interrupt object, made by this driver on its bound
     * thread with no call of the library's. An observation of the
     * system, printed and not judged. */
    {
        PKINTERRUPT object = NULL;
        NTSTATUS ns;

        KeSetSystemAffinityThread(lowBit);
        ns = IoConnectInterrupt(&object, MtLineIsr, d, NULL, d->Line.Vector, d->Line.Irql, d->Line.Irql,
                                d->Line.Mode, (BOOLEAN)(d->Line.ShareDisposition == CmResourceShareShared),
                                d->Line.Affinity, FALSE);
        if (!NT_SUCCESS(ns)) {
            KeRevertToUserAffinityThread();
            MtTrace("MT: target: the kernel's own calls: IoConnectInterrupt %08lx, not observed\n", (ULONG)ns);
            return;
        }
        (VOID)MtAffinityProbe(lowBit, "bound, then this driver's own IoConnectInterrupt", &cpu[0], &late[0]);
        KeSetSystemAffinityThread(lowBit);
        IoDisconnectInterrupt(object);
        (VOID)MtAffinityProbe(lowBit, "bound, then this driver's own IoDisconnectInterrupt", &cpu[1], &late[1]);
        KeRevertToUserAffinityThread();
        MtTrace("MT: target: the kernel's own calls on a bound thread: after IoConnectInterrupt %s, after "
                "IoDisconnectInterrupt %s\n", late[0] ? "still bound" : "no longer bound",
                late[1] ? "still bound" : "no longer bound");
    }
}

#if MT_ISA
static BOOLEAN MtLegClaim(MT_DEV *d, const char *Leg)
{
    MSGIRQ_CONNECT_PARAMS p;
    MSGIRQ_ISA_PARAMS o;
    ULONG st;

    MtIsaOptions(d, &o);
    MtParams(d, &p, 0);
    RtlZeroMemory(&d->IsaResult, sizeof(d->IsaResult));
    d->IsaResult.Size = sizeof(d->IsaResult);
    st = MsgIrqIsaClaim(&p, &o, &d->IsaResult);
    d->IsaClaimed = (BOOLEAN)(st == MSGIRQ_STATUS_OK);
    d->IsaIrq = d->IsaResult.Irq;
    MtLegResult(d, Leg, "claim", (BOOLEAN)(st == MSGIRQ_STATUS_OK), (st << 16) | d->IsaResult.Irq);
    return d->IsaClaimed;
}

static VOID MtLegRelease(MT_DEV *d, const char *Leg)
{
    MSGIRQ_CONNECT_PARAMS p;
    ULONG st;

    MtParams(d, &p, 0);
    st = MsgIrqIsaRelease(&p);
    if (st == MSGIRQ_STATUS_OK) {
        d->IsaClaimed = FALSE;
        d->IsaIrq = 0;
    }
    MtLegResult(d, Leg, "claim-released", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
}

#endif

/* The copy ended and started again: nothing was left held. */
static VOID MtLegUninit(MT_DEV *d, const char *Leg)
{
    ULONG st[2];
    ULONG mode;

    st[0] = MsgIrqUninitialize();
    mode = MsgIrqGetMode();
    st[1] = MtInitialize(d->Fdo->DriverObject);
    MtLegResult(d, Leg, "uninitialize-then-ok",
                (BOOLEAN)(st[0] == MSGIRQ_STATUS_OK && mode == MSGIRQ_MODE_NONE && st[1] == MSGIRQ_STATUS_OK &&
                          MsgIrqGetMode() == MSGIRQ_MODE_FAKE_IRQ), (st[0] << 16) | st[1]);
}

/* A drain that does not count (section 11.4), at a disconnect or, with
 * ViaConnect (hosted build), in the unwind of a connect whose arm fails
 * after MSI Enable was written: the call returns CONFIG_ACCESS and the
 * connection is whole (Info, the interrupt object, the trampoline, the
 * claim), the copy refuses to end, the next disconnect is refused as
 * well while the hook stays, a re-arm delivers through the same object,
 * and with the hook cleared the disconnect, the claim's release and the
 * copy's end succeed. */
static VOID MtRejectLeg(MT_DEV *d, const char *Leg, BOOLEAN Isa, BOOLEAN ViaConnect)
{
    MSGIRQ_CONNECT_PARAMS p;
    MSGIRQ_CONNECT_PARAMS p0;
#if MT_ISA
    MSGIRQ_ISA_STATE is;
#endif
    PMSGIRQ_MESSAGE_INFO info = NULL;
    PMSGIRQ_MESSAGE_INFO info2 = NULL;
    MSGIRQP_CONN *c;
    PKINTERRUPT obj = NULL;
    ULONG st;
#if MT_ISA
    ULONG st2;
#endif
    ULONG got = 0;
    ULONG seen;
    USHORT ctl;
    USHORT cmd;
    BOOLEAN ok;

    MtTrace("MT: %s: begin\n", Leg);
#if MT_ISA
    if (Isa && !MtLegClaim(d, Leg)) {
        return;
    }
    MtParams(d, &p0, 0);
    MtParams(d, &p, Isa ? MSGIRQ_CONNECT_FLAG_ISA_LINE : MT_OWN_FLAGS);
#else
    UNREFERENCED_PARAMETER(Isa);
    MtParams(d, &p0, 0);
    MtParams(d, &p, MT_OWN_FLAGS);
#endif
    MtDrainReject = 0;
    MtDrainRejected = 0;
    d->IsrCount = 0;
    if (ViaConnect) {
        d->MsiCap = MtFindCap(d, 0x05);
        d->FailAfterEnable = 1;
        MtDrainReject = 1;
        st = MsgIrqConnect(&p, &info);
        ok = (BOOLEAN)(st == MSGIRQ_STATUS_CONFIG_ACCESS && info != NULL && MtDrainRejected == 1 &&
                       d->MsiCap != 0 && d->FailAfterEnable == 0);
        d->FailAfterEnable = 0;
        d->Info = info;
    } else {
        st = MsgIrqConnect(&p, &info);
        d->Info = info;
        if (st != MSGIRQ_STATUS_OK || info == NULL) {
            MtLegResult(d, Leg, "connect", FALSE, st);
            goto out;
        }
        got = MtPing(d, MT_SHORT_PINGS);
        obj = info->MessageInfo[0].InterruptObject;
        MtDrainReject = 1;
        st = MsgIrqDisconnect(info, 0);
        ok = (BOOLEAN)(st == MSGIRQ_STATUS_CONFIG_ACCESS && MtDrainRejected == 1 && got == MT_SHORT_PINGS);
    }
    MtLegResult(d, Leg, "config-access", ok, (st << 16) | MtDrainRejected);
    if (info == NULL) {
        goto out;
    }
    c = MsgIrqpFind(info);
    ok = (BOOLEAN)(c != NULL && c->Interrupt != NULL && c->Tramp != NULL && info->MessageCount == 1 &&
                   info->MessageInfo[0].InterruptObject == c->Interrupt &&
                   (obj == NULL || obj == c->Interrupt) && MsgIrqpListed(d->Bus, d->Dev, d->Func));
    MtLegResult(d, Leg, "info-and-object-kept", ok, (ULONG)(ULONG_PTR)info->MessageInfo[0].InterruptObject);
    MtLegResult(d, Leg, "msi-off", (BOOLEAN)(MtMsiState(d, &ctl, &cmd) && (ctl & 1) == 0),
                ((ULONG)ctl << 16) | cmd);
    st = MsgIrqUninitialize();
    MtLegResult(d, Leg, "uninitialize-in-use",
                (BOOLEAN)(st == MSGIRQ_STATUS_IN_USE && MsgIrqGetMode() == MSGIRQ_MODE_FAKE_IRQ), st);
    st = MsgIrqConnect(&p, &info2);
    MtLegResult(d, Leg, "second-connect-in-use", (BOOLEAN)(st == MSGIRQ_STATUS_IN_USE && info2 == NULL), st);
#if MT_ISA
    if (Isa) {
        is.Size = sizeof(is);
        st = MsgIrqIsaQuery(info, &is);
        st2 = MsgIrqIsaRelease(&p0);
        MtLegResult(d, Leg, "claim-kept",
                    (BOOLEAN)(st == MSGIRQ_STATUS_OK && st2 == MSGIRQ_STATUS_IN_USE &&
                              MsgIrqpIsaFind(d->Bus, d->Dev, d->Func) != NULL), (st << 16) | st2);
    }
#endif
    st = MsgIrqDisconnect(info, 0);                     /* the hook still set */
    MtLegResult(d, Leg, "refused-again",
                (BOOLEAN)(st == MSGIRQ_STATUS_CONFIG_ACCESS && MtDrainRejected == 2 && MsgIrqpFind(info) != NULL),
                (st << 16) | MtDrainRejected);
    st = MsgIrqReArm(info);
    d->IsrCount = 0;
    got = MtPing(d, MT_SHORT_PINGS);
    MtLegResult(d, Leg, "rearm-delivers",
                (BOOLEAN)(st == MSGIRQ_STATUS_OK && got == MT_SHORT_PINGS && d->IsrCount == MT_SHORT_PINGS),
                (st << 16) | got);
    MtDrainReject = 0;
    seen = MtDrainSeen;
    st = MsgIrqDisconnect(info, 0);
    if (st == MSGIRQ_STATUS_OK) {
        d->Info = NULL;
    }
    MtLegResult(d, Leg, "retry-disconnect",
                (BOOLEAN)(st == MSGIRQ_STATUS_OK && MtDrainSeen == seen + 1 && MsgIrqpFind(info) == NULL &&
                          !MsgIrqpListed(d->Bus, d->Dev, d->Func)), st);
    if (st == MSGIRQ_STATUS_OK) {
        MtLegResult(d, Leg, "msi-off-after", (BOOLEAN)(MtMsiState(d, &ctl, &cmd) && (ctl & 1) == 0),
                    ((ULONG)ctl << 16) | cmd);
    }
out:
    MtDrainReject = 0;
    d->FailAfterEnable = 0;
    if (d->Info != NULL) {
        return;                                 /* MtStop ends it, and releases the claim */
    }
#if MT_ISA
    if (Isa && d->IsaClaimed) {
        MtLegRelease(d, Leg);
    }
#endif
    if (!d->IsaClaimed) {
        MtLegUninit(d, Leg);
    }
}

#if defined(MSGTEST_HOSTED)
/* The same failed arm with the drain left alone: the unwind releases the
 * connection and no Info is returned. */
static VOID MtUnwindControl(MT_DEV *d)
{
    static const char leg[] = "unwind";
    MSGIRQ_CONNECT_PARAMS p;
    PMSGIRQ_MESSAGE_INFO info = NULL;
    ULONG st;
    ULONG seen = MtDrainSeen;
    USHORT ctl;
    USHORT cmd;

    MtParams(d, &p, MT_OWN_FLAGS);
    d->MsiCap = MtFindCap(d, 0x05);
    d->FailAfterEnable = 1;
    st = MsgIrqConnect(&p, &info);
    d->Info = info;
    MtLegResult(d, leg, "released-when-the-drain-counts",
                (BOOLEAN)(st == MSGIRQ_STATUS_CONFIG_ACCESS && info == NULL && MtDrainSeen == seen + 1 &&
                          d->FailAfterEnable == 0 && !MsgIrqpListed(d->Bus, d->Dev, d->Func)),
                (st << 16) | (MtDrainSeen - seen));
    d->FailAfterEnable = 0;
    MtLegResult(d, leg, "msi-off", (BOOLEAN)(MtMsiState(d, &ctl, &cmd) && (ctl & 1) == 0),
                ((ULONG)ctl << 16) | cmd);
}
#endif

/* The refusals of the library's own thread as a caller (section 11.1). No
 * call can be made on that thread, which runs nothing of a client's; so
 * for the length of these calls the copy's record of its thread is made
 * to name the caller. With a live connection on a claim every call would
 * otherwise answer something else (the answers after the record is put
 * back), so INVALID_PARAMETER here is the entry check's; and a check that
 * returned with a lock held would hang the calls that follow. */
#if MT_ISA
static VOID MtSelfLeg(MT_DEV *d)
{
    static const char leg[] = "own-thread";
    MSGIRQ_CONNECT_PARAMS p;
    MSGIRQ_CONNECT_PARAMS p0;
    MSGIRQ_ISA_PARAMS o;
    MSGIRQ_ISA_RESULT *r;
    MSGIRQ_ISA_STATE is;
    PMSGIRQ_MESSAGE_INFO info = NULL;
    PMSGIRQ_MESSAGE_INFO info2 = NULL;
    PVOID real;
    ULONG s[7];
    ULONG n[5];
    ULONG got;
    ULONG st;
    ULONG i;
    BOOLEAN ok = TRUE;

    MtTrace("MT: %s: begin\n", leg);
    if (!MtLegClaim(d, leg)) {
        return;
    }
    MtParams(d, &p0, 0);
    MtParams(d, &p, MSGIRQ_CONNECT_FLAG_ISA_LINE);
    MtIsaOptions(d, &o);
    st = MsgIrqConnect(&p, &info);
    d->Info = info;
    if (st != MSGIRQ_STATUS_OK || info == NULL) {
        MtLegResult(d, leg, "connect", FALSE, st);
        goto out;
    }
    r = (MSGIRQ_ISA_RESULT *)ExAllocatePoolWithTag(NonPagedPool, sizeof(*r), MT_TAG);
    if (r == NULL) {
        MtLegResult(d, leg, "memory", FALSE, 0);
        goto end;
    }
    RtlZeroMemory(r, sizeof(*r));
    r->Size = sizeof(*r);
    is.Size = sizeof(is);
    real = MsgIrqpG.Thread;
    MsgIrqpG.Thread = MSGIRQP_T_SELF();
    s[0] = MsgIrqConnect(&p, &info2);
    s[1] = MsgIrqReArm(info);
    s[2] = MsgIrqDisconnect(info, 0);
    s[3] = MsgIrqUninitialize();
    s[4] = MsgIrqIsaClaim(&p0, &o, r);
    s[5] = MsgIrqIsaRelease(&p0);
    s[6] = MsgIrqIsaQuery(info, &is);
    MsgIrqpG.Thread = real;
    ExFreePool(r);
    for (i = 0; i < 7; i++) {
        if (s[i] != MSGIRQ_STATUS_INVALID_PARAMETER) {
            ok = FALSE;
        }
    }
    MtTrace("MT: %s: connect %lu rearm %lu disconnect %lu uninitialize %lu claim %lu release %lu query %lu\n",
            leg, s[0], s[1], s[2], s[3], s[4], s[5], s[6]);
    MtLegResult(d, leg, "seven-calls-refused", (BOOLEAN)(ok && real != NULL && info2 == NULL), s[4] | (s[5] << 8) | (s[6] << 16));
    n[0] = MsgIrqConnect(&p, &info2);
    n[1] = MsgIrqReArm(info);
    n[2] = MsgIrqUninitialize();
    n[3] = MsgIrqIsaRelease(&p0);
    n[4] = MsgIrqIsaQuery(info, &is);
    d->IsrCount = 0;
    got = MtPing(d, MT_SHORT_PINGS);
    MtTrace("MT: %s: afterwards connect %lu rearm %lu uninitialize %lu release %lu query %lu pings %lu\n", leg,
            n[0], n[1], n[2], n[3], n[4], got);
    MtLegResult(d, leg, "answers-afterwards",
                (BOOLEAN)(n[0] == MSGIRQ_STATUS_IN_USE && info2 == NULL && n[1] == MSGIRQ_STATUS_OK &&
                          n[2] == MSGIRQ_STATUS_IN_USE && n[3] == MSGIRQ_STATUS_IN_USE &&
                          n[4] == MSGIRQ_STATUS_OK && got == MT_SHORT_PINGS), got);
end:
    st = MsgIrqDisconnect(info, 0);
    if (st == MSGIRQ_STATUS_OK) {
        d->Info = NULL;
    }
    MtLegResult(d, leg, "disconnect", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
out:
    if (d->Info != NULL) {
        return;
    }
    if (d->IsaClaimed) {
        MtLegRelease(d, leg);
    }
    if (!d->IsaClaimed) {
        MtLegUninit(d, leg);
    }
}
#else
/* The legacy build has no claim: the same refusals with a live connection
 * on the function's own line, for the four calls it has. */
static VOID MtSelfLeg(MT_DEV *d)
{
    static const char leg[] = "own-thread";
    MSGIRQ_CONNECT_PARAMS p;
    PMSGIRQ_MESSAGE_INFO info = NULL;
    PMSGIRQ_MESSAGE_INFO info2 = NULL;
    PVOID real;
    ULONG s[4];
    ULONG n[3];
    ULONG got;
    ULONG st;
    ULONG i;
    BOOLEAN ok = TRUE;

    MtTrace("MT: %s: begin\n", leg);
    MtParams(d, &p, MT_OWN_FLAGS);
    st = MsgIrqConnect(&p, &info);
    d->Info = info;
    if (st != MSGIRQ_STATUS_OK || info == NULL) {
        MtLegResult(d, leg, "connect", FALSE, st);
        goto out;
    }
    real = MsgIrqpG.Thread;
    MsgIrqpG.Thread = MSGIRQP_T_SELF();
    s[0] = MsgIrqConnect(&p, &info2);
    s[1] = MsgIrqReArm(info);
    s[2] = MsgIrqDisconnect(info, 0);
    s[3] = MsgIrqUninitialize();
    MsgIrqpG.Thread = real;
    for (i = 0; i < 4; i++) {
        if (s[i] != MSGIRQ_STATUS_INVALID_PARAMETER) {
            ok = FALSE;
        }
    }
    MtTrace("MT: %s: connect %lu rearm %lu disconnect %lu uninitialize %lu\n", leg, s[0], s[1], s[2], s[3]);
    MtLegResult(d, leg, "four-calls-refused", (BOOLEAN)(ok && real != NULL && info2 == NULL),
                s[0] | (s[1] << 8) | (s[2] << 16) | (s[3] << 24));
    n[0] = MsgIrqConnect(&p, &info2);
    n[1] = MsgIrqReArm(info);
    n[2] = MsgIrqUninitialize();
    d->IsrCount = 0;
    got = MtPing(d, MT_SHORT_PINGS);
    MtTrace("MT: %s: afterwards connect %lu rearm %lu uninitialize %lu pings %lu\n", leg, n[0], n[1], n[2],
            got);
    MtLegResult(d, leg, "answers-afterwards",
                (BOOLEAN)(n[0] == MSGIRQ_STATUS_IN_USE && info2 == NULL && n[1] == MSGIRQ_STATUS_OK &&
                          n[2] == MSGIRQ_STATUS_IN_USE && got == MT_SHORT_PINGS), got);
    st = MsgIrqDisconnect(info, 0);
    if (st == MSGIRQ_STATUS_OK) {
        d->Info = NULL;
    }
    MtLegResult(d, leg, "disconnect", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
out:
    if (d->Info != NULL) {
        return;
    }
    MtLegUninit(d, leg);
}
#endif

static VOID MtThreadLegs(MT_DEV *d)
{
    if (d->Rocker || d->Isa) {
        return;
    }
    MtTrace("MT: the thread's legs begin\n");
    MtTargetLeg(d);
    if (d->Info == NULL) {
        MtRejectLeg(d, "reject-disconnect", FALSE, FALSE);
    }
#if defined(MSGTEST_HOSTED)
    if (d->Info == NULL) {
        MtUnwindControl(d);
    }
    if (d->Info == NULL) {
        MtRejectLeg(d, "reject-connect", FALSE, TRUE);
    }
#endif
#if MT_ISA
    if (d->Info == NULL && !d->IsaClaimed) {
        MtRejectLeg(d, "reject-disconnect-claim", TRUE, FALSE);
    }
#endif
#if defined(MSGTEST_HOSTED)
    if (d->Info == NULL && !d->IsaClaimed) {
        MtRejectLeg(d, "reject-connect-claim", TRUE, TRUE);
    }
#endif
    if (d->Info == NULL && !d->IsaClaimed) {
        MtSelfLeg(d);
    }
    MtTrace("MT: the thread's legs end, drains asked for %lu\n", MtDrainSeen);
}
#endif

#if defined(MSGTEST_Q3_LEGS)
/* ------------------------------------------------------------------ */
/* Roadmap Q3, RollLeg: a connect made to fail at each step it can fail */
/* at, and what it leaves behind (design record 01, section 2).         */
/* ------------------------------------------------------------------ */

#if defined(_AMD64_)
void __sidt(void *);
#pragma intrinsic(__sidt)
#define MT_GATE_BYTES 16
#else
#define MT_GATE_BYTES 8
#endif
#define MT_CAP_BYTES 24

/* What a failed connect must leave as it found it. */
typedef struct _MT_SNAP {
    UCHAR Gate[MT_GATE_BYTES];          /* the IDT gate of the line's vector on the target processor */
    UCHAR Cap[MT_CAP_BYTES];            /* the MSI capability, from its first byte */
    USHORT Command;
    ULONG Mode;
    LONG Live;                          /* blocks the library holds */
    ULONG Irr, Isr;                     /* the vector's request and in-service bits there */
    BOOLEAN Listed;                     /* the function in the library's list */
    BOOLEAN Read;
} MT_SNAP;

static KAFFINITY MtRollTarget(MT_DEV *d)
{
    return d->Line.Affinity & (~d->Line.Affinity + 1);      /* the lowest processor of the line */
}

static VOID MtSnap(MT_DEV *d, MT_SNAP *s)
{
    ULONG v = d->Line.Vector & 0xFF;
    UCHAR idtr[10];
    PUCHAR base;
    KIRQL old;

    RtlZeroMemory(s, sizeof(*s));
    KeSetSystemAffinityThread(MtRollTarget(d));
    KeRaiseIrql(DISPATCH_LEVEL, &old);
#if defined(_AMD64_)
    __sidt(idtr);
    base = (PUCHAR)(*(ULONG_PTR *)&idtr[2]);
#else
    __asm { sidt idtr }
    base = (PUCHAR)(ULONG_PTR)(*(ULONG *)&idtr[2]);
#endif
    RtlCopyMemory(s->Gate, base + v * MT_GATE_BYTES, MT_GATE_BYTES);
    s->Irr = MtLapicBit(0x200, v);
    s->Isr = MtLapicBit(0x100, v);
    KeLowerIrql(old);
    KeRevertToUserAffinityThread();
    s->Read = (BOOLEAN)(d->MsiCap != 0 && d->MsiCap + MT_CAP_BYTES <= 0x100 &&
                        MtConfig(d, TRUE, d->MsiCap, s->Cap, MT_CAP_BYTES) == MT_CAP_BYTES &&
                        MtConfig(d, TRUE, 0x04, &s->Command, 2) == 2);
    s->Mode = MsgIrqGetMode();
    s->Live = MtAllocLive;
    s->Listed = MsgIrqpListed(d->Bus, d->Dev, d->Func);
}

/* After a failed connect against the state before it: 0 when everything
 * is as it was, else a bit for each thing that is not. Interrupt Disable
 * is the one bit a failed connect may leave changed, and only set (the
 * teardown's rule, section 2): *IntdSet says that it did. The address and
 * data registers are not part of the comparison: with MSI Enable clear
 * they mean nothing, and *Written says that they were written. */
static ULONG MtSnapDiff(const MT_SNAP *a, const MT_SNAP *b, BOOLEAN *IntdSet, BOOLEAN *Written)
{
    ULONG diff = 0;

    *IntdSet = (BOOLEAN)((a->Command & 0x0400) == 0 && (b->Command & 0x0400) != 0);
    *Written = (BOOLEAN)(RtlCompareMemory(a->Cap + 4, b->Cap + 4, MT_CAP_BYTES - 4) != MT_CAP_BYTES - 4);
    if (!a->Read || !b->Read) {
        diff |= 0x01;                           /* the function could not be read */
    }
    if (RtlCompareMemory(a->Gate, b->Gate, MT_GATE_BYTES) != MT_GATE_BYTES) {
        diff |= 0x02;                           /* the IDT gate */
    }
    if ((b->Cap[2] & 1) != 0 || a->Cap[2] != b->Cap[2] || a->Cap[3] != b->Cap[3]) {
        diff |= 0x04;                           /* MSI Enable, or the rest of Message Control */
    }
    if (((a->Command ^ b->Command) & (USHORT)~0x0400) != 0 ||
        ((a->Command & 0x0400) != 0 && (b->Command & 0x0400) == 0)) {
        diff |= 0x08;                           /* the command register, Interrupt Disable aside */
    }
    if (a->Mode != b->Mode || b->Listed) {
        diff |= 0x10;                           /* the library's mode, or the function still listed */
    }
    if (a->Live != b->Live) {
        diff |= 0x20;                           /* a block not given back */
    }
    if (b->Irr != 0 || b->Isr != 0) {
        diff |= 0x40;                           /* a request or in-service bit left */
    }
    return diff;
}

/* One attempt: Interrupt Disable cleared first, the state read, the
 * connect, the state read again. A connection the failure left live is
 * ended here and counted as not rolled back. */
static ULONG MtRollTry(MT_DEV *d, PMSGIRQ_MESSAGE_INFO *Info, ULONG *Diff, BOOLEAN *IntdSet, BOOLEAN *Written)
{
    MSGIRQ_CONNECT_PARAMS p;
    MT_SNAP a, b;
    ULONG st;

    (VOID)MtClearIntd(d);
    MtSnap(d, &a);
    MtParams(d, &p, MT_OWN_FLAGS);
    *Info = NULL;
    d->CfgCount = 0;
    st = MsgIrqConnect(&p, Info);
    if (st == MSGIRQ_STATUS_OK) {
        *Diff = 0;
        *IntdSet = *Written = FALSE;
        return st;                              /* the caller's: nothing failed */
    }
    {
        ULONG fired = d->CfgCount;
        ULONG at = d->CfgFailAt;

        d->CfgFailAt = 0;                       /* the reads below are not part of the attempt */
        MtSnap(d, &b);
        d->CfgCount = fired;
        d->CfgFailAt = at;
    }
    *Diff = MtSnapDiff(&a, &b, IntdSet, Written);
    if (*Info != NULL) {
        *Diff |= 0x80;                          /* returned live: not rolled back */
        d->CfgFailAt = 0;
        if (MsgIrqDisconnect(*Info, 0) == MSGIRQ_STATUS_OK) {
            *Info = NULL;
        }
        d->Info = *Info;
    }
    return st;
}

static VOID MtRollLeg(MT_DEV *d)
{
    MSGIRQ_CONNECT_PARAMS p;
    PMSGIRQ_MESSAGE_INFO info = NULL;
    PKINTERRUPT own = NULL;
    NTSTATUS ns;
    ULONG st, diff, n, got;
    ULONG bad, fails, intd, written, tolerated, first;
    BOOLEAN is, wr;

    MtTrace("MT: roll leg: begin, line vector %lx irql %lu processor mask %08lx\n", d->Line.Vector,
            (ULONG)d->Line.Irql, (ULONG)MtRollTarget(d));
    d->MsiCap = MtFindCap(d, 0x05);

    /* 1. An allocation of the library's fails: the first, the second, and
     * so on until a connect is made with none failing. */
    bad = fails = 0;
    for (n = 1; n <= 16 && d->Info == NULL; n++) {
        MtAllocFail = n;
        st = MtRollTry(d, &info, &diff, &is, &wr);
        if (MtAllocFail != 0) {                 /* not reached: every allocation was made */
            MtAllocFail = 0;
            if (st == MSGIRQ_STATUS_OK && info != NULL) {
                st = MsgIrqDisconnect(info, 0);
                d->Info = (st == MSGIRQ_STATUS_OK) ? NULL : info;
            }
            break;
        }
        fails++;
        MtTrace("MT: roll leg: allocation %lu fails: connect %lu, changed %02lx\n", n, st, diff);
        if (st != MSGIRQ_STATUS_NO_MEMORY || diff != 0) {
            bad++;
        }
    }
    MtAllocFail = 0;
    MtResult(d, "roll-allocation-fails-nothing-changed", (BOOLEAN)(fails >= 2 && bad == 0 && d->Info == NULL),
             (fails << 16) | bad);
    if (d->Info != NULL) {
        return;
    }

    /* 2. A configuration access fails, once: the first of the connect, the
     * second, and so on until a connect is made with none failing. */
    bad = fails = intd = written = tolerated = 0;
    first = 0;
    for (n = 1; n <= 400 && d->Info == NULL; n++) {
        d->CfgFailAt = n;
        st = MtRollTry(d, &info, &diff, &is, &wr);
        if (d->CfgCount < n) {                  /* not reached: every access was made */
            d->CfgFailAt = 0;
            if (st == MSGIRQ_STATUS_OK && info != NULL) {
                st = MsgIrqDisconnect(info, 0);
                d->Info = (st == MSGIRQ_STATUS_OK) ? NULL : info;
            } else {
                bad++;
            }
            break;
        }
        d->CfgFailAt = 0;
        if (st == MSGIRQ_STATUS_OK) {
            /* the library went on without what that access would have told
             * it: a connection, which must work and end */
            tolerated++;
            d->Info = info;
            d->IsrCount = 0;
            got = MtPing(d, 10);
            st = MsgIrqDisconnect(info, 0);
            MtTrace("MT: roll leg: access %lu fails: connected all the same, %lu of 10, disconnect %lu\n", n, got, st);
            if (st == MSGIRQ_STATUS_OK) {
                d->Info = NULL;
            }
            if (got != 10 || st != MSGIRQ_STATUS_OK) {
                bad++;
            }
            continue;
        }
        fails++;
        intd += is ? 1 : 0;
        written += wr ? 1 : 0;
        if (is && first == 0) {
            first = n;
        }
        MtTrace("MT: roll leg: access %lu fails: connect %lu, changed %02lx%s%s\n", n, st, diff,
                is ? ", Interrupt Disable left set" : "", wr ? ", address or data written" : "");
        if (diff != 0) {
            bad++;
        }
    }
    d->CfgFailAt = 0;
    MtTrace("MT: roll leg: %lu accesses in a connect; failed connects %lu, connected all the same %lu, "
            "Interrupt Disable left set by %lu (from access %lu), address or data written by %lu, not as before %lu\n",
            n - 1, fails, tolerated, intd, first, written, bad);
    MtResult(d, "roll-config-access-fails-nothing-changed",
             (BOOLEAN)(fails >= 4 && bad == 0 && n <= 400 && d->Info == NULL), (fails << 16) | bad);
    if (d->Info != NULL) {
        return;
    }

    /* 3. The kernel's connect fails: the line is this driver's own,
     * connected exclusively, when the library asks for it. The device has
     * not been written to, so its INTx still arrives. */
    bad = 1;
    got = 0;
    st = 0xFFFFFFFFUL;
    diff = 0xFF;
    (VOID)MtClearIntd(d);
    d->LineCount = 0;
    ns = IoConnectInterrupt(&own, MtLineIsr, d, NULL, d->Line.Vector, d->Line.Irql, d->Line.Irql,
                            d->Line.Mode, FALSE, d->Line.Affinity, FALSE);
    if (NT_SUCCESS(ns)) {
        st = MtRollTry(d, &info, &diff, &is, &wr);
        if (st != MSGIRQ_STATUS_OK) {
            got = MtPing(d, 10);
            bad = (st == MSGIRQ_STATUS_NO_VECTORS && diff == 0 && !is && !wr && got == 10 && d->LineCount == 10) ? 0 : 1;
        } else if (info != NULL) {
            d->Info = info;
        }
        IoDisconnectInterrupt(own);
    }
    MtTrace("MT: roll leg: the line held by another connection (%08lx): connect %lu, changed %02lx, INTx %lu of 10\n",
            (ULONG)ns, st, diff, got);
    MtResult(d, "roll-kernel-connect-fails-nothing-changed", (BOOLEAN)(bad == 0 && d->Info == NULL), (st << 16) | diff);
    if (d->Info != NULL) {
        return;
    }

#if defined(_X86_)
    /* 4. The IDT confirmation fails (the header's test hook): the kernel's
     * connect is undone before any device write. */
    MtIdtReject = 1;
    st = MtRollTry(d, &info, &diff, &is, &wr);
    MtIdtReject = 0;
    MtTrace("MT: roll leg: the IDT confirmation fails: connect %lu, changed %02lx\n", st, diff);
    MtResult(d, "roll-idt-confirmation-fails-nothing-changed",
             (BOOLEAN)(st == MSGIRQ_STATUS_HAL_UNSUPPORTED && info == NULL && diff == 0 && !is && !wr),
             (st << 16) | diff);
    if (st == MSGIRQ_STATUS_OK && info != NULL) {
        d->Info = info;
        return;
    }
#endif

    /* 5. After all of it the line and the library are usable: INTx on the
     * line, then a connection with its hundred messages. */
    (VOID)MtClearIntd(d);
    d->LineCount = 0;
    got = 0;
    ns = IoConnectInterrupt(&own, MtLineIsr, d, NULL, d->Line.Vector, d->Line.Irql, d->Line.Irql,
                            d->Line.Mode, (BOOLEAN)(d->Line.ShareDisposition == CmResourceShareShared),
                            d->Line.Affinity, FALSE);
    if (NT_SUCCESS(ns)) {
        got = MtPing(d, MT_SHORT_PINGS);
        IoDisconnectInterrupt(own);
    }
    MtResult(d, "roll-then-intx", (BOOLEAN)(NT_SUCCESS(ns) && got == MT_SHORT_PINGS && d->LineCount == MT_SHORT_PINGS),
             (got << 16) | (ULONG)d->LineCount);
    MtParams(d, &p, MT_OWN_FLAGS);
    d->IsrCount = 0;
    got = 0;
    st = MsgIrqConnect(&p, &info);
    if (st == MSGIRQ_STATUS_OK) {
        d->Info = info;
        got = MtPing(d, MT_SHORT_PINGS);
        st = MsgIrqDisconnect(info, 0);
        if (st == MSGIRQ_STATUS_OK) {
            d->Info = NULL;
        }
    } else if (info != NULL) {
        d->Info = info;
    }
    MtResult(d, "roll-then-connect-ping-disconnect",
             (BOOLEAN)(st == MSGIRQ_STATUS_OK && got == MT_SHORT_PINGS && d->IsrCount == MT_SHORT_PINGS),
             (st << 16) | got);
    MtTrace("MT: roll leg: end\n");
}

/* ------------------------------------------------------------------ */
/* Roadmap Q3, EoiLeg: one EOI for a message. The local APIC's EOI      */
/* register cannot be read, so the count is the emulator's: the script  */
/* that runs the guest switches the emulator's trace of the local APIC  */
/* on between this leg's two marks and counts the EOI writes between    */
/* one delivery of the message's vector and the next                    */
/* (test/qemu/m4nqemu.py, "apictrace"). For that the leg runs with the  */
/* thread on the target processor at DISPATCH_LEVEL from the first      */
/* message to the last, so that no software interrupt is serviced       */
/* between two messages, and the routine queues no DPC. What the guest  */
/* itself can see is checked here: the vector in service in the         */
/* routine, and not after it.                                           */
/* ------------------------------------------------------------------ */

#define MT_EOI_PINGS 1000

static VOID MtEoiLeg(MT_DEV *d)
{
    MSGIRQ_CONNECT_PARAMS p;
    PMSGIRQ_MESSAGE_INFO info = NULL;
    ULONG st, v, i, k, got = 0, clear = 0;
    LONG before;
    KIRQL old;

    MtParams(d, &p, MT_OWN_FLAGS);
    st = MsgIrqConnect(&p, &info);
    if (info != NULL) {
        d->Info = info;
    }
    MtResult(d, "eoi-leg-connect", (BOOLEAN)(st == MSGIRQ_STATUS_OK), st);
    if (st != MSGIRQ_STATUS_OK) {
        return;
    }
    v = info->MessageInfo[0].MessageData & 0xFF;
    d->EoiVector = v;
    d->EoiInService = 0;
    d->IsrCount = 0;
    MtTrace("MT: eoi leg: begin vector %02lx messages %lu\n", v, (ULONG)MT_EOI_PINGS);
    MtFlush();
    MtDelay(15000);                             /* the script switches the trace on */
    KeSetSystemAffinityThread(info->MessageInfo[0].Affinity);
    KeRaiseIrql(DISPATCH_LEVEL, &old);
    InterlockedExchange((PLONG)&d->EoiOn, 1);
    for (i = 0; i < MT_EOI_PINGS; i++) {
        before = d->IsrCount;
        MtRaise(d);
        for (k = 0; k < 20000 && d->IsrCount == before; k++) {
            KeStallExecutionProcessor(10);
        }
        if (d->IsrCount == before + 1) {
            got++;
        }
        if (MtLapicBit(0x100, v) == 0) {
            clear++;
        }
    }
    InterlockedExchange((PLONG)&d->EoiOn, 0);
    KeLowerIrql(old);
    KeRevertToUserAffinityThread();
    MtDelay(3000);
    MtTrace("MT: eoi leg: end, delivered %lu, routine entries %lu, in service in the routine %lu, clear after it %lu\n",
            got, (ULONG)d->IsrCount, (ULONG)d->EoiInService, clear);
    MtFlush();
    MtDelay(8000);                              /* the script switches the trace off */
    MtResult(d, "eoi-leg-each-message-delivered-once",
             (BOOLEAN)(got == MT_EOI_PINGS && d->IsrCount == MT_EOI_PINGS), (got << 16) | ((ULONG)d->IsrCount & 0xFFFF));
    MtResult(d, "eoi-leg-in-service-in-the-routine", (BOOLEAN)(d->EoiInService == MT_EOI_PINGS),
             (ULONG)d->EoiInService);
    MtResult(d, "eoi-leg-in-service-clear-after-the-routine", (BOOLEAN)(clear == MT_EOI_PINGS), clear);
    d->IsrCount = 0;
    got = MtPing(d, MT_SHORT_PINGS);
    st = MsgIrqDisconnect(info, 0);
    if (st == MSGIRQ_STATUS_OK) {
        d->Info = NULL;
    }
    MtResult(d, "eoi-leg-then-ping-disconnect", (BOOLEAN)(got == MT_SHORT_PINGS && st == MSGIRQ_STATUS_OK),
             (st << 16) | got);
}
#endif

static NTSTATUS MtStart(MT_DEV *d, PIRP Irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    PCM_RESOURCE_LIST list = sp->Parameters.StartDevice.AllocatedResourcesTranslated;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR r;
    ULONG i;
    ULONG len;
    ULONG addr;

    if (list == NULL || list->Count == 0) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    for (i = 0; i < list->List[0].PartialResourceList.Count; i++) {
        r = &list->List[0].PartialResourceList.PartialDescriptors[i];
#if defined(MSGTEST_BENCH)
        if (r->Type == CmResourceTypeMemory) {
            continue;                           /* never mapped on a real function */
        }
#endif
        if (r->Type == CmResourceTypeMemory && d->Bar == NULL) {
            d->BarBytes = r->u.Memory.Length;
            d->Bar = (PUCHAR)MmMapIoSpace(r->u.Memory.Start, d->BarBytes, MmNonCached);
        } else if (r->Type == CmResourceTypeInterrupt && !d->HaveLine) {
            /* The interrupt PnP gave the function, raw (the bus-relative
             * input) and translated, for record 05's legs on a slot the
             * firmware routes above 23. */
            PCM_RESOURCE_LIST raw = sp->Parameters.StartDevice.AllocatedResources;
            ULONG k;

            for (k = 0; raw != NULL && raw->Count != 0 &&
                        k < raw->List[0].PartialResourceList.Count; k++) {
                PCM_PARTIAL_RESOURCE_DESCRIPTOR q = &raw->List[0].PartialResourceList.PartialDescriptors[k];

                if (q->Type == CmResourceTypeInterrupt) {
                    MtTrace("MT: start interrupt raw level %lu vector %lu share %lu flags %lx\n",
                            q->u.Interrupt.Level, q->u.Interrupt.Vector, (ULONG)q->ShareDisposition,
                            (ULONG)q->Flags);
                }
            }
            MtTrace("MT: start interrupt translated vector %lx irql %lu affinity %lx:%lx share %lu flags %lx\n",
                    r->u.Interrupt.Vector, r->u.Interrupt.Level,
                    (ULONG)((ULONGLONG)r->u.Interrupt.Affinity >> 32), (ULONG)r->u.Interrupt.Affinity,
                    (ULONG)r->ShareDisposition, (ULONG)r->Flags);
            d->Line.Vector = r->u.Interrupt.Vector;
            d->Line.Irql = (KIRQL)r->u.Interrupt.Level;
            d->Line.Affinity = r->u.Interrupt.Affinity;
            d->Line.Mode = (r->Flags & CM_RESOURCE_INTERRUPT_LATCHED) ? Latched : LevelSensitive;
            d->Line.ShareDisposition = r->ShareDisposition;
            d->HaveLine = TRUE;
        }
    }
#if !defined(MSGTEST_BENCH)
    if (d->Bar == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
#endif
    if (!NT_SUCCESS(IoGetDeviceProperty(d->Pdo, DevicePropertyBusNumber, sizeof(ULONG), &d->Bus, &len)) ||
        !NT_SUCCESS(IoGetDeviceProperty(d->Pdo, DevicePropertyAddress, sizeof(ULONG), &addr, &len))) {
        return STATUS_UNSUCCESSFUL;
    }
    d->Dev = addr >> 16;
    d->Func = addr & 0xFFFF;
    {
        ULONG id = 0;

        (VOID)MtConfig(d, TRUE, 0, &id, 4);
        d->Rocker = (BOOLEAN)(id == ROCKER_ID);
    }
    d->Access.Read = MtConfigRead;
    d->Access.Write = MtConfigWrite;
    d->Access.ConfigContext = d;
    if (d->Info != NULL) {
        /* A start on a started device (record 05, section 2.4): the claim
         * and the connection stay; re-arm and check delivery. */
        ULONG st = MsgIrqReArm(d->Info);
#if defined(MSGTEST_BENCH)
        ULONG got = MT_SHORT_PINGS;             /* nothing can be pinged */
#else
        ULONG got = MtPing(d, MT_SHORT_PINGS);
#endif

        MtResult(d, "restart-keeps-connection", (BOOLEAN)(st == MSGIRQ_STATUS_OK && got == MT_SHORT_PINGS),
                 (st << 16) | got);
        MtHistory(d, "restart");
        MtTrace("MT: RESULT %s fails %lu\n", d->Fails ? "FAIL" : "PASS", d->Fails);
        return STATUS_SUCCESS;
    }
    d->Fails = 0;
    d->Failed = FALSE;
#if defined(MSGTEST_BENCH)
    MtReadSettings(d);                          /* the test's values, read at each fresh start */
#endif
    d->LateWas = FALSE;
    InterlockedExchange((PLONG)&d->ResumeClosed, 0);
    {
        ULONG k;

        KeWaitForSingleObject(&MtDevsLock, Executive, KernelMode, FALSE, NULL);
        d->Stopping = FALSE;
        for (k = 0; k < MT_MAX_DEVS; k++) {
            if (MtDevs[k] == d) {
                break;
            }
        }
        for (k = (k < MT_MAX_DEVS) ? MT_MAX_DEVS : 0; k < MT_MAX_DEVS; k++) {
            if (MtDevs[k] == NULL) {
                MtDevs[k] = d;
                break;
            }
        }
        KeSetEvent(&MtDevsLock, 0, FALSE);
    }
#if defined(MSGTEST_BENCH)
    d->IsaStatus = MSGIRQ_STATUS_OK;
    if (!d->Quarantined) {
        MtBench(d);
    }
    if (d->IsaStatus == MSGIRQ_STATUS_CLAIM_KEPT || d->Quarantined) {
        /* A claim the library keeps for the boot has its owner object
         * under this driver: the image stays (record 05, section 2.4). */
        d->Fdo->DriverObject->DriverUnload = NULL;
        MtTrace("MT: start refused: %s\n", d->Quarantined ? "quarantined earlier in this boot" :
                "claim kept for the boot");
        MtFlush();
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    MtTrace("MT: RESULT %s fails %lu\n", d->Fails ? "FAIL" : "PASS", d->Fails);
    MtFlush();
    return STATUS_SUCCESS;
#endif
#if MT_ISA
    if (d->EnumDump == 1) {
        MtEnumDump();
    } else if (d->EnumDump != 0) {
        MtEnumDumpRaw((BOOLEAN)(d->EnumDump >= 3));
    }
    if (d->Race != 0 && !d->Quarantined) {
        MtRaceStart(d);
        return STATUS_SUCCESS;
    }
#endif
    if (d->PmLeg) {
        MtPmLeg(d);
        MtHistory(d, "pm-leg");
        MtTrace("MT: RESULT %s fails %lu\n", d->Fails ? "FAIL" : "PASS", d->Fails);
        return STATUS_SUCCESS;
    }
#if MT_ISA
#if !defined(MSGTEST_BENCH)
    if (d->IsaAuto) {
        MtRunAutoIsa(d);
        MtTrace("MT: RESULT %s fails %lu\n", d->Fails ? "FAIL" : "PASS", d->Fails);
        MtFlush();
        return STATUS_SUCCESS;
    }
#endif
    if (d->Isa) {
        MtIsaClaim(d);
        if (d->IsaStatus == MSGIRQ_STATUS_CLAIM_KEPT || d->Quarantined) {
            /* The function's claim is kept for the boot (record 05,
             * section 2.4): the library refuses a new one, and the
             * function is not started again before a restart. */
            MtResult(d, "isa-claim-kept", (BOOLEAN)(d->IsaStatus == MSGIRQ_STATUS_CLAIM_KEPT), d->IsaStatus);
            MtHistory(d, "start refused");
            MtTrace("MT: start refused: claim kept for the boot\n");
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        }
    } else
#endif
    if (d->Quarantined) {
        MtTrace("MT: start refused after quarantine\n");
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    MtRun(d);
    if (d->SelfQuery && d->Info != NULL) {
        /* The query-stop and cancel-stop work, run here once (see the
         * top of the file). */
        (VOID)MtQueryStop(d);
        MtCancelStop(d);
    }
    MtHistRefusals(d);
    MtHistory(d, "start");
    MtTrace("MT: RESULT %s fails %lu\n", d->Fails ? "FAIL" : "PASS", d->Fails);
    if (!d->Failed) {
        MtLateStart(d);                         /* never against an unrestored connection */
    }
    if (d->Rebalance > 0 && !d->Failed) {
        d->Rebalance--;
        d->RebalanceAsk = TRUE;
        MtTrace("MT: asking for a rebalance\n");
        IoInvalidateDeviceState(d->Pdo);
    }
    return STATUS_SUCCESS;
}

/* Before the connection changes hands: no shared test, late ping, drive
 * timer or D0 work item of this function is running or can start. */
static VOID MtQuiesce(MT_DEV *d)
{
    KeWaitForSingleObject(&MtDevsLock, Executive, KernelMode, FALSE, NULL);
    d->Stopping = TRUE;
    KeSetEvent(&MtDevsLock, 0, FALSE);
    while (d->SharedRefs > 0) {
        MtDelay(10);                            /* another function's shared test */
    }
    if (d->LateRunning) {
        d->LateWas = TRUE;
    }
    MtLateStop(d);
#if MT_ISA
    MtRaceStop(d);
#endif
    MtDriveStop(d);
    InterlockedExchange((PLONG)&d->ResumeClosed, 1);
    while (d->ResumeQueued != 0) {
        MtDelay(10);                            /* a D0 work item is finishing */
    }
}

static VOID MtUnquiesce(MT_DEV *d)
{
    KeWaitForSingleObject(&MtDevsLock, Executive, KernelMode, FALSE, NULL);
    d->Stopping = FALSE;
    KeSetEvent(&MtDevsLock, 0, FALSE);
    InterlockedExchange((PLONG)&d->ResumeClosed, 0);
    if (d->LateWas) {
        d->LateWas = FALSE;
        MtLateStart(d);                         /* the late ping starts its wait again */
    }
}

/* Delivery could not be restored (the guide: report the device failed).
 * The function stays quiesced. */
static VOID MtFail(MT_DEV *d)
{
    d->Failed = TRUE;
    MtTrace("MT: delivery not restored: reporting the device failed\n");
    IoInvalidateDeviceState(d->Pdo);
}

/* IRP_MN_QUERY_STOP_DEVICE (the integration guide's row): the causes are
 * masked (these devices raise nothing unasked), then the connection is
 * released. FALSE refuses the query: MSI could not be proven off, the
 * connection stays live and is re-armed, and it is never quarantined
 * here. */
static BOOLEAN MtQueryStop(MT_DEV *d)
{
    ULONG st;
    ULONG st2;
    ULONG got;

    MtQuiesce(d);
    d->QueryState = 0;
    if (d->Info == NULL) {
        return TRUE;
    }
    if (d->FailStop) {
        d->FailConfig = TRUE;
    }
    st = MsgIrqDisconnect(d->Info, 0);
    d->FailConfig = FALSE;
    MtTrace("MT: query-stop disconnect %lu\n", st);
    if (st == MSGIRQ_STATUS_OK) {
#if defined(MSGTEST_HOSTED)
        if (d->FailStop) {
            /* The injected failure did not refuse the disconnect. */
            MtResult(d, "query-stop-refused-connection-kept", FALSE, st);
        }
#endif
        d->Info = NULL;
        d->QueryState = 1;
        MtDpcRundown(d);
        return TRUE;
    }
    d->QueryState = 2;
    st2 = MsgIrqReArm(d->Info);
    got = 0;
    if (st2 == MSGIRQ_STATUS_OK) {
        d->IsrCount = 0;
        got = MtPingOrSkip(d, MT_SHORT_PINGS);  /* only on an armed connection */
    }
    MtResult(d, "query-stop-refused-connection-kept",
             (BOOLEAN)(st == MSGIRQ_STATUS_CONFIG_ACCESS && st2 == MSGIRQ_STATUS_OK &&
                       got == MT_SHORT_PINGS), (st << 16) | (st2 << 8) | got);
    if (st2 != MSGIRQ_STATUS_OK) {
        MtFail(d);
    }
    return FALSE;
}

/* IRP_MN_CANCEL_STOP_DEVICE: after a query that released the connection,
 * connect again as at start with the same line or the claim kept across
 * the query; after one that refused, the connection is live already. */
static VOID MtCancelStop(MT_DEV *d)
{
    MSGIRQ_CONNECT_PARAMS p;
    ULONG st;
    ULONG got;

#if defined(MSGTEST_BENCH)
    if (d->QueryState == 1 && !d->IsaClaimed) {
        /* The bench never connects a line it would have to assert
         * private. */
        d->QueryState = 0;
    }
#endif
    if (d->QueryState == 1) {
#if MT_ISA
        MtParams(d, &p, d->IsaClaimed ? MSGIRQ_CONNECT_FLAG_ISA_LINE : MT_OWN_FLAGS);
#else
        MtParams(d, &p, MT_OWN_FLAGS);
#endif
        st = MsgIrqConnect(&p, &d->Info);
        d->IsrCount = 0;
        got = (st == MSGIRQ_STATUS_OK) ? MtPingOrSkip(d, MT_SHORT_PINGS) : 0;
        MtResult(d, "cancel-stop-reconnect", (BOOLEAN)(st == MSGIRQ_STATUS_OK && got == MT_SHORT_PINGS),
                 (st << 16) | got);
        if (st != MSGIRQ_STATUS_OK) {
            d->QueryState = 0;
            MtFail(d);
            return;
        }
    }
    d->QueryState = 0;
    if (!d->Failed) {
        MtUnquiesce(d);
    }
}

/* ------------------------------------------------------------------ */
/* The removal legs: roadmap Q16 (GoneLeg) and Q14 (RemoveQuarantine,  */
/* KeepByDevice)                                                       */
/* ------------------------------------------------------------------ */

/* A verdict whose name says what was seen: "MT: <name> PASS" only records
 * that it was seen, so that the rows compare it from start to start; the
 * numbers are in the trace line beside it. */
static char MtName[128];

static const char *MtCat(const char *a, const char *b, const char *c)
{
    const char *part[3];
    ULONG k, n = 0;
    const char *s;

    part[0] = a;
    part[1] = b;
    part[2] = c;
    for (k = 0; k < 3; k++) {
        for (s = part[k]; s != NULL && *s != 0 && n + 1 < sizeof(MtName); s++) {
            MtName[n++] = *s;
        }
    }
    MtName[n] = 0;
    return MtName;
}

/* Q16: what each configuration route returns for the function's first
 * dword at a removal: IRP_MN_READ_CONFIG to the top of the PDO's stack
 * (the WDM default route, and this driver's own for the hosted build), and
 * HalGetBusDataByOffset with the function's bus and slot (the legacy
 * route). Reads only. When is "surprise-removal" or "remove". */
static VOID MtGoneProbe(MT_DEV *d, const char *When)
{
    ULONG v = 0xA5A5A5A5UL;
    ULONG h = 0xA5A5A5A5UL;
    ULONG n, hn;
    NTSTATUS ns;
    PCI_SLOT_NUMBER slot;
    const char *what;

    n = MtConfigEx(d, TRUE, 0, &v, 4, &ns);
    if (!NT_SUCCESS(ns)) {
        what = "-read-config-fails";
    } else if (n != 4) {
        what = "-read-config-reads-short";
    } else if (v == 0xFFFFFFFFUL) {
        what = "-read-config-reads-all-ones";
    } else {
        what = "-read-config-reads-the-function";
    }
    MtTrace("MT: gone at %s: IRP_MN_READ_CONFIG status %08lx, %lu bytes, %08lx\n", When, (ULONG)ns, n, v);
    MtResult(d, MtCat("gone-at-", When, what), TRUE, (ULONG)ns);
    slot.u.AsULONG = 0;
    slot.u.bits.DeviceNumber = d->Dev;
    slot.u.bits.FunctionNumber = d->Func;
    hn = HalGetBusDataByOffset(PCIConfiguration, d->Bus, slot.u.AsULONG, &h, 0, 4);
    if (hn == 0) {
        what = "-hal-bus-data-returns-nothing";
    } else if (hn == 2 && (h & 0xFFFF) == 0xFFFF) {
        what = "-hal-bus-data-returns-2-bytes-ffff";
    } else if (hn != 4) {
        what = "-hal-bus-data-reads-short";
    } else if (h == 0xFFFFFFFFUL) {
        what = "-hal-bus-data-reads-all-ones";
    } else {
        what = "-hal-bus-data-reads-the-function";
    }
    MtTrace("MT: gone at %s: HalGetBusDataByOffset bus %lu device %lu function %lu: %lu bytes, %08lx\n", When,
            d->Bus, d->Dev, d->Func, hn, h);
    MtResult(d, MtCat("gone-at-", When, what), TRUE, hn);
}

/* Q14: the line of a quarantined connection, kept for the checks that its
 * vector stays held, and the function device objects still there. */
static ULONG MtKeptVector;
static KIRQL MtKeptIrql;
static KAFFINITY MtKeptAffinity;
static KINTERRUPT_MODE MtKeptMode;
static BOOLEAN MtKeptLine;
static volatile LONG MtFdos;            /* function device objects of this driver */
static PDEVICE_OBJECT MtKeepObject;     /* KeepByDevice: the object that keeps the image */
static BOOLEAN MtKeepStarted;

static BOOLEAN __stdcall MtNoIsr(PKINTERRUPT Interrupt, PVOID Context)
{
    UNREFERENCED_PARAMETER(Interrupt);
    UNREFERENCED_PARAMETER(Context);
    return FALSE;
}

/* Is the kept line's vector free? An exclusive connect of a routine that
 * claims nothing, disconnected at once when it is made. */
static VOID MtVectorCheck(MT_DEV *d, const char *Name, BOOLEAN WantHeld)
{
    PKINTERRUPT obj = NULL;
    NTSTATUS ns;

    if (!MtKeptLine) {
        return;
    }
    ns = IoConnectInterrupt(&obj, MtNoIsr, NULL, NULL, MtKeptVector, MtKeptIrql, MtKeptIrql, MtKeptMode, FALSE,
                            MtKeptAffinity, FALSE);
    if (NT_SUCCESS(ns)) {
        IoDisconnectInterrupt(obj);
    }
    MtTrace("MT: vector %lx irql %lu: an exclusive connect of another routine returned %08lx\n", MtKeptVector,
            (ULONG)MtKeptIrql, (ULONG)ns);
    MtResult(d, Name, (BOOLEAN)(WantHeld ? !NT_SUCCESS(ns) : NT_SUCCESS(ns)), (ULONG)ns);
}

/* Q14: started at a quarantine. It waits until this driver's last function
 * device object has been deleted, and five seconds more, then checks that
 * the vector is still held and says that it ran: this is code in the image,
 * so it runs only while the image is loaded, and an image unloaded under
 * it would stop the system. */
static VOID MtKeepThread(PVOID Context)
{
    ULONG i;

    UNREFERENCED_PARAMETER(Context);
    for (i = 0; i < 600 && MtFdos != 0; i++) {
        MtDelay(100);
    }
    MtDelay(5000);
    MtTrace("MT: keep: %ld function device objects left; the image is kept by %s\n", MtFdos,
            MtKeepObject != NULL ? "a device object of its own" : "a NULL DriverUnload");
    MtResult(NULL, MtFdos == 0 ? "image-kept-after-the-last-function-device-object" :
                                 "image-kept-function-device-objects-left", (BOOLEAN)(MtFdos == 0), (ULONG)MtFdos);
    MtVectorCheck(NULL, "quarantined-vector-held-after-the-last-function-device-object", TRUE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* At a quarantine of the final teardown: keep the image (a NULL
 * DriverUnload, or with KeepByDevice a device object of its own while
 * DriverUnload stays), keep the line for the checks, and start the
 * thread once. */
static VOID MtKeepImage(MT_DEV *d)
{
    HANDLE h;

    if (d->KeepByDevice) {
        if (MtKeepObject == NULL &&
            !NT_SUCCESS(IoCreateDevice(d->Fdo->DriverObject, 0, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE,
                                       &MtKeepObject))) {
            MtKeepObject = NULL;
        }
        if (MtKeepObject != NULL) {
            MtKeepObject->Flags &= ~DO_DEVICE_INITIALIZING;
        } else {
            d->Fdo->DriverObject->DriverUnload = NULL;      /* no object: the rule of record 01 */
        }
        MtTrace("MT: quarantine: the image is kept by %s\n", MtKeepObject != NULL ? "a device object of its own" :
                "a NULL DriverUnload (no device object could be made)");
    } else {
        d->Fdo->DriverObject->DriverUnload = NULL;      /* record 01: the image stays */
    }
    if ((d->GoneLeg || d->RemoveQuarantine) && d->HaveLine && !MtKeepStarted) {
        MtKeptVector = d->Line.Vector;
        MtKeptIrql = d->Line.Irql;
        MtKeptAffinity = d->Line.Affinity;
        MtKeptMode = d->Line.Mode;
        MtKeptLine = TRUE;
        if (NT_SUCCESS(PsCreateSystemThread(&h, THREAD_ALL_ACCESS, NULL, NULL, NULL, MtKeepThread, NULL))) {
            ZwClose(h);
            MtKeepStarted = TRUE;
        }
    }
}

/* The teardown at stop, surprise removal and removal. A stop follows a
 * query that released the connection, so it finds none; the final
 * teardowns disconnect, retry once, and then clear Bus Master Enable and
 * quarantine (the integration guide's removal rows). Flags:
 * MSGIRQ_DISCONNECT_ABSENT_OK only at a removal Windows reported (surprise
 * removal and removal), never at a stop. */
static VOID MtStop(MT_DEV *d, ULONG Flags)
{
    MSGIRQ_CONNECT_PARAMS p;
    ULONG st;
    USHORT cmd;

    MtQuiesce(d);
    d->QueryState = 0;
    if (d->Info != NULL) {
        st = MSGIRQ_STATUS_CONFIG_ACCESS;
        if (d->RemoveQuarantine && (Flags & MSGIRQ_DISCONNECT_ABSENT_OK)) {
            /* Q14: the final teardown of a client that cannot silence its
             * device, made so by the setting: no disconnect is tried. */
            MtTrace("MT: remove: quarantine asked for (RemoveQuarantine), no disconnect tried\n");
        } else if (!(d->IsaQuarantine && d->IsaClaimed)) {
            st = MsgIrqDisconnect(d->Info, Flags);
            MtTrace("MT: remove disconnect %lu flags %lu\n", st, Flags);
            if (st == MSGIRQ_STATUS_CONFIG_ACCESS) {
                st = MsgIrqDisconnect(d->Info, Flags);
                MtTrace("MT: remove disconnect, again %lu\n", st);
            }
        }
        d->GoneStatus = st;
        d->GoneQuarantined = (BOOLEAN)(st != MSGIRQ_STATUS_OK);
        if (st == MSGIRQ_STATUS_OK) {
            d->Info = NULL;
        } else {
            /* Not proven off: the function sends nothing meanwhile, and
             * its vector stays held for the boot. */
            if (MtConfig(d, TRUE, 0x04, &cmd, 2) == 2) {
                cmd = (USHORT)(cmd & ~0x0004);
                (VOID)MtConfig(d, FALSE, 0x04, &cmd, 2);
            }
            st = MsgIrqDisconnect(d->Info, MSGIRQ_DISCONNECT_QUARANTINE);
            MtTrace("MT: quarantine %lu\n", st);
            d->Quarantined = TRUE;
            MtKeepImage(d);                     /* record 01: the image stays */
            d->Info = NULL;
        }
    }
    MtDpcRundown(d);
#if MT_ISA
    if (d->IsaClaimed) {
        MtParams(d, &p, 0);
        st = MsgIrqIsaRelease(&p);
        MtTrace("MT: isa release %lu\n", st);
        if (st == MSGIRQ_STATUS_CLAIM_KEPT) {
            d->Fdo->DriverObject->DriverUnload = NULL;      /* its owner object stays */
        }
        d->IsaClaimed = FALSE;
        d->IsaIrq = 0;
    }
#else
    UNREFERENCED_PARAMETER(p);
#endif
    if (d->Bar != NULL) {
        MmUnmapIoSpace(d->Bar, d->BarBytes);
        d->Bar = NULL;
    }
    d->HaveLine = FALSE;
    MtHistory(d, "teardown");
#if defined(MSGTEST_BENCH)
    MtTrace("MT: teardown of %lu:%lu.%lu done\n", d->Bus, d->Dev, d->Func);
    MtFlush();
#endif
}

/* Surprise removal and removal: the final teardown (MtStop with
 * MSGIRQ_DISCONNECT_ABSENT_OK, a removal Windows reported), with the
 * removal legs around it: GoneLeg reads the function through both
 * configuration routes first (at both requests, so also after a surprise
 * removal has ended the connection), and for a teardown that found a
 * connection it says how it ended and whether the vector is free or held
 * after it. */
static VOID MtRemoval(MT_DEV *d, const char *When)
{
    BOOLEAN live = (BOOLEAN)(d->Info != NULL);

    if (d->GoneLeg) {
        MtGoneProbe(d, When);
    }
    if (d->GoneLate && When[0] == 's') {
        /* GoneLate: the final teardown waits for the removal that
         * follows the surprise removal. */
        MtTrace("MT: gone at %s: the final teardown is left to the removal (GoneLate)\n", When);
        MtResult(d, "gone-at-surprise-removal-teardown-left-to-the-removal", TRUE, (ULONG)live);
        return;
    }
    if ((d->GoneLeg || d->RemoveQuarantine) && live && d->HaveLine) {
        MtKeptVector = d->Line.Vector;
        MtKeptIrql = d->Line.Irql;
        MtKeptAffinity = d->Line.Affinity;
        MtKeptMode = d->Line.Mode;
        MtKeptLine = TRUE;
    }
    MtStop(d, MSGIRQ_DISCONNECT_ABSENT_OK);
    if ((d->GoneLeg || d->RemoveQuarantine) && live) {
        MtTrace("MT: gone at %s: the final teardown's disconnect %lu, %s\n", When, d->GoneStatus,
                d->GoneQuarantined ? "quarantined" : "released");
        MtResult(d, MtCat("gone-at-", When, d->GoneQuarantined ? "-quarantined" : "-disconnected-and-released"),
                 TRUE, d->GoneStatus);
        MtVectorCheck(d, d->GoneQuarantined ? "quarantined-vector-held" : "released-vector-free",
                      d->GoneQuarantined);
    }
}

#if defined(MSGTEST_BENCH)
/* IRP_MN_FILTER_RESOURCE_REQUIREMENTS (the bench build): a function the
 * firmware routes no interrupt for gets none from Windows 2000 and XP -
 * XP leaves it at Code 12, 2000 with an ACPI HAL can stop with 0xA5 when
 * asked to route it. As xHCI98 does from 3.4.2.0: on XP and XP x64 (NT
 * 5.1, 5.2) the lower drivers' configuration stays first and a copy of it
 * without its interrupt follows; on Windows 2000 (NT 5.0) the interrupt is
 * taken out of it. The bench services no interrupt of the device, so a
 * start without one only means "no own line". A list of another shape is
 * passed on unchanged on XP and withdrawn on 2000 (the start then fails:
 * never the interrupt request that can stop 2000). */
/* The one configuration XP's and 2000's PCI driver give, checked as
 * xHCI98's filter checks it (record 18 there): one alternative list, no
 * configuration priority (ConfigData), no list opening on an alternative,
 * no run mixing an interrupt with another type, at least one interrupt and
 * at least one other descriptor. Returns the interrupt descriptors in
 * *Dropped, or FALSE for a shape that is not rewritten. */
/* TRUE for a list whose sizes add up and that asks for no interrupt in any
 * alternative: it passes on unchanged, whatever its shape. */
static BOOLEAN MtIoNoIntr(PIO_RESOURCE_REQUIREMENTS_LIST L)
{
    PUCHAR p = (PUCHAR)&L->List[0];
    PUCHAR end = (PUCHAR)L + L->ListSize;
    PIO_RESOURCE_LIST r;
    ULONG a;
    ULONG k;

    if (L->ListSize < FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List) || L->AlternativeLists > 1024) {
        return FALSE;
    }
    for (a = 0; a < L->AlternativeLists; a++) {
        r = (PIO_RESOURCE_LIST)p;
        if (p + FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) > end || r->Count > 4096 ||
            p + FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) + r->Count * sizeof(IO_RESOURCE_DESCRIPTOR) > end) {
            return FALSE;
        }
        for (k = 0; k < r->Count; k++) {
            if (r->Descriptors[k].Type == CmResourceTypeInterrupt) {
                return FALSE;
            }
        }
        p += FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) + r->Count * sizeof(IO_RESOURCE_DESCRIPTOR);
    }
    return TRUE;
}

static BOOLEAN MtIoCheck(PIO_RESOURCE_REQUIREMENTS_LIST L, ULONG *Dropped, BOOLEAN *NoIntr)
{
    PIO_RESOURCE_LIST r;
    PIO_RESOURCE_DESCRIPTOR x;
    ULONG k;
    BOOLEAN runIntr = FALSE;
    BOOLEAN runOther = FALSE;

    *Dropped = 0;
    *NoIntr = FALSE;
    if (MtIoNoIntr(L)) {
        *NoIntr = TRUE;                         /* nothing to take out */
        return FALSE;
    }
    if (L->AlternativeLists != 1 || L->ListSize < FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List) +
                                                   FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors)) {
        return FALSE;
    }
    r = &L->List[0];
    if (r->Count == 0 || r->Count > 256 ||
        L->ListSize < FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List) + FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) +
                          r->Count * sizeof(IO_RESOURCE_DESCRIPTOR)) {
        return FALSE;
    }
    for (k = 0; k < r->Count; k++) {
        x = &r->Descriptors[k];
        if ((x->Option & IO_RESOURCE_ALTERNATIVE) == 0) {
            runIntr = FALSE;
            runOther = FALSE;
        } else if (k == 0) {
            return FALSE;
        }
        if (x->Type == CmResourceTypeConfigData) {
            return FALSE;
        }
        if (x->Type == CmResourceTypeInterrupt) {
            if (x->Flags & 0x0002) {                /* CM_RESOURCE_INTERRUPT_MESSAGE: not NT 5's */
                return FALSE;
            }
            runIntr = TRUE;
            (*Dropped)++;
        } else {
            runOther = TRUE;
        }
        if (runIntr && runOther) {
            return FALSE;
        }
    }
    return (BOOLEAN)(*Dropped != 0 && *Dropped < r->Count);
}

static NTSTATUS MtFilterRequirements(MT_DEV *d, PIRP Irp)
{
    PIO_RESOURCE_REQUIREMENTS_LIST L;
    PIO_RESOURCE_REQUIREMENTS_LIST N;
    PIO_RESOURCE_LIST r;
    PIO_RESOURCE_LIST w;
    NTSTATUS status;
    ULONG major = 0;
    ULONG minor = 0;
    ULONG dropped = 0;
    ULONG first;
    ULONG size;
    ULONG k;
    BOOLEAN w2k;
    BOOLEAN ok;
    BOOLEAN noIntr = FALSE;

    status = MtForwardWait(d, Irp);
    L = (PIO_RESOURCE_REQUIREMENTS_LIST)Irp->IoStatus.Information;
    (VOID)PsGetVersion(&major, &minor, NULL, NULL);
    if (major != 5 || (!NT_SUCCESS(status) && status != STATUS_NOT_SUPPORTED) || L == NULL) {
        MtTrace("MB: resource requirements: passed on (status %lx, list %s, NT %lu.%lu)\n", (ULONG)status,
                L != NULL ? "given" : "none", major, minor);
        MtFlush();
        Irp->IoStatus.Status = status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return status;
    }
    w2k = (BOOLEAN)(minor == 0 || d->BenchStripAll);
    ok = MtIoCheck(L, &dropped, &noIntr);
    N = NULL;
    if (ok) {
        r = &L->List[0];
        first = FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List) + FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) +
                r->Count * sizeof(IO_RESOURCE_DESCRIPTOR);
        /* XP: the list as given, then the copy without the interrupt;
         * 2000: the copy alone. */
        size = (w2k ? FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List) : first) +
               FIELD_OFFSET(IO_RESOURCE_LIST, Descriptors) + (r->Count - dropped) * sizeof(IO_RESOURCE_DESCRIPTOR);
        N = (PIO_RESOURCE_REQUIREMENTS_LIST)ExAllocatePoolWithTag(PagedPool, size, MT_TAG);
        if (N != NULL) {
            RtlZeroMemory(N, size);
            if (w2k) {
                RtlCopyMemory(N, L, FIELD_OFFSET(IO_RESOURCE_REQUIREMENTS_LIST, List));
                w = &N->List[0];
            } else {
                RtlCopyMemory(N, L, first);
                w = (PIO_RESOURCE_LIST)((PUCHAR)N + first);
            }
            w->Version = r->Version;
            w->Revision = r->Revision;
            w->Count = 0;
            for (k = 0; k < r->Count; k++) {
                if (r->Descriptors[k].Type != CmResourceTypeInterrupt) {
                    w->Descriptors[w->Count++] = r->Descriptors[k];
                }
            }
            N->ListSize = size;
            N->AlternativeLists = w2k ? 1 : 2;
        }
    }
    if (N != NULL) {
        MtTrace("MB: resource requirements: %s\n", w2k ? "Windows 2000 (or BenchStripAll): the interrupt is taken out of the list "
                "(the device starts with no line)" : "a copy without the interrupt added after the list (a start "
                "with no line where Windows can give none)");
        ExFreePool(L);
        Irp->IoStatus.Information = (ULONG_PTR)N;
        status = STATUS_SUCCESS;
    } else if (noIntr) {
        MtTrace("MB: resource requirements: no interrupt asked for: unchanged\n");
    } else if (w2k) {
        /* The interrupt must not reach the PnP manager on 2000 (0xA5 on
         * the boards that route none): with no list the start is refused
         * instead (MtStart: no resources). */
        MtTrace("MB: resource requirements: Windows 2000, a list that cannot be rewritten (%s): withdrawn; the "
                "device does not start\n", ok ? "no memory" : "its shape");
        ExFreePool(L);
        Irp->IoStatus.Information = 0;
        status = STATUS_SUCCESS;
    } else {
        MtTrace("MB: resource requirements: %s: passed on unchanged\n",
                ok ? "no memory for the copy" : "a shape that is not rewritten");
    }
    MtFlush();
    Irp->IoStatus.Status = status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}
#endif

static NTSTATUS MtPnp(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    MT_DEV *d = (MT_DEV *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS status;

    switch (sp->MinorFunction) {
    case IRP_MN_START_DEVICE:
        MtTrace("MT: pnp start\n");
        status = MtForwardWait(d, Irp);
        if (NT_SUCCESS(status)) {
            status = MtStart(d, Irp);
        }
        Irp->IoStatus.Status = status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return status;
#if defined(MSGTEST_BENCH)
    case IRP_MN_FILTER_RESOURCE_REQUIREMENTS:
        return MtFilterRequirements(d, Irp);
#elif defined(M4NFLT_TEST_REQUIREMENTS)
    case IRP_MN_FILTER_RESOURCE_REQUIREMENTS:
        /* the test build of the test filter's rows only (m4nreq.h) */
        status = MtForwardWait(d, Irp);
        status = M4nReqAfter(Irp, sp->Parameters.FilterResourceRequirements.IoResourceRequirementList, status,
                             "msgtest");
        Irp->IoStatus.Status = status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return status;
#endif
    case IRP_MN_QUERY_PNP_DEVICE_STATE:
        status = MtForwardWait(d, Irp);
        if (d->Failed) {
            if (!NT_SUCCESS(status)) {
                status = STATUS_SUCCESS;
                Irp->IoStatus.Information = 0;
            }
            Irp->IoStatus.Information |= PNP_DEVICE_FAILED;
        }
        if (d->RebalanceAsk) {
            d->RebalanceAsk = FALSE;
            if (!NT_SUCCESS(status)) {
                status = STATUS_SUCCESS;
                Irp->IoStatus.Information = 0;
            }
            Irp->IoStatus.Information |= PNP_DEVICE_RESOURCE_REQUIREMENTS_CHANGED;
            MtTrace("MT: pnp state: resource requirements changed\n");
        }
        Irp->IoStatus.Status = status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return status;
    case IRP_MN_STOP_DEVICE:
        MtTrace("MT: pnp stop\n");
        MtStop(d, 0);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;
    case IRP_MN_SURPRISE_REMOVAL:
        MtTrace("MT: pnp surprise removal\n");
        MtRemoval(d, "surprise-removal");
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;
    case IRP_MN_QUERY_STOP_DEVICE:
        MtTrace("MT: pnp query stop\n");
        if (!MtQueryStop(d)) {
            /* The connection stays live and the device started. */
            if (!d->Failed) {
                MtUnquiesce(d);
            }
            d->QueryState = 0;
            Irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return STATUS_UNSUCCESSFUL;
        }
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;
    case IRP_MN_CANCEL_STOP_DEVICE:
        MtTrace("MT: pnp cancel stop\n");
        (VOID)MtForwardWait(d, Irp);
        MtCancelStop(d);
        Irp->IoStatus.Status = STATUS_SUCCESS;          /* a cancel always succeeds */
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_SUCCESS;
    case IRP_MN_QUERY_REMOVE_DEVICE:
    case IRP_MN_CANCEL_REMOVE_DEVICE:
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;
    case IRP_MN_REMOVE_DEVICE:
        MtTrace("MT: pnp remove\n");
        MtRemoval(d, "remove");
        Irp->IoStatus.Status = STATUS_SUCCESS;
        IoSkipCurrentIrpStackLocation(Irp);
        status = IoCallDriver(d->Lower, Irp);
        /* Down first: a lower driver may hold a power IRP until it sees
         * the remove. Then every power IRP that still has this extension
         * as its completion context is waited for (MtPowerHold): a D0 IRP
         * pending below comes back to MtD0Done, which finds the gate shut
         * (MtQuiesce) and keeps nothing. */
        if (d->PowerRefs != 0) {
            MtTrace("MT: remove: waiting for %ld power request(s) still below\n", (LONG)d->PowerRefs);
            while (d->PowerRefs != 0) {
                MtDelay(10);
            }
            MtTrace("MT: remove: the power requests are back; nothing of theirs was kept\n");
        }
        IoDetachDevice(d->Lower);
        IoFreeWorkItem(d->ResumeItem);
        {
            ULONG k;

            KeWaitForSingleObject(&MtDevsLock, Executive, KernelMode, FALSE, NULL);
            for (k = 0; k < MT_MAX_DEVS; k++) {
                if (MtDevs[k] == d) {
                    MtDevs[k] = NULL;
                }
            }
            KeSetEvent(&MtDevsLock, 0, FALSE);
        }
        IoDeleteDevice(Fdo);
        InterlockedDecrement((PLONG)&MtFdos);
        return status;
    default:
        break;
    }
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(d->Lower, Irp);
}

static NTSTATUS MtPass(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    MT_DEV *d = (MT_DEV *)Fdo->DeviceExtension;

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(d->Lower, Irp);
}

static ULONG MtRegDword(HANDLE Key, PCWSTR Name, ULONG Default)
{
    UNICODE_STRING n;
    UCHAR buf[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION v = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    ULONG len;

    RtlInitUnicodeString(&n, Name);
    if (NT_SUCCESS(ZwQueryValueKey(Key, &n, KeyValuePartialInformation, v, sizeof(buf), &len)) &&
        v->Type == REG_DWORD && v->DataLength == sizeof(ULONG)) {
        return *(ULONG *)v->Data;
    }
    return Default;
}

/* Up to Max bytes of a REG_BINARY value; returns the count (0 = none). */
static ULONG MtRegBinary(HANDLE Key, PCWSTR Name, UCHAR *Out, ULONG Max)
{
    UNICODE_STRING n;
    UCHAR buf[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 64];     /* the longest value read: 32 bytes */
    PKEY_VALUE_PARTIAL_INFORMATION v = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    ULONG len;
    ULONG i;

    RtlInitUnicodeString(&n, Name);
    if (!NT_SUCCESS(ZwQueryValueKey(Key, &n, KeyValuePartialInformation, v, sizeof(buf), &len)) ||
        v->Type != REG_BINARY || v->DataLength > Max) {
        return 0;
    }
    for (i = 0; i < v->DataLength; i++) {
        Out[i] = v->Data[i];
    }
    return v->DataLength;
}

/* The ISA-claim settings and the stimuli from the driver key. */
#if defined(MSGTEST_BENCH)
/* The bench build: the few values a real machine may use, from the
 * service's Parameters key (a .reg file sets them without reg.exe on
 * 2000). Every stimulus and expectation of the emulator legs stays 0. The
 * second pool needs BenchHigh 1 beside IsaPools, and its budget is at
 * most 16 translations a boot. */
static VOID MtReadSettings(MT_DEV *d)
{
    WCHAR path[300];
    UNICODE_STRING s;
    OBJECT_ATTRIBUTES oa;
    HANDLE key;
    ULONG last;

    d->Isa = d->IsaShare = d->IsaQuiet = d->IsaExclude = d->IsaPools = 0;
    d->IsaHighFirst = d->IsaHighLast = d->IsaHighBudget = d->IsaOrderCount = 0;
    d->RacePeriod = 2000;
    d->RaceHold = 200;
    d->ExpectNew = 0xFFFFFFFFUL;
    d->ExpectSpent = 0xFFFFFFFFUL;
    s.Buffer = path;
    s.Length = 0;
    s.MaximumLength = sizeof(path);
    if (!NT_SUCCESS(RtlAppendUnicodeStringToString(&s, &MtRegPath)) ||
        !NT_SUCCESS(RtlAppendUnicodeToString(&s, L"\\Parameters"))) {
        MtTrace("MB: settings: no Parameters path; defaults (own line)\n");
        return;
    }
    InitializeObjectAttributes(&oa, &s, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&key, KEY_READ, &oa))) {
        MtTrace("MB: settings: no Parameters key; defaults (own line)\n");
        return;
    }
    d->Isa = MtRegDword(key, L"Isa", 0) ? 1 : 0;
    d->IsaShare = MtRegDword(key, L"IsaShare", 0) ? 1 : 0;
    d->IsaQuiet = MtRegDword(key, L"IsaQuiet", 0);
    d->IsaExclude = MtRegDword(key, L"IsaExclude", 0) & 0xFFFF;
    d->IsaPools = MtRegDword(key, L"IsaPools", 0) & (MSGIRQ_POOL_ISA | MSGIRQ_POOL_HIGH);
    if ((d->IsaPools & MSGIRQ_POOL_HIGH) && MtRegDword(key, L"BenchHigh", 0) != 1) {
        MtTrace("MB: settings: the second pool was asked for without BenchHigh 1: ISA IRQs only\n");
        d->IsaPools = MSGIRQ_POOL_ISA;
    }
    if (d->IsaPools & MSGIRQ_POOL_HIGH) {
        d->IsaHighFirst = MtRegDword(key, L"IsaHighFirst", 0);
        d->IsaHighLast = MtRegDword(key, L"IsaHighLast", 0);
        d->IsaHighBudget = MtRegDword(key, L"IsaHighBudget", 0);
        if (d->IsaHighBudget == 0 || d->IsaHighBudget > 16) {
            d->IsaHighBudget = 16;
        }
    }
    d->BenchStripAll = MtRegDword(key, L"BenchStripAll", 0) ? 1 : 0;
    last = MtRegDword(key, L"LastIrq", 0);
    if (MtRegDword(key, L"UseLastIrq", 0) == 1 && (d->IsaPools & MSGIRQ_POOL_HIGH) == 0 && last >= 1 &&
        last <= 15) {
        d->IsaOrder[0] = (UCHAR)last;
        d->IsaOrderCount = 1;
    }
    ZwClose(key);
}
#else
static VOID MtReadSettings(MT_DEV *d)
{
    HANDLE key;

    if (!NT_SUCCESS(IoOpenDeviceRegistryKey(d->Pdo, PLUGPLAY_REGKEY_DRIVER, KEY_READ, &key))) {
        return;
    }
    d->Isa = MtRegDword(key, L"Isa", 0);
    d->PmLeg = MtRegDword(key, L"PmLeg", 0);
#if MT_ISA
    d->IsaAuto = MtRegDword(key, L"IsaAuto", 0);
    d->IsaOrderCount = MtRegBinary(key, L"IsaOrder", d->IsaOrder, MSGIRQ_ISA_MAX_CANDIDATES);
#endif
    d->IsaQuiet = MtRegDword(key, L"IsaQuiet", 0);
    d->IsaQuarantine = MtRegDword(key, L"IsaQuarantine", 0);
    d->IsaOverride = MtRegDword(key, L"IsaOverride", 0);
    d->IsaShare = MtRegDword(key, L"IsaShare", 0);
    d->IsaBrake = MtRegDword(key, L"IsaBrake", 0);
    d->IsaExclude = MtRegDword(key, L"IsaExclude", 0);
    d->IsaMaxMembers = MtRegDword(key, L"IsaMaxMembers", 0);
    d->IsaJoinFirst = MtRegDword(key, L"IsaJoinFirst", 0);
    d->IsaPools = MtRegDword(key, L"IsaPools", 0);
    d->IsaHighFirst = MtRegDword(key, L"IsaHighFirst", 0);
    d->IsaHighLast = MtRegDword(key, L"IsaHighLast", 0);
    d->IsaHighIoApics = MtRegDword(key, L"IsaHighIoApics", 0);
#if MT_ISA
    d->IsaHighExcludeBytes = MtRegBinary(key, L"IsaHighExclude", d->IsaHighExclude,
                                         sizeof(d->IsaHighExclude));
#else
    /* No claim in the legacy build: whatever the key says, no leg of it. */
    d->Isa = 0;
#endif
    d->IsaV1 = MtRegDword(key, L"IsaV1", 0);
    d->ExpectIrq = MtRegDword(key, L"ExpectIrq", 0);
    d->ExpectPools = MtRegDword(key, L"ExpectPools", 0);
    d->ExpectEnd = MtRegDword(key, L"ExpectEnd", 0);
    d->IsaHighBudget = MtRegDword(key, L"IsaHighBudget", 0);
    d->ExpectNew = MtRegDword(key, L"ExpectNew", 0xFFFFFFFFUL);
    d->ExpectSpent = MtRegDword(key, L"ExpectSpent", 0xFFFFFFFFUL);
    d->Exhaust = MtRegDword(key, L"Exhaust", 0);
    d->ExhaustWhen = MtRegDword(key, L"ExhaustWhen", 0);
    d->ExpectConnect = MtRegDword(key, L"ExpectConnect", 0);
    d->ExpectStray = MtRegDword(key, L"ExpectStray", 0);
    d->ExpectBrake = MtRegDword(key, L"ExpectBrake", 0);
    d->HostDrive = MtRegDword(key, L"HostDrive", 0);
    d->ExpectHighBytes = MtRegBinary(key, L"ExpectHigh", d->ExpectHigh, sizeof(d->ExpectHigh));
    d->DriveIrq = MtRegDword(key, L"DriveIrq", 0) & 0xF;
    d->DriveWhen = MtRegDword(key, L"DriveWhen", 0);
    d->Rebalance = MtRegDword(key, L"Rebalance", 0);
    d->LatePing = MtRegDword(key, L"LatePing", 0);
    d->SharedRace = MtRegDword(key, L"SharedRace", 0);
    d->SharedShrink = MtRegDword(key, L"SharedShrink", 0);
    d->ExpectPic = MtRegDword(key, L"ExpectPic", 0);
    d->ExpectClaim = MtRegDword(key, L"ExpectClaim", 0);
    d->SelfQuery = MtRegDword(key, L"SelfQuery", 0);
    d->SharedLate = MtRegDword(key, L"SharedLate", 0);
    d->ExpectFull = MtRegDword(key, L"ExpectFull", 0);
    d->ExpectMembers = MtRegDword(key, L"ExpectMembers", 0);
    d->FailStop = MtRegDword(key, L"FailStop", 0);
    d->HeldLeg = MtRegDword(key, L"HeldLeg", 0);
    d->RollLeg = MtRegDword(key, L"RollLeg", 0);
    d->EoiLeg = MtRegDword(key, L"EoiLeg", 0);
    d->IdtLeg = MtRegDword(key, L"IdtLeg", 0);
    d->GoneLeg = MtRegDword(key, L"GoneLeg", 0);
    d->GoneLate = MtRegDword(key, L"GoneLate", 0);
    d->RemoveQuarantine = MtRegDword(key, L"RemoveQuarantine", 0);
    d->KeepByDevice = MtRegDword(key, L"KeepByDevice", 0);
    d->Race = MtRegDword(key, L"Race", 0);
    d->EnumDump = MtRegDword(key, L"EnumDump", 0);
    d->RacePeriod = MtRegDword(key, L"RacePeriod", 2000);
    d->RaceStep = MtRegDword(key, L"RaceStep", 0);
    d->RaceHold = MtRegDword(key, L"RaceHold", 200);
    if (d->RaceHold > 5000) {
        d->RaceHold = 5000;
    }
    if (d->RaceStep > 1000) {
        d->RaceStep = 1000;
    }
    if (d->LatePing > 400) {
        d->LatePing = 400;
    }
    ZwClose(key);
    MtTrace("MT: settings isa %lu order %lu override %lu share %lu quiet %lu brake %lu quarantine %lu "
            "drive %lu/%lu rebalance %lu late %lu race %lu shrink %lu pic %lu/%lu query %lu/%lu late %lu full %lu members %lu\n", d->Isa,
            d->IsaOrderCount, d->IsaOverride, d->IsaShare, d->IsaQuiet, d->IsaBrake, d->IsaQuarantine,
            d->DriveIrq, d->DriveWhen, d->Rebalance, d->LatePing, d->SharedRace, d->SharedShrink,
            d->ExpectPic, d->ExpectClaim, d->SelfQuery, d->FailStop, d->SharedLate, d->ExpectFull,
            d->ExpectMembers);
}
#endif

static NTSTATUS MtAddDevice(PDRIVER_OBJECT Driver, PDEVICE_OBJECT Pdo)
{
    PDEVICE_OBJECT fdo;
    MT_DEV *d;
    NTSTATUS status;

#if defined(MSI4NT_X86) && !defined(MSGTEST_LEGACY)
    if (!MtServicesReady)
        return STATUS_NOT_SUPPORTED;
#endif
    status = IoCreateDevice(Driver, sizeof(MT_DEV), NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &fdo);
    if (!NT_SUCCESS(status)) {
        return status;
    }
    d = (MT_DEV *)fdo->DeviceExtension;
    RtlZeroMemory(d, sizeof(*d));
    d->Fdo = fdo;
    d->Pdo = Pdo;
    MtReadSettings(d);
    KeInitializeDpc(&d->Dpc, MtDpc, d);
    KeInitializeEvent(&d->Event, NotificationEvent, FALSE);
    KeInitializeTimer(&d->DriveTimer);
    KeInitializeDpc(&d->DriveDpc, MtDriveDpc, d);
    KeInitializeEvent(&d->LateStop, NotificationEvent, FALSE);
    KeInitializeEvent(&d->LateDone, NotificationEvent, TRUE);
    KeInitializeEvent(&d->RaceStop, NotificationEvent, FALSE);
    d->ResumeItem = IoAllocateWorkItem(fdo);
    if (d->ResumeItem == NULL) {
        IoDeleteDevice(fdo);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    d->Lower = IoAttachDeviceToDeviceStack(fdo, Pdo);
    if (d->Lower == NULL) {
        IoFreeWorkItem(d->ResumeItem);
        IoDeleteDevice(fdo);
        return STATUS_NO_SUCH_DEVICE;
    }
    fdo->Flags |= DO_POWER_PAGABLE;
    fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    InterlockedIncrement((PLONG)&MtFdos);
    return STATUS_SUCCESS;
}

/* The copy's start: DriverEntry's, and the unload's second one. */
static ULONG MtInitialize(PDRIVER_OBJECT Driver)
{
#if defined(MSGTEST_HOSTED)
    MSGIRQ_HOST host;

#if defined(MSI4NT_X86)
    MtFindLookup();
#endif
    RtlZeroMemory(&host, sizeof(host));
    host.Size = sizeof(host);
    host.Resolve = MtResolve;
    host.Allocate = MtAllocate;
    host.Free = MtFree;
    return MsgIrqInitializeForDriver(&host, Driver);
#else
    return MsgIrqInitializeForDriver(NULL, Driver);
#endif
}

typedef BOOLEAN (NTAPI *MT_ADDRESS_VALID)(PVOID Address);

/* The upper half of an address, for the log (0 on x86). */
static ULONG MtHigh(PVOID p)
{
#if defined(_WIN64)
    return (ULONG)((ULONG_PTR)p >> 32);
#else
    UNREFERENCED_PARAMETER(p);
    return 0;
#endif
}

/* The unload ends the copy (design record 01, section 10), which on an
 * APIC-mode HAL unmaps the local APIC page. As the test of it, the copy
 * is then started again and ended again: the second start must find the
 * mode the first one found, each end must leave MSGIRQ_MODE_NONE, and an
 * end of an ended copy must succeed. The mapping is looked at where the
 * library keeps it (this file compiles the implementation in): mapped
 * and answering before the first end on the fake-IRQ path, forgotten
 * and no longer a valid address after it, mapped again by the second
 * start; in every other mode there is none at any point. This routine is
 * not reached when a test made the library keep something (DriverUnload
 * is NULL then). */
static VOID MtUnload(PDRIVER_OBJECT Driver)
{
    UNICODE_STRING name;
    MT_ADDRESS_VALID valid;
    ULONG mode;
    ULONG st[4];
    PVOID va[2];
    BOOLEAN was = FALSE;
    BOOLEAN is = FALSE;
    BOOLEAN ok;
    BOOLEAN map;

    MtHistory(NULL, "unload");
    RtlInitUnicodeString(&name, L"MmIsAddressValid");
    valid = (MT_ADDRESS_VALID)MtSystemRoutine(&name);
    mode = MsgIrqGetMode();
    va[0] = MsgIrqpG.ApicVa;
    if (valid != NULL && va[0] != NULL) {
        was = valid(va[0]);
    }
    st[0] = MsgIrqUninitialize();
    ok = (BOOLEAN)(st[0] == MSGIRQ_STATUS_OK && MsgIrqGetMode() == MSGIRQ_MODE_NONE);
    map = (BOOLEAN)(MsgIrqpG.ApicVa == NULL);
    if (valid != NULL && va[0] != NULL) {
        is = valid(va[0]);
    }
    st[1] = MtInitialize(Driver);
    ok = (BOOLEAN)(ok && st[1] == MSGIRQ_STATUS_OK && MsgIrqGetMode() == mode);
    va[1] = MsgIrqpG.ApicVa;
    st[2] = MsgIrqUninitialize();
    ok = (BOOLEAN)(ok && st[2] == MSGIRQ_STATUS_OK && MsgIrqGetMode() == MSGIRQ_MODE_NONE);
    map = (BOOLEAN)(map && MsgIrqpG.ApicVa == NULL);
    st[3] = MsgIrqUninitialize();
    ok = (BOOLEAN)(ok && st[3] == MSGIRQ_STATUS_OK && MsgIrqGetMode() == MSGIRQ_MODE_NONE);
    MtResult(NULL, "uninit-init-uninit", ok,
             st[0] | (st[1] << 8) | (st[2] << 16) | (st[3] << 24) | (mode << 4));
    if (mode == MSGIRQ_MODE_FAKE_IRQ) {
        map = (BOOLEAN)(map && va[0] != NULL && va[1] != NULL && valid != NULL && was && !is);
    } else {
        map = (BOOLEAN)(map && va[0] == NULL && va[1] == NULL);
    }
    MtTrace("MT: uninit mapping %08lx:%08lx valid %lu, after the end valid %lu; mapped again at %08lx:%08lx\n",
            MtHigh(va[0]), (ULONG)(ULONG_PTR)va[0], (ULONG)was, (ULONG)is, MtHigh(va[1]),
            (ULONG)(ULONG_PTR)va[1]);
    MtResult(NULL, "uninit-mapping-released", map, mode);
    MtHistory(NULL, "uninit");                  /* the ring is read after the copy's end too */
}

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path)
{
    ULONG st;
    ULONG i;

    st = MtInitialize(Driver);
#if defined(MSI4NT_X86) && !defined(MSGTEST_LEGACY)
    MtServicesReady = MtServices();
#if defined(MSGTEST_BENCH)
    if (!MtServicesReady) {
        (VOID)MsgIrqUninitialize();
        return STATUS_NOT_SUPPORTED;
    }
#endif
#endif
    /* The path the upper pool's claims pass (record 05, section 2.9): a
     * copy, since the system's string does not outlive DriverEntry. */
    MtRegPath.Buffer = MtRegPathText;
    MtRegPath.MaximumLength = sizeof(MtRegPathText);
    MtRegPath.Length = 0;
    if (Path != NULL && Path->Length <= sizeof(MtRegPathText)) {
        RtlCopyMemory(MtRegPathText, Path->Buffer, Path->Length);
        MtRegPath.Length = Path->Length;
    }
    KeInitializeEvent(&MtDevsLock, SynchronizationEvent, TRUE);
    KeInitializeEvent(&MtSharedLock, SynchronizationEvent, TRUE);
#if defined(MSGTEST_BENCH)
    KeInitializeEvent(&MtLogLock, SynchronizationEvent, TRUE);
    {
        LARGE_INTEGER t;

        KeQueryTickCount(&t);
        MtTrace("\nMB: ===== msgbench.sys loaded (msi4nt %lu, %s build), %lu s after boot; the bench build: no "
                "port writes and no debug console, the device's registers are never touched, MSI only, no "
                "interrupt is raised\n", MSI4NT_VERSION,
#if defined(MSI4NT_AMD64)
                "amd64",
#else
                "x86",
#endif
                (ULONG)((t.QuadPart * KeQueryTimeIncrement()) / 10000000));
    }
#endif
    MtTrace("MT: init %lu mode %lu\n", st, MsgIrqGetMode());
    KeInitializeEvent(&MtHistLock, SynchronizationEvent, TRUE);
    MtHistory(NULL, "init");
    MtFlush();
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) {
        Driver->MajorFunction[i] = MtPass;
    }
    Driver->MajorFunction[IRP_MJ_PNP] = MtPnp;
    Driver->MajorFunction[IRP_MJ_POWER] = MtPower;
    Driver->DriverExtension->AddDevice = MtAddDevice;
    Driver->DriverUnload = MtUnload;
    return STATUS_SUCCESS;
}
