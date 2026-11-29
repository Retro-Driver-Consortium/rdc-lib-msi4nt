/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msginfo.c - the first thing to run on a machine (design record 02,
 * sections 2.1 and 5): the HAL, the mode msi4nt reports, and every PCI
 * function's MSI and MSI-X capability. No interrupt is raised and no
 * device is touched beyond reading configuration space.
 *
 * It needs an administrator, and msginfod.sys beside it: it creates the
 * service msginfod for that file, or finds it, starts it, asks, and stops
 * it again, so that nothing stays loaded. msginfo /remove stops and
 * deletes the service. Two copies may be started at once: everything a
 * copy does with the service and the driver is inside one named mutex,
 * so they run one after the other.
 *
 * Exit code: 0 a path is usable (fake IRQ, or native on Vista and
 * later); 1 none is (a PIC-mode HAL, a local APIC in x2APIC mode); 2 the
 * program could not find out.
 */

#include <windows.h>
#include <winioctl.h>
#include <stdio.h>
#include <string.h>

#define MSGSMPL_NAMES
#include "msgsmpl.h"
#include "msgrule.h"
#include "msgprog.h"

#define SERVICE "msginfod"
#define MUTEX   "Global\\msi4nt-msginfod-service"       /* the prefix is accepted from Windows 2000 on */

typedef union _CONFIG {
    QUERY_SERVICE_CONFIGA c;
    char room[4096];
} CONFIG;

/* The whole path of msginfod.sys beside this program, as a long drive
   path; FALSE when it cannot be had whole. GetModuleFileName gives no
   terminating zero when the path does not fit (Windows XP and 2000), so a
   result that fills the buffer is refused before it is read as a string. */
static BOOL DriverPath(char *path, DWORD size)
{
    char own[MAX_PATH], full[MAX_PATH], *slash;
    DWORD n;

    n = GetModuleFileNameA(NULL, own, sizeof(own));
    if (n == 0 || n >= sizeof(own)) {
        printf("msginfo: this program's own path could not be read whole (%lu)\n", GetLastError());
        return FALSE;
    }
    n = GetLongPathNameA(own, full, sizeof(full));
    if (n == 0 || n >= sizeof(full))
        strcpy(full, own);
    slash = strrchr(full, '\\');
    if (slash == NULL || (size_t)(slash + 1 - full) + sizeof("msginfod.sys") > size) {
        printf("msginfo: the path of msginfod.sys is too long\n");
        return FALSE;
    }
    slash[1] = 0;
    strcpy(path, full);
    strcat(path, "msginfod.sys");
    if (!MsgRuleDrivePath(path)) {
        printf("msginfo: run it from a folder on a drive letter, not from %s\n", full);
        return FALSE;
    }
    return TRUE;
}

/* Whose service is it (msgrule.h, MsgRuleService): this program's, another
   copy's, or foreign; -1 when the service did not answer. The image path
   is brought to the folder's long names first, when the file is there. */
static int Whose(SC_HANDLE svc, const char *path, CONFIG *q)
{
    char windir[MAX_PATH], image[MAX_PATH], longer[MAX_PATH];
    DWORD need, n;

    if (!QueryServiceConfigA(svc, &q->c, sizeof(*q), &need)) {
        printf("msginfo: the service did not answer (%lu)\n", GetLastError());
        return -1;
    }
    n = GetWindowsDirectoryA(windir, sizeof(windir));
    if (n == 0 || n >= sizeof(windir))
        return -1;
    if (!MsgRuleImagePath(q->c.lpBinaryPathName ? q->c.lpBinaryPathName : "", windir, image, sizeof(image)))
        return MSGRULE_SERVICE_FOREIGN;
    n = GetLongPathNameA(image, longer, sizeof(longer));
    if (n != 0 && n < sizeof(longer))
        strcpy(image, longer);
    return (int)MsgRuleService(q->c.dwServiceType == SERVICE_KERNEL_DRIVER, image, path, "msginfod.sys");
}

static void NotOurs(const CONFIG *q, const char *path)
{
    printf("msginfo: a service named " SERVICE " is not this program's:\n  its image %s\n  wanted    %s\n",
           q->c.lpBinaryPathName ? q->c.lpBinaryPathName : "?", path);
}

