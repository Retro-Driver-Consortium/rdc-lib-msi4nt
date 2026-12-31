/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * test_calls.c - host tests of whole public calls. The library is compiled
 * as in a driver, with the Windows 2000 DDK, but into a program: the few
 * kernel routines these calls reach are written below, the local APIC is a
 * page of memory, and device memory is what MmMapIoSpace below hands out.
 *
 * 1. MsgIrqReArm maps the MSI-X table again after the function's BAR moved,
 *    and never writes through the old mapping (1.1.1 did).
 * 2. MsgIrqConnect reads no field of a structure of another Version (1.1.1
 *    did, in every build that keeps the history or publishes its state).
 * 3. MsgIrqReArm of an MSI-X function whose table lies above 4 GB maps it
 *    only where the processor runs with PAE (1.1.1 mapped it always), and
 *    gives it back untouched when this kernel's page tables cannot hold
 *    the address (the kernel below keeps Frame bits of it).
 * 4. On a PIC-mode HAL (the classic build) MsgIrqReArm does not answer OK
 *    while the local APIC is off (1.1.1 did), and enables it again in a
 *    build with MSI4NT_PIC_ENABLE.
 *
 * 5. An ISA claim on NT 3.1 to 4.0 does not ask for a line that the resource
 *    map lists as another driver's (1.1.1 did, and Windows wrote an error to
 *    the System log), and asks after all when nothing else is left.
 *
 * Some of the library's instructions are not a program's to run: cli, sti
 * and the read of CR4. Each stops the program with an exception, and Trap
 * below does what the processor would have done.
 *
 * calls.cmd compiles this file three times for x86: as it is, with
 * MSI4NT_CLASSIC_NT, and with MSI4NT_PIC_ENABLE as well; once for x64; and
 * once more for x86 with TEST_LAYER, the default WDM build with its own
 * thread, for TestLayer alone: what MsgIrqInitialize asks a WDM layer for on
 * each system.
 *
 * Built and run by test/host/calls.cmd (needs the Windows 2000 DDK; WDK
 * 7.1 for the x64 build).
 */
#include <excpt.h>
#include <ntdef.h>
#undef DECLSPEC_IMPORT
#define DECLSPEC_IMPORT                 /* the kernel's routines are the ones below */
#include <ntddk.h>
#undef KeRaiseIrql                      /* imported by name even so */
#undef KeLowerIrql
#define KeRaiseIrql(n, o) ((void)(*(o) = PASSIVE_LEVEL))
#define KeLowerIrql(o) ((void)(o))
#if defined(_AMD64_)                    /* inline there: they read a register, or the kernel's own page */
#undef KeQueryInterruptTime
#undef KeQuerySystemTime
#define KeGetCurrentIrql() PASSIVE_LEVEL
#define KeQueryInterruptTime() 0
#define KeQuerySystemTime(t) ((void)((t)->QuadPart = 0))
typedef SIZE_T LENGTH;
#define PROGRAM_COUNTER Rip
#else
typedef ULONG LENGTH;
#define PROGRAM_COUNTER Eip
#endif

#if !defined(MSI4NT_CLASSIC_NT) && !defined(TEST_LAYER)
#define MSI4NT_CALLER_AFFINITY          /* the processor-bound reads on this thread */
#endif
#define MSI4NT_IMPLEMENTATION
#define __declspec(x)                   /* the names it declares itself, too */
#include "msi4nt.h"
#undef __declspec

int __cdecl printf(const char *, ...);
#if !defined(NO_TAKEN_LOOK)                 /* defined to run these tests on a header before it */
#define TAKEN_LOOK
#endif
__declspec(dllimport) PVOID __stdcall VirtualAlloc(PVOID, ULONG_PTR, ULONG, ULONG);

static int Checks, Failures;
#define CHECK(c) do { Checks++; if (!(c)) { Failures++; printf("FAIL %d: %s\n", __LINE__, #c); } } while (0)

/* ---- The kernel ---- */
#if defined(MSI4NT_CLASSIC_NT)
VOID NTAPI KeRaiseIrql(KIRQL N, PKIRQL O) { UNREFERENCED_PARAMETER(N); *O = PASSIVE_LEVEL; }
VOID NTAPI KeLowerIrql(KIRQL O) { UNREFERENCED_PARAMETER(O); }
struct _KTHREAD * NTAPI KeGetCurrentThread(VOID) { return NULL; }     /* the caller: not the library's */
static CCHAR One = 1;
PCCHAR KeNumberProcessors = &One;
#endif
#if !defined(_AMD64_)
KIRQL KeGetCurrentIrql(VOID) { return PASSIVE_LEVEL; }
#endif
VOID KeInitializeEvent(PRKEVENT E, EVENT_TYPE T, BOOLEAN S) { E->Header.Type = (UCHAR)T; E->Header.SignalState = S; }
LONG KeSetEvent(PRKEVENT E, KPRIORITY I, BOOLEAN W)
{
    UNREFERENCED_PARAMETER(I);
    UNREFERENCED_PARAMETER(W);
    E->Header.SignalState = 1;
    return 0;
}
NTSTATUS KeWaitForSingleObject(PVOID O, KWAIT_REASON R, KPROCESSOR_MODE M, BOOLEAN A, PLARGE_INTEGER T)
{
    UNREFERENCED_PARAMETER(R);
    UNREFERENCED_PARAMETER(M);
    UNREFERENCED_PARAMETER(A);
    UNREFERENCED_PARAMETER(T);
#if defined(MSI4NT_CLASSIC_NT)
    if (O == (PVOID)&MsgIrqpG.Done) {       /* the library's thread has answered */
        if (MsgIrqpG.Req.Op == MSGIRQP_BOUND_CONNECT) {
            MsgIrqpG.Kc.Status = IoConnectInterrupt(&MsgIrqpG.Kc.Object, MsgIrqpG.Kc.Routine, MsgIrqpG.Kc.Context,
                                                    NULL, MsgIrqpG.Kc.Vector, MsgIrqpG.Kc.Irql, MsgIrqpG.Kc.Sync,
                                                    MsgIrqpG.Kc.Mode, MsgIrqpG.Kc.Share, MsgIrqpG.Kc.Affinity, FALSE);
        } else if (MsgIrqpG.Req.Op == MSGIRQP_BOUND_DISCONNECT) {
            IoDisconnectInterrupt(MsgIrqpG.Kc.Object);
        } else {
            CHECK(MsgIrqpG.Req.Op == MSGIRQP_BOUND_ID && MsgIrqpG.Req.Cpu == 0);
        }
        MsgIrqpG.Req.Id = 2;
        MsgIrqpG.Req.Reached = TRUE;
        return STATUS_SUCCESS;
    }
#endif
    if (T != NULL && ((PRKEVENT)O)->Header.SignalState == 0) {
        return 0x102;                       /* STATUS_TIMEOUT */
    }
    CHECK(((PRKEVENT)O)->Header.SignalState != 0);
    ((PRKEVENT)O)->Header.SignalState = 0;
    return STATUS_SUCCESS;
}
#if !defined(_AMD64_)
ULONGLONG KeQueryInterruptTime(VOID) { return 0; }
VOID KeQuerySystemTime(PLARGE_INTEGER T) { T->LowPart = 0; T->HighPart = 0; }
#endif

