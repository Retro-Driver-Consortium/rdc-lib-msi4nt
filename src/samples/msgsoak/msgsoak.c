/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msgsoak.c - does msi4nt survive the real world (design record 02,
 * sections 2.3 and 6): many runs of the samples' driver back to back, each
 * one connection, its triggers one outstanding and counted by token, and its
 * disconnect, with the counts added up; around them, as asked, the device
 * disabled and enabled between rounds, a standby or a hibernation in the
 * middle of a round, a disk kept busy on its own interrupt, and two drivers,
 * each with its own copy of the library, on two devices at once.
 *
 *   msgsoak [/own | /isa] [/n:<triggers a round>] [/r:<rounds> | /m:<minutes>]
 *           [/g:<ms between rounds>] [/t:<ms>] [/d:<device 0-7>] [/second]
 *           [/cycle] [/load] [/s3:<round> | /s4:<round> [/keep] [/sn:<triggers>]]
 *           [/two [/b:own | /b:isa | /b:line]]
 *
 *   /own, /isa   where the vector comes from, as for msgping; with neither,
 *                try a device-exclusive own line, then ISA. The INTx fallback is never
 *                asked for: a soak is of msi4nt's path.
 *   /n   1 to 100000 triggers a round (10000); /r 1 to 10000 rounds, or /m 1
 *        to 600 minutes of rounds (10 minutes); /g 0 to 60000 ms (100);
 *        /t 10 to 10000 ms for one delivery (1000)
 *   /second  the first round connects the function a second time while its
 *        connection lives: IN_USE is the one right answer
 *   /cycle   between rounds the device is disabled and enabled (its driver's
 *        removal and a new start), and the next round goes to it again
 *   /load    a disk kept busy for the whole soak: a file written and read
 *        back, unbuffered, beside the program
 *   /s3:k, /s4:k  standby or hibernation asked for (not forced) a second into
 *        round k, which then has runs of 100000 triggers (/sn) so that one is in
 *        progress when the device's power request comes; the round is cut
 *        there, with nothing lost, and the next round must pass. /s4 first
 *        reserves the hibernation file; /s3 sets a timer that wakes the
 *        machine after 30 s
 *   /keep    the sleep's round keeps its connection across the sleep, re-arms
 *        it with MsgIrqReArm back in D0 and goes on with its triggers on it
 *        (design record 02, section 6.2): the run in progress at the
 *        device's power request must deliver every trigger, the re-arm must
 *        succeed and leave the connect's vector and data. A hibernation
 *        that came while no run's trials were going (in a run's tail, or
 *        between two runs) keeps nothing; with nothing lost it is asked
 *        for again, in the same round, up to three in all, and only one
 *        that crossed a run's trials counts (design record 02, section 6.4)
 *   /sn      1 to 10000000 triggers in each run of the sleep's round (100000):
 *        runs long enough that the device's power request comes while the
 *        round's first run is still in its trials (design record 02,
 *        section 6.5)
 *   /two     the rounds on \\.\MSGSMPL<d> and on \\.\MSGSMPB0 (msgsmp2.sys,
 *        the driver built a second time with its own copy of the library) at
 *        once, each with /second's check on its first round; not with
 *        /cycle, /s3 or /s4. /b gives the second driver another source
 *        than the first's (own, isa, or line: as Windows reported it), for
 *        a machine where the two devices share a line
 *
 * Exit code: 0 pass; 1 fail; 2 no device, no answer or a parameter
 * refused; 3 incomplete, which is not a pass: a leg asked for could not be
 * made (a sleep refused or cutting no round, with /keep a sleep that kept
 * no round's connection, a cycle refused, a load that
 * completed nothing, two drivers whose rounds did not overlap, a second
 * connect not made); 5 qualified, which is not a pass (as msgping's: the
 * device may send a message twice); 6 not applicable: msi4nt refused the
 * first round's connect because the HAL is not an APIC-mode one (a
 * clean-refusal row, design record 02, section 4).
 *
 * MSGSOAK_NT3, the build for NT 3.5, 3.51 and 3.1 (design record 02,
 * section 6.6): those systems have no SetupAPI (setupapi.dll), no waitable
 * timer and no sleeping state, and the legacy driver has no Plug and Play,
 * so that build leaves out the cycle and the sleep and refuses /cycle, /s3,
 * /s4 and /keep; everything else is the same.
 */

/* the waitable timer is declared from NT 4.0 on */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0400
#endif
#include <windows.h>
#include <winioctl.h>
#include <setupapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MSGSMPL_NAMES
#include "msgsmpl.h"
#include "msgrule.h"
#include "msgprog.h"

/* Newer than Visual C++ 6.0's setupapi.h; the values are SetupAPI's. */
#ifndef SPDRP_BUSNUMBER
#define SPDRP_BUSNUMBER 0x00000015
#endif
#ifndef SPDRP_ADDRESS
#define SPDRP_ADDRESS 0x0000001C
#endif

#define PIT_HZ 1193182.0
#define SOAK_ROUNDS_MAX 10000UL
#define SOAK_MINUTES_MAX 600UL
#define SOAK_GAP_MAX 60000UL
#define SOAK_COUNT_DEFAULT 10000UL
#define SOAK_WAIT_MS 300000UL           /* for a device to come back after a sleep or a cycle */
#define SOAK_SLEEP_JOIN_MS 900000UL     /* for the system to come back from a sleep */
#define SOAK_RUNS_MAX 1000UL            /* runs of the sleep's round before the sleep comes */
#define SOAK_LOAD_BLOCK 65536UL
#define SOAK_LOAD_BLOCKS 16UL
#define HAL_UNSUPPORTED 3UL             /* MSGIRQ_STATUS_HAL_UNSUPPORTED */

typedef BOOLEAN (WINAPI *SET_SUSPEND)(BOOLEAN Hibernate, BOOLEAN Force, BOOLEAN NoWake);
typedef LONG (WINAPI *CALL_POWER)(int Level, PVOID In, ULONG InLength, PVOID Out, ULONG OutLength);
#define SYSTEM_RESERVE_HIBER_FILE 10    /* the POWER_INFORMATION_LEVEL that makes the file */
#define SYSTEM_POWER_CAPABILITIES 4     /* and the one that says which sleeping states there are */

typedef struct _ROUND {
    MSGSMPL_PING_OUT O;
    unsigned long Count;
    unsigned long Verdict;              /* MsgRuleRound */
    unsigned long Sleep;                /* 1: a sleep was asked for in this round */
    unsigned long Before;               /* the sleep's round: runs that passed before the last */
    unsigned long BeforeSent, BeforeDelivered, BeforeEmpty, BeforeQualified;
    unsigned long Tries;                /* /keep: the hibernations asked for in the round */
    unsigned long Missed;               /* of them, those that missed the run's trials */
    DWORD T0, T1;                       /* GetTickCount around the call (the last run's) */
    DWORD First;                        /* the first run's T0 */
} ROUND;