/* The service stopped, that is, the driver unloaded: TRUE when it is. */
static BOOL Stop(SC_HANDLE svc)
{
    SERVICE_STATUS ss;
    int n;

    if (!QueryServiceStatus(svc, &ss))
        return FALSE;
    if (ss.dwCurrentState == SERVICE_STOPPED)
        return TRUE;
    if (!ControlService(svc, SERVICE_CONTROL_STOP, &ss) && GetLastError() != ERROR_SERVICE_NOT_ACTIVE) {
        printf("msginfo: the driver did not take the stop (%lu)\n", GetLastError());
        return FALSE;
    }
    for (n = 0; n < 100; n++) {
        if (QueryServiceStatus(svc, &ss) && ss.dwCurrentState == SERVICE_STOPPED)
            return TRUE;
        Sleep(100);
    }
    printf("msginfo: the driver has not stopped after ten seconds\n");
    return FALSE;
}

/* The service for msginfod.sys beside this program, created or found,
   and started (design record 02, section 5); NULL when it is not to be
   had. The caller holds the mutex, so a driver found loaded is one a run
   that died left behind, this copy's or another's: it is stopped first.
   A service whose image is another copy's msginfod.sys is pointed at
   this one; any other service of this name is left alone. */
static SC_HANDLE Service(SC_HANDLE scm, const char *path)
{
    CONFIG q;
    SC_HANDLE svc;
    int whose;
    BOOL ok = FALSE;

    svc = CreateServiceA(scm, SERVICE, SERVICE, SERVICE_ALL_ACCESS, SERVICE_KERNEL_DRIVER,
                         SERVICE_DEMAND_START, SERVICE_ERROR_NORMAL, path, NULL, NULL, NULL, NULL,
                         NULL);
    if (svc == NULL && GetLastError() == ERROR_SERVICE_EXISTS)
        svc = OpenServiceA(scm, SERVICE, SERVICE_ALL_ACCESS);
    if (svc == NULL) {
        printf(GetLastError() == ERROR_SERVICE_MARKED_FOR_DELETE
               ? "msginfo: the service is marked for deletion: restart first (%lu)\n"
               : "msginfo: no service for msginfod.sys (%lu)\n", GetLastError());
        return NULL;
    }
    whose = Whose(svc, path, &q);
    if (whose == MSGRULE_SERVICE_FOREIGN) {
        NotOurs(&q, path);
    } else if (whose == MSGRULE_SERVICE_OURS || whose == MSGRULE_SERVICE_COPY) {
        if (!Stop(svc)) {
            printf("msginfo: a msginfod.sys is loaded and cannot be unloaded: restart first\n");
        } else if (whose == MSGRULE_SERVICE_COPY &&
                   !ChangeServiceConfigA(svc, SERVICE_NO_CHANGE, SERVICE_DEMAND_START, SERVICE_NO_CHANGE,
                                         path, NULL, NULL, NULL, NULL, NULL, NULL)) {
            printf("msginfo: the service could not be pointed at %s (%lu)\n", path, GetLastError());
        } else if (Whose(svc, path, &q) != MSGRULE_SERVICE_OURS) {
            NotOurs(&q, path);                  /* read again before the start */
        } else if (!StartServiceA(svc, 0, NULL)) {
            printf("msginfo: %s did not start (%lu)\n", path, GetLastError());
        } else if (Whose(svc, path, &q) != MSGRULE_SERVICE_OURS) {
            NotOurs(&q, path);                  /* and after it */
            (void)Stop(svc);
        } else {
            ok = TRUE;
        }
    }
    if (!ok) {
        CloseServiceHandle(svc);
        return NULL;
    }
    return svc;
}

/* msginfo /remove: the service, if it is this program's, stopped and
   deleted. */
static BOOL Remove(SC_HANDLE scm, const char *path)
{
    CONFIG q;
    SC_HANDLE svc;
    BOOL ok = FALSE;
    int whose;

    svc = OpenServiceA(scm, SERVICE, SERVICE_ALL_ACCESS);
    if (svc == NULL) {
        printf("msginfo: no service to remove (%lu)\n", GetLastError());
        return FALSE;
    }
    whose = Whose(svc, path, &q);
    if (whose == MSGRULE_SERVICE_OURS) {
        if (!Stop(svc))
            printf("msginfo: the driver stays loaded until the restart\n");
        ok = DeleteService(svc) || GetLastError() == ERROR_SERVICE_MARKED_FOR_DELETE;
        printf(ok ? "msginfo: the service is removed\n" : "msginfo: the service was not removed (%lu)\n",
               GetLastError());
    } else if (whose != -1) {
        NotOurs(&q, path);
        printf("  it is left alone: run msginfo /remove from that folder\n");
    }
    CloseServiceHandle(svc);
    return ok;
}