/* The processor: what it does at the instructions a program may not run. */
static ULONG Cr4;
static LONG Trap(PEXCEPTION_POINTERS E)
{
    PUCHAR p = (PUCHAR)E->ContextRecord->PROGRAM_COUNTER;

    if (E->ExceptionRecord->ExceptionCode == STATUS_PRIVILEGED_INSTRUCTION) {
        if (p[0] == 0xFA || p[0] == 0xFB) {                     /* cli, sti */
            E->ContextRecord->PROGRAM_COUNTER++;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
#if !defined(_AMD64_)
        if (p[0] == 0x0F && p[1] == 0x32) {                     /* rdmsr: the local APIC is off */
            E->ContextRecord->Eax = E->ContextRecord->Edx = 0;
            E->ContextRecord->Eip += 2;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
        if (p[0] == 0x0F && p[1] == 0x20 && p[2] == 0xE0) {     /* mov eax, cr4 */
            E->ContextRecord->Eax = Cr4;
            E->ContextRecord->Eip += 3;
            return EXCEPTION_CONTINUE_EXECUTION;
        }
#endif
    }
    printf("stopped at %02x %02x %02x\n", p[0], p[1], p[2]);
    return EXCEPTION_EXECUTE_HANDLER;
}

/* Device memory: two places of the same function's table. */
static ULONG Memory[2][32];
static ULONG Base[2] = { 0xFEB02000UL, 0xFEA02000UL };
static ULONG High;                      /* the upper half of the address both have */
static int Maps, Unmaps, MapFails, Asked;
static ULONG Frame = 0xFFFFFFFFUL;      /* the bits of the upper half a page table entry of this kernel holds */
static LONG LastHigh;                   /* added to the upper half of a mapping's last byte */
#if defined(MSGIRQP_PHYS_BITS_PAE)
static LONGLONG NTAPI PhysicalAt(PVOID Va)
{
    LARGE_INTEGER a;
    int i = (PUCHAR)Va >= (PUCHAR)Memory[1] && (PUCHAR)Va < (PUCHAR)(Memory[1] + 32);
    ULONG at = (ULONG)((PUCHAR)Va - (PUCHAR)Memory[i]);

    CHECK(at < sizeof(Memory[0]));
    a.LowPart = Base[i] + at;
    a.HighPart = (LONG)(High & Frame) + ((at != 0) ? LastHigh : 0);
    return a.QuadPart;
}
#endif
PVOID MmMapIoSpace(PHYSICAL_ADDRESS A, LENGTH Bytes, MEMORY_CACHING_TYPE C)
{
    int i;

    UNREFERENCED_PARAMETER(C);
    Asked++;
    CHECK(A.HighPart == (LONG)High && Bytes == 8 * 16);
    CHECK(High == 0 || (Cr4 & 0x20) != 0);
    for (i = 0; i < 2 && !MapFails; i++) {
        if (A.LowPart == Base[i]) {
            Maps++;
            return Memory[i];
        }
    }
    return NULL;
}
VOID MmUnmapIoSpace(PVOID A, LENGTH Bytes)
{
    CHECK((A == Memory[0] || A == Memory[1]) && Bytes == 8 * 16);
    Unmaps++;
}

/* ---- The function ---- */
static UCHAR Cfg[256];
static ULONG NTAPI CfgRead(PVOID C, ULONG Off, PVOID B, ULONG L)
{
    ULONG i;

    UNREFERENCED_PARAMETER(C);
    CHECK(Off + L <= 256);
    for (i = 0; i < L; i++) {
        ((PUCHAR)B)[i] = Cfg[Off + i];
    }
    return L;
}
static ULONG NTAPI CfgWrite(PVOID C, ULONG Off, PVOID B, ULONG L)
{
    ULONG i;

    UNREFERENCED_PARAMETER(C);
    CHECK(Off + L <= 256);
    for (i = 0; i < L; i++) {
        Cfg[Off + i] = ((PUCHAR)B)[i];
    }
    return L;
}
static VOID Put32(ULONG Off, ULONG V) { *(ULONG *)&Cfg[Off] = V; }

static VOID NTAPI AffinityStub(KAFFINITY A) { UNREFERENCED_PARAMETER(A); }
static VOID NTAPI RevertStub(VOID) { }
static ULONG Apic[0x400];

static MSGIRQP_CONN Conn;
static MSGIRQP_TRAMP Tramp;
static MSGIRQ_MESSAGE_INFO Info;

static VOID Connected(VOID)
{
    int i;

    for (i = 0; i < 256; i++) {
        Cfg[i] = 0;
    }
    for (i = 0; i < 32; i++) {
        Memory[0][i] = Memory[1][i] = 0xA5A5A5A4UL;
    }
    Put32(0x00, 0x11E81234UL);
    Put32(0x04, 0x00100006UL);
    Put32(0x10, 0xFEB00000UL);
    Cfg[0x34] = 0x70;
    Put32(0x70, 0x00070011UL);          /* MSI-X, 8 entries */
    Put32(0x74, 0x2000);
    Maps = Unmaps = MapFails = 0;
    High = Cr4 = 0;
    Apic[0x30 / 4] = 0x00050014UL;
    Apic[0xF0 / 4] = 0x1FF;
    Conn.Magic = MSGIRQP_MAGIC;
    Conn.Info = &Info;
    Conn.Path = MSGIRQP_PATH_FAKE;
    Conn.Tramp = &Tramp;
    Conn.Route.Bus = 3;
    Conn.Route.Dev = 4;
    Conn.Route.Func = 0;
    Conn.Route.Access.Read = CfgRead;
    Conn.Route.Access.Write = CfgWrite;
    Conn.Vector = 0x61;
    Conn.Target.Type = MSGIRQ_MESSAGE_MSIX;
    Conn.Target.Cap = 0x70;
    Conn.Target.Control = 7;
    Conn.Target.IntdCapable = TRUE;
    Conn.Target.Table = NULL;
    Conn.TableVa = NULL;
    Conn.Next = NULL;
    MsgIrqpG.List = &Conn;
#if MSI4NT_VERSION_NUM >= 10102
    Conn.Target.Id = 0x11E81234UL;
#endif
    {
        MSGIRQP_IO io;

        MsgIrqpIoFor(&Conn.Route, &io);
        CHECK(MsgIrqpMapTable(&io, &Conn, 0x70, 7) == MSGIRQ_STATUS_OK);
    }
    CHECK(Conn.TableVa == (PVOID)Memory[0] && Maps == 1);
}

static BOOLEAN Untouched(int Which)
{
    int i;

    for (i = 0; i < 32; i++) {
        if (Memory[Which][i] != 0xA5A5A5A4UL) {
            return FALSE;
        }
    }
    return TRUE;
}

static VOID TestMoved(VOID)
{
    /* where it was: the same mapping */
    Connected();
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_OK);
    CHECK(Maps == 1 && Unmaps == 0 && Memory[0][2] == 0x61 && (Memory[0][3] & 1) == 0 && Untouched(1));
    /* moved: mapped again, the message in the new place, the old one left alone */
    Connected();
    Put32(0x10, 0xFEA00000UL);
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_OK);
    CHECK(Untouched(0) && Maps == 2 && Unmaps == 1 && Conn.TableVa == (PVOID)Memory[1]);
    CHECK(Memory[1][2] == 0x61 && (Memory[1][3] & 1) == 0 && (Cfg[0x73] & 0x80) != 0);
    /* and once more: nothing further is mapped */
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_OK && Maps == 2 && Unmaps == 1);
    /* moved, and cannot be mapped: refused, nothing written, the old mapping kept */
    Connected();
    Put32(0x10, 0xFEA00000UL);
    MapFails = 1;
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_CONFIG_ACCESS);
    CHECK(Untouched(0) && Untouched(1) && Unmaps == 0 && Conn.TableVa == (PVOID)Memory[0]);
    CHECK(Cfg[0x73] == 0 && Cfg[0x05] == 0);
    /* asleep still: refused before the table is looked for */
    Connected();
    Cfg[0x04] = 0;
    Put32(0x10, 0xFEA00000UL);
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_CONFIG_ACCESS && Maps == 1 && Untouched(0) && Untouched(1));
    MsgIrqpG.List = NULL;
}

