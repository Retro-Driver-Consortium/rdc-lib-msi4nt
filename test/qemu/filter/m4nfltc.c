/* SPDX-License-Identifier: MPL-2.0 */
/*
 * m4nfltc.c - TEST SCAFFOLDING, in no release: the console program of the
 * test filter m4nflt.sys (m4nflt.c; docs/contributing/build-and-test.md,
 * "The test filter"). Each call sends the filter one command or reads its
 * log, and one more verb asks the system to sleep.
 *
 *   m4nfltc arm stop|remove|qsys|qdev [n]   the filter fails the next n (1)
 *                                           query-stop, query-remove, system
 *                                           query-power or device query-power
 *   m4nfltc report failed|changed|both      the filter reports that device
 *                                           state to Windows, once; the
 *                                           program then waits twelve seconds
 *   m4nfltc move mem | irq <n>|other | off  armed at the filter for the next
 *                                           resource requirements, which the
 *                                           function driver's test build
 *                                           changes (m4nreq.h); the filter
 *                                           passes that request on unchanged
 *   m4nfltc power d0|d1|d2|d3               the filter asks for that device
 *                                           power state itself
 *   m4nfltc cut gone|dark|eject             the filter switches off the slot
 *                                           of the PCI Express port above
 *                                           the device: gone, the emulator
 *                                           completes its hot-unplug; dark,
 *                                           the device stays without power;
 *                                           eject (i440FX): the emulator's
 *                                           ACPI hot-plug controller ejects
 *                                           the device's slot (Windows is
 *                                           not told: msginst -s has it look
 *                                           at the bus again)
 *   m4nfltc hold <ms> [d0]                  the filter holds the next device
 *                                           set-power below D0 that long; d0:
 *                                           the next one to D0, which a
 *                                           remove overtakes (m4nflt.h)
 *   m4nfltc chain                           the filter asks for D0 and, as
 *                                           that request comes back up
 *                                           through it, for D3 at once
 *   m4nfltc keeprun <seconds>               not the filter's: runs of 100000
 *                                           triggers asked of the samples'
 *                                           driver (\\.\MSGSMPL0) with the
 *                                           connection to be kept across a
 *                                           sleep (MSGSMPL_PING_KEEP), back
 *                                           to back until one was cut or
 *                                           kept across one, failed, or the
 *                                           seconds are over; that run's
 *                                           result
 *   m4nfltc log [all] [keep]                the requests the filter was sent
 *                                           (all: the others too; keep: the
 *                                           log is not emptied)
 *   m4nfltc sleep standby|hibernate         SetSuspendState, not forced: a
 *                                           driver that fails the query stops
 *                                           it. Returns when the system is
 *                                           awake again, or was never asleep.
 *   m4nfltc disable|enable <instance ID>    Device Manager's Disable or
 *                                           Enable of every present device
 *                                           whose instance ID begins so; the
 *                                           filter has no part in it
 *   m4nfltc bg <file> <command ...>         starts the command and leaves it
 *                                           running, its output in the file
 *
 * Exit code: 0 done (sleep: the system slept and woke); 1 sleep: the system
 * refused, with its error; disable, enable: not done, a veto included;
 * 2 no filter, a command the filter refused, or wrong arguments.
 */

#include <windows.h>
#include <winioctl.h>
#include <setupapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "m4nflt.h"
#include "msgsmpl.h"

#define REPORT_WAIT_S 12

typedef BOOLEAN (WINAPI *SUSPEND)(BOOLEAN Hibernate, BOOLEAN ForceCritical, BOOLEAN DisableWakeEvent);

static int Usage(void)
{
    printf("m4nfltc arm stop|remove|qsys|qdev [n] | report failed|changed|both | move mem|irq <n>|off\n"
           "        | power d0..d3 | cut gone|dark|eject | hold <ms> | log [all] [keep]\n"
           "        | sleep standby|hibernate | disable|enable <id> | chain | hold <ms> d0\n"
           "        | keeprun <seconds>\n");
    return 2;
}