typedef struct _DEV {
    char Name[16];                      /* MSGSMPL<n> or MSGSMPB<n> */
    const char *Prefix;
    const char *Service;
    HANDLE H;
    MSGSMPL_INFO Info;
    ROUND *R;
    unsigned long Rounds;               /* answered */
    MSGRULE_SOAK S;
    int Error;                          /* 1: the soak on it ended on an error */
    int NotApplicable;
    unsigned long Source;               /* MSGSMPL_SOURCE_*: where its vector comes from */
    unsigned long FirstLoss;            /* the first round that lost a trial, 0 for none */
    unsigned long RefusedRound;         /* the round the driver refused after a loss and its
                                           quarantine, 0 for none */
} DEV;

/* The soak's parameters, the same for every device. */
static MSGSMPL_PING_IN In;
static unsigned long Rounds, Minutes = 10, Gap = 100, SleepRound, Second, Cycle, Load, Two, Keep;
static unsigned long SleepCount = MSGRULE_COUNT_MAX;   /* /sn: the triggers of each run of the sleep's round */
static unsigned long SourceB = 0xFFFFFFFFUL;  /* /b: the second driver's source, when not the first's */
static int SleepS4;
static DWORD Begin;

/* The sleep's thread: its outcome. */
static volatile LONG SleepDone;
static BOOLEAN SleepOk;
static DWORD SleepError;
static LONG HiberStatus = -1;
static int WakeTimer;
static LONG Caps = -1;                  /* the query of the system's power capabilities */
static unsigned char CapsBuf[256];      /* SYSTEM_POWER_CAPABILITIES: bytes 3 to 6 say S1 to S4 */

static void PrintRound(const DEV *d, unsigned long k, const char *prefix);

/* The load's thread. */
static volatile LONG LoadStop;
static unsigned long LoadOps, LoadErrors;
static DWORD LoadFirstError;

static double Rate(const MSGSMPL_PING_OUT *o, int k)
{
    double tsc = o->CalTscHigh[k] * 4294967296.0 + o->CalTscLow[k];

    if (o->CalTicks[k] < 12000 || o->CalTicks[k] > 60000 || tsc <= 0)
        return 0;
    return tsc * PIT_HZ / o->CalTicks[k];
}

static const char *SourceName(unsigned long s)
{
    return s == MSGSMPL_SOURCE_OWN ? "own" : s == MSGSMPL_SOURCE_ISA ? "isa" : "reported";
}

static const char *VerdictName(unsigned long v)
{
    return v == MSGRULE_VERDICT_PASS ? "PASS" : v == MSGRULE_VERDICT_QUALIFIED ? "QUALIFIED"
           : v == MSGRULE_ROUND_CUT ? "CUT by the sleep, nothing lost"
           : v == MSGRULE_ROUND_KEPT ? "KEPT across the sleep and re-armed, nothing lost" : "FAIL";
}

/* A round's verdict as printed: a FAIL names the first check the run
   failed (MsgRuleRoundWhy; design record 02, section 6.4). */
static const char *RoundVerdict(const ROUND *r)
{
    static char buf[128];
    const char *why = "the rule";

    if (r->Verdict != MSGRULE_VERDICT_FAIL)
        return VerdictName(r->Verdict);
    (void)MsgRuleRoundWhy(&r->O, r->Count, &why);
    sprintf(buf, "FAIL (%.100s)", why);
    return buf;
}