/* The table's 64-bit BAR has gone above 4 GB. */
static VOID TestHigh(VOID)
{
#if !defined(_AMD64_)
    /* no PAE: MmMapIoSpace would drop the upper half and map other memory */
    Connected();
    Put32(0x10, 0xFEA00004UL);
    Put32(0x14, 1);
    High = 1;
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_CONFIG_ACCESS);
    CHECK(Maps == 1 && Unmaps == 0 && Untouched(0) && Untouched(1) && Cfg[0x73] == 0);
#endif
    /* PAE; x64 always has page tables of that form */
    Connected();
    Put32(0x10, 0xFEA00004UL);
    Put32(0x14, 1);
    High = 1;
    Cr4 = 0x20;
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_OK && Maps == 2 && Untouched(0) && Memory[1][2] == 0x61);
    /* (These need a test PC with 39 address bits or more, as made since 2011.)
     * PAE, but the page tables hold 38 bits: 60FEA02000h would become
     * 20FEA02000h. The mapping is given back, nothing is read or written. */
    Connected();
    Put32(0x10, 0xFEA00004UL);
    Put32(0x14, 0x60);
    High = 0x60;
    Cr4 = 0x20;
    Frame = 0x3F;
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_CONFIG_ACCESS);
    CHECK(Maps == 2 && Unmaps == 1 && Untouched(0) && Untouched(1) && Cfg[0x73] == 0);
    CHECK(Conn.TableVa == (PVOID)Memory[0]);
    /* the first byte is held and the last is not */
    Connected();
    Put32(0x10, 0xFEA00004UL);
    Put32(0x14, 0x20);
    High = 0x20;
    Cr4 = 0x20;
    LastHigh = -1;
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_CONFIG_ACCESS);
    CHECK(Maps == 2 && Unmaps == 1 && Untouched(0) && Untouched(1));
    LastHigh = 0;
    /* an address they hold */
    Connected();
    Put32(0x10, 0xFEA00004UL);
    Put32(0x14, 0x0C);
    High = 0x0C;
    Cr4 = 0x20;
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_OK && Maps == 2 && Unmaps == 1 && Memory[1][2] == 0x61);
    Frame = 0xFFFFFFFFUL;
    /* no processor has 64 address bits: not even asked for */
    Connected();
    Put32(0x10, 0xFEA00004UL);
    Put32(0x14, 0x80000000UL);
    High = 0x80000000UL;
    Cr4 = 0x20;
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_CONFIG_ACCESS && Maps == 1 && Unmaps == 0);
    MsgIrqpG.List = NULL;
#if defined(MSGIRQP_PHYS_BITS_PAE)
    /* a kernel without the routine to ask */
    Connected();
    Put32(0x10, 0xFEA00004UL);
    Put32(0x14, 1);
    High = 1;
    Cr4 = 0x20;
    MsgIrqpG.PhysicalAt = NULL;
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_CONFIG_ACCESS && Maps == 2 && Unmaps == 1 && Untouched(1));
    MsgIrqpG.PhysicalAt = PhysicalAt;
    MsgIrqpG.List = NULL;
#endif
}

#if defined(MSI4NT_CLASSIC_NT)
static VOID TestPicOff(VOID)
{
    Connected();
    Tramp.Pic = TRUE;
    Apic[0x320 / 4] = Apic[0x370 / 4] = Apic[0x340 / 4] = Apic[0x330 / 4] = 0x10000UL;
    Apic[0x350 / 4] = 0x700;
    Apic[0x360 / 4] = 0x400;
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_OK);
    CHECK((Cfg[0x73] & 0x80) != 0 && Memory[0][2] == 0x61 && Apic[0xF0 / 4] == 0x1FF);
    /* the firmware left the local APIC off */
    Apic[0xF0 / 4] = 0xFF;
    Apic[0x350 / 4] = Apic[0x360 / 4] = 0x10000UL;
#if defined(MSI4NT_PIC_ENABLE)
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_OK && (Cfg[0x73] & 0x80) != 0);
    CHECK(Apic[0xF0 / 4] == 0x1FF && Apic[0x350 / 4] == 0x700 && Apic[0x360 / 4] == 0x400);
#else
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_HAL_UNSUPPORTED && (Cfg[0x73] & 0x80) == 0);
    CHECK(Apic[0xF0 / 4] == 0xFF);