/* The HAL the system started with: the file a /HAL= start option names,
   else hal.dll, and the original file name its version resource gives (a
   HAL that Setup installed is called hal.dll on disk whatever it is). */
static void Hal(void)
{
    char options[512], file[64], path[MAX_PATH], query[80], *p, *value;
    BYTE *info;
    DWORD type, size, zero, n;
    UINT len;
    HKEY key;
    struct { WORD lang, page; } *tr;

    strcpy(file, "hal.dll");
    options[0] = 0;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control", 0, KEY_READ,
                      &key) == ERROR_SUCCESS) {
        size = sizeof(options) - 1;
        if (RegQueryValueExA(key, "SystemStartOptions", NULL, &type, (BYTE *)options, &size) !=
            ERROR_SUCCESS || type != REG_SZ)
            options[0] = 0;
        options[sizeof(options) - 1] = 0;
        RegCloseKey(key);
    }
    for (p = options; *p != 0; p++)
        if (*p >= 'a' && *p <= 'z')
            *p -= 'a' - 'A';
    p = strstr(options, "HAL=");
    if (p != NULL) {
        for (n = 0, p += 4; n < sizeof(file) - 1 && *p != 0 && *p != ' '; n++)
            file[n] = *p++;
        file[n] = 0;
    }
    printf("Start options: %s\n", options[0] ? options : "(none)");
    GetSystemDirectoryA(path, sizeof(path) - 80);
    strcat(path, "\\");
    strcat(path, file);
    printf("HAL file: %s\n", path);
    size = GetFileVersionInfoSizeA(path, &zero);
    info = size ? (BYTE *)malloc(size) : NULL;
    if (info == NULL || !GetFileVersionInfoA(path, 0, size, info) ||
        !VerQueryValueA(info, "\\VarFileInfo\\Translation", (void **)&tr, &len) || len < 4) {
        printf("HAL: not read (%lu)\n", GetLastError());
        return;
    }
    sprintf(query, "\\StringFileInfo\\%04x%04x\\OriginalFilename", tr->lang, tr->page);
    if (VerQueryValueA(info, query, (void **)&value, &len) && len != 0)
        printf("HAL: %s\n", value);
    else
        printf("HAL: no original file name\n");
    sprintf(query, "\\StringFileInfo\\%04x%04x\\FileVersion", tr->lang, tr->page);
    if (VerQueryValueA(info, query, (void **)&value, &len) && len != 0)
        printf("HAL version: %s\n", value);
    free(info);
}

static void Function(const MSGSMPL_FUNCTION *f)
{
    printf("%02lx:%02lx.%lx  %04lx:%04lx  class %06lx ", f->Location >> 8,
           (f->Location >> 3) & 0x1F, f->Location & 7, f->Id & 0xFFFF, f->Id >> 16,
           f->ClassRev >> 8);
    if (f->MsiWalk == MSGRULE_CAP_ABSENT && f->MsixWalk == MSGRULE_CAP_ABSENT)
        printf(" -");
    if (f->MsiWalk == MSGRULE_CAP_FOUND)
        printf(" MSI at %02lxh: %lu message(s)%s%s%s", f->MsiCap,
               1UL << ((f->MsiControl >> 1) & 7), (f->MsiControl & 0x80) ? ", 64-bit" : "",
               (f->MsiControl & 0x100) ? ", per-vector mask" : "",
               (f->MsiControl & 1) ? ", ENABLED" : "");
    else if (f->MsiWalk != MSGRULE_CAP_ABSENT)
        printf(" MSI: capability list %s", MsgSmplWalkName(f->MsiWalk));
    if (f->MsixWalk == MSGRULE_CAP_FOUND)
        printf(" MSI-X at %02lxh: table of %lu%s", f->MsixCap, (f->MsixControl & 0x7FF) + 1,
               (f->MsixControl & 0x8000) ? ", ENABLED" : "");
    else if (f->MsixWalk != MSGRULE_CAP_ABSENT && f->MsixWalk != f->MsiWalk)
        printf(" MSI-X: capability list %s", MsgSmplWalkName(f->MsixWalk));
    printf("\n");
}