/* "keeprun": what msgsoak /keep asks of the samples' driver in its
   sleep's round, without the sleep, which the row's other commands make
   (a set-power from the filter). Only what does not vary from run to run
   is printed. */
static int KeepRun(unsigned long seconds)
{
    static const char *ends[] = { "by itself", "cancelled", "the device's power request", "a stop or removal asked",
                                  "the device removed", "the run's time limit", "the device not at rest",
                                  "the re-arm failed" };
    HANDLE token, h;
    TOKEN_PRIVILEGES tp;
    MSGSMPL_PING_IN in;
    MSGSMPL_PING_OUT o;
    DWORD got, start = GetTickCount();
    unsigned long runs = 0;

    /* the samples' driver opens only for a holder of the load-driver privilege */
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) {
        tp.PrivilegeCount = 1;
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        if (LookupPrivilegeValueA(NULL, "SeLoadDriverPrivilege", &tp.Privileges[0].Luid))
            AdjustTokenPrivileges(token, FALSE, &tp, 0, NULL, NULL);
        CloseHandle(token);
    }
    h = CreateFileA("\\\\.\\MSGSMPL0", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        printf("keeprun: the samples' driver does not open (%lu)\n", GetLastError());
        return 2;
    }
    for (;;) {
        memset(&in, 0, sizeof(in));
        memset(&o, 0, sizeof(o));
        in.Size = sizeof(in);
        in.Source = MSGSMPL_SOURCE_OWN;
        in.Count = 100000;
        in.Flags = MSGSMPL_PING_KEEP;
        if (!DeviceIoControl(h, IOCTL_MSGSMPL_PING, &in, sizeof(in), &o, sizeof(o), &got, NULL)) {
            printf("keeprun: the driver made no run (%lu), after %lu run(s)\n", GetLastError(), runs);
            CloseHandle(h);
            return 2;
        }
        runs++;
        if (o.Sleeps != 0 || o.End != MSGSMPL_END_COMPLETE || o.Pass != 1 || o.Sent != in.Count ||
            GetTickCount() - start >= seconds * 1000)
            break;
    }
    CloseHandle(h);
    printf("keeprun: the last run ended %s; path %s, connect status %lu\n",
           o.End < sizeof(ends) / sizeof(ends[0]) ? ends[o.End] : "?",
           o.Path == MSGSMPL_PATH_MSI ? "msi4nt" : o.Path == MSGSMPL_PATH_INTX ? "INTx" : "none", o.ConnectStatus);
    printf("keeprun: sent %s, delivered %s, lost %lu, duplicate %lu, late %lu\n",
           o.Sent == in.Count ? "all 100000" : "fewer than 100000", o.Delivered == o.Sent ? "all sent" : "FEWER THAN SENT",
           o.Lost, o.Duplicates, o.Late);
    if (o.Sleeps != 0)
        printf("keeprun: the connection kept across %lu sleep(s); re-arm status %lu; vector and data after it %s\n",
               o.Sleeps, o.ReArmStatus,
               o.VectorAfter == o.Vector && o.DataAfter == o.Data ? "the connect's" : "NOT the connect's");
    else
        printf("keeprun: the connection kept across no sleep\n");
    printf("keeprun: disconnect status %lu%s; MSI and MSI-X Enable after it: %s; verdict %s\n", o.DisconnectStatus,
           o.Quarantined ? ", QUARANTINED" : "", o.EnableAfter == 0 ? "clear" : o.EnableAfter == 1 ? "SET" : "not known",
           o.Pass == 1 ? "pass" : o.Pass == 2 ? "qualified" : "FAIL");
    return (o.Pass == 1 && o.Sleeps != 0) ? 0 : 1;
}

static int Pick(const char *arg, const char *names[], int count)
{
    int n;

    for (n = 0; n < count; n++)
        if (!_stricmp(arg, names[n]))
            return n;
    return -1;
}