#endif
    /* on, but with a task priority that holds the vector back, or a line
     * of its own open: connect takes neither, and no more does a re-arm */
    Apic[0xF0 / 4] = 0x1FF;
    Apic[0x320 / 4] = Apic[0x370 / 4] = Apic[0x340 / 4] = Apic[0x330 / 4] = 0x10000UL;
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_OK && (Cfg[0x73] & 0x80) != 0);
    Apic[0x80 / 4] = 0x60;
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_HAL_UNSUPPORTED && (Cfg[0x73] & 0x80) == 0);
    Apic[0x80 / 4] = 0;
    Apic[0x320 / 4] = 0x000000EFUL;
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_HAL_UNSUPPORTED && (Cfg[0x73] & 0x80) == 0);
    Apic[0x320 / 4] = 0x10000UL;
    /* a message of its own that is pending is no reason */
    Apic[(0x200 + (0x61 >> 5) * 0x10) / 4] = 1UL << (0x61 & 31);
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_OK && (Cfg[0x73] & 0x80) != 0);
    Apic[(0x200 + (0x61 >> 5) * 0x10) / 4] = 0;
    /* or it does not answer at all */
    Apic[0xF0 / 4] = Apic[0x30 / 4] = 0xFFFFFFFFUL;
    CHECK(MsgIrqReArm(&Info) == MSGIRQ_STATUS_HAL_UNSUPPORTED && (Cfg[0x73] & 0x80) == 0);
    Tramp.Pic = FALSE;
    MsgIrqpG.List = NULL;
}
#endif

/* A table whose offset carries over the 4 GB boundary. */
static VOID TestCarry(VOID)
{
    MSGIRQP_IO io;

    Connected();
    MsgIrqpIoFor(&Conn.Route, &io);
    Conn.TableVa = NULL;
    Put32(0x10, 0xF0000004UL);
    Put32(0x14, 0);
    Put32(0x74, 0x20000000UL);
    High = 1;
    Cr4 = 0x20;
    Base[1] = 0x10000000UL;
    CHECK(MsgIrqpMapTable(&io, &Conn, 0x70, 7) == MSGIRQ_STATUS_OK && Conn.TableVa == (PVOID)Memory[1]);
    Base[1] = 0xFEA02000UL;
    MsgIrqpG.List = NULL;
}

/* The ACPI tables of an ISA claim: read above 4 GB with PAE only. */
static VOID TestAcpiHigh(VOID)
{
    High = 1;
    Cr4 = 0;
    MapFails = 1;                           /* nothing is there to map: only what is asked for counts */
    Asked = 0;
#if !defined(_AMD64_)
    CHECK(MsgIrqpMapPhys(((ULONGLONG)1 << 32) + 0x1000, 8 * 16) == NULL && Asked == 0);
#endif
    Cr4 = 0x20;
    CHECK(MsgIrqpMapPhys(((ULONGLONG)1 << 32) + 0x1000, 8 * 16) == NULL && Asked == 1);
    /* a table this kernel cannot map: given back, not read */
    MapFails = 0;
    High = 0x40;
    Frame = 0x3F;
    Maps = Unmaps = 0;
    CHECK(MsgIrqpMapPhys(((ULONGLONG)0x40 << 32) + Base[1], 8 * 16) == NULL && Maps == 1 && Unmaps == 1);
    High = 0x20;
    CHECK(MsgIrqpMapPhys(((ULONGLONG)0x20 << 32) + Base[1], 8 * 16) == (PUCHAR)Memory[1]);
    /* a range that ends past the last address: its end is not at 0 */
    High = 0xFFFFFFFFUL;
    Asked = 0;
    CHECK(MsgIrqpMapPhys(((ULONGLONG)High << 32) + 0xFFFFFFC0UL, 8 * 16) == NULL && Asked == 0);
    Frame = 0xFFFFFFFFUL;
    High = Cr4 = 0;
}

#if !defined(_AMD64_)
/* ---- An ISA claim on a system before Windows 2000 ---- */