static int Privilege(const char *name)
{
    HANDLE token;
    TOKEN_PRIVILEGES tp;
    BOOL ok;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return 0;
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    ok = LookupPrivilegeValueA(NULL, name, &tp.Privileges[0].Luid) &&
         AdjustTokenPrivileges(token, FALSE, &tp, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
    CloseHandle(token);
    return ok ? 1 : 0;
}

/* ---- The devices ------------------------------------------------------------ */

static int Info(DEV *d)
{
    DWORD got;

    return DeviceIoControl(d->H, IOCTL_MSGSMPL_INFO, NULL, 0, &d->Info, sizeof(d->Info), &got, NULL) &&
           got == sizeof(d->Info) && d->Info.Size == sizeof(d->Info);
}

/* Opens <Prefix><n>: the one numbered Want (0 to 7), or the first that
   answers; with Location not 0xFFFFFFFF, only one at that location. */
static int Open(DEV *d, int Want, unsigned long Location)
{
    int n;

    for (n = 0; n < MSGSMPL_MAX_DEVICES; n++) {
        if (Want >= 0 && n != Want)
            continue;
        sprintf(d->Name, "%s%d", d->Prefix, n);
        {
            char path[32];

            sprintf(path, "\\\\.\\%s", d->Name);
            d->H = MsgProgOpen(path);
        }
        if (d->H == INVALID_HANDLE_VALUE)
            continue;
        if (Info(d) && (Location == 0xFFFFFFFFUL || d->Info.Location == Location))
            return 1;
        CloseHandle(d->H);
        d->H = INVALID_HANDLE_VALUE;
    }
    return 0;
}

static void PrintDevice(const DEV *d)
{
    const MSGSMPL_INFO *i = &d->Info;

    printf("device %s: %02lx:%02lx.%lx %04lx:%04lx, back-end %s\n", d->Name, i->Location >> 8,
           (i->Location >> 3) & 0x1F, i->Location & 7, i->Id & 0xFFFF, i->Id >> 16,
           i->Backend == MSGSMPL_BACKEND_EDU ? "edu" : i->Backend == MSGSMPL_BACKEND_E1000E ? "e1000e"
                                                                                       : "none");
    printf("msi4nt: version %lu, initialise %s, mode %s; query %s: MSI %lu, MSI-X %lu\n",
           i->LibraryVersion, MsgSmplStatusName(i->InitStatus), MsgSmplModeName(i->Mode),
           MsgSmplStatusName(i->QueryStatus), i->MsiMessages, i->MsixMessages);
    if (i->Repeats)
        printf("device: it may send a message again while a cause is pending; a round that meets\n"
               "        such entries is QUALIFIED, not a pass\n");
    if (i->Quarantined)
        printf("driver: a connection was quarantined in this boot; no run until the restart\n");
    if (i->LineValid)
        printf("line: vector %lxh, IRQL %lu, %s, %s\n", i->LineVector, i->LineIrql,
               i->LineLatched ? "latched" : "level", i->LineShare == 3 ? "shared"
               : i->LineShare == 1 ? "device exclusive" : "other disposition");
    else
        printf("line: none\n");
}

/* The device's node, found by its service and its location, disabled and
   enabled again (the driver's removal, then a new start), as Device
   Manager does. The handle is closed first: an open handle vetoes the
   removal. 0 done and the device answers again at the same location; 1
   the system refused the disable or the enable; 2 it did not come back. */
#if defined(MSGSOAK_NT3)
static int CycleDevice(DEV *d, unsigned long k)
{
    (void)d;
    printf("cycle %lu: not in this build\n", k);
    return 1;
}
#else
static int CycleDevice(DEV *d, unsigned long k)
{
    HDEVINFO set;
    SP_DEVINFO_DATA dev;
    SP_PROPCHANGE_PARAMS pc;
    SP_DEVINSTALL_PARAMS_A ip;
    char svc[64];
    DWORD i, bus, addr, start;
    unsigned long loc = d->Info.Location;
    int found = 0, pass, refused = 0;

    CloseHandle(d->H);
    d->H = INVALID_HANDLE_VALUE;
    set = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) {
        printf("cycle %lu: the device list could not be read (%lu)\n", k, GetLastError());
        return 1;
    }
    for (i = 0;; i++) {
        memset(&dev, 0, sizeof(dev));
        dev.cbSize = sizeof(dev);
        if (!SetupDiEnumDeviceInfo(set, i, &dev))
            break;
        svc[0] = 0;
        bus = addr = 0xFFFFFFFFUL;
        if (!SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_SERVICE, NULL, (PBYTE)svc,
                                               sizeof(svc) - 1, NULL))
            continue;
        svc[sizeof(svc) - 1] = 0;
        if (_stricmp(svc, d->Service) != 0)
            continue;
        (void)SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_BUSNUMBER, NULL, (PBYTE)&bus, sizeof(bus), NULL);
        (void)SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_ADDRESS, NULL, (PBYTE)&addr, sizeof(addr), NULL);
        if (bus == (loc >> 8) && addr == ((((loc >> 3) & 0x1F) << 16) | (loc & 7))) {
            found = 1;
            break;
        }
    }
    if (!found) {
        SetupDiDestroyDeviceInfoList(set);
        printf("cycle %lu: the device's node was not found\n", k);
        return 1;
    }
    /* the disable, global; the enable, global and for this hardware profile */
    for (pass = 0; pass < 3 && !refused; pass++) {
        memset(&pc, 0, sizeof(pc));
        pc.ClassInstallHeader.cbSize = sizeof(SP_CLASSINSTALL_HEADER);
        pc.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
        pc.StateChange = pass == 0 ? DICS_DISABLE : DICS_ENABLE;
        pc.Scope = pass == 2 ? DICS_FLAG_CONFIGSPECIFIC : DICS_FLAG_GLOBAL;
        pc.HwProfile = 0;
        if (!SetupDiSetClassInstallParamsA(set, &dev, &pc.ClassInstallHeader, sizeof(pc)) ||
            !SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, set, &dev)) {
            if (pass < 2) {
                printf("cycle %lu: the %s was refused (%lu)\n", k, pass == 0 ? "disable" : "enable",
                       GetLastError());
                refused = 1;
            }
            continue;
        }
        memset(&ip, 0, sizeof(ip));
        ip.cbSize = sizeof(ip);
        if (pass == 0 && SetupDiGetDeviceInstallParamsA(set, &dev, &ip) &&
            (ip.Flags & (DI_NEEDREBOOT | DI_NEEDRESTART))) {
            printf("cycle %lu: the disable needs a restart (vetoed)\n", k);
            refused = 1;
            /* the enable all the same, so that the device is left as it was */
            pc.StateChange = DICS_ENABLE;
            if (SetupDiSetClassInstallParamsA(set, &dev, &pc.ClassInstallHeader, sizeof(pc)))
                (void)SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, set, &dev);
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    start = GetTickCount();
    while (!Open(d, -1, loc)) {
        if (GetTickCount() - start > 60000) {
            printf("cycle %lu: the device did not answer again within 60 s\n", k);
            return refused ? 1 : 2;
        }
        Sleep(250);
    }
    if (refused)
        return 1;
    printf("cycle %lu: disabled and enabled; %s answers again at the same location\n", k, d->Name);
    return 0;
}
#endif

/* ---- The sleep and the load ---------------------------------------------- */

/* A thread of this program. The id is asked for though nothing reads it:
   NT 3.5's CreateThread writes it without checking for NULL, and a NULL
   there faults in kernel32.dll (read on NT 3.5 in QEMU, design record 02,
   section 6.6). */
static HANDLE StartThread(LPTHREAD_START_ROUTINE Routine, LPVOID Context)
{
    DWORD id;

    return CreateThread(NULL, 0, Routine, Context, 0, &id);
}

#if defined(MSGSOAK_NT3)
static DWORD WINAPI SleepThread(LPVOID unused)
{
    (void)unused;
    SleepOk = FALSE;
    SleepError = ERROR_NOT_SUPPORTED;
    InterlockedExchange((PLONG)&SleepDone, 1);
    return 0;
}
#else
static DWORD WINAPI SleepThread(LPVOID unused)
{
    HMODULE pp = LoadLibraryA("powrprof.dll");
    SET_SUSPEND suspend = pp ? (SET_SUSPEND)GetProcAddress(pp, "SetSuspendState") : NULL;
    CALL_POWER power = pp ? (CALL_POWER)GetProcAddress(pp, "CallNtPowerInformation") : NULL;
    BOOLEAN on = TRUE;
    HANDLE timer;
    LARGE_INTEGER due;

    (void)unused;
    Sleep(1000);
    if (power != NULL)
        Caps = power(SYSTEM_POWER_CAPABILITIES, NULL, 0, CapsBuf, sizeof(CapsBuf));
    if (SleepS4 && power != NULL) {
        Privilege("SeCreatePagefilePrivilege");
        HiberStatus = power(SYSTEM_RESERVE_HIBER_FILE, &on, sizeof(on), NULL, 0);
    }
    if (!SleepS4) {
        timer = CreateWaitableTimerA(NULL, TRUE, NULL);
        due.QuadPart = -300000000;              /* 30 s, relative */
        WakeTimer = timer != NULL && SetWaitableTimer(timer, &due, 0, NULL, NULL, TRUE);
    }
    if (suspend == NULL) {
        SleepOk = FALSE;
        SleepError = ERROR_PROC_NOT_FOUND;
    } else {
        SleepOk = suspend((BOOLEAN)(SleepS4 ? TRUE : FALSE), FALSE, FALSE);
        SleepError = SleepOk ? 0 : GetLastError();
    }
    InterlockedExchange((PLONG)&SleepDone, 1);
    return 0;
}
#endif