/* The shutdown privilege, which a request to sleep needs. */
static void Privilege(void)
{
    HANDLE token;
    TOKEN_PRIVILEGES tp;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return;
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (LookupPrivilegeValueA(NULL, "SeShutdownPrivilege", &tp.Privileges[0].Luid))
        AdjustTokenPrivileges(token, FALSE, &tp, 0, NULL, NULL);
    CloseHandle(token);
}

/* Windows 2000 tells the user of a sleep that a driver refused with a
   dialog ("System Standby Failed"), and asks for no other sleep while it
   is on the screen. Its words name the device whose driver refused, so
   they are printed; then the dialog is closed. */
static int FlDialogs;

static BOOL CALLBACK Words(HWND window, LPARAM unused)
{
    char kind[32], text[500];

    (void)unused;
    if (GetClassNameA(window, kind, sizeof(kind)) && !_stricmp(kind, "Static") &&
        GetWindowTextA(window, text, sizeof(text)) > 0)
        printf("m4nfltc: it says: %s\n", text);
    return TRUE;
}

static BOOL CALLBACK Top(HWND window, LPARAM unused)
{
    char kind[32], title[200];

    (void)unused;
    if (!IsWindowVisible(window) || !GetClassNameA(window, kind, sizeof(kind)) || strcmp(kind, "#32770") ||
        GetWindowTextA(window, title, sizeof(title)) <= 0 || strstr(title, "Failed") == NULL)
        return TRUE;
    printf("m4nfltc: the system shows a dialog, \"%s\"\n", title);
    EnumChildWindows(window, Words, 0);
    PostMessageA(window, WM_CLOSE, 0, 0);
    printf("m4nfltc: the dialog is closed\n");
    FlDialogs++;
    return TRUE;
}

static int Sleeps(const char *kind)
{
    static const char *kinds[] = { "standby", "hibernate" };
    HMODULE lib;
    SUSPEND suspend;
    int n, k = Pick(kind, kinds, 2);
    DWORD error;

    if (k < 0)
        return Usage();
    EnumWindows(Top, 0);                /* one left from an earlier refusal */
    FlDialogs = 0;
    lib = LoadLibraryA("powrprof.dll");
    suspend = lib ? (SUSPEND)GetProcAddress(lib, "SetSuspendState") : NULL;
    if (suspend == NULL) {
        printf("m4nfltc: no SetSuspendState in powrprof.dll (%lu)\n", GetLastError());
        return 2;
    }
    Privilege();
    SetLastError(0);
    if (suspend((BOOLEAN)k, FALSE, FALSE)) {
        printf("m4nfltc: the system was asked for %s, not forced, and is awake again\n", kinds[k]);
        return 0;
    }
    error = GetLastError();
    printf("m4nfltc: the system did not go to %s (error %lu)\n", kinds[k], error);
    for (n = 0; n < 10 && FlDialogs == 0; n++) {
        EnumWindows(Top, 0);
        if (FlDialogs == 0)
            Sleep(500);
    }
    return 1;
}

/* A command started and left running, its output in a file: for a program
   that has to be there while the next command of the list runs. Of this
   process's handles it inherits the file and no other: the list's own
   output file must not stay open in it. */