/* The registry's resource map: classes, their drivers, their values. */
typedef struct { const WCHAR *Name; ULONG Type; const VOID *Data; ULONG Bytes; NTSTATUS Fails; ULONG Claims; } VAL;
typedef struct { const WCHAR *Name; VAL Val[3]; } DRV;
static DRV Map[2][3];
static const WCHAR * const Classes[2] = { L"Hardware Abstraction Layer", L"OtherDrivers" };
static int Opens, Closes, Live, MapMissing, AllocFails;
static ULONG Chars(const WCHAR *S) { ULONG n = 0; while (S[n] != 0) { n++; } return n; }
static BOOLEAN Same(const WCHAR *A, ULONG N, const WCHAR *B)
{
    ULONG i;

    for (i = 0; i < N; i++) {
        if (B[i] == 0 || A[i] != B[i]) {
            return FALSE;
        }
    }
    return (BOOLEAN)(B[N] == 0);
}
static NTSTATUS NTAPI OpenStub(PHANDLE K, ACCESS_MASK A, POBJECT_ATTRIBUTES O)
{
    ULONG p = (ULONG)O->RootDirectory;
    ULONG i;
    ULONG n = O->ObjectName->Length / 2;

    UNREFERENCED_PARAMETER(A);
    if (p == 0) {
        CHECK(Same(O->ObjectName->Buffer, n, L"\\Registry\\Machine\\HARDWARE\\RESOURCEMAP"));
        if (MapMissing) {
            return (NTSTATUS)0xC0000034L;
        }
        *K = (HANDLE)0x100;
        Opens++;
        return STATUS_SUCCESS;
    }
    for (i = 0; i < (p == 0x100 ? 2UL : 3UL); i++) {
        if (Same(O->ObjectName->Buffer, n, p == 0x100 ? Classes[i] : Map[p - 0x200][i].Name)) {
            *K = (HANDLE)(p == 0x100 ? 0x200 + i : 0x300 + (p - 0x200) * 16 + i);
            Opens++;
            return STATUS_SUCCESS;
        }
    }
    CHECK(FALSE);
    return STATUS_UNSUCCESSFUL;
}
static NTSTATUS NTAPI CloseStub(HANDLE K) { UNREFERENCED_PARAMETER(K); Closes++; return STATUS_SUCCESS; }
static NTSTATUS NTAPI EnumKeyStub(HANDLE K, ULONG I, ULONG C, PVOID B, ULONG L, PULONG R)
{
    ULONG p = (ULONG)K;
    PKEY_BASIC_INFORMATION b = (PKEY_BASIC_INFORMATION)B;
    const WCHAR *n;
    ULONG i;

    CHECK(C == KeyBasicInformation && L == MSGIRQP_REG_NAME_BYTES);
    if (I >= (p == 0x100 ? 2UL : 3UL) || (p != 0x100 && Map[p - 0x200][I].Name == NULL)) {
        return STATUS_NO_MORE_ENTRIES;
    }
    n = p == 0x100 ? Classes[I] : Map[p - 0x200][I].Name;
    b->NameLength = Chars(n) * 2;
    for (i = 0; i < b->NameLength / 2; i++) {
        b->Name[i] = n[i];
    }
    *R = b->NameLength;
    return STATUS_SUCCESS;
}
static NTSTATUS NTAPI EnumValueStub(HANDLE K, ULONG I, ULONG C, PVOID B, ULONG L, PULONG R)
{
    ULONG p = (ULONG)K - 0x300;
    PKEY_VALUE_FULL_INFORMATION b = (PKEY_VALUE_FULL_INFORMATION)B;
    const VAL *v;
    ULONG i;

    CHECK(C == KeyValueFullInformation && L == MSGIRQP_REG_VALUE_BYTES && p < 0x20);
    if (I >= 3 || Map[p >> 4][p & 15].Val[I].Name == NULL) {
        return STATUS_NO_MORE_ENTRIES;
    }
    v = &Map[p >> 4][p & 15].Val[I];
    b->Type = v->Type;
    b->NameLength = Chars(v->Name) * 2;
    b->DataOffset = (FIELD_OFFSET(KEY_VALUE_FULL_INFORMATION, Name) + b->NameLength + 7) & ~7UL;
    b->DataLength = v->Claims != 0 ? v->Claims : v->Bytes;
    for (i = 0; i < b->NameLength / 2; i++) {
        b->Name[i] = v->Name[i];
    }
    if (v->Fails != 0) {
        return v->Fails;
    }
    for (i = 0; i < v->Bytes; i++) {
        ((PUCHAR)b)[b->DataOffset + i] = ((const UCHAR *)v->Data)[i];
    }
    *R = b->DataOffset + v->Bytes;
    return STATUS_SUCCESS;
}
static PVOID NTAPI AllocStub(PVOID C, ULONG N)
{
    UNREFERENCED_PARAMETER(C);
    if (AllocFails != 0 && N == MSGIRQP_REG_VALUE_BYTES) {
        return NULL;
    }
    Live++;
    return VirtualAlloc(NULL, N, 0x3000, 0x04);
}
static VOID NTAPI FreeStub(PVOID C, PVOID P) { UNREFERENCED_PARAMETER(C); CHECK(P != NULL); Live--; }

/* The reporter: HeldBy lists the IRQs it gives to nobody; each one asked for
 * is an entry in the System log. */
static ULONG HeldBy, Reserved, Asks, Logged;
static NTSTATUS NTAPI ReportStub(PUNICODE_STRING C, PDRIVER_OBJECT D, PCM_RESOURCE_LIST DL, ULONG DS,
                                 PDEVICE_OBJECT O, PCM_RESOURCE_LIST L, ULONG S, BOOLEAN Over, PBOOLEAN Conflict)
{
    ULONG irq;

    UNREFERENCED_PARAMETER(D);
    CHECK(C == NULL && DL == NULL && DS == 0 && O != NULL && S == sizeof(*L) && !Over);
    if (L->Count == 0) {
        Reserved = 0;
        return STATUS_SUCCESS;
    }
    irq = L->List[0].PartialResourceList.PartialDescriptors[0].u.Interrupt.Level;
    Asks |= 1UL << irq;
    if (HeldBy & (1UL << irq)) {
        Logged++;
        *Conflict = TRUE;
        return STATUS_SUCCESS;
    }
    Reserved = 1UL << irq;
    return STATUS_SUCCESS;
}
static DEVICE_OBJECT Owner;
static int Owners;
static NTSTATUS NTAPI CreateStub(PDRIVER_OBJECT D, ULONG E, PUNICODE_STRING N, DEVICE_TYPE T, ULONG C, BOOLEAN X,
                                 PDEVICE_OBJECT *O)
{
    UNREFERENCED_PARAMETER(D); UNREFERENCED_PARAMETER(E); UNREFERENCED_PARAMETER(N);
    UNREFERENCED_PARAMETER(T); UNREFERENCED_PARAMETER(C); UNREFERENCED_PARAMETER(X);
    Owners++;
    *O = &Owner;
    return STATUS_SUCCESS;
}
static VOID NTAPI DeleteStub(PDEVICE_OBJECT O) { CHECK(O == &Owner); Owners--; }
static ULONG AffinityGiven = 1;
static ULONG NTAPI VectorStub(INTERFACE_TYPE T, ULONG B, ULONG L, ULONG V, PKIRQL Q, PKAFFINITY A)
{
    CHECK(T == Isa && B == 0 && L == V);
    *Q = 8;                                  /* as an APIC-mode HAL pairs them */
    *A = AffinityGiven;
    return 0x91 + L;
}
static PEPROCESS SystemStub = (PEPROCESS)&Owner;
static PEPROCESS NTAPI ProcessStub(VOID) { return SystemStub; }
static ULONG Busy;                          /* IRQs an interrupt object holds, reported or not */
NTSTATUS IoConnectInterrupt(PKINTERRUPT *O, PKSERVICE_ROUTINE R, PVOID C, PKSPIN_LOCK S, ULONG V, KIRQL Q, KIRQL Y,
                            KINTERRUPT_MODE M, BOOLEAN H, KAFFINITY A, BOOLEAN F)
{
    UNREFERENCED_PARAMETER(R); UNREFERENCED_PARAMETER(C); UNREFERENCED_PARAMETER(S); UNREFERENCED_PARAMETER(Q);
    UNREFERENCED_PARAMETER(Y); UNREFERENCED_PARAMETER(M); UNREFERENCED_PARAMETER(H); UNREFERENCED_PARAMETER(A);
    UNREFERENCED_PARAMETER(F);
    if (Busy & (1UL << (V - 0x91))) {
        return STATUS_INVALID_PARAMETER;
    }
    *O = (PKINTERRUPT)&Owner;
    return STATUS_SUCCESS;
}
VOID IoDisconnectInterrupt(PKINTERRUPT O) { CHECK(O == (PKINTERRUPT)&Owner); }

