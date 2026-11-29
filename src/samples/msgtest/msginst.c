/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msginst.c - installs a test driver INF on the edu device in a test
 * guest (Windows 2000 and XP): UpdateDriverForPlugAndPlayDevices from
 * newdev.dll, looked up at run time.
 *
 *   msginst <full path of the .inf> [hardware id [instance]]
 *   msginst -r <the beginning of a device instance ID>
 *   msginst -s
 *   msginst -l <the beginning of a device instance ID>
 *   msginst -q <service name>
 *
 * The hardware ID defaults to the edu device's, PCI\VEN_1234&DEV_11E8.
 * With an instance (a part of the device instance ID, for example the
 * "28" of a device at 0:5.0, whose instance ID ends in "&28") only the
 * present devices whose instance ID begins with the hardware ID and
 * contains that part are given the INF's driver, through SetupAPI: two
 * devices of one model can then be bound to two different drivers. The
 * INF must be of the device's present setup class. With -r, every
 * device whose instance ID begins as given is removed, present or not, as
 * Device Manager's Uninstall does (to take a legacy device's
 * configuration out of a test guest whose machine no longer has it).
 * With -s the device tree is enumerated again (Device Manager's "Scan for
 * hardware changes"), which is how a guest notices a device that vanished.
 * With -l every device whose instance ID begins as given is listed,
 * present or not: its status and problem code as the configuration
 * manager gives them (or "not present"), and its service.
 * With -q the service controller's state of a service is printed: for a
 * kernel driver it says RUNNING while the driver is loaded, whether or
 * not it has a device.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <windows.h>
#include <setupapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Newer than Visual C++ 6.0's setupapi.h; the values are SetupAPI's. */
#ifndef SPDRP_BUSNUMBER
#define SPDRP_BUSNUMBER 0x00000015
#endif
#ifndef SPDRP_ADDRESS
#define SPDRP_ADDRESS 0x0000001C
#endif

typedef BOOL (WINAPI *UPDATE_DRIVER)(HWND Parent, LPCSTR HardwareId, LPCSTR InfPath,
                                     DWORD Flags, PBOOL RebootRequired);
typedef HWND (WINAPI *GET_CONSOLE_WINDOW)(void);

#define INSTALL_FORCE 0x00000001

static void Upper(char *s)
{
    for (; *s != 0; s++) {
        if (*s >= 'a' && *s <= 'z') {
            *s = (char)(*s - 'a' + 'A');
        }
    }
}

/* The INF's driver on every present device whose instance ID begins with
 * Id and contains Part. Returns the number of devices installed, or -1. */
static int InstallOn(const char *Inf, const char *Id, const char *Part)
{
    HDEVINFO set;
    SP_DEVINFO_DATA dev;
    SP_DEVINSTALL_PARAMS_A ip;
    SP_DRVINFO_DATA_A drv;
    char inst[512];
    char id[256];
    char part[256];
    DWORD i;
    int done = 0;

    strncpy(id, Id, sizeof(id) - 1);
    id[sizeof(id) - 1] = 0;
    strncpy(part, Part, sizeof(part) - 1);
    part[sizeof(part) - 1] = 0;
    Upper(id);
    Upper(part);
    set = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) {
        return -1;
    }
    for (i = 0;; i++) {
        dev.cbSize = sizeof(dev);
        if (!SetupDiEnumDeviceInfo(set, i, &dev)) {
            break;
        }
        if (!SetupDiGetDeviceInstanceIdA(set, &dev, inst, sizeof(inst), NULL)) {
            continue;
        }
        Upper(inst);
        if (strncmp(inst, id, strlen(id)) != 0 || strstr(inst + strlen(id), part) == NULL) {
            continue;
        }
        printf("msginst: %s\n", inst);
        memset(&ip, 0, sizeof(ip));
        ip.cbSize = sizeof(ip);
        if (!SetupDiGetDeviceInstallParamsA(set, &dev, &ip)) {
            printf("msginst: install parameters, error %lu\n", GetLastError());
            done = -1;
            break;
        }
        ip.Flags |= DI_ENUMSINGLEINF | DI_QUIETINSTALL;
        strncpy(ip.DriverPath, Inf, sizeof(ip.DriverPath) - 1);
        memset(&drv, 0, sizeof(drv));
        drv.cbSize = sizeof(drv);
        if (!SetupDiSetDeviceInstallParamsA(set, &dev, &ip) ||
            !SetupDiBuildDriverInfoList(set, &dev, SPDIT_COMPATDRIVER) ||
            !SetupDiEnumDriverInfoA(set, &dev, SPDIT_COMPATDRIVER, 0, &drv) ||
            !SetupDiSetSelectedDriverA(set, &dev, &drv) ||
            !SetupDiCallClassInstaller(DIF_INSTALLDEVICEFILES, set, &dev) ||
            !SetupDiCallClassInstaller(DIF_INSTALLDEVICE, set, &dev)) {
            printf("msginst: failed, error %lu\n", GetLastError());
            done = -1;
            break;
        }
        done++;
    }
    SetupDiDestroyDeviceInfoList(set);
    return done;
}

