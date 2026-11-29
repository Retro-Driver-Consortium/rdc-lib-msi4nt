/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msgping.c - connect a test device's MSI through msi4nt, make it
 * interrupt 1000 times, count, and disconnect (design record 02,
 * sections 2.2 and 5). The run itself is in the driver, msgsmpl.sys,
 * installed on the test device with msgsmpl.inf; this program asks for
 * it and prints what came back.
 *
 *   msgping [/own | /isa] [/noisa] [/irq:N[,N...]] [/nofallback] [/n:<triggers>] [/t:<ms>]
 *           [/w:<messages wanted>] [/d:<device 0-7>]
 *
 *   /own    try the device's own line as private, then ISA
 *   /isa    use an ISA claim only
 *   /noisa  use an acceptable own line only
 *   /irq    pre-claim from the listed IRQs, in order
 *   by default, try a device-exclusive line before ISA
 *   /n     1 to 100000 triggers (1000); /t 10 to 10000 ms for one
 *          delivery (1000)
 *   /attach is reserved: attach mode is unsupported in this release, and
 *          no run is made
 *   /hold:<seconds>  no run either: the device is opened as always and the
 *          handle kept open and idle for 1 to 600 seconds, for whoever
 *          wants to see what Windows does with a removal it asks for
 *          politely while a handle is open (it is refused; exit code 3)
 *
 * A run can be ended from outside: Ctrl+C, the device disabled or
 * removed, the system going to sleep. The driver then disconnects first
 * and the run fails, with the reason printed.
 *
 * Exit code: 0 pass through msi4nt; 4 msi4nt refused and the run passed
 * over the device's own line (the fallback); 5 qualified, which is not a
 * pass: through msi4nt every delivery check passed, and the check that
 * the routine is entered once for a message could not be made, because
 * the device may send a message twice (the e1000e back-end) and the
 * routine was entered without a cause; 1 fail; 2 no device, no answer, a
 * parameter the driver refuses, or /attach; 3 /hold: the handle was held
 * and no run was made.
 */

#include <windows.h>
#include <winioctl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MSGSMPL_NAMES
#include "msgsmpl.h"
#include "msgrule.h"
#include "msgprog.h"

#define PIT_HZ 1193182.0
#define MSGPING_HOLD_MAX 600UL

/* The time-stamp counter's rate from one calibration; 0 when it is not
   usable (the window is some 20 ms: 24000 ticks). */
static double Rate(const MSGSMPL_PING_OUT *o, int k)
{
    double tsc = o->CalTscHigh[k] * 4294967296.0 + o->CalTscLow[k];

    if (o->CalTicks[k] < 12000 || o->CalTicks[k] > 60000 || tsc <= 0)
        return 0;
    return tsc * PIT_HZ / o->CalTicks[k];
}

static const char *EnableName(unsigned long e)
{
    return e == MSGRULE_ENABLE_CLEAR ? "clear" : e == MSGRULE_ENABLE_SET ? "SET" : "not known";
}