/* One translated list of Count interrupts from First on. */
typedef struct { CM_RESOURCE_LIST L; CM_PARTIAL_RESOURCE_DESCRIPTOR More[3]; } LISTED;
static ULONG List(LISTED *L, ULONG First, ULONG Count)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR d = L->L.List[0].PartialResourceList.PartialDescriptors;
    PUCHAR p = (PUCHAR)L;
    ULONG i;

    for (i = 0; i < sizeof(*L); i++) {
        p[i] = 0;
    }
    L->L.Count = 1;
    ((MSGIRQP_FULL_HEAD *)&L->L.List[0])->InterfaceType = Isa;
    L->L.List[0].PartialResourceList.Count = Count;
    for (i = 0; i < Count; i++) {
        d[i].Type = CmResourceTypeInterrupt;
        d[i].ShareDisposition = CmResourceShareShared;
        d[i].u.Interrupt.Level = 8;
        d[i].u.Interrupt.Vector = 0x91 + First + i;
        d[i].u.Interrupt.Affinity = 1;
    }
    return FIELD_OFFSET(CM_RESOURCE_LIST, List[0].PartialResourceList.PartialDescriptors) + Count * sizeof(*d);
}

static MSGIRQP_ISA_PICK Pick;
static ULONG Claim(ULONG *Irq)
{
    static DRIVER_OBJECT driver;
    static MSGIRQ_ISA_PARAMS options;
    static MSGIRQP_POOLS pools;
    static const UCHAR order[5] = { 10, 5, 7, 6, 3 };
    MSGIRQP_CLAIM_RUN run;
    PUCHAR p = (PUCHAR)&run;
    ULONG i;
    ULONG status;

    for (i = 0; i < sizeof(run); i++) {
        p[i] = 0;
    }
    p = (PUCHAR)&Pick;
    for (i = 0; i < sizeof(Pick); i++) {
        p[i] = 0;
    }
    Pick.Reason[10] = MSGIRQ_ISA_LEVEL;
    driver.DriverName.Buffer = L"\\Driver\\Mine";
    driver.DriverName.Length = (USHORT)(Chars(driver.DriverName.Buffer) * 2);
    options.DriverObject = &driver;
    pools.IsaCount = 5;
    for (i = 0; i < 5; i++) {
        pools.IsaOrder[i] = order[i];
    }
    run.Options = &options;
    run.Pools = &pools;
    run.Pick = &Pick;
    Asks = Logged = Reserved = 0;
    Opens = Closes = 0;
    status = MsgIrqpIsaStep(&run);
    CHECK(Opens == Closes);
    *Irq = 0;
    if (status == MSGIRQ_STATUS_OK) {
        *Irq = run.Claim->Irq;
        CHECK(Reserved == 1UL << *Irq && Live == 1 && Owners == 1);
        MsgIrqpFree(run.Claim);
        Owners = 0;
    } else {
        CHECK(Reserved == 0 && Live == 0 && Owners == 0);
    }
    return status;
}
#define B(n) (1UL << (n))