/* Removes (DIF_REMOVE, as Device Manager's Uninstall does) every device,
 * present or not, whose instance ID begins with Id. Returns the count, or
 * -1. */
static int RemoveAll(const char *Id)
{
    HDEVINFO set;
    SP_DEVINFO_DATA dev;
    char inst[512];
    char id[256];
    DWORD i;
    int done = 0;

    strncpy(id, Id, sizeof(id) - 1);
    id[sizeof(id) - 1] = 0;
    Upper(id);
    set = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE) {
        return -1;
    }
    for (i = 0;; i++) {
        dev.cbSize = sizeof(dev);
        if (!SetupDiEnumDeviceInfo(set, i, &dev)) {
            break;
        }
        if (!SetupDiGetDeviceInstanceIdA(set, &dev, inst, sizeof(inst), NULL)) {
            continue;
        }
        Upper(inst);
        if (strncmp(inst, id, strlen(id)) != 0) {
            continue;
        }
        printf("msginst: removing %s\n", inst);
        if (!SetupDiCallClassInstaller(DIF_REMOVE, set, &dev)) {
            printf("msginst: failed, error %lu\n", GetLastError());
            done = -1;
            break;
        }
        done++;
    }
    SetupDiDestroyDeviceInfoList(set);
    return done;
}

/* Asks the PnP manager to enumerate the whole device tree again, as
 * Device Manager's "Scan for hardware changes" does. */
typedef DWORD (WINAPI *CM_LOCATE)(DWORD *DevInst, char *Id, ULONG Flags);
typedef DWORD (WINAPI *CM_REENUM)(DWORD DevInst, ULONG Flags);

static int Rescan(void)
{
    HMODULE lib = LoadLibraryA("setupapi.dll");
    CM_LOCATE locate = lib ? (CM_LOCATE)GetProcAddress(lib, "CM_Locate_DevNodeA") : NULL;
    CM_REENUM reenum = lib ? (CM_REENUM)GetProcAddress(lib, "CM_Reenumerate_DevNode") : NULL;
    DWORD root = 0;
    DWORD r;

    if (locate == NULL || reenum == NULL) {
        return -1;
    }
    r = locate(&root, NULL, 0);
    if (r == 0) {
        r = reenum(root, 1);                    /* CM_REENUMERATE_SYNCHRONOUS */
    }
    printf("msginst: rescan %lu\n", r);
    return (r == 0) ? 0 : 1;
}

/* Lists every device, present or not, whose instance ID begins with Id:
 * the devnode's status and problem code, and its service. Returns the
 * count, or -1. */
typedef DWORD (WINAPI *CM_STATUS)(ULONG *Status, ULONG *Problem, DWORD DevInst, ULONG Flags);