static DWORD WINAPI LoadThread(LPVOID unused)
{
    unsigned char *buf = (unsigned char *)VirtualAlloc(NULL, SOAK_LOAD_BLOCK, MEM_COMMIT, PAGE_READWRITE);
    HANDLE f;
    DWORD got, b, i;
    unsigned long pass = 0;

    (void)unused;
    f = CreateFileA("msgsoak.tmp", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                    FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (buf == NULL || f == INVALID_HANDLE_VALUE) {
        LoadErrors++;
        LoadFirstError = GetLastError();
        return 0;
    }
    while (!LoadStop) {
        pass++;
        SetFilePointer(f, 0, NULL, FILE_BEGIN);
        for (b = 0; b < SOAK_LOAD_BLOCKS && !LoadStop; b++) {
            for (i = 0; i < SOAK_LOAD_BLOCK; i++)
                buf[i] = (unsigned char)(pass + b + i);
            if (WriteFile(f, buf, SOAK_LOAD_BLOCK, &got, NULL) && got == SOAK_LOAD_BLOCK) {
                LoadOps++;
            } else {
                if (LoadErrors++ == 0)
                    LoadFirstError = GetLastError();
            }
        }
        SetFilePointer(f, 0, NULL, FILE_BEGIN);
        for (b = 0; b < SOAK_LOAD_BLOCKS && !LoadStop; b++) {
            if (!ReadFile(f, buf, SOAK_LOAD_BLOCK, &got, NULL) || got != SOAK_LOAD_BLOCK) {
                if (LoadErrors++ == 0)
                    LoadFirstError = GetLastError();
                continue;
            }
            for (i = 0; i < SOAK_LOAD_BLOCK && buf[i] == (unsigned char)(pass + b + i); i++)
                ;
            if (i == SOAK_LOAD_BLOCK) {
                LoadOps++;
            } else {
                if (LoadErrors++ == 0)
                    LoadFirstError = ERROR_CRC;
            }
        }
    }
    CloseHandle(f);
    VirtualFree(buf, 0, MEM_RELEASE);
    return 0;
}

/* ---- The rounds -------------------------------------------------------------- */

/* One round's call, with the retries a sleep or a cycle needs: after them
   the device refuses runs until its D0 request has completed. 1 answered,
   0 not (the error printed). */
static int Ping(DEV *d, const MSGSMPL_PING_IN *in, ROUND *r, int Patient)
{
    DWORD got, start = GetTickCount(), err;

    for (;;) {
        memset(&r->O, 0, sizeof(r->O));
        r->T0 = GetTickCount();
        if (DeviceIoControl(d->H, IOCTL_MSGSMPL_PING, (void *)in, sizeof(*in), &r->O, sizeof(r->O), &got,
                            NULL) && got == sizeof(r->O) && r->O.Size == sizeof(r->O)) {
            r->T1 = GetTickCount();
            return 1;
        }
        err = GetLastError();
        if (!Patient || GetTickCount() - start > SOAK_WAIT_MS) {
            printf("%s: the driver made no run (%lu)\n", d->Name, err);
            return 0;
        }
        Sleep(500);
    }
}

/* The rounds on one device, until the count or the time is reached; one
   line a round when Print is set (the two drivers print theirs at the end,
   in order). */
static void Soak(DEV *d, int Print)
{
    MSGSMPL_PING_IN in = In;
    unsigned long k;
    int cutBefore = 0, patient = 0;
    HANDLE sleeper = NULL;
    ROUND *r;

    for (k = 1; k <= SOAK_ROUNDS_MAX; k++) {
        if (Rounds != 0 && k > Rounds)
            break;
        if (Rounds == 0 && k > 1 && GetTickCount() - Begin >= Minutes * 60000UL &&
            !(SleepRound != 0 && k <= SleepRound + 1))
            break;
        if (Cycle && k > 1) {
            int c = CycleDevice(d, k - 1);

            d->S.CyclesAsked++;
            if (c == 1)
                d->S.CyclesRefused++;
            else if (c == 2)
                d->S.CyclesLost++;
            if (d->H == INVALID_HANDLE_VALUE) {
                d->Error = 1;
                break;
            }
            patient = 1;
        }
        r = &d->R[k - 1];
        memset(r, 0, sizeof(*r));
        in.Count = In.Count;
        in.Flags = MSGSMPL_PING_NO_FALLBACK | ((k == 1 && Second) ? MSGSMPL_PING_SECOND : 0);
        if (k == SleepRound) {
            in.Count = SleepCount;
            r->Sleep = 1;
            d->S.SleepsAsked++;
            if (Keep) {
                in.Flags |= MSGSMPL_PING_KEEP;
                d->S.KeepAsked++;
            }
            SleepDone = 0;
            sleeper = StartThread(SleepThread, NULL);
            if (sleeper == NULL) {
                printf("round %lu: the sleep's thread was not made (%lu)\n", k, GetLastError());
                d->S.SleepsRefused++;
            }
        }
        in.Source = d->Source;
        r->Count = in.Count;
        if (!Ping(d, &in, r, patient || cutBefore || r->Sleep)) {
            const ROUND *p = k > 1 ? &d->R[k - 2] : NULL;

            d->Error = 1;
            /* the round before lost a trial and its connection was
               quarantined: the driver makes no run until the restart, and
               this refusal is that loss (design record 02, section 6.6) */
            if (p != NULL && p->Verdict == MSGRULE_VERDICT_FAIL && p->O.Lost != 0 && p->O.Quarantined) {
                d->S.RefusedAfterLoss = 1;
                d->RefusedRound = k;
            }
            break;
        }
        r->First = r->T0;
        /* the sleep's round: runs of 100000 back to back, for as long as the
           sleep has not come; a run that ends by itself meanwhile passed
           before the sleep and is counted in the round, and the next one
           goes at once, so that a run is in progress when the device's
           power request comes */
        if (r->Sleep && Keep)
            r->Tries = 1;
        for (;;) {
            unsigned long v;

            while (r->Sleep && sleeper != NULL && WaitForSingleObject(sleeper, 0) == WAIT_TIMEOUT &&
                   r->Before < SOAK_RUNS_MAX) {
                v = MsgRuleRound(&r->O, r->Count);
                if (v != MSGRULE_VERDICT_PASS && v != MSGRULE_VERDICT_QUALIFIED)
                    break;
                r->Before++;
                r->BeforeSent += r->O.Sent;
                r->BeforeDelivered += r->O.Delivered;
                r->BeforeEmpty += r->O.Empty;
                if (v == MSGRULE_VERDICT_QUALIFIED)
                    r->BeforeQualified = 1;
                in.Flags &= ~(unsigned long)MSGSMPL_PING_SECOND;
                if (!Ping(d, &in, r, 1)) {
                    d->Error = 1;
                    break;
                }
            }
            /* /keep: a hibernation that has come and gone while no run's
               trials were going kept nothing; the last run is then a pass
               or a cut with nothing lost. That run is counted with the
               runs before it, and the hibernation is asked for again, up
               to MSGRULE_SLEEP_TRIES in all (design record 02, section 6.4) */
            if (d->Error || !(r->Sleep && Keep && sleeper != NULL) || r->Tries >= MSGRULE_SLEEP_TRIES ||
                WaitForSingleObject(sleeper, SOAK_SLEEP_JOIN_MS) != WAIT_OBJECT_0 || !(SleepDone && SleepOk))
                break;
            v = MsgRuleRound(&r->O, r->Count);
            if (v == MSGRULE_ROUND_KEPT || v == MSGRULE_VERDICT_FAIL)
                break;
            r->Missed++;
            d->S.Missed++;
            r->Before++;
            r->BeforeSent += r->O.Sent;
            r->BeforeDelivered += r->O.Delivered;
            r->BeforeEmpty += r->O.Empty;
            if (v == MSGRULE_VERDICT_QUALIFIED || (v == MSGRULE_ROUND_CUT && r->O.Empty != 0))
                r->BeforeQualified = 1;
            CloseHandle(sleeper);
            r->Tries++;
            d->S.SleepsAsked++;
            d->S.KeepAsked++;
            SleepDone = 0;
            sleeper = StartThread(SleepThread, NULL);
            if (sleeper == NULL) {
                printf("round %lu: the sleep's thread was not made (%lu)\n", k, GetLastError());
                d->S.SleepsRefused++;
                break;
            }
            in.Flags &= ~(unsigned long)MSGSMPL_PING_SECOND;
            if (!Ping(d, &in, r, 1)) {
                d->Error = 1;
                break;
            }
        }
        if (d->Error)
            break;
        patient = 0;
        d->Rounds = k;
        if (k == 1 && r->O.Path == MSGSMPL_PATH_NONE &&
            (r->O.ConnectStatus == HAL_UNSUPPORTED || r->O.ClaimStatus == HAL_UNSUPPORTED)) {
            d->NotApplicable = 1;
            if (Print)
                printf("round 1: claim %s, connect %s: msi4nt has no path on this HAL\n",
                       MsgSmplStatusName(r->O.ClaimStatus), MsgSmplStatusName(r->O.ConnectStatus));
            break;
        }
        r->Verdict = MsgRuleRound(&r->O, r->Count);
        d->S.Rounds++;
        if (r->BeforeQualified)
            d->S.Qualified++;
        if (r->Verdict == MSGRULE_ROUND_KEPT) {
            if (r->Sleep) {
                d->S.Kept++;
                if (r->O.Empty != 0)
                    d->S.Qualified++;
            } else {
                d->S.Failed++;                  /* kept across a sleep no one asked for */
            }
        } else if (r->Verdict == MSGRULE_ROUND_CUT) {
            if (r->Sleep) {
                d->S.Cut++;
                cutBefore = 1;
                if (r->O.Empty != 0)
                    d->S.Qualified++;
            } else {
                d->S.Failed++;                  /* the device left D0, and no sleep was asked for */
            }
        } else if (r->Verdict == MSGRULE_VERDICT_FAIL) {
            d->S.Failed++;
            if (r->O.Lost != 0 && d->FirstLoss == 0)
                d->FirstLoss = k;
        } else {
            if (r->Verdict == MSGRULE_VERDICT_QUALIFIED)
                d->S.Qualified++;
            if (cutBefore) {
                d->S.Resumed++;
                cutBefore = 0;
            }
        }
        if (k == 1 && Second) {
            d->S.SecondAsked++;
            if (r->O.SecondStatus == MSGSMPL_STATUS_IN_USE)
                d->S.SecondSeen++;
        }
        if (Print) {
            PrintRound(d, k, "");
            fflush(stdout);
        }
        if (sleeper != NULL) {
            /* the system is back when SetSuspendState has returned */
            if (WaitForSingleObject(sleeper, SOAK_SLEEP_JOIN_MS) != WAIT_OBJECT_0)
                printf("sleep: SetSuspendState had not returned after %lu s\n", SOAK_SLEEP_JOIN_MS / 1000);
            CloseHandle(sleeper);
            sleeper = NULL;
            if (Caps == 0)
                printf("sleep: the system reports S1 %s, S2 %s, S3 %s, S4 %s\n", CapsBuf[3] ? "yes" : "no",
                       CapsBuf[4] ? "yes" : "no", CapsBuf[5] ? "yes" : "no", CapsBuf[6] ? "yes" : "no");
            else
                printf("sleep: the system's power capabilities not read (%08lx)\n", (unsigned long)Caps);
            if (SleepS4)
                printf("sleep: hibernation file %s (%08lx)\n", HiberStatus == 0 ? "reserved" : "NOT reserved",
                       (unsigned long)HiberStatus);
            else
                printf("sleep: wake timer %s\n", WakeTimer ? "set for 30 s" : "NOT set");
            printf("sleep: %s asked at round %lu; SetSuspendState %s", SleepS4 ? "hibernation" : "standby",
                   k, SleepDone && SleepOk ? "returned TRUE" : "returned FALSE");
            if (!(SleepDone && SleepOk))
                printf(" (%lu)", SleepError);
            printf("\n");
            if (Keep)
                printf("sleep: %lu hibernation(s) asked in round %lu, %lu of them missing the run's trials "
                       "with nothing lost\n", r->Tries, k, r->Missed);
            if (!(SleepDone && SleepOk))
                d->S.SleepsRefused++;
            else if (Keep && r->Verdict != MSGRULE_ROUND_KEPT)
                printf("sleep: the round's connection was not kept across it: the round %s\n",
                       r->Verdict == MSGRULE_VERDICT_FAIL ? "failed" : r->Verdict == MSGRULE_ROUND_CUT
                       ? "was cut" : "ended before the device left D0");
            else if (!Keep && r->Verdict != MSGRULE_ROUND_CUT)
                printf("sleep: the round was not cut: it %s before the device left D0\n",
                       r->Verdict == MSGRULE_VERDICT_FAIL ? "failed" : "ended");
            patient = 1;
        }
        if (Gap != 0)
            Sleep(Gap);
    }
    if (sleeper != NULL) {
        WaitForSingleObject(sleeper, SOAK_SLEEP_JOIN_MS);
        CloseHandle(sleeper);
    }
}

static void PrintRound(const DEV *d, unsigned long k, const char *prefix)
{
    const ROUND *r = &d->R[k - 1];
    const MSGSMPL_PING_OUT *o = &r->O;

    if (r->Sleep)
        printf("%sround %lu: %lu runs of %lu passed while the sleep was coming: sent %lu, delivered %lu, "
               "without a cause %lu\n", prefix, k, r->Before, r->Count, r->BeforeSent, r->BeforeDelivered,
               r->BeforeEmpty);
    if (o->End != MSGSMPL_END_COMPLETE)
        printf("%sround %lu: ended early: %s\n", prefix, k, MsgSmplEndName(o->End));
    if (o->Path == MSGSMPL_PATH_NONE)
        printf("%sround %lu: claim %s, connect %s, no connection\n", prefix, k,
               MsgSmplStatusName(o->ClaimStatus), MsgSmplStatusName(o->ConnectStatus));
    printf("%sround %lu: sent %lu, delivered %lu, lost %lu, duplicate %lu, late %lu, without a cause %lu\n",
           prefix, k, o->Sent, o->Delivered, o->Lost, o->Duplicates, o->Late, o->Empty);
    if (o->SecondStatus != MSGSMPL_STATUS_NOT_CALLED)
        printf("%sround %lu: a second connect on the same function: %s\n", prefix, k,
               MsgSmplStatusName(o->SecondStatus));
    if (o->Keep && o->Sleeps != 0) {
        /* the keep mode (design record 02, section 6.2) */
        printf("%sround %lu: the connection kept across %lu sleep%s: before it sent %lu, delivered %lu; "
               "after the re-arm sent %lu, delivered %lu\n", prefix, k, o->Sleeps, o->Sleeps == 1 ? "" : "s",
               o->SentAtSleep, o->DeliveredAtSleep, o->Sent - o->SentAtSleep, o->Delivered - o->DeliveredAtSleep);
        if (o->WakeControl != MSGSMPL_NOT_READ)
            printf("%sround %lu: at the wake, before the re-arm: MSI control %04lxh, address %08lxh, data %04lxh; "
                   "command %04lxh\n", prefix, k, o->WakeControl, o->WakeAddress, o->WakeData, o->WakeCommand);
        else
            printf("%sround %lu: at the wake, before the re-arm: the MSI capability not read\n", prefix, k);
        printf("%sround %lu: re-arm %s; after it vector %lxh, address %08lxh, data %04lxh (%s "
               "vector and data)\n", prefix, k, MsgSmplStatusName(o->ReArmStatus), o->VectorAfter, o->AddressAfter,
               o->DataAfter, o->VectorAfter == o->Vector && o->DataAfter == o->Data ? "the connect's" : "NOT the connect's");
        if (o->ArmedControl != MSGSMPL_NOT_READ)
            printf("%sround %lu: the function after the re-arm: MSI control %04lxh, address %08lxh, data %04lxh "
                   "(%s)\n", prefix, k, o->ArmedControl, o->ArmedAddress, o->ArmedData,
                   (o->ArmedControl & 1) && o->ArmedAddress == o->AddressAfter &&
                   o->ArmedData == (o->DataAfter & 0xFFFF) ? "as the library reports" : "NOT as the library reports");
        else
            printf("%sround %lu: the function after the re-arm: the MSI capability not read\n", prefix, k);
    }
    if (o->Path == MSGSMPL_PATH_MSI)
        printf("%sround %lu: vector %lxh, LAPIC ID %lu, processor %lu, other processor %lu; disconnect %s%s; "
               "%s\n", prefix, k, o->Vector, (o->Address >> 12) & 0xFF, o->Processor, o->OtherProcessor,
               MsgSmplStatusName(o->DisconnectStatus), o->Quarantined ? ", QUARANTINED" : "",
               RoundVerdict(r));
    else
        printf("%sround %lu: %s\n", prefix, k, RoundVerdict(r));
}

/* The totals, the latencies, the targets. */
static void PrintTotals(const DEV *d, const char *prefix)
{
    unsigned long k, sent = 0, delivered = 0, lost = 0, dup = 0, late = 0, empty = 0, timed = 0, changes = 0;
    double sum = 0, n = 0, lo = 0, hi = 0, r0, r1, rate, s;
    const ROUND *r, *first = NULL;
    DWORD busy = 0;

    for (k = 0; k < d->Rounds; k++) {
        r = &d->R[k];
        sent += r->O.Sent + r->BeforeSent;
        delivered += r->O.Delivered + r->BeforeDelivered;
        lost += r->O.Lost;
        dup += r->O.Duplicates;
        late += r->O.Late;
        empty += r->O.Empty + r->BeforeEmpty;
        busy += r->T1 - r->First;
        if (r->O.Path != MSGSMPL_PATH_MSI)
            continue;
        if (first == NULL)
            first = r;
        else if (r->O.Vector != first->O.Vector || r->O.Address != first->O.Address ||
                 r->O.Processor != first->O.Processor)
            changes++;
        r0 = Rate(&r->O, 0);
        r1 = Rate(&r->O, 1);
        if (!r->O.TimeValid || r->O.Delivered == 0 || r0 == 0 || r1 == 0 || r0 > r1 * 1.05 || r1 > r0 * 1.05)
            continue;
        rate = (r0 + r1) / 2;
        s = r->O.SumTscHigh * 4294967296.0 + r->O.SumTscLow;
        if (timed == 0 || r->O.MinTsc * 1e6 / rate < lo)
            lo = r->O.MinTsc * 1e6 / rate;
        if (timed == 0 || r->O.MaxTsc * 1e6 / rate > hi)
            hi = r->O.MaxTsc * 1e6 / rate;
        sum += s * 1e6 / rate;
        n += r->O.Delivered;
        timed++;
    }
    printf("%stotal: %lu rounds, sent %lu, delivered %lu, lost %lu, duplicate %lu, late %lu, without a cause %lu\n",
           prefix, d->Rounds, sent, delivered, lost, dup, late, empty);
    if (timed != 0)
        printf("%slatency: min %.1f avg %.1f max %.1f us, over %lu of %lu rounds\n", prefix, lo, sum / n, hi,
               timed, d->Rounds);
    else
        printf("%slatency: not measured in any round\n", prefix);
    printf("%srate: %.0f triggers/s while the rounds ran\n", prefix, busy ? sent * 1000.0 / busy : 0.0);
    if (first != NULL && changes == 0)
        printf("%starget: vector %lxh, LAPIC ID %lu, processor %lu in every round\n", prefix, first->O.Vector,
               (first->O.Address >> 12) & 0xFF, first->O.Processor);
    else if (first != NULL)
        printf("%starget: %lu rounds had another vector, LAPIC ID or processor than the first\n", prefix,
               changes);
    if (d->FirstLoss != 0)
        printf("%sthe rounds after round %lu, the first to lose a trial, are reported for diagnosis\n", prefix,
               d->FirstLoss);
    if (d->RefusedRound != 0) {
        r = &d->R[d->RefusedRound - 2];
        printf("%sloss: round %lu lost %lu message%s (sent %lu, delivered %lu) and its connection was "
               "quarantined\n%sloss: the driver refused round %lu: no run until the restart, so the soak "
               "stopped there\n", prefix, d->RefusedRound - 1, r->O.Lost, r->O.Lost == 1 ? "" : "s",
               r->O.Sent, r->O.Delivered, prefix, d->RefusedRound);
    }
}

/* ---- The two drivers --------------------------------------------------------- */

static DWORD WINAPI SoakThread(LPVOID p)
{
    Soak((DEV *)p, 0);
    return 0;
}

/* The time both drivers had a round in progress with its connection, in ms. */
static DWORD Overlap(const DEV *a, const DEV *b)
{
    unsigned long i, j;
    DWORD sum = 0, lo, hi;

    for (i = 0; i < a->Rounds; i++)
        for (j = 0; j < b->Rounds; j++) {
            if (a->R[i].O.Path != MSGSMPL_PATH_MSI || b->R[j].O.Path != MSGSMPL_PATH_MSI)
                continue;                       /* only rounds that had a connection */
            lo =a->R[i].T0 - Begin > b->R[j].T0 - Begin ? a->R[i].T0 : b->R[j].T0;
            hi = a->R[i].T1 - Begin < b->R[j].T1 - Begin ? a->R[i].T1 : b->R[j].T1;
            if (hi - Begin > lo - Begin)
                sum += hi - lo;
        }
    return sum;
}

/* ---- The program ------------------------------------------------------------- */

static unsigned long Verdict(DEV *d)
{
    MSGRULE_SOAK *s = &d->S;

    if (Load) {
        s->LoadAsked = 1;
        s->LoadOps = LoadOps;
        s->LoadErrors = LoadErrors;
    }
    s->Error = d->Error ? 1 : 0;
    return MsgRuleSoak(s);
}

static int Usage(void)
{
    printf("msgsoak [/own | /isa] [/n:<triggers a round>] [/r:<rounds> | /m:<minutes>] [/g:<ms>]\n"
           "        [/t:<ms>] [/d:<device 0-7>] [/second] [/cycle] [/load]\n"
           "        [/s3:<round> | /s4:<round> [/keep] [/sn:<triggers>]]\n"
           "        [/two [/b:own | /b:isa | /b:line]]\n");
    return 2;
}

int main(int argc, char **argv)
{
    DEV a, b;
    HANDLE loader = NULL, pair = NULL;
    unsigned long va, vb = MSGRULE_SOAK_PASS, v;
    int n, device = -1, rc, haveR = 0, haveM = 0, haveSn = 0;

    memset(&In, 0, sizeof(In));
    In.Size = sizeof(In);
    In.Count = SOAK_COUNT_DEFAULT;
    for (n = 1; n < argc; n++) {
        if (!_stricmp(argv[n], "/own"))
            In.Source = MSGSMPL_SOURCE_OWN;
        else if (!_stricmp(argv[n], "/isa"))
            In.Source = MSGSMPL_SOURCE_ISA;
        else if (!_strnicmp(argv[n], "/n:", 3))
            In.Count = strtoul(argv[n] + 3, NULL, 10);
        else if (!_strnicmp(argv[n], "/r:", 3))
            Rounds = strtoul(argv[n] + 3, NULL, 10), haveR = 1;
        else if (!_strnicmp(argv[n], "/m:", 3))
            Minutes = strtoul(argv[n] + 3, NULL, 10), haveM = 1;
        else if (!_strnicmp(argv[n], "/g:", 3))
            Gap = strtoul(argv[n] + 3, NULL, 10);
        else if (!_strnicmp(argv[n], "/t:", 3))
            In.TimeoutMs = strtoul(argv[n] + 3, NULL, 10);
        else if (!_strnicmp(argv[n], "/d:", 3))
            device = atoi(argv[n] + 3);
        else if (!_stricmp(argv[n], "/second"))
            Second = 1;
        else if (!_stricmp(argv[n], "/cycle"))
            Cycle = 1;
        else if (!_stricmp(argv[n], "/load"))
            Load = 1;
        else if (!_strnicmp(argv[n], "/s3:", 4))
            SleepRound = strtoul(argv[n] + 4, NULL, 10), SleepS4 = 0;
        else if (!_strnicmp(argv[n], "/s4:", 4))
            SleepRound = strtoul(argv[n] + 4, NULL, 10), SleepS4 = 1;
        else if (!_stricmp(argv[n], "/keep"))
            Keep = 1;
        else if (!_strnicmp(argv[n], "/sn:", 4))
            SleepCount = strtoul(argv[n] + 4, NULL, 10), haveSn = 1;
        else if (!_stricmp(argv[n], "/two"))
            Two = 1;
        else if (!_stricmp(argv[n], "/b:own"))
            SourceB = MSGSMPL_SOURCE_OWN;
        else if (!_stricmp(argv[n], "/b:isa"))
            SourceB = MSGSMPL_SOURCE_ISA;
        else if (!_stricmp(argv[n], "/b:line"))
            SourceB = MSGSMPL_SOURCE_REPORTED;
        else
            return Usage();
    }
    if (In.Count == 0 || In.Count > MSGRULE_COUNT_MAX || (haveR && (Rounds == 0 || Rounds > SOAK_ROUNDS_MAX)) ||
        (haveM && (Minutes == 0 || Minutes > SOAK_MINUTES_MAX)) || (haveR && haveM) || Gap > SOAK_GAP_MAX ||
        (In.TimeoutMs != 0 && (In.TimeoutMs < MSGRULE_TIMEOUT_MIN || In.TimeoutMs > MSGRULE_TIMEOUT_MAX)) ||
        device > 7 || (Two && (Cycle || SleepRound != 0)) || (!Two && SourceB != 0xFFFFFFFFUL) ||
        (Keep && SleepRound == 0) || SleepCount == 0 || SleepCount > MSGRULE_RUN_COUNT_MAX ||
        (haveSn && SleepRound == 0)) {
        printf("msgsoak: /n 1 to %lu, /r 1 to %lu or /m 1 to %lu, /g 0 to %lu, /t %lu to %lu; /two not with\n"
               "         /cycle, /s3 or /s4; /b only with /two; /keep and /sn (1 to %lu) only with /s3 or /s4\n",
               MSGRULE_COUNT_MAX, SOAK_ROUNDS_MAX, SOAK_MINUTES_MAX, SOAK_GAP_MAX,
               MSGRULE_TIMEOUT_MIN, MSGRULE_TIMEOUT_MAX, MSGRULE_RUN_COUNT_MAX);
        return Usage();
    }
    for (n = 1; n < argc; n++)
        if ((!_strnicmp(argv[n], "/s3:", 4) || !_strnicmp(argv[n], "/s4:", 4)) &&
            (SleepRound == 0 || (haveR && SleepRound >= Rounds))) {
            printf("msgsoak: the sleep's round must have a round after it (/r)\n");
            return Usage();
        }
#if defined(MSGSOAK_NT3)
    if (Cycle || SleepRound != 0 || Keep) {
        printf("msgsoak: /cycle, /s3, /s4 and /keep are not in the NT 3.x build: no Plug and Play\n"
               "         and no sleeping state there\n");
        return Usage();
    }
#endif
    if (Two)
        Second = 1;
    if (!MsgProgPrivilege())
        printf("msgsoak: the load-driver privilege is not held: run as an administrator\n");

    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));
    a.Prefix = "MSGSMPL";
    a.Service = "msgsmpl";
    b.Prefix = "MSGSMPB";
    b.Service = "msgsmp2";
    a.Source = In.Source;
    b.Source = SourceB != 0xFFFFFFFFUL ? SourceB : In.Source;
    a.H = b.H = INVALID_HANDLE_VALUE;
    a.R = (ROUND *)calloc(SOAK_ROUNDS_MAX, sizeof(ROUND));
    b.R = Two ? (ROUND *)calloc(SOAK_ROUNDS_MAX, sizeof(ROUND)) : NULL;
    if (a.R == NULL || (Two && b.R == NULL)) {
        printf("msgsoak: no memory\nRESULT ERROR\n");
        return 2;
    }
    if (!Open(&a, device, 0xFFFFFFFFUL)) {
        printf("msgsoak: no test device with msgsmpl.sys opened (%lu)\nRESULT ERROR\n", GetLastError());
        return 2;
    }
    PrintDevice(&a);
    if (Two) {
        if (!Open(&b, -1, 0xFFFFFFFFUL)) {
            printf("msgsoak: no test device with msgsmp2.sys opened (%lu)\nRESULT ERROR\n", GetLastError());
            return 2;
        }
        PrintDevice(&b);
        if (a.Info.Location == b.Info.Location) {
            printf("msgsoak: the two drivers report one location\nRESULT ERROR\n");
            return 2;
        }
        printf("drivers: %s with library version %lu, %s with library version %lu%s\n", a.Name,
               a.Info.LibraryVersion, b.Name, b.Info.LibraryVersion,
               a.Info.LibraryVersion == b.Info.LibraryVersion ? " (two copies of one version)" : "");
    }
    printf("soak: %s%lu %s of %lu triggers, source %s%s%s%s, gap %lu ms%s%s%s%s", Two ? "on two devices, " : "",
           Rounds ? Rounds : Minutes, Rounds ? "rounds" : "minutes of rounds", In.Count, SourceName(a.Source),
           Two && b.Source != a.Source ? " (the second driver " : "",
           Two && b.Source != a.Source ? SourceName(b.Source) : "", Two && b.Source != a.Source ? ")" : "", Gap,
           Second ? ", second connect" : "", Cycle ? ", a cycle between rounds" : "", Load ? ", disk load" : "",
           SleepRound ? (SleepS4 ? ", hibernation" : ", standby") : "");
    if (SleepRound)
        printf(" in round %lu%s", SleepRound, Keep ? ", the connection kept across it" : "");
    if (SleepRound && haveSn)
        printf(", its runs of %lu triggers", SleepCount);
    printf("\n");
    fflush(stdout);

    Begin = GetTickCount();
    if (Load) {
        loader = StartThread(LoadThread, NULL);
        if (loader == NULL)
            LoadErrors++;
    }
    if (Two) {
        pair = StartThread(SoakThread, &b);
        if (pair == NULL) {
            printf("msgsoak: the second device's thread was not made\nRESULT ERROR\n");
            return 2;
        }
        Soak(&a, 0);
        WaitForSingleObject(pair, INFINITE);
        CloseHandle(pair);
    } else {
        Soak(&a, 1);
    }
    if (loader != NULL) {
        InterlockedExchange((PLONG)&LoadStop, 1);
        WaitForSingleObject(loader, INFINITE);
        CloseHandle(loader);
    }
    if (a.H != INVALID_HANDLE_VALUE)
        CloseHandle(a.H);
    if (b.H != INVALID_HANDLE_VALUE)
        CloseHandle(b.H);

    if (a.NotApplicable) {
        printf("RESULT NOT APPLICABLE\n  msi4nt refused the connect: this is a clean-refusal row\n");
        return 6;
    }
    if (Two) {
        unsigned long k;

        for (k = 1; k <= a.Rounds; k++)
            PrintRound(&a, k, "MSGSMPL ");
        for (k = 1; k <= b.Rounds; k++)
            PrintRound(&b, k, "MSGSMPB ");
        PrintTotals(&a, "MSGSMPL ");
        PrintTotals(&b, "MSGSMPB ");
        a.S.PairAsked = 1;
        a.S.PairOverlapMs = Overlap(&a, &b);
        printf("pair: the two drivers' rounds overlapped for %lu ms\n", a.S.PairOverlapMs);
        if (b.NotApplicable)
            b.Error = 1;
        vb = Verdict(&b);
    } else {
        PrintTotals(&a, "");
    }
    if (Cycle)
        printf("cycles: %lu asked, %lu refused, %lu not back\n", a.S.CyclesAsked, a.S.CyclesRefused,
               a.S.CyclesLost);
    if (Load) {
        printf("load: %lu writes and reads of 64 KB compared, %lu errors", LoadOps, LoadErrors);
        if (LoadErrors)
            printf(" (the first %lu)", LoadFirstError);
        printf("\n");
    }
    va = Verdict(&a);
    v = va;
    if (va == MSGRULE_SOAK_ERROR || vb == MSGRULE_SOAK_ERROR)
        v = MSGRULE_SOAK_ERROR;
    else if (va == MSGRULE_SOAK_FAIL || vb == MSGRULE_SOAK_FAIL)
        v = MSGRULE_SOAK_FAIL;
    else if (va == MSGRULE_SOAK_INCOMPLETE || vb == MSGRULE_SOAK_INCOMPLETE)
        v = MSGRULE_SOAK_INCOMPLETE;
    else if (va == MSGRULE_SOAK_QUALIFIED || vb == MSGRULE_SOAK_QUALIFIED)
        v = MSGRULE_SOAK_QUALIFIED;
    switch (v) {
    case MSGRULE_SOAK_PASS:
        printf("RESULT PASS\n");
        rc = 0;
        break;
    case MSGRULE_SOAK_QUALIFIED:
        printf("RESULT QUALIFIED\n"
               "  delivery checks passed; the duplicate-dispatch check is unresolved without\n"
               "  independent evidence of the messages the device sent\n");
        rc = 5;
        break;
    case MSGRULE_SOAK_INCOMPLETE:
        printf("RESULT INCOMPLETE\n  a leg that was asked for could not be made; this is not a pass\n");
        rc = 3;
        break;
    case MSGRULE_SOAK_FAIL:
        printf("RESULT FAIL\n");
        if (a.RefusedRound != 0 || b.RefusedRound != 0)
            printf("  a message was lost; its connection was quarantined, and the device's interrupts\n"
                   "  stay stopped until the restart\n");
        rc = 1;
        break;
    default:
        printf("RESULT ERROR\n");
        rc = 2;
        break;
    }
    return rc;
}