static VOID TestTaken(VOID)
{
    LISTED a, b;
    ULONG irq, n, i;
    UCHAR odd[300];

    MsgIrqpG.HaveHost = TRUE;
    MsgIrqpG.Host.Allocate = AllocStub;
    MsgIrqpG.Host.Free = FreeStub;
    MsgIrqpG.IsaReport = NULL;
    MsgIrqpG.IsaReportUsage = ReportStub;
    MsgIrqpG.IsaCreate = CreateStub;
    MsgIrqpG.IsaDelete = DeleteStub;
    MsgIrqpG.IsaVector = VectorStub;
    MsgIrqpG.IsaOpenKey = OpenStub;
    MsgIrqpG.IsaEnumKey = EnumKeyStub;
    MsgIrqpG.IsaClose = CloseStub;
    MsgIrqpG.IsaProcess = ProcessStub;
    MsgIrqpG.IsaSystemProcess = &SystemStub;
#if defined(TAKEN_LOOK)
    MsgIrqpG.IsaEnumValue = EnumValueStub;
#endif
    /* IRQ 5, 7 and 6 are taken and listed: only 3 is asked for */
    HeldBy = B(5) | B(6) | B(7);
    n = List(&a, 5, 3);
    Map[1][0].Name = L"Floppy";
    Map[1][0].Val[0].Name = L"\\Device\\Floppy0.Raw";
    Map[1][0].Val[0].Type = REG_RESOURCE_LIST;
    Map[1][0].Val[1].Name = L"\\Device\\Floppy0.Translated";
    Map[1][0].Val[1].Type = REG_RESOURCE_LIST;
    Map[1][0].Val[1].Data = &a;
    Map[1][0].Val[1].Bytes = n;
    CHECK(Claim(&irq) == MSGIRQ_STATUS_OK && irq == 3);
    CHECK(Logged == 0 && Asks == B(3));
    CHECK(Pick.Reason[5] == MSGIRQ_ISA_CONFLICT && Pick.Detail[6] == (ULONG)STATUS_CONFLICTING_ADDRESSES &&
          Pick.Reason[3] == MSGIRQ_ISA_CHOSEN && Pick.Reason[10] == MSGIRQ_ISA_LEVEL);
    /* again in the same boot: the same line */
    CHECK(Claim(&irq) == MSGIRQ_STATUS_OK && irq == 3 && Logged == 0);
    /* a second driver's list, the bare value name, letters in any case */
    a.L.List[0].PartialResourceList.Count = 1;              /* only 5 */
    n = List(&b, 6, 2);
    Map[0][0].Name = L"Other";
    Map[0][0].Val[0].Name = L".translated";
    Map[0][0].Val[0].Type = REG_RESOURCE_LIST;
    Map[0][0].Val[0].Data = &b;
    Map[0][0].Val[0].Bytes = n;
    CHECK(Claim(&irq) == MSGIRQ_STATUS_OK && irq == 3 && Logged == 0 && Asks == B(3));
    /* not listed, but taken since: the reporter judges, and logs */
    Map[0][0].Name = NULL;
    CHECK(Claim(&irq) == MSGIRQ_STATUS_OK && irq == 3 && Logged == 2 && Asks == (B(3) | B(6) | B(7)));
    /* listed, and an unlisted line that an interrupt object holds: not used */
    HeldBy = B(5);
    Busy = B(7);
    CHECK(Claim(&irq) == MSGIRQ_STATUS_OK && irq == 6 && Logged == 0 && Pick.Reason[7] == MSGIRQ_ISA_HELD);
    Busy = 0;

    /* everything listed and taken: each is asked for once, and the claim
     * ends as it did */
    HeldBy = B(3) | B(5) | B(6) | B(7);
    n = List(&a, 5, 3);
    Map[1][0].Val[1].Bytes = n;
    n = List(&b, 3, 1);
    Map[0][0].Name = L"Other";
    Map[0][0].Val[0].Bytes = n;
    CHECK(Claim(&irq) == MSGIRQ_STATUS_NO_VECTORS && Logged == 4 && Asks == HeldBy);
    CHECK(Pick.Reason[3] == MSGIRQ_ISA_CONFLICT && Pick.Detail[3] != 0);
    /* listed, but free in truth (an old list): not lost */
    HeldBy = B(3) | B(5) | B(7);
    CHECK(Claim(&irq) == MSGIRQ_STATUS_OK && irq == 6);
    CHECK(Pick.Reason[6] == MSGIRQ_ISA_CHOSEN && Pick.Reason[7] == MSGIRQ_ISA_CONFLICT);
    Map[0][0].Name = NULL;

    /* the line of a claim this copy holds for another device */
    {
        static MSGIRQP_ISA held;

        held.Irq = 5;
        Map[1][0].Val[1].Bytes = 0;
        HeldBy = B(5);
        MsgIrqpG.IsaList = &held;
        CHECK(Claim(&irq) == MSGIRQ_STATUS_OK && irq == 7 && Logged == 0 && Asks == B(7));
        CHECK(Pick.Reason[5] == MSGIRQ_ISA_CONFLICT);
        held.Irq = 40;                                      /* an input of the upper pool is none of these */
        HeldBy = 0;
        CHECK(Claim(&irq) == MSGIRQ_STATUS_OK && irq == 5);
        MsgIrqpG.IsaList = NULL;
        n = List(&a, 5, 3);
        Map[1][0].Val[1].Bytes = n;
    }

    /* what is no conflict, or not known to be one, is asked for as before */
    HeldBy = 0;
#define FIRST() (Claim(&irq) == MSGIRQ_STATUS_OK && irq == 5 && Asks == B(5))
    Map[1][0].Name = L"mine";                               /* this driver's own */
    CHECK(FIRST());
    Map[1][0].Name = L"NotMine";
    CHECK(Claim(&irq) == MSGIRQ_STATUS_OK && irq == 3 && Asks == B(3));
    a.L.List[0].PartialResourceList.PartialDescriptors[0].u.Interrupt.Affinity = 2;     /* another processor */
    CHECK(FIRST());
    AffinityGiven = 3;                                      /* now one of both */
    CHECK(Claim(&irq) == MSGIRQ_STATUS_OK && irq == 3);
    AffinityGiven = 1;
    n = List(&a, 5, 3);
    a.L.List[0].PartialResourceList.PartialDescriptors[0].u.Interrupt.Level = 5;        /* another IRQL */
    CHECK(FIRST());
    n = List(&a, 5, 3);
    ((MSGIRQP_FULL_HEAD *)&a.L.List[0])->InterfaceType = Internal;
    CHECK(FIRST());
    n = List(&a, 5, 3);
    a.L.List[0].PartialResourceList.PartialDescriptors[0].Type = CmResourceTypePort;
    CHECK(FIRST());
    n = List(&a, 5, 3);
    Map[1][0].Val[1].Type = 3;                              /* REG_BINARY */
    CHECK(FIRST());
    Map[1][0].Val[1].Type = REG_RESOURCE_LIST;
    Map[1][0].Val[1].Name = L"ranslated";
    CHECK(FIRST());
    Map[1][0].Val[1].Name = L"\\Device\\Floppy0.Translated";

    /* lists that are odd name nothing and are not read past their end */
    a.L.Count = 0;
    CHECK(FIRST());
    a.L.Count = 0xFFFFFFFFUL;
    CHECK(FIRST());
    a.L.Count = 1;
    a.L.List[0].PartialResourceList.Count = 0xFFFFFFFFUL;
    CHECK(FIRST());
    a.L.List[0].PartialResourceList.Count = 4;
    CHECK(FIRST());
    a.L.List[0].PartialResourceList.Count = 3;
    a.L.List[0].PartialResourceList.PartialDescriptors[1].Type = CmResourceTypeDeviceSpecific;
    a.More[0].u.DeviceSpecificData.DataSize = 0xFFFFFFF0UL;
    CHECK(FIRST());
    n = List(&a, 5, 3);
    for (i = 0; i < n; i++) {
        Map[1][0].Val[1].Bytes = i;                         /* cut short at every length */
        CHECK(FIRST());
    }
    Map[1][0].Val[1].Bytes = n;
    CHECK(Claim(&irq) == MSGIRQ_STATUS_OK && irq == 3);
    for (i = 0; i < sizeof(odd); i++) {
        odd[i] = (UCHAR)(i * 37 + 11);
    }
    Map[1][0].Val[1].Data = odd;
    Map[1][0].Val[1].Bytes = sizeof(odd);
    CHECK(FIRST());
    Map[1][0].Val[1].Data = &a;
    Map[1][0].Val[1].Bytes = n;
    Map[1][0].Val[1].Claims = 0x4000;                       /* says it is longer than the room */
    CHECK(FIRST());
    Map[1][0].Val[1].Claims = 0xFFFFFFFFUL;
    CHECK(FIRST());
    Map[1][0].Val[1].Claims = 0;
    Map[1][0].Val[1].Fails = (NTSTATUS)0x80000005L;         /* STATUS_BUFFER_OVERFLOW: a very long one */
    CHECK(FIRST());
    Map[1][0].Val[1].Fails = STATUS_UNSUCCESSFUL;
    CHECK(FIRST());
    Map[1][0].Val[1].Fails = 0;
    /* no map, no pool, no routine */
    MapMissing = 1;
    CHECK(FIRST() && Opens == 0);
    MapMissing = 0;
    AllocFails = 1;
    CHECK(FIRST() && Opens == 0);
    AllocFails = 0;
#if defined(TAKEN_LOOK)
    MsgIrqpG.IsaEnumValue = NULL;
    CHECK(FIRST() && Opens == 0);
    HeldBy = B(5) | B(6) | B(7);
    CHECK(Claim(&irq) == MSGIRQ_STATUS_OK && irq == 3 && Logged == 3 && Opens == 0);
#endif
    MsgIrqpG.HaveHost = FALSE;
}
#endif