static int ListAll(const char *Id)
{
    HMODULE lib = LoadLibraryA("setupapi.dll");
    CM_STATUS status = lib ? (CM_STATUS)GetProcAddress(lib, "CM_Get_DevNode_Status") : NULL;
    HDEVINFO set;
    SP_DEVINFO_DATA dev;
    char inst[512];
    char id[256];
    char svc[128];
    ULONG st, pb;
    DWORD i, r;
    DWORD bus, addr;
    char desc[256];
    int done = 0;

    if (status == NULL) {
        return -1;
    }
    strncpy(id, Id, sizeof(id) - 1);
    id[sizeof(id) - 1] = 0;
    Upper(id);
    set = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE) {
        return -1;
    }
    for (i = 0;; i++) {
        dev.cbSize = sizeof(dev);
        if (!SetupDiEnumDeviceInfo(set, i, &dev)) {
            break;
        }
        if (!SetupDiGetDeviceInstanceIdA(set, &dev, inst, sizeof(inst), NULL)) {
            continue;
        }
        Upper(inst);
        if (strncmp(inst, id, strlen(id)) != 0) {
            continue;
        }
        svc[0] = 0;
        if (!SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_SERVICE, NULL, (PBYTE)svc, sizeof(svc) - 1,
                                               NULL)) {
            svc[0] = 0;
        }
        svc[sizeof(svc) - 1] = 0;
        st = pb = 0;
        bus = addr = 0xFFFFFFFFUL;
        desc[0] = 0;
        (void)SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_BUSNUMBER, NULL, (PBYTE)&bus, sizeof(bus), NULL);
        (void)SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_ADDRESS, NULL, (PBYTE)&addr, sizeof(addr), NULL);
        if (!SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_DEVICEDESC, NULL, (PBYTE)desc, sizeof(desc) - 1,
                                               NULL)) {
            desc[0] = 0;
        }
        desc[sizeof(desc) - 1] = 0;
        if (bus != 0xFFFFFFFFUL && addr != 0xFFFFFFFFUL && strncmp(inst, "PCI\\", 4) == 0) {
            printf("msginst: at bus %lu, device %lu, function %lu: %s\n", bus, addr >> 16, addr & 0xFFFF, desc);
        } else {
            printf("msginst: name <%s>\n", desc);
        }
        r = status(&st, &pb, dev.DevInst, 0);
        if (r == 0) {
            printf("msginst: device %s status %08lx problem %lu service <%s>\n", inst, st, pb, svc);
        } else {
            printf("msginst: device %s not present (%lu) service <%s>\n", inst, r, svc);
        }
        done++;
    }
    SetupDiDestroyDeviceInfoList(set);
    return done;
}

/* ------------------------------------------------------------------ */
/* The bench kit's commands: a PCI function chosen by its location      */
/* (bus, device, function), as the owner reads it in Device Manager.    */
/*                                                                      */
/*   msginst -w <bus> <dev> <func>         show the function there      */
/*   msginst -b <inf> <bus> <dev> <func>   install the INF on it        */
/*   msginst -d|-e <bus> <dev> <func>      disable / enable it          */
/*   msginst -x <bus> <dev> <func>         remove it (Device Manager's  */
/*                                         Uninstall)                   */
/*                                                                      */
/* -b refuses every function that is not a USB 3 (xHCI, class 0C0330)  */
/* or Ethernet (class 0200) controller, so a disk, display, keyboard or */
/* bridge function can never be taken.                                  */
/* ------------------------------------------------------------------ */

