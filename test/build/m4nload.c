/* SPDX-License-Identifier: MPL-2.0 */
/*
 * m4nload.c - starts one image of the NT 4.0 load probe (probe.c) or the
 * binding probe (bind.c) as a kernel service and says what the system
 * answered, for design record 01, section 7, steps 2 and 3. Built by
 * test/build/run.cmd nt4 with Visual C++ 6.0 against the NT 4.0 DDK's
 * user-mode import libraries, without the C run-time library, so that it
 * imports only what that kit carries (test/build/imports-probe-load.txt).
 *
 *   m4nload <name> <image path> [read | keep]
 *
 * creates the demand-start kernel service <name> for <image path> (or
 * finds one of that name), starts it, opens \\.\<name>, then stops and
 * deletes the service. Each step writes one line with the system's error
 * number as GetLastError gives it, the number and nothing read into it.
 * With "read" (the binding probe), between the open and the stop it sends
 * the device IOCTL_M4NBIND_READ and writes the text the device returns,
 * as the device returns it, after the request's own line.
 * With "keep" (the legacy sample driver of design record 01, section 7.7,
 * whose device a program opens afterwards) it starts the service and
 * leaves it: no open, no stop, no delete.
 * Exit code: 0 started and opened (with "read", and read); 1 the start
 * failed; 2 started and the open failed; 3 the service could not be
 * created or found, or usage; 4 with "read", the request failed.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <windows.h>

/* CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS),
 * the request bind.c answers */
#define IOCTL_M4NBIND_READ 0x00222000UL

static HANDLE Out;
static char Text[4096];

static void Put(const char *s)
{
    DWORD n = 0;
    DWORD done;

    while (s[n] != 0) {
        n++;
    }
    (void)WriteFile(Out, s, n, &done, NULL);
}

static void PutNumber(DWORD v)
{
    char b[12];
    int i = 11;

    b[i] = 0;
    do {
        b[--i] = (char)('0' + v % 10);
        v /= 10;
    } while (v != 0);
    Put(&b[i]);
}

/* "<what>: ok" or "<what>: error <n>", from the last call's result. */
static BOOL Say(const char *what, BOOL ok)
{
    DWORD e = ok ? 0 : GetLastError();

    Put("m4nload: ");
    Put(what);
    if (ok) {
        Put(": ok\r\n");
    } else {
        Put(": error ");
        PutNumber(e);
        Put("\r\n");
    }
    SetLastError(e);
    return ok;
}

/* The command line's next word, in place; NULL when there is none. */
static char *Word(char **p)
{
    char *s = *p;
    char *w;

    while (*s == ' ' || *s == '\t') {
        s++;
    }
    if (*s == 0) {
        *p = s;
        return NULL;
    }
    if (*s == '"') {
        w = ++s;
        while (*s != 0 && *s != '"') {
            s++;
        }
    } else {
        w = s;
        while (*s != 0 && *s != ' ' && *s != '\t') {
            s++;
        }
    }
    if (*s != 0) {
        *s++ = 0;
    }
    *p = s;
    return w;
}

/* The optional third word must be exactly "read" or "keep". */
static BOOL IsRead(const char *w)
{
    return w[0] == 'r' && w[1] == 'e' && w[2] == 'a' && w[3] == 'd' && w[4] == 0;
}

static BOOL IsKeep(const char *w)
{
    return w[0] == 'k' && w[1] == 'e' && w[2] == 'e' && w[3] == 'p' && w[4] == 0;
}

static UINT Run(void)
{
    char *line = GetCommandLineA();
    char *name;
    char *path;
    char *read;
    char dev[64];
    int i;
    SC_HANDLE scm;
    SC_HANDLE svc;
    SERVICE_STATUS ss;
    HANDLE h;
    DWORD got;
    UINT code;

    (void)Word(&line);                                  /* the program */
    name = Word(&line);
    path = Word(&line);
    read = Word(&line);
    if (name == NULL || path == NULL || (read != NULL && !IsRead(read) && !IsKeep(read)) ||
        Word(&line) != NULL) {
        Put("usage: m4nload <name> <image path> [read | keep]\r\n");
        return 3;
    }
    for (i = 0; name[i] != 0 && i < 50; i++) {
    }
    if (name[i] != 0) {
        Put("m4nload: the name is too long\r\n");
        return 3;
    }
    scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (!Say("service manager", scm != NULL)) {
        return 3;
    }
    svc = CreateServiceA(scm, name, name, SERVICE_ALL_ACCESS, SERVICE_KERNEL_DRIVER,
                         SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, path, NULL, NULL, NULL,
                         NULL, NULL);
    if (svc == NULL && GetLastError() == ERROR_SERVICE_EXISTS) {
        Put("m4nload: the service exists; it is used as it is\r\n");
        svc = OpenServiceA(scm, name, SERVICE_ALL_ACCESS);
    }
    if (!Say("service", svc != NULL)) {
        CloseServiceHandle(scm);
        return 3;
    }
    if (!Say("start", StartServiceA(svc, 0, NULL))) {
        code = 1;
    } else if (read != NULL && IsKeep(read)) {
        Put("m4nload: kept running\r\n");
        CloseServiceHandle(svc);
        CloseServiceHandle(scm);
        return 0;
    } else {
        lstrcpyA(dev, "\\\\.\\");
        lstrcatA(dev, name);
        h = CreateFileA(dev, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (Say("open", h != INVALID_HANDLE_VALUE)) {
            code = 0;
            if (read != NULL) {
                got = 0;
                if (Say("read", DeviceIoControl(h, IOCTL_M4NBIND_READ, NULL, 0, Text,
                                                sizeof(Text) - 1, &got, NULL))) {
                    Text[got < sizeof(Text) ? got : sizeof(Text) - 1] = 0;
                    Put(Text);
                } else {
                    code = 4;
                }
            }
            CloseHandle(h);
        } else {
            code = 2;
        }
        (void)Say("stop", ControlService(svc, SERVICE_CONTROL_STOP, &ss));
    }
    (void)Say("delete", DeleteService(svc));
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return code;
}

void __cdecl m4nloadStart(void)
{
    Out = GetStdHandle(STD_OUTPUT_HANDLE);
    ExitProcess(Run());
}