static int Run(HANDLE h, const MSGSMPL_PING_REQUEST *request, const char *what, ULONG mode)
{
    MSGSMPL_PING_OUT o;
    DWORD got;
    double r0, r1, rate, sum;
    MSGSMPL_PING_REQUEST run;
    unsigned long verdict;

    if (!MsgRuleCheckPingRequest(&request->In, request->In.Size, &run)) {
        printf("%s: a parameter is outside its limits (/n 1 to %lu, /t %lu to %lu, /w 1 to %lu)\n",
               what, MSGRULE_COUNT_MAX, MSGRULE_TIMEOUT_MIN, MSGRULE_TIMEOUT_MAX, MSGRULE_WANTED_MAX);
        return 2;
    }
    memset(&o, 0, sizeof(o));
    if (!DeviceIoControl(h, IOCTL_MSGSMPL_PING, (void *)request, request->In.Size, &o, sizeof(o), &got,
                         NULL) || got != sizeof(o) || o.Size != sizeof(o)) {
        printf("%s: the driver made no run (%lu)\n", what, GetLastError());
        return 2;
    }
    if (o.ClaimStatus == 0 && o.ClaimIrq != 0)
        printf("%s: claim OK (IRQ %lu)", what, o.ClaimIrq);
    else if (o.ClaimStatus == 0 && o.Path == MSGSMPL_PATH_MSI && mode != MSGSMPL_MODE_NATIVE)
        printf("%s: claim OK (connection uses own line)", what);
    else if (o.ClaimStatus == 0)
        printf("%s: claim IRQ unreported", what);
    else
        printf("%s: claim %s", what, MsgSmplStatusName(o.ClaimStatus));
    printf(", connect %s, path %s\n", MsgSmplStatusName(o.ConnectStatus),
           o.Path == MSGSMPL_PATH_MSI ? "msi4nt" : o.Path == MSGSMPL_PATH_INTX ? "INTx fallback"
                                                                               : "none");
    if (o.Path == MSGSMPL_PATH_MSI && o.ClaimIrq != 0)
        printf("%s: route ISA IRQ %lu\n", what, o.ClaimIrq);
    else if (o.Path == MSGSMPL_PATH_MSI)
        printf("%s: route %s\n", what, mode == MSGSMPL_MODE_NATIVE ? "native MSI" : "own line");
    else if (o.Path == MSGSMPL_PATH_INTX)
        printf("%s: route INTx fallback\n", what);
    else
        printf("%s: route none\n", what);
    if (o.End != MSGSMPL_END_COMPLETE)
        printf("%s: ended early: %s\n", what, MsgSmplEndName(o.End));
    if (o.Path == MSGSMPL_PATH_NONE) {
        if (o.IntxDisable == 1)
            printf("%s: no fallback: Interrupt Disable did not clear\n", what);
        else if (o.FallbackNtStatus != 0)
            printf("%s: the fallback did not connect (%08lx)\n", what, o.FallbackNtStatus);
        printf("%s: disconnect %s%s, enable after %s (MSI %s, MSI-X %s)\n", what,
               MsgSmplStatusName(o.DisconnectStatus), o.Quarantined ? ", QUARANTINED" : "",
               EnableName(o.EnableAfter), MsgSmplWalkName(o.MsiWalk), MsgSmplWalkName(o.MsixWalk));
        return 1;
    }
    printf("%s: vector %lxh, IRQL %lu, affinity %08lx, run on processor %lu", what, o.Vector,
           o.Irql, o.Affinity, o.Processor);
    if (o.Path == MSGSMPL_PATH_MSI)
        printf(", granted %lu, address %08lx (LAPIC ID %lu), data %04lx", o.Granted, o.Address,
               (o.Address >> 12) & 0xFF, o.Data);
    printf("\n");
    printf("%s: sent %lu, delivered %lu, lost %lu, duplicate %lu, late %lu\n", what,
           o.Sent, o.Delivered, o.Lost, o.Duplicates, o.Late);
    printf("%s: routine entries %lu, with the device's cause %lu, without %lu\n", what, o.Entries,
           o.Owned, o.Entries - o.Owned);
    if (o.Path == MSGSMPL_PATH_MSI && o.Empty != 0)
        printf("%s: %lu without a cause are not counted as duplicates and not excused: this device\n"
               "%s: may send a message again while a cause is pending, and the driver cannot tell\n"
               "%s: that from the routine entered twice for one message\n", what, o.Empty, what, what);
    r0 = Rate(&o, 0);
    r1 = Rate(&o, 1);
    rate = (r0 + r1) / 2;
    if (!o.TimeValid) {
        /* a time-stamp counter is one processor's: no figure across two */
        printf("%s: latency not measured (%lu of %lu deliveries taken on another processor than %lu)\n",
               what, o.OtherProcessor, o.Delivered, o.Processor);
    } else if (o.Delivered == 0 || r0 == 0 || r1 == 0 || r0 > r1 * 1.05 || r1 > r0 * 1.05) {
        printf("%s: latency not measured (clock %.0f and %.0f counts/s)\n", what, r0, r1);
    } else {
        sum = o.SumTscHigh * 4294967296.0 + o.SumTscLow;
        printf("%s: latency min %.1f avg %.1f max %.1f us (clock %.0f counts/s)\n", what,
               o.MinTsc * 1e6 / rate, sum / o.Delivered * 1e6 / rate, o.MaxTsc * 1e6 / rate, rate);
    }
    printf("%s: bus master %lu; in 100 ms masked, before the disconnect: the device's cause %lu, "
           "other entries %lu\n", what, o.BusMaster, o.QuietOwned, o.QuietEntries - o.QuietOwned);
    printf("%s: disconnect %s%s, release %s, enable after %s (MSI %s, MSI-X %s)\n", what,
           MsgSmplStatusName(o.DisconnectStatus), o.Quarantined ? ", QUARANTINED" : "",
           MsgSmplStatusName(o.ReleaseStatus), EnableName(o.EnableAfter), MsgSmplWalkName(o.MsiWalk),
           MsgSmplWalkName(o.MsixWalk));
    /* the driver's verdict, and the same rule applied here to what it sent:
       both must say the same, or the run fails */
    verdict = MsgRuleVerdict(&o, run.In.Count);
    if (o.Pass != verdict || verdict == MSGRULE_VERDICT_FAIL)
        return 1;
    if (verdict == MSGRULE_VERDICT_QUALIFIED)
        return 5;
    return o.Path == MSGSMPL_PATH_MSI ? 0 : 4;
}