static VOID TestVersion(VOID)
{
    /* One readable page before one that is not: the structure's Version is
     * its last readable field. */
    PUCHAR p = (PUCHAR)VirtualAlloc(NULL, 0x2000, 0x2000, 0x04);
    MSGIRQ_CONNECT_PARAMS *q;
    PMSGIRQ_MESSAGE_INFO info;
    ULONG status = 0xFFFFFFFFUL;

    CHECK(p != NULL && VirtualAlloc(p, 0x1000, 0x1000, 0x04) != NULL);
    q = (MSGIRQ_CONNECT_PARAMS *)(p + 0x1000 - sizeof(ULONG));
    *(ULONG *)q = 0x77;
    CHECK(FIELD_OFFSET(MSGIRQ_CONNECT_PARAMS, Version) == 0);
    __try {
        status = MsgIrqConnect(q, &info);
    } __except (1) {
        printf("MsgIrqConnect read past Version\n");
        status = 0xFFFFFFFEUL;
        KeSetEvent(&MsgIrqpG.Lock, 0, FALSE);
    }
    CHECK(status == MSGIRQ_STATUS_VERSION && info == NULL);
}

#if defined(TEST_LAYER)
/* A WDM layer that answers every name, the later reporter's as well. The
 * claim looks at the resource map on NT 3.1 to 4.0 whichever reporter it was
 * given, and never on 2000 and later. */
static ULONG Major;
static int EnumAsked;
static BOOLEAN NTAPI VersionStub(PULONG A, PULONG B, PULONG C, PUNICODE_STRING D)
{
    UNREFERENCED_PARAMETER(B); UNREFERENCED_PARAMETER(C); UNREFERENCED_PARAMETER(D);
    *A = Major;
    return FALSE;
}
static KAFFINITY NTAPI ActiveStub(VOID) { return 1; }
static VOID NTAPI AnyStub(VOID) { CHECK(FALSE); }
BOOLEAN IoIsWdmVersionAvailable(UCHAR A, UCHAR B) { return (BOOLEAN)(A == 1 && B <= 0x10); }
static BOOLEAN Without;                     /* the layer does not know the later reporter */
static PVOID NTAPI LayerStub(PVOID C, PCWSTR N)
{
    ULONG n = Chars(N);

    UNREFERENCED_PARAMETER(C);
    if (Same(N, n, L"PsGetVersion")) {
        return (PVOID)VersionStub;
    }
    if (Same(N, n, L"KeQueryActiveProcessors")) {
        return (PVOID)ActiveStub;
    }
    if (Without && Same(N, n, L"IoReportResourceForDetection")) {
        return NULL;
    }
    if (Same(N, n, L"ZwEnumerateValueKey")) {
        EnumAsked++;
        return (PVOID)EnumValueStub;
    }
    return (PVOID)AnyStub;
}
/* the registry of the published state: not there */
VOID RtlInitUnicodeString(PUNICODE_STRING U, PCWSTR S)
{
    U->Buffer = (PWSTR)S;
    U->Length = (USHORT)(Chars(S) * 2);
    U->MaximumLength = (USHORT)(U->Length + 2);
}
NTSTATUS NTAPI ZwCreateKey(PHANDLE K, ACCESS_MASK A, POBJECT_ATTRIBUTES O, ULONG T, PUNICODE_STRING C, ULONG P, PULONG D)
{
    UNREFERENCED_PARAMETER(K); UNREFERENCED_PARAMETER(A); UNREFERENCED_PARAMETER(O); UNREFERENCED_PARAMETER(T);
    UNREFERENCED_PARAMETER(C); UNREFERENCED_PARAMETER(P); UNREFERENCED_PARAMETER(D);
    return STATUS_UNSUCCESSFUL;
}
static VOID Layer(ULONG M, BOOLEAN NoLater, BOOLEAN Looks)
{
    MSGIRQ_HOST host;
    PUCHAR p = (PUCHAR)&MsgIrqpG;
    ULONG i;

    for (i = 0; i < sizeof(MsgIrqpG); i++) {
        p[i] = 0;
    }
    p = (PUCHAR)&host;
    for (i = 0; i < sizeof(host); i++) {
        p[i] = 0;
    }
    host.Size = sizeof(host);
    host.Resolve = LayerStub;
    host.Allocate = AllocStub;
    host.Free = FreeStub;
    host.Platform = MSGIRQ_PLATFORM_NT;
    Major = M;
    Without = NoLater;
    EnumAsked = 0;
    CHECK(MsgIrqInitialize(&host) == MSGIRQ_STATUS_OK);
    CHECK((MsgIrqpG.IsaReport == NULL) == NoLater);
    CHECK((MsgIrqpG.IsaReportUsage != NULL) == (NoLater && M < 5));
    CHECK((MsgIrqpG.IsaEnumValue == EnumValueStub) == Looks && EnumAsked == (Looks ? 1 : 0));
}
static VOID TestLayer(VOID)
{
    Layer(4, FALSE, TRUE);                  /* NT 4.0; the layer answers the later reporter */
    Layer(4, TRUE, TRUE);
    Layer(3, FALSE, TRUE);
    Layer(5, FALSE, FALSE);                 /* 2000 to Server 2003 */
    Layer(5, TRUE, FALSE);
}
#endif

int __cdecl main(void)
{
#if defined(TEST_LAYER)
    __try {
        TestLayer();
    } __except (Trap(GetExceptionInformation())) {
        CHECK(FALSE);
    }
    printf("msi4nt layer tests: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
#else
    MsgIrqpG.Mode = MSGIRQ_MODE_FAKE_IRQ;
    MsgIrqpG.Initialized = TRUE;
    MsgIrqpG.ApicVa = Apic;
    Apic[0x20 / 4] = 2UL << 24;
#if defined(MSI4NT_CLASSIC_NT)
    MsgIrqpG.Thread = &Conn;                /* there is one: KeWaitForSingleObject above */
    KeInitializeEvent(&MsgIrqpG.Work, SynchronizationEvent, FALSE);
#else
    MsgIrqpG.SetAffinity = (MSGIRQP_SET_AFFINITY)AffinityStub;
    MsgIrqpG.RevertAffinity = (MSGIRQP_REVERT_AFFINITY)RevertStub;
#endif
#if defined(MSGIRQP_PHYS_BITS_PAE)
    MsgIrqpG.PhysicalAt = PhysicalAt;
#endif
    KeInitializeEvent(&MsgIrqpG.Lock, SynchronizationEvent, TRUE);
#if defined(MSGIRQP_CALLS)
    KeInitializeEvent(&MsgIrqpG.PubLock, SynchronizationEvent, TRUE);
#endif
    __try {
        TestMoved();
        TestHigh();
        TestCarry();
        TestAcpiHigh();
#if !defined(_AMD64_)
        TestTaken();
#endif
#if defined(MSI4NT_CLASSIC_NT)
        TestPicOff();
#endif
    } __except (Trap(GetExceptionInformation())) {
        CHECK(FALSE);
    }
    TestVersion();
    printf("msi4nt call tests: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
#endif
}