static int Background(int argc, char **argv)
{
    static char line[1024];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    SECURITY_ATTRIBUTES sa;
    HANDLE file;
    int n;

    line[0] = 0;
    for (n = 3; n < argc; n++) {
        if (strlen(line) + strlen(argv[n]) + 2 > sizeof(line))
            return Usage();
        strcat(line, argv[n]);
        strcat(line, n + 1 < argc ? " " : "");
    }
    SetHandleInformation(GetStdHandle(STD_INPUT_HANDLE), HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(GetStdHandle(STD_OUTPUT_HANDLE), HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(GetStdHandle(STD_ERROR_HANDLE), HANDLE_FLAG_INHERIT, 0);
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = NULL;
    sa.bInheritHandle = TRUE;
    file = CreateFileA(argv[2], GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        printf("m4nfltc: no file %s (%lu)\n", argv[2], GetLastError());
        return 2;
    }
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = INVALID_HANDLE_VALUE;
    si.hStdOutput = si.hStdError = file;
    if (!CreateProcessA(NULL, line, NULL, NULL, TRUE, DETACHED_PROCESS, NULL, NULL, &si, &pi)) {
        printf("m4nfltc: not started (%lu)\n", GetLastError());
        CloseHandle(file);
        return 2;
    }
    CloseHandle(file);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    printf("m4nfltc: started and left running, its output in %s\n", argv[2]);
    return 0;
}

typedef DWORD (WINAPI *CM_ABLE)(DWORD DevInst, ULONG Flags);
/* CM_DISABLE_UI_NOT_OK, as the configuration manager documents it: a veto
   is returned and no dialog is shown (Windows 2000 shows one otherwise,
   and the call waits for it). */
#define CM_DISABLE_NO_UI 0x00000004

/* Device Manager's Disable or Enable for every present device whose
   instance ID begins with Id, asked of the configuration manager
   directly (CM_Disable_DevNode, CM_Enable_DevNode), so that its answer
   can be printed: 0 done, 23 the removal was vetoed. A disable is a
   removal asked for politely: Windows queries first, and cancels when
   the query is refused. */
static int Able(const char *id, int enable)
{
    HMODULE lib = LoadLibraryA("setupapi.dll");
    CM_ABLE able = lib ? (CM_ABLE)GetProcAddress(lib, enable ? "CM_Enable_DevNode" : "CM_Disable_DevNode")
                       : NULL;
    HDEVINFO set = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    SP_DEVINFO_DATA dev;
    char name[400];
    DWORD k, r;
    int found = 0, rc = 0;

    if (able == NULL || set == INVALID_HANDLE_VALUE) {
        printf("m4nfltc: no configuration manager call (%lu)\n", GetLastError());
        return 2;
    }
    dev.cbSize = sizeof(dev);
    for (k = 0; SetupDiEnumDeviceInfo(set, k, &dev); k++) {
        if (!SetupDiGetDeviceInstanceIdA(set, &dev, name, sizeof(name), NULL) ||
            _strnicmp(name, id, strlen(id)))
            continue;
        found++;
        r = able(dev.DevInst, enable ? 0 : CM_DISABLE_NO_UI);
        printf("m4nfltc: %s %s: %s (configuration manager code %lu)\n", enable ? "enable" : "disable",
               name, r == 0 ? "done" : r == 23 ? "the removal was vetoed" : "not done", r);
        if (r != 0)
            rc = 1;
    }
    SetupDiDestroyDeviceInfoList(set);
    if (!found) {
        printf("m4nfltc: no present device begins with %s\n", id);
        return 2;
    }
    return rc;
}

int main(int argc, char **argv)
{
    static const char *arms[] = { "stop", "remove", "qsys", "qdev" };
    static const char *reports[] = { "", "failed", "changed", "both" };
    static const char *moves[] = { "off", "mem", "irq" };
    static const char *states[] = { "d0", "d1", "d2", "d3" };
    static const char *cuts[] = { "", "gone", "dark", "eject" };
    static char text[M4NFLT_LOG_SIZE + 128];
    M4NFLT_CMD c;
    HANDLE h;
    DWORD got, flags = 0;
    char *line, *next;
    int n, all = 0, log = 0;

    if (argc < 2)
        return Usage();
    if (!_stricmp(argv[1], "sleep"))
        return argc == 3 ? Sleeps(argv[2]) : Usage();
    if (!_stricmp(argv[1], "disable") || !_stricmp(argv[1], "enable"))
        return argc == 3 ? Able(argv[2], !_stricmp(argv[1], "enable")) : Usage();
    if (!_stricmp(argv[1], "bg"))
        return argc >= 4 ? Background(argc, argv) : Usage();
    if (!_stricmp(argv[1], "keeprun"))
        return argc == 3 ? KeepRun(strtoul(argv[2], NULL, 10)) : Usage();
    memset(&c, 0, sizeof(c));
    if (!_stricmp(argv[1], "arm") && argc >= 3 && argc <= 4 && (n = Pick(argv[2], arms, 4)) >= 0) {
        c.Op = M4NFLT_OP_ARM;
        c.A = n;
        c.B = argc == 4 ? strtoul(argv[3], NULL, 10) : 1;
    } else if (!_stricmp(argv[1], "report") && argc == 3 && (n = Pick(argv[2], reports, 4)) > 0) {
        c.Op = M4NFLT_OP_REPORT;
        c.A = n;
    } else if (!_stricmp(argv[1], "move") && argc >= 3 && (n = Pick(argv[2], moves, 3)) >= 0 &&
               argc == (n == M4NFLT_MOVE_IRQ ? 4 : 3)) {
        c.Op = M4NFLT_OP_MOVE;
        c.A = n;
        c.B = n != M4NFLT_MOVE_IRQ ? 0 : !_stricmp(argv[3], "other") ? M4NFLT_IRQ_OTHER : strtoul(argv[3], NULL, 10);
    } else if (!_stricmp(argv[1], "power") && argc == 3 && (n = Pick(argv[2], states, 4)) >= 0) {
        c.Op = M4NFLT_OP_POWER;
        c.A = n;
    } else if (!_stricmp(argv[1], "cut") && argc == 3 && (n = Pick(argv[2], cuts, 4)) > 0) {
        c.Op = M4NFLT_OP_CUT;
        c.A = n;
    } else if (!_stricmp(argv[1], "hold") && (argc == 3 || (argc == 4 && !_stricmp(argv[3], "d0")))) {
        c.Op = M4NFLT_OP_HOLD;
        c.A = strtoul(argv[2], NULL, 10);
        c.B = argc == 4 ? M4NFLT_HOLD_D0_LATE : M4NFLT_HOLD_DX;
    } else if (!_stricmp(argv[1], "chain") && argc == 2) {
        c.Op = M4NFLT_OP_CHAIN;
    } else if (!_stricmp(argv[1], "log")) {
        log = 1;
        for (n = 2; n < argc; n++) {
            if (!_stricmp(argv[n], "all"))
                all = 1;
            else if (!_stricmp(argv[n], "keep"))
                flags |= M4NFLT_LOG_KEEP;
            else
                return Usage();
        }
    } else {
        return Usage();
    }
    h = CreateFileA(M4NFLT_WIN32_NAME, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        printf("m4nfltc: the test filter is not loaded (%lu)\n", GetLastError());
        return 2;
    }
    if (!log) {
        if (!DeviceIoControl(h, IOCTL_M4NFLT_CMD, &c, sizeof(c), NULL, 0, &got, NULL)) {
            printf("m4nfltc: the filter refused the command (%lu)\n", GetLastError());
            CloseHandle(h);
            return 2;
        }
        CloseHandle(h);
        if (c.Op == M4NFLT_OP_REPORT) {
            /* What Windows does on the report can take the batch's output
               port away for some seconds (seen on the ACPI systems: lines
               written to COM1 just after a report were lost), so the
               program stays until that is over. */
            Sleep(REPORT_WAIT_S * 1000);
            printf("m4nfltc: report %s done, and %d s waited\n", argv[2], REPORT_WAIT_S);
            return 0;
        }
        printf("m4nfltc: %s %s done\n", argv[1], argc > 2 ? argv[2] : "asked");
        return 0;
    }
    if (!DeviceIoControl(h, IOCTL_M4NFLT_LOG, &flags, sizeof(flags), text, sizeof(text) - 1, &got, NULL)) {
        printf("m4nfltc: the filter gave no log (%lu)\n", GetLastError());
        CloseHandle(h);
        return 2;
    }
    CloseHandle(h);
    text[got] = 0;
    n = 0;
    for (line = text; *line != 0; line = next) {
        next = strchr(line, '\n');
        if (next != NULL)
            *next++ = 0;
        else
            next = line + strlen(line);
        if (line[0] == '!' || all) {
            printf("filter: %s\n", line + 1);
            n++;
        }
    }
    if (n == 0)
        printf("filter: nothing\n");
    return 0;
}