/* Two runs' results as one: an error or a failure before anything, then
   qualified, then the first. */
static int Worse(int a, int b)
{
    if (a == 2 || b == 2)
        return 2;
    if (a == 1 || b == 1)
        return 1;
    if (a == 5 || b == 5)
        return 5;
    return a;
}

static int HasOption(int argc, char **argv, const char *prefix)
{
    int n;

    for (n = 1; n < argc; n++)
        if (!_strnicmp(argv[n], prefix, strlen(prefix)))
            return 1;
    return 0;
}

int main(int argc, char **argv)
{
    MSGSMPL_PING_REQUEST request;
    MSGSMPL_PING_IN *in = &request.In;
    MSGSMPL_INFO info;
    HANDLE h = INVALID_HANDLE_VALUE;
    char name[32];
    DWORD got;
    ULONG most, hold = 0;
    int n, device = -1, rc, attach = 0;

    memset(&request, 0, sizeof(request));
    in->Size = sizeof(*in);
    for (n = 1; n < argc; n++) {
        if (!_stricmp(argv[n], "/own")) {
            if (MsgRulePingRoute(&request, MSGSMPL_SOURCE_OWN) < 0)
                goto bad_route;
        } else if (!_stricmp(argv[n], "/isa")) {
            if (MsgRulePingRoute(&request, MSGSMPL_SOURCE_ISA) < 0)
                goto bad_route;
        } else if (!_stricmp(argv[n], "/noisa")) {
            in->Flags |= MSGSMPL_PING_NO_ISA;
        } else if (!_strnicmp(argv[n], "/irq:", 5)) {
            if (MsgRulePingIrqs(&request, argv[n] + 5) < 0)
                goto bad_route;
        } else if (!_stricmp(argv[n], "/attach"))
            attach = 1;
        else if (!_stricmp(argv[n], "/nofallback"))
            in->Flags |= MSGSMPL_PING_NO_FALLBACK;
        else if (!_strnicmp(argv[n], "/n:", 3))
            in->Count = strtoul(argv[n] + 3, NULL, 10);
        else if (!_strnicmp(argv[n], "/t:", 3))
            in->TimeoutMs = strtoul(argv[n] + 3, NULL, 10);
        else if (!_strnicmp(argv[n], "/w:", 3))
            in->Wanted = strtoul(argv[n] + 3, NULL, 10);
        else if (!_strnicmp(argv[n], "/d:", 3))
            device = atoi(argv[n] + 3);
        else if (!_strnicmp(argv[n], "/hold:", 6))
            hold = strtoul(argv[n] + 6, NULL, 10);
        else {
            printf("msgping [/own | /isa] [/noisa] [/irq:N[,N...]] [/nofallback] [/n:<triggers>] [/t:<ms>] "
                   "[/w:<messages>] [/d:<device 0-7>] | /hold:<seconds> [/d:<device 0-7>]\n"
                   "/irq accepts 3, 4, 5, 6, 7, 10 and 11 in the order you give.\n");
            return 2;
        }
    }
    if ((in->Flags & MSGSMPL_PING_NO_ISA) &&
        (in->Source == MSGSMPL_SOURCE_ISA || request.CandidateCount != 0))
        goto bad_route;
    if (HasOption(argc, argv, "/hold:") && (hold == 0 || hold > MSGPING_HOLD_MAX)) {
        printf("msgping: /hold takes 1 to %lu seconds\n", MSGPING_HOLD_MAX);
        return 2;
    }
    if (attach) {
        /* before any device is opened: nothing here can be read as an
           attach-mode result */
        printf("msgping: attach mode is reserved; unsupported in this release\n");
        return 2;
    }
    if (in->Count == 0 || in->Count > MSGRULE_COUNT_MAX) {
        if (in->Count != 0 || HasOption(argc, argv, "/n:")) {
            printf("msgping: /n takes 1 to %lu\n", MSGRULE_COUNT_MAX);
            return 2;
        }
    }
    if (!MsgProgPrivilege())
        printf("msgping: the load-driver privilege is not held: run as an administrator\n");
    for (n = 0; n < MSGSMPL_MAX_DEVICES && h == INVALID_HANDLE_VALUE; n++) {
        if (device >= 0 && n != device)
            continue;
        sprintf(name, "\\\\.\\MSGSMPL%d", n);
        h = MsgProgOpen(name);
#if defined(MSGPING_DIAG)
        /* the NT 3.1 build's diagnosis (design record 11, section 11) */
        if (h == INVALID_HANDLE_VALUE)
            printf("msgping: open %s: error %lu\n", name, GetLastError());
#endif
    }
    if (h == INVALID_HANDLE_VALUE) {
        printf("msgping: no test device with msgsmpl.sys opened (%lu)\n", GetLastError());
        printf("RESULT ERROR\n");
        return 2;
    }
    if (!DeviceIoControl(h, IOCTL_MSGSMPL_INFO, NULL, 0, &info, sizeof(info), &got, NULL) ||
        got != sizeof(info) || info.Size != sizeof(info)) {
        printf("msgping: the driver did not answer (%lu)\n", GetLastError());
        printf("RESULT ERROR\n");
        return 2;
    }
    printf("device %s: ", name + 4);
    if (info.Location != MSGSMPL_NOT_READ)
        printf("%02lx:%02lx.%lx ", info.Location >> 8, (info.Location >> 3) & 0x1F, info.Location & 7);
    printf("%04lx:%04lx, back-end %s\n", info.Id & 0xFFFF, info.Id >> 16,
           info.Backend == MSGSMPL_BACKEND_EDU ? "edu"
           : info.Backend == MSGSMPL_BACKEND_E1000E ? "e1000e" : "none");
    printf("msi4nt: version %lu, initialise %s, mode %s; query %s: MSI %lu, MSI-X %lu\n",
           info.LibraryVersion, MsgSmplStatusName(info.InitStatus), MsgSmplModeName(info.Mode),
           MsgSmplStatusName(info.QueryStatus), info.MsiMessages, info.MsixMessages);
    if (info.Repeats)
        printf("device: it may send a message again while a cause is pending; a run through\n"
               "        msi4nt that meets such entries is QUALIFIED, not a pass\n");
    if (info.Quarantined)
        printf("driver: a connection was quarantined in this boot; no run until the restart\n");
    else if (info.Resident)
        printf("driver: it stays loaded until the restart (a kept claim, or a claim or a\n"
               "        release that a stop, a removal or a sleep did not wait for)\n");
    if (info.LineValid)
        printf("line: vector %lxh, IRQL %lu, %s, %s\n", info.LineVector, info.LineIrql,
               info.LineLatched ? "latched" : "level", info.LineShare == 3 ? "shared"
               : info.LineShare == 1 ? "device exclusive" : "other disposition");
    else
        printf("line: none\n");

    if (hold != 0) {
        /* no run: the handle kept open and idle, and whether the driver
           still answers through it afterwards */
        printf("hold: the handle is kept open for %lu s; no run is made\n", hold);
        fflush(stdout);
        Sleep(hold * 1000);
        printf("hold: %lu s over; the driver %s through the handle\n", hold,
               DeviceIoControl(h, IOCTL_MSGSMPL_INFO, NULL, 0, &info, sizeof(info), &got, NULL) &&
               got == sizeof(info) ? "still answers" : "no longer answers");
        CloseHandle(h);
        printf("RESULT HELD\n");
        return 3;
    }
    rc = Run(h, &request, "run 1", info.Mode);
    most = info.MsiMessages > info.MsixMessages ? info.MsiMessages : info.MsixMessages;
    if ((rc == 0 || rc == 5) && in->Wanted == 0 && most > 1) {
        /* the device has several messages: ask for all, test what is granted */
        in->Wanted = most;
        rc = Worse(rc, Run(h, &request, "run 2", info.Mode));
    }
    CloseHandle(h);
    if (rc == 5)
        printf("RESULT QUALIFIED\n"
               "  delivery checks passed; the duplicate-dispatch check is unresolved without\n"
               "  independent evidence of the messages the device sent\n");
    else
        printf(rc == 0 ? "RESULT PASS\n" : rc == 4 ? "RESULT FALLBACK PASS\n"
               : rc == 1 ? "RESULT FAIL\n" : "RESULT ERROR\n");
    return rc;

bad_route:
    printf("msgping: incompatible route options or invalid /irq list (use 3, 4, 5, 6, 7, 10 or 11)\n");
    return 2;
}