/* What the driver says: the mode, and the scan. The exit code. */
static int Ask(void)
{
    MSGSMPL_INFO info;
    MSGSMPL_SCAN scan;
    HANDLE h;
    DWORD got;
    ULONG total = 0, capable = 0, n;
    int rc = 2;

    h = MsgProgOpen("\\\\.\\MSGINFOD");
    if (h == INVALID_HANDLE_VALUE) {
        printf("msginfo: the driver's device did not open (%lu)\n", GetLastError());
        return 2;
    }
    if (DeviceIoControl(h, IOCTL_MSGSMPL_INFO, NULL, 0, &info, sizeof(info), &got, NULL) &&
        got == sizeof(info) && info.Size == sizeof(info)) {
        printf("msi4nt: version %lu, initialise %s, mode %s\n", info.LibraryVersion,
               MsgSmplStatusName(info.InitStatus), MsgSmplModeName(info.Mode));
        printf("Processors: %08lx\n", info.Processors);
        rc = info.Mode != 0 ? 0 : 1;
    } else {
        printf("msginfo: the driver did not answer (%lu)\n", GetLastError());
    }
    memset(&scan, 0, sizeof(scan));
    while (rc != 2 && scan.Next != 0xFFFFFFFFUL) {
        scan.Size = sizeof(scan);
        if (!DeviceIoControl(h, IOCTL_MSGSMPL_SCAN, &scan, sizeof(scan), &scan, sizeof(scan),
                             &got, NULL) || got != sizeof(scan) ||
            scan.Count > MSGSMPL_SCAN_FUNCTIONS) {
            printf("msginfo: the scan failed (%lu)\n", GetLastError());
            rc = 2;
            break;
        }
        for (n = 0; n < scan.Count; n++) {
            Function(&scan.Function[n]);
            total++;
            if (scan.Function[n].MsiWalk == MSGRULE_CAP_FOUND ||
                scan.Function[n].MsixWalk == MSGRULE_CAP_FOUND)
                capable++;
        }
    }
    CloseHandle(h);                             /* before the stop: an open handle keeps the driver */
    if (rc != 2)
        printf("PCI functions: %lu, with MSI or MSI-X: %lu\n", total, capable);
    return rc;
}

int main(int argc, char **argv)
{
    OSVERSIONINFOA v;
    char path[MAX_PATH];
    SC_HANDLE scm, svc;
    HANDLE mutex;
    DWORD wait;
    BOOL remove;
    int rc = 2;

    v.dwOSVersionInfoSize = sizeof(v);
    if (GetVersionExA(&v))
        printf("Windows: %lu.%lu build %lu %s\n", v.dwMajorVersion, v.dwMinorVersion,
               v.dwBuildNumber, v.szCSDVersion);
    Hal();
    if (!MsgProgPrivilege())
        printf("msginfo: the load-driver privilege is not held: run as an administrator\n");
    remove = argc > 1 && !_stricmp(argv[1], "/remove");
    if (argc > 1 && !remove) {
        printf("msginfo [/remove]\n");
        return 2;
    }
    /* One copy of the program at a time on the machine, from the first
       look at the service to the driver's unload: two copies in two
       folders then never see each other's driver loaded or the service
       half changed. A mutex whose owner died is taken over, and what
       that owner left is dealt with in Service. */
    mutex = DriverPath(path, sizeof(path)) ? CreateMutexA(NULL, FALSE, MUTEX) : NULL;
    wait = mutex != NULL ? WaitForSingleObject(mutex, 120000) : WAIT_FAILED;
    if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) {
        if (mutex != NULL) {
            printf("msginfo: another msginfo holds the service (%lu)\n", wait);
            CloseHandle(mutex);
        }
        if (!remove)
            printf("RESULT ERROR\n");
        return 2;
    }
    scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (scm == NULL) {
        printf("msginfo: the service control manager refused (%lu): run as an administrator\n",
               GetLastError());
    } else if (remove) {
        rc = Remove(scm, path) ? 0 : 2;
    } else {
        svc = Service(scm, path);
        if (svc != NULL) {
            rc = Ask();
            if (!Stop(svc))
                printf("msginfo: msginfod.sys stays loaded; the next run unloads it\n");
            CloseServiceHandle(svc);
        }
    }
    if (scm != NULL)
        CloseServiceHandle(scm);
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    if (!remove)
        printf(rc == 0 ? "RESULT USABLE\n" : rc == 1 ? "RESULT NONE\n" : "RESULT ERROR\n");
    return rc;
}