/* The present PCI function at the location, in a new set (SetupDi's). */
static HDEVINFO FindAt(unsigned long Bus, unsigned long Dev, unsigned long Func, SP_DEVINFO_DATA *Out)
{
    HDEVINFO set;
    char inst[512];
    DWORD bus;
    DWORD addr;
    DWORD i;

    set = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) {
        return set;
    }
    for (i = 0;; i++) {
        Out->cbSize = sizeof(*Out);
        if (!SetupDiEnumDeviceInfo(set, i, Out)) {
            break;
        }
        if (!SetupDiGetDeviceInstanceIdA(set, Out, inst, sizeof(inst), NULL)) {
            continue;
        }
        Upper(inst);
        if (strncmp(inst, "PCI\\", 4) != 0) {
            continue;
        }
        if (SetupDiGetDeviceRegistryPropertyA(set, Out, SPDRP_BUSNUMBER, NULL, (PBYTE)&bus, sizeof(bus), NULL) &&
            SetupDiGetDeviceRegistryPropertyA(set, Out, SPDRP_ADDRESS, NULL, (PBYTE)&addr, sizeof(addr), NULL) &&
            bus == Bus && addr == ((Dev << 16) | Func)) {
            return set;
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    return INVALID_HANDLE_VALUE;
}

/* The function's PCI class code (base, sub, interface) from its
 * compatible IDs (PCI\CC_ccsspp); 0xFFFFFFFF when none says it. */
static unsigned long ClassCode(HDEVINFO Set, SP_DEVINFO_DATA *Dev)
{
    char ids[2048];
    char *p;
    unsigned long cc = 0xFFFFFFFFUL;

    memset(ids, 0, sizeof(ids));
    if (!SetupDiGetDeviceRegistryPropertyA(Set, Dev, SPDRP_COMPATIBLEIDS, NULL, (PBYTE)ids, sizeof(ids) - 2, NULL)) {
        return cc;
    }
    for (p = ids; *p != 0; p += strlen(p) + 1) {
        Upper(p);
        if (strncmp(p, "PCI\\CC_", 7) == 0 && strlen(p) == 13) {
            cc = strtoul(p + 7, NULL, 16);
            break;
        }
    }
    return cc;
}

/* Prints what the owner checks before a function is taken. */
static void Show(HDEVINFO Set, SP_DEVINFO_DATA *Dev, unsigned long Bus, unsigned long D, unsigned long F,
                 ULONG *Problem, ULONG *Status, char *Service, size_t ServiceBytes)
{
    HMODULE lib = LoadLibraryA("setupapi.dll");
    CM_STATUS status = lib ? (CM_STATUS)GetProcAddress(lib, "CM_Get_DevNode_Status") : NULL;
    char inst[512];
    char desc[256];
    char cls[64];
    char svc[128];
    char loc[256];
    ULONG st = 0;
    ULONG pb = 0;

    inst[0] = desc[0] = cls[0] = svc[0] = loc[0] = 0;
    (void)SetupDiGetDeviceInstanceIdA(Set, Dev, inst, sizeof(inst), NULL);
    if (!SetupDiGetDeviceRegistryPropertyA(Set, Dev, SPDRP_FRIENDLYNAME, NULL, (PBYTE)desc, sizeof(desc) - 1, NULL)) {
        (void)SetupDiGetDeviceRegistryPropertyA(Set, Dev, SPDRP_DEVICEDESC, NULL, (PBYTE)desc, sizeof(desc) - 1, NULL);
    }
    (void)SetupDiGetDeviceRegistryPropertyA(Set, Dev, SPDRP_CLASS, NULL, (PBYTE)cls, sizeof(cls) - 1, NULL);
    (void)SetupDiGetDeviceRegistryPropertyA(Set, Dev, SPDRP_SERVICE, NULL, (PBYTE)svc, sizeof(svc) - 1, NULL);
    (void)SetupDiGetDeviceRegistryPropertyA(Set, Dev, SPDRP_LOCATION_INFORMATION, NULL, (PBYTE)loc, sizeof(loc) - 1,
                                            NULL);
    desc[sizeof(desc) - 1] = cls[sizeof(cls) - 1] = svc[sizeof(svc) - 1] = loc[sizeof(loc) - 1] = 0;
    if (status != NULL) {
        (void)status(&st, &pb, Dev->DevInst, 0);
    }
    printf("msginst: location  bus %lu, device %lu, function %lu (%s)\n", Bus, D, F, loc);
    printf("msginst: name      %s\n", desc);
    printf("msginst: class     <%s>, PCI class code %06lx\n", cls, ClassCode(Set, Dev));
    printf("msginst: driver    service <%s>, status %08lx, problem %lu\n", svc, st, pb);
    printf("msginst: instance  %s\n", inst);
    *Problem = pb;
    *Status = st;
    strncpy(Service, svc, ServiceBytes - 1);
    Service[ServiceBytes - 1] = 0;
}

static int ParseLoc(char **argv, unsigned long *B, unsigned long *D, unsigned long *F)
{
    char *e1;
    char *e2;
    char *e3;

    *B = strtoul(argv[0], &e1, 10);
    *D = strtoul(argv[1], &e2, 10);
    *F = strtoul(argv[2], &e3, 10);
    if (*e1 != 0 || *e2 != 0 || *e3 != 0 || argv[0][0] == 0 || argv[1][0] == 0 || argv[2][0] == 0 || *B > 255 ||
        *D > 31 || *F > 7) {
        printf("msginst: a location is three decimal numbers: bus (0-255) device (0-31) function (0-7)\n");
        return 0;
    }
    return 1;
}

/* The configuration manager's problem codes the bench can meet (Device
 * Manager shows them as "Code N"). */
static const char *ProblemName(ULONG Problem)
{
    switch (Problem) {
    case 0: return "none";
    case 1: return "not configured: no driver installed yet";
    case 3: return "out of memory";
    case 10: return "the driver failed its start";
    case 12: return "not enough free resources (Windows could give it no interrupt or memory)";
    case 14: return "a restart is needed";
    case 18: return "the driver must be installed again";
    case 19: return "its registry entries are incomplete";
    case 21: return "Windows is removing it";
    case 22: return "disabled";
    case 24: return "not present";
    case 28: return "no driver installed";
    case 31: return "Windows could not load the driver";
    case 32: return "the driver's service is disabled";
    case 39: return "the driver is missing or damaged";
    case 47: return "safe removal prepared";
    default: return "(see Device Manager)";
    }
}

/* Reads the devnode back after a change and prints it. Want 1: started
 * (polled for up to 15 s; returns 0 only when started with no problem);
 * 0: not started (returns 0 when stopped); 2: report only (returns 0). */
static int Settle(DWORD DevInst, int Want)
{
    HMODULE lib = LoadLibraryA("setupapi.dll");
    CM_STATUS status = lib ? (CM_STATUS)GetProcAddress(lib, "CM_Get_DevNode_Status") : NULL;
    ULONG st = 0;
    ULONG pb = 0;
    DWORD r = 1;
    int i;
    int started = 0;

    if (status == NULL) {
        printf("msginst: cannot read the device's state back\n");
        return (Want == 2) ? 0 : 1;
    }
    for (i = 0; i < 30; i++) {
        st = pb = 0;
        r = status(&st, &pb, DevInst, 0);
        started = (r == 0 && (st & 0x00000008UL) != 0 && (st & 0x00000400UL) == 0) ? 1 : 0;   /* DN_STARTED, DN_HAS_PROBLEM */
        if (Want != 1 || started || (r == 0 && pb != 0 && pb != 22)) {
            break;
        }
        Sleep(500);
    }
    if (r != 0) {
        printf("msginst: now: not present (%lu)\n", r);
        return (Want == 1) ? 1 : 0;
    }
    if (started) {
        printf("msginst: now: STARTED (status %08lx)\n", st);
    } else {
        printf("msginst: now: NOT STARTED (status %08lx), problem %lu: %s\n", st, pb, ProblemName(pb));
    }
    if (Want == 1) {
        return started ? 0 : 1;
    }
    if (Want == 0) {
        return started ? 1 : 0;
    }
    return 0;
}

static int AtLocation(int argc, char **argv)
{
    HDEVINFO set;
    SP_DEVINFO_DATA dev;
    SP_DEVINSTALL_PARAMS_A ip;
    SP_DRVINFO_DATA_A drv;
    SP_PROPCHANGE_PARAMS pc;
    unsigned long b, d, f, cc;
    ULONG problem = 0;
    ULONG status = 0;
    char svc[128];
    char oldcls[64];
    int moved = 0;
    char cmd = argv[1][1];
    char **loc = argv + 2;
    const char *inf = NULL;
    int rc = 0;

    if (cmd == 'b') {
        if (argc != 6) {
            printf("usage: msginst -b <full path of the .inf> <bus> <dev> <func>\n");
            return 2;
        }
        inf = argv[2];
        loc = argv + 3;
    } else if (argc != 5) {
        printf("usage: msginst -%c <bus> <dev> <func>\n", cmd);
        return 2;
    }
    if (!ParseLoc(loc, &b, &d, &f)) {
        return 2;
    }
    set = FindAt(b, d, f, &dev);
    if (set == INVALID_HANDLE_VALUE) {
        printf("msginst: no present PCI function at bus %lu, device %lu, function %lu\n", b, d, f);
        return 1;
    }
    Show(set, &dev, b, d, f, &problem, &status, svc, sizeof(svc));
    cc = ClassCode(set, &dev);
    if (cmd == 'b') {
        if (cc != 0x0C0330UL && (cc >> 8) != 0x0200UL) {
            printf("msginst: REFUSED: only a USB 3 (xHCI, class 0C0330) or Ethernet (class 0200xx) controller\n"
                   "msginst: may be taken for the test; this function is class %06lx\n", cc);
            rc = 1;
        } else if (_stricmp(svc, "msgbench") != 0 && problem != 28 && problem != 1 && problem != 22) {
            /* A function another driver runs in this boot may have DMA
             * and interrupts set up, and devices behind it in use. */
            printf("msginst: REFUSED: this function has a driver running (service <%s>, problem %lu).\n"
                   "msginst: Disable it in Device Manager, shut the machine down, power it on, then\n"
                   "msginst: take it (a function with no driver needs nothing first).\n", svc, problem);
            rc = 1;
        } else {
            memset(&ip, 0, sizeof(ip));
            ip.cbSize = sizeof(ip);
            memset(&drv, 0, sizeof(drv));
            drv.cbSize = sizeof(drv);
            if (!SetupDiGetDeviceInstallParamsA(set, &dev, &ip)) {
                rc = 1;
            } else {
                ip.Flags |= DI_ENUMSINGLEINF | DI_QUIETINSTALL;
                strncpy(ip.DriverPath, inf, sizeof(ip.DriverPath) - 1);
                if (SetupDiSetDeviceInstallParamsA(set, &dev, &ip) &&
                    SetupDiBuildDriverInfoList(set, &dev, SPDIT_COMPATDRIVER) &&
                    !SetupDiEnumDriverInfoA(set, &dev, SPDIT_COMPATDRIVER, 0, &drv)) {
                    /* A function Windows put in another setup class (Net, USB)
                     * is not offered a System-class driver: it is moved to
                     * System first. REMOVE.BAT deletes the device node, and the
                     * rescan gives it its own class and driver again. */
                    static const char sys[] = "{4D36E97D-E325-11CE-BFC1-08002BE10318}";

                    memset(oldcls, 0, sizeof(oldcls));
                    if (!SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_CLASSGUID, NULL, (PBYTE)oldcls,
                                                           sizeof(oldcls) - 1, NULL)) {
                        oldcls[0] = 0;                  /* none: removed again on failure */
                    }
                    printf("msginst: moving the function from setup class %s to System for the test\n",
                           oldcls[0] ? oldcls : "(none)");
                    (void)SetupDiDestroyDriverInfoList(set, &dev, SPDIT_COMPATDRIVER);
                    if (!SetupDiSetDeviceRegistryPropertyA(set, &dev, SPDRP_CLASSGUID, (const BYTE *)sys,
                                                           sizeof(sys))) {
                        printf("msginst: could not change the setup class, error %lu\n", GetLastError());
                    } else {
                        moved = 1;
                    }
                    (void)SetupDiGetDeviceInstallParamsA(set, &dev, &ip);
                    ip.Flags |= DI_ENUMSINGLEINF | DI_QUIETINSTALL;
                    strncpy(ip.DriverPath, inf, sizeof(ip.DriverPath) - 1);
                    (void)SetupDiSetDeviceInstallParamsA(set, &dev, &ip);
                    (void)SetupDiBuildDriverInfoList(set, &dev, SPDIT_COMPATDRIVER);
                }
                memset(&drv, 0, sizeof(drv));
                drv.cbSize = sizeof(drv);
                if (!SetupDiEnumDriverInfoA(set, &dev, SPDIT_COMPATDRIVER, 0, &drv) ||
                    !SetupDiSetSelectedDriverA(set, &dev, &drv) ||
                    !SetupDiCallClassInstaller(DIF_INSTALLDEVICEFILES, set, &dev) ||
                    !SetupDiCallClassInstaller(DIF_INSTALLDEVICE, set, &dev)) {
                    DWORD e = GetLastError();

                    rc = 1;
                    if (moved) {
                        /* Nothing installed: the function goes back to its class. */
                        if (SetupDiSetDeviceRegistryPropertyA(set, &dev, SPDRP_CLASSGUID,
                                                              oldcls[0] ? (const BYTE *)oldcls : NULL,
                                                              oldcls[0] ? (DWORD)strlen(oldcls) + 1 : 0)) {
                            printf("msginst: setup class put back\n");
                        } else {
                            printf("msginst: COULD NOT PUT BACK the setup class %s (error %lu): run REMOVE.BAT\n",
                                   oldcls[0] ? oldcls : "(none)", GetLastError());
                        }
                    }
                    SetLastError(e);
                }
            }
            printf(rc ? "msginst: install failed, error %lu\n" : "msginst: installed\n", GetLastError());
            if (rc == 0) {
                /* What the device has now, read back. */
                svc[0] = 0;
                if (!SetupDiGetDeviceRegistryPropertyA(set, &dev, SPDRP_SERVICE, NULL, (PBYTE)svc,
                                                       sizeof(svc) - 1, NULL)) {
                    svc[0] = 0;
                }
                svc[sizeof(svc) - 1] = 0;
                if (_stricmp(svc, "msgbench") != 0) {
                    printf("msginst: INSTALL NOT DONE: the device's service is <%s>, not msgbench\n", svc);
                    rc = 1;
                }
                (void)Settle(dev.DevInst, 2);
            }
        }
    } else if (cmd == 'd' || cmd == 'e') {
        /* A device can be disabled globally or for the current hardware
         * profile (DICS_FLAG_CONFIGSPECIFIC); the enable clears both, each
         * tried and reported on its own, and the result is read back. */
        int pass;
        int done = 0;

        for (pass = 0; pass < ((cmd == 'e') ? 2 : 1); pass++) {
            memset(&pc, 0, sizeof(pc));
            pc.ClassInstallHeader.cbSize = sizeof(SP_CLASSINSTALL_HEADER);
            pc.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
            pc.StateChange = (cmd == 'd') ? DICS_DISABLE : DICS_ENABLE;
            pc.Scope = (pass == 0) ? DICS_FLAG_GLOBAL : DICS_FLAG_CONFIGSPECIFIC;
            pc.HwProfile = 0;                   /* the current profile */
            if (!SetupDiSetClassInstallParamsA(set, &dev, &pc.ClassInstallHeader, sizeof(pc)) ||
                !SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, set, &dev)) {
                printf("msginst: %s (%s) refused, error %lu\n", cmd == 'd' ? "disable" : "enable",
                       pass == 0 ? "global" : "this hardware profile", GetLastError());
            } else {
                printf("msginst: %s (%s) done\n", cmd == 'd' ? "disable" : "enable",
                       pass == 0 ? "global" : "this hardware profile");
                done++;
            }
        }
        rc = Settle(dev.DevInst, cmd == 'e');
        if (done == 0) {
            rc = 1;
        }
    } else if (cmd == 'x') {
        if (!SetupDiCallClassInstaller(DIF_REMOVE, set, &dev)) {
            printf("msginst: remove failed, error %lu\n", GetLastError());
            rc = 1;
        } else {
            printf("msginst: removed\n");
        }
    }
    if (cmd != 'w') {
        memset(&ip, 0, sizeof(ip));
        ip.cbSize = sizeof(ip);
        if (SetupDiGetDeviceInstallParamsA(set, &dev, &ip) && (ip.Flags & (DI_NEEDREBOOT | DI_NEEDRESTART))) {
            printf("msginst: WINDOWS ASKS FOR A RESTART to finish this\n");
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    return rc;
}

/* The service controller's state of a service (-q). */
static int ServiceState(const char *Name)
{
    static const char *states[] = { "?", "STOPPED", "START_PENDING", "STOP_PENDING", "RUNNING",
                                    "CONTINUE_PENDING", "PAUSE_PENDING", "PAUSED" };
    SC_HANDLE scm = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    SC_HANDLE svc;
    SERVICE_STATUS ss;

    if (scm == NULL) {
        printf("msginst: no service controller, error %lu\n", GetLastError());
        return 2;
    }
    svc = OpenServiceA(scm, Name, SERVICE_QUERY_STATUS);
    if (svc == NULL) {
        printf("msginst: no service %s, error %lu\n", Name, GetLastError());
        CloseServiceHandle(scm);
        return 1;
    }
    if (!QueryServiceStatus(svc, &ss)) {
        printf("msginst: service %s: no state, error %lu\n", Name, GetLastError());
        CloseServiceHandle(svc);
        CloseServiceHandle(scm);
        return 1;
    }
    printf("msginst: service %s: %s\n", Name, ss.dwCurrentState < 8 ? states[ss.dwCurrentState] : "?");
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return 0;
}

int main(int argc, char **argv)
{
    HMODULE lib;
    UPDATE_DRIVER update;
    GET_CONSOLE_WINDOW consoleWindow;
    HWND parent;
    BOOL reboot = FALSE;
    const char *id = "PCI\\VEN_1234&DEV_11E8";
    int n;

    if (argc < 2) {
        printf("usage: msginst <inf> [hardware id [instance]]\n");
        return 2;
    }
    if (argv[1][0] == '-' && argv[1][2] == 0 &&
        (argv[1][1] == 'w' || argv[1][1] == 'b' || argv[1][1] == 'd' || argv[1][1] == 'e' || argv[1][1] == 'x')) {
        return AtLocation(argc, argv);
    }
    if (argc > 2) {
        id = argv[2];
    }
    if (strcmp(argv[1], "-s") == 0) {
        return Rescan();
    }
    if (strcmp(argv[1], "-q") == 0) {
        return (argc == 3) ? ServiceState(argv[2]) : 2;
    }
    if (strcmp(argv[1], "-l") == 0) {
        n = (argc > 2) ? ListAll(id) : -1;
        printf("msginst: listed %d\n", n);
        return (n >= 0) ? 0 : 1;
    }
    if (strcmp(argv[1], "-r") == 0) {
        n = (argc > 2) ? RemoveAll(id) : -1;
        printf("msginst: removed %d\n", n);
        return (n > 0) ? 0 : 1;
    }
    if (argc > 3) {
        n = InstallOn(argv[1], id, argv[3]);
        if (n <= 0) {
            printf("msginst: %s\n", n == 0 ? "no such device" : "failed");
            return 1;
        }
        printf("msginst: installed on %d\n", n);
        return 0;
    }
    lib = LoadLibraryA("newdev.dll");
    update = lib ? (UPDATE_DRIVER)GetProcAddress(lib, "UpdateDriverForPlugAndPlayDevicesA") : NULL;
    if (update == NULL) {
        printf("msginst: newdev.dll has no UpdateDriverForPlugAndPlayDevicesA\n");
        return 3;
    }
    /* Give SetupAPI an owner so the console cannot cover its install dialog.
     * Look it up at run time for builds using the Visual C++ 6.0 SDK. */
    consoleWindow = (GET_CONSOLE_WINDOW)GetProcAddress(GetModuleHandleA("kernel32.dll"),
                                                      "GetConsoleWindow");
    parent = consoleWindow != NULL ? consoleWindow() : NULL;
    if (!update(parent, id, argv[1], INSTALL_FORCE, &reboot)) {
        printf("msginst: failed, error %lu\n", GetLastError());
        return 1;
    }
    printf("msginst: installed%s\n", reboot ? ", restart needed" : "");
    return 0;
}
