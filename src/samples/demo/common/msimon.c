/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msimon.c - MSI4NT Monitor (M4NMON.EXE), the monitor demo's window: a
 * driver writer's view of the library at work, refreshed four times a
 * second. It reads what each client driver's copy of msi4nt published
 * (HKLM\HARDWARE\msi4nt\Functions; msi4nt design record 07) and needs
 * no demo driver; when the demo driver runs (\\.\MSIMON0 to
 * \\.\MSIMON7) its controllers are listed above, with their interrupt
 * counts and a button that makes one interrupt. "Copy all" puts the whole
 * view on the clipboard as text.
 *
 * One source for Windows 2000 and XP: ANSI calls only, and nothing beyond
 * KERNEL32, USER32, GDI32, COMCTL32 and ADVAPI32 (the service functions
 * looked up at run time).
 */

#include <windows.h>
#include <winioctl.h>
#include <commctrl.h>
#include <stdio.h>
#include <string.h>
#define MSIMON_NT_PARSE
#define MSIMON_STATE_HELPERS
#include "msimon.h"
#define MSILOG_IMPLEMENTATION
#include "msilog.h"

/* The name the user sees: the version comes from MSI4NT_VERSION_STRING in
   msi4nt.h (a kernel header, so build.cmd reads its three version lines and
   passes them as MSIMON_VMAJOR, MSIMON_VMINOR and MSIMON_VPATCH). */
#if !defined(MSIMON_VMAJOR) || !defined(MSIMON_VMINOR) || !defined(MSIMON_VPATCH)
#error msimon.c: define MSIMON_VMAJOR, MSIMON_VMINOR and MSIMON_VPATCH (build.cmd)
#endif
#define MSIMON_STR2(x) #x
#define MSIMON_STR(x) MSIMON_STR2(x)
#define MSIMON_NAME "RDC MSI4NT Monitor " MSIMON_STR(MSIMON_VMAJOR) "." MSIMON_STR(MSIMON_VMINOR) "." \
                    MSIMON_STR(MSIMON_VPATCH)

#define ID_LIST     100
#define ID_FIRE     101
#define ID_CLOSE    102
#define ID_STATUS   103
#define ID_COREINFO 105
#define ID_DETAIL   107
#define ID_COPY     108
#define ID_CONNLBL  109
#define ID_CONNLIST 110
#define ID_DETAIL2  111
#define ID_TIMER    1
#define MAX_RECS    256             /* msi4nt snapshots shown; more are counted */
#define REFRESH_MS  250

typedef struct DEV {
    HANDLE h;
    MSIMON_STATE st;
    int have;                           /* st was read */
    unsigned long base, rate;           /* the rate over the last second */
    DWORD baseTick;
} DEV;

static HINSTANCE g_inst;
static HWND g_main, g_list, g_detail, g_fire, g_copy, g_close, g_status;
static HWND g_coreInfo, g_connLbl, g_connList, g_detail2;
static HFONT g_font;
static DEV g_dev[MSIMON_MAX_DEVICES];
static int g_rows = -1;
static char g_note[160];

/* ---- Texts ---------------------------------------------------------------- */

static const char *lib_code(unsigned long s)
{
    static const char *n[] = { "OK", "VERSION", "NO_MSI_CAP", "HAL_UNSUPPORTED", "NO_VECTORS",
                               "UNSUPPORTED", "IN_USE", "NOT_INITIALIZED", "NO_MEMORY",
                               "INVALID_PARAMETER", "CONFIG_ACCESS", "RESERVED", "CLAIM_KEPT",
                               "BRAKED", "NO_INPUTS", "NO_THREAD" };
    return s < sizeof(n) / sizeof(n[0]) ? n[s] : "status";
}

static const char *lib_text(const MSIMON_STATE *s)
{
    switch (s->LibStatus) {
    case 2:  return "The controller has no MSI or MSI-X";
    case 3:  return "Windows does not run an APIC HAL here, so there is no MSI";
    case 4:  return s->NoLine ? "The firmware gave this controller no interrupt line, and no free ISA IRQ "
                                "could be claimed for it (the driver's log names each IRQ's reason)"
                  : (s->PinPrivate ? "The controller's IRQ could not be taken for MSI"
                                   : "The controller's IRQ may be shared: set PinPrivate to 1 if it is not");
    case 12: return "This controller's ISA IRQ claim is kept until Windows restarts: restart Windows";
    case 13: return "The claimed ISA IRQ fired too often without the controller, so msi4nt stopped it";
    case 14: return "No IOAPIC input above 23 was found";
    case 5:  return "Not supported on this version of Windows";
    case 6:  return "Another driver already uses this controller's MSI";
    case 8:  return "Out of memory";
    case 10: return "The controller's configuration could not be read or written";
    case 1:  return "The library does not know this request's version";
    case 7:  return "The library was not initialised";
    case 9:  return "The request was invalid";
    default: return "The library refused";
    }
}

static const char *hc_text(unsigned long e)
{
    switch (e) {
    case MSX_NO_BAR:        return "No memory range of the controller was found";
    case MSX_MAP:           return "The controller's registers could not be mapped";
    case MSX_NOT_XHCI:      return "Not a USB 3 (xHCI) controller";
    case MSX_FIRMWARE_KEPT: return "The BIOS did not hand the controller over";
    case MSX_HALT_TIMEOUT:  return "The controller did not stop";
    case MSX_RESET_TIMEOUT: return "The controller did not finish its reset";
    case MSX_NOT_READY:     return "The controller stayed not ready";
    case MSX_NO_MEMORY:     return "Out of memory for the controller";
    case MSX_SCRATCHPADS:   return "The controller asks for more scratchpad buffers than the demo has";
    case MSX_RUN_TIMEOUT:   return "The controller did not start";
    case MSX_HOST_ERROR:    return "The controller reported an error";
    case MSX_BAD_REGISTERS: return "The controller's registers make no sense";
    case MSX_PAGESIZE:      return "The controller has no 4 KB page size";
    default:                return "The controller could not be set up";
    }
}

static void status_text(const MSIMON_STATE *s, char *b, int n)
{
    switch (s->Stage) {
    case MSIMON_STAGE_RUNNING:
        if (s->Source == MSIMON_SRC_CLAIM && !s->NoLine)
            _snprintf(b, n, "Running (ISA IRQ %lu claimed)%s", s->ClaimIrq, s->Lost ? "; MESSAGES LOST" : "");
        else if (s->Source == MSIMON_SRC_CLAIM)
            _snprintf(b, n, "Running (no interrupt line from the firmware: ISA IRQ %lu claimed)%s", s->ClaimIrq,
                      s->Lost ? "; MESSAGES LOST" : "");
        else
            _snprintf(b, n, "Running%s", s->Lost ? "; MESSAGES LOST" : "");
        break;
    case MSIMON_STAGE_LIBRARY:
    case MSIMON_STAGE_QUERY:
    case MSIMON_STAGE_CONNECT:
        _snprintf(b, n, "%s (%s, %lu)", lib_text(s), lib_code(s->LibStatus), s->LibStatus);
        break;
    case MSIMON_STAGE_CONTROLLER:
        _snprintf(b, n, "%s (%lu, %lXh)", hc_text(s->HcError), s->HcError, s->HcDetail);
        break;
    case MSIMON_STAGE_STOPPED:
        _snprintf(b, n, "%s", s->StopReason == MSIMON_STOP_STANDBY ?
                  "Stopped for standby: disable and enable the device to restart it" :
                  "Stopped by Windows");
        break;
    default:
        _snprintf(b, n, "Starting");
        break;
    }
    b[n - 1] = 0;
}

static const char *vendor(unsigned long v)
{
    switch (v) {
    case 0x1033: return "NEC";
    case 0x1912: return "Renesas";
    case 0x1B21: return "ASMedia";
    case 0x1106: return "VIA";
    case 0x1B6F: return "Etron";
    case 0x1B73: return "Fresco Logic";
    case 0x8086: return "Intel";
    case 0x1022: return "AMD";
    case 0x1B36: return "QEMU";
    default:     return "USB 3";
    }
}

/* msi4nt's statuses in words, for a published record (its API's table) */
static const char *nt_status_text(unsigned long s)
{
    switch (s) {
    case 0:  return "succeeded";
    case 1:  return "the request's version is unknown to this copy";
    case 2:  return "the device has no capability of the type asked for";
    case 3:  return "the HAL runs in PIC mode, or cannot be used for MSI";
    case 4:  return "no line to borrow, or the line could not be connected exclusively";
    case 5:  return "not supported here";
    case 6:  return "the function is already owned";
    case 7:  return "the library was not initialised";
    case 8:  return "out of memory or a mapping failed";
    case 9:  return "an invalid parameter";
    case 10: return "configuration space could not be read or written";
    case 12: return "the claim is kept for the rest of the boot";
    case 13: return "the claim's brake has tripped";
    case 14: return "no IOAPIC input above 23 in the call's scope";
    default: return "an unknown status";
    }
}

static const char *nt_call_text(unsigned long c)
{
    static const char *n[] = { "-", "connect", "disconnect", "re-arm", "ISA claim", "ISA release" };
    return c < sizeof(n) / sizeof(n[0]) ? n[c] : "?";
}

static const char *nt_source_text(unsigned long s)
{
    static const char *n[] = { "-", "own line, vector", "ISA IRQ", "upper input", "native" };
    return s < sizeof(n) / sizeof(n[0]) ? n[s] : "?";
}

static const char *nt_hal_text(unsigned long r)
{
    switch (r) {
    case 0:  return "";
    case 1:  return "PIC-mode HAL";
    case 2:  return "the HAL's mode could not be determined";
    case 3:  return "the local APIC is in x2APIC mode";
    case 4:  return "the line's vector is not one an APIC HAL hands out";
    case 5:  return "the IDT gate of the vector leads elsewhere";
    case 6:  return "the claim's line is no longer what the HAL gives";
    case 7:  return "the library's thread could not be created";
    case 9:  return "the local APIC is off or has changed since the connect";
    default: return "a reason unknown to this monitor";
    }
}

static const char *msg_type(unsigned long t)
{
    return t == MSIMON_MSG_MSI ? "MSI" : t == MSIMON_MSG_MSIX ? "MSI-X" : "-";
}

/* ---- Devices: the demo driver --------------------------------------------- */

static void open_devices(void)
{
    int i;
    char name[16];
    for (i = 0; i < MSIMON_MAX_DEVICES; i++) {
        if (g_dev[i].h != INVALID_HANDLE_VALUE && g_dev[i].h != 0)
            continue;
        sprintf(name, "\\\\.\\MSIMON%d", i);
        g_dev[i].h = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 NULL, OPEN_EXISTING, 0, NULL);
        g_dev[i].have = 0;
        g_dev[i].rate = 0;
        g_dev[i].baseTick = 0;
    }
}

static int query(DEV *d)
{
    DWORD got = 0;
    MSIMON_STATE r, s;
    if (d->h == INVALID_HANDLE_VALUE || d->h == 0)
        return 0;
    memset(&r, 0, sizeof(r));
    /* a version 1 driver answers with its smaller state: taken, the rest 0 */
    if (!DeviceIoControl(d->h, IOCTL_MSIMON_QUERY, NULL, 0, &r, sizeof(r), &got, NULL) ||
        !msimon_state_accept(&r, got, &s)) {
        CloseHandle(d->h);              /* the controller went away: try again later */
        d->h = INVALID_HANDLE_VALUE;
        d->have = 0;
        return 0;
    }
    d->st = s;
    d->have = 1;
    return 1;
}

/* ---- msi4nt's published records (2000 / XP) -------------------------------- */

typedef struct REC {
    char copy[24], func[16];            /* copy: 8 or 16 hex digits */
    MSIMON_NT_SNAPSHOT s;
    unsigned long len;                  /* bytes the snapshot covers (Size and the value) */
} REC;

static REC g_rec[MAX_RECS];
static int g_nrec;

/* Each copy's event history (msi4nt record 08): the "History" value of
   its key, read with msilog.h. */
#define MAX_HIST    16
typedef struct HIST {
    char copy[24];
    int state;                          /* 1 read; -1 not readable by this monitor */
    MSILOG_VIEW v;
    unsigned long loadLow, loadHigh;    /* msi4nt's LoadTime, after the first 48 bytes */
    int haveLoad;
} HIST;
static HIST g_hist[MAX_HIST];
static int g_nhist;
static int g_histOmitted;               /* copies with a History value beyond MAX_HIST */

/* A copy's "History" value, when it has one; a copy without one takes no
   slot (nt_hist_of then finds none). */
static void nt_read_history(HKEY ck, const char *copy)
{
    HIST *hs;
    DWORD type = 0, len = 0;
    BYTE *buf;
    const unsigned long *u;

    if (RegQueryValueExA(ck, "History", NULL, &type, NULL, &len) != ERROR_SUCCESS || type != REG_BINARY)
        return;
    if (g_nhist >= MAX_HIST) {
        g_histOmitted++;
        return;
    }
    hs = &g_hist[g_nhist++];
    memset(hs, 0, sizeof(*hs));
    strncpy(hs->copy, copy, sizeof(hs->copy) - 1);
    hs->state = -1;                     /* until read and taken */
    if (len > 1048576)
        return;
    buf = (BYTE *)LocalAlloc(LMEM_FIXED, len ? len : 1);
    if (buf == NULL)
        return;
    if (RegQueryValueExA(ck, "History", NULL, &type, buf, &len) == ERROR_SUCCESS && type == REG_BINARY &&
        len >= MSILOG_HEADER_BYTES) {
        u = (const unsigned long *)buf;
        /* a later version whose meaning changed is not read (record 08, section 6) */
        if (u[1] <= MSILOG_VERSION && msilog_take(&hs->v, buf, len, GetTickCount())) {
            hs->state = 1;
            if (u[2] >= 56 && len >= 56) {
                hs->loadLow = u[12];
                hs->loadHigh = u[13];
                hs->haveLoad = 1;
            }
        }
    }
    LocalFree(buf);
}

static const HIST *nt_hist_of(const char *copy)
{
    int i;
    for (i = 0; i < g_nhist; i++)
        if (strcmp(g_hist[i].copy, copy) == 0)
            return &g_hist[i];
    return NULL;
}

/* Whether a copy's history belongs to the load that wrote a snapshot. */
static int nt_hist_matches(const HIST *hs, const MSIMON_NT_SNAPSHOT *s)
{
    return hs != NULL && hs->state == 1 && hs->haveLoad && (hs->loadLow || hs->loadHigh) &&
           hs->loadLow == s->LoadTimeLow && hs->loadHigh == s->LoadTimeHigh;
}

/* One record as "#sequence, n.nnn s before it was written: text" (the age is the value's Now, when the copy wrote it, less the record's time: not the age at the read). */
static void nt_hist_line(const HIST *hs, unsigned long i, char *b, int n)
{
    char age[32], t[300];

    msilog_age(&hs->v, i, age, sizeof(age));
    msilog_text(&hs->v, i, t, sizeof(t));
    _snprintf(b, n, "#%lu%s%s%s: %s", hs->v.r[i].Sequence, age[0] ? ", " : "", age, age[0] ? " s before it was written" : "", t);
    b[n - 1] = 0;
}

/* The function's latest events (and the copy's own), newest last. */
static void nt_hist_tail(const REC *r, const HIST *hs, char *b, int n, int most)
{
    unsigned short loc;
    unsigned bus, dev, fn;
    char e[400];
    unsigned long i, from;
    int shown = 0, all = 0;             /* all: the copy's events, any function */

    b[0] = 0;
    if (hs == NULL) {
        _snprintf(b, n, g_histOmitted ? " No history read (more copies have one than this monitor shows)." :
                  " No history (the driver's msi4nt is older, or is built without it).");
        b[n - 1] = 0;
        return;
    }
    if (hs->state < 0) {
        _snprintf(b, n, " History of a version this monitor does not read.");
        b[n - 1] = 0;
        return;
    }
    loc = 0;
    if (r == NULL || !nt_hist_matches(hs, &r->s) || sscanf(r->func, "%u_%u_%u", &bus, &dev, &fn) != 3)
        all = 1;
    else
        loc = (unsigned short)((bus << 8) | (dev << 3) | fn);
    for (from = hs->v.n; from > 0 && shown < most; from--) {
        const MSILOG_RECORD *v = &hs->v.r[from - 1];
        if (all || (v->Kind & MSILOG_KIND_OWN) || v->Location == loc)
            shown++;
    }
    if (r == NULL)
        _snprintf(b, n, " History of copy %s (%lu lost):", hs->copy, hs->v.h.Lost);
    else if (all)
        _snprintf(b, n, " The copy's history is of another load than this snapshot (or its load is not known); "
                  "its last events (%lu lost):", hs->v.h.Lost);
    else
        _snprintf(b, n, " History (%lu lost):", hs->v.h.Lost);
    b[n - 1] = 0;
    for (i = from; i < hs->v.n; i++) {
        const MSILOG_RECORD *v = &hs->v.r[i];
        if (!all && !(v->Kind & MSILOG_KIND_OWN) && v->Location != loc)
            continue;
        nt_hist_line(hs, i, e, sizeof(e));
        if ((int)(strlen(b) + strlen(e) + 4) < n) {
            strcat(b, " ");
            strcat(b, e);
            strcat(b, ".");
        }
    }
    b[n - 1] = 0;
}

static int g_omitted;                   /* snapshots beyond MAX_RECS */
static char g_ledger[512];              /* the services with an upper-pool ledger */
static int g_ntTree;                    /* the msi4nt-state key exists */

static const char *nt_conn_text(unsigned long s)
{
    static const char *n[] = { "-", "connected", "live, not proven safe", "disconnected", "quarantined",
                               "armed", "prepared" };
    return s < sizeof(n) / sizeof(n[0]) ? n[s] : "?";
}

static const char *nt_claim_text(unsigned long s)
{
    static const char *n[] = { "", "claimed", "claim kept for the boot", "claim released" };
    return s < sizeof(n) / sizeof(n[0]) ? n[s] : "?";
}

static const char *nt_detail_kind(unsigned long k)
{
    static const char *n[] = { "", "NTSTATUS", "configuration offset", "physical address", "HAL reason" };
    return k < sizeof(n) / sizeof(n[0]) ? n[k] : "detail";
}

/* One "Snapshot" value (record 07 section 3): REG_BINARY, read whole
   whatever its length, then taken by msimon_nt_parse (msimon.h). */
static int nt_read_snapshot(HKEY fk, REC *rc)
{
    DWORD type = 0, len = 0;
    BYTE *buf;
    unsigned long eff;
    int ok = 0;

    if (RegQueryValueExA(fk, "Snapshot", NULL, &type, NULL, &len) != ERROR_SUCCESS || type != REG_BINARY ||
        len < MSIMON_NT_SNAPSHOT_MIN || len > 65536)
        return 0;
    buf = (BYTE *)LocalAlloc(LMEM_FIXED, len);
    if (buf == NULL)
        return 0;
    if (RegQueryValueExA(fk, "Snapshot", NULL, &type, buf, &len) == ERROR_SUCCESS && type == REG_BINARY) {
        eff = msimon_nt_parse(buf, len, &rc->s);
        if (eff != 0) {
            rc->len = eff;
            ok = 1;
        }
    }
    LocalFree(buf);
    return ok;
}

static void nt_refresh(void)
{
    HKEY root, ck, fk, lk;
    char cname[32], fname[32], lname[96];
    DWORD i, j, n, type, len;
    unsigned char bytes[64];
    int r, b, bits;

    g_nrec = 0;
    g_omitted = 0;
    g_ntTree = 0;
    g_nhist = 0;
    g_histOmitted = 0;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, MSIMON_NT_STATE, 0, KEY_READ, &root) == ERROR_SUCCESS) {
        g_ntTree = 1;
        for (i = 0;; i++) {
            n = sizeof(cname);
            if (RegEnumKeyExA(root, i, cname, &n, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            if (RegOpenKeyExA(root, cname, 0, KEY_READ, &ck) != ERROR_SUCCESS)
                continue;
            nt_read_history(ck, cname);
            for (j = 0;; j++) {
                REC *rc = &g_rec[g_nrec < MAX_RECS ? g_nrec : MAX_RECS - 1];
                n = sizeof(fname);
                if (RegEnumKeyExA(ck, j, fname, &n, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                    break;
                if (g_nrec >= MAX_RECS) {
                    g_omitted++;
                    continue;
                }
                if (RegOpenKeyExA(ck, fname, 0, KEY_READ, &fk) != ERROR_SUCCESS)
                    continue;
                memset(rc, 0, sizeof(*rc));
                strncpy(rc->copy, cname, sizeof(rc->copy) - 1);
                strncpy(rc->func, fname, sizeof(rc->func) - 1);
                if (nt_read_snapshot(fk, rc))
                    g_nrec++;
                RegCloseKey(fk);
            }
            RegCloseKey(ck);
        }
        RegCloseKey(root);
    }
    /* the upper pool's ledgers: <service> keys holding HighInputs */
    g_ledger[0] = 0;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, MSIMON_NT_LEDGERS, 0, KEY_READ, &root) == ERROR_SUCCESS) {
        for (i = 0;; i++) {
            n = sizeof(lname);
            if (RegEnumKeyExA(root, i, lname, &n, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
                break;
            if (RegOpenKeyExA(root, lname, 0, KEY_READ, &lk) != ERROR_SUCCESS)
                continue;
            len = sizeof(bytes);
            if (RegQueryValueExA(lk, "HighInputs", NULL, &type, bytes, &len) == ERROR_SUCCESS && type == REG_BINARY) {
                for (bits = 0, b = 0; b < (int)len; b++)
                    for (r = 0; r < 8; r++)
                        bits += (bytes[b] >> r) & 1;
                if (strlen(g_ledger) + strlen(lname) + 40 < sizeof(g_ledger))
                    sprintf(g_ledger + strlen(g_ledger), "%s%s: %d upper inputs charged", g_ledger[0] ? "; " : "",
                            lname, bits);
            }
            RegCloseKey(lk);
        }
        RegCloseKey(root);
    }
}

static void rec_text(int i, char *b, int n)
{
    const REC *r = &g_rec[i];
    const MSIMON_NT_SNAPSHOT *s = &r->s;
    char hal[96], det[64], cnt[64], drv[40], src[96], bud[64];

    if (s->Version > MSIMON_NT_SNAPSHOT_VERSION)
        _snprintf(hal, sizeof(hal), " (snapshot version %lu: only its first fields are read)", s->Version);
    else if (s->DetailKind == 4)
        _snprintf(hal, sizeof(hal), " (%s)", nt_hal_text(s->Detail));
    else if (s->InitReason && s->ConnState != 1)
        _snprintf(hal, sizeof(hal), " (at start: %s)", nt_hal_text(s->InitReason));
    else
        hal[0] = 0;
    hal[sizeof(hal) - 1] = 0;
    if (s->DetailKind && s->DetailKind != 4)
        _snprintf(det, sizeof(det), ", %s %08lXh", nt_detail_kind(s->DetailKind), s->Detail);
    else
        det[0] = 0;
    det[sizeof(det) - 1] = 0;
    if (s->Counted)
        _snprintf(cnt, sizeof(cnt), "calls %lu, not mine %lu", s->Calls, s->NotMine);
    else
        strcpy(cnt, "calls not counted");
    cnt[sizeof(cnt) - 1] = 0;
    if (s->DriverName[0])
        _snprintf(drv, sizeof(drv), " (%s)", s->DriverName);
    else
        drv[0] = 0;
    drv[sizeof(drv) - 1] = 0;
    /* the connection's route; a claim's IRQ and members only with a claim */
    if (s->Source == 1)
        _snprintf(src, sizeof(src), "own line, vector %lXh", s->LineVector);
    else
        _snprintf(src, sizeof(src), "%s", nt_source_text(s->Source));
    src[sizeof(src) - 1] = 0;
    if (s->ClaimState)
        _snprintf(src + strlen(src), sizeof(src) - strlen(src), "; claim on %lu%s, %lu member(s)", s->Irq,
                  s->Joinable ? ", joinable" : "", s->Members);
    src[sizeof(src) - 1] = 0;
    if (s->Budget)
        _snprintf(bud, sizeof(bud), " Upper inputs %lu of %lu at the last claim.", s->BudgetUsed, s->Budget);
    else
        bud[0] = 0;
    bud[sizeof(bud) - 1] = 0;
    _snprintf(b, n, "Function %s, copy %s%s, as last reported (#%lu, loaded %08lX%08lXh): %s%s%s%s. "
              "Last call %s: %s (%s, %lu)%s%s. Source %s. %s, vector %lXh, IRQL %lu, "
              "affinity %lXh, address %08lXh, data %04lXh.%s %s. msi4nt %lu.",
              r->func, r->copy, drv, s->Generation, s->LoadTimeHigh, s->LoadTimeLow,
              (s->Flags & MSIMON_NT_INCOMPLETE) ? "INCOMPLETE (earlier calls may be missing; not the whole state): " : "", nt_conn_text(s->ConnState),
              s->ClaimState ? ", " : "", nt_claim_text(s->ClaimState),
              nt_call_text(s->LastCall), nt_status_text(s->LastStatus), lib_code(s->LastStatus), s->LastStatus,
              det, hal, src, (s->Type == 0 && s->Source == 4) ? "message type not known" : msg_type(s->Type),
              s->Vector, s->Irql, s->Affinity,
              s->MessageAddress, s->MessageData, bud, cnt, s->Header);
    b[n - 1] = 0;
}

/* ---- The window -------------------------------------------------------------- */

static void add_column(HWND lv, int i, const char *t, int w, int right)
{
    LVCOLUMNA c;
    memset(&c, 0, sizeof(c));
    c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_FMT;
    c.fmt = right ? LVCFMT_RIGHT : LVCFMT_LEFT;
    c.cx = w;
    c.pszText = (char *)t;
    SendMessageA(lv, LVM_INSERTCOLUMNA, i, (LPARAM)&c);
}

static void set_cell(HWND lv, int row, int col, const char *t)
{
    LVITEMA it;
    char old[200];
    memset(&it, 0, sizeof(it));
    it.iSubItem = col;
    it.pszText = old;
    it.cchTextMax = sizeof(old);
    old[0] = 0;
    SendMessageA(lv, LVM_GETITEMTEXTA, row, (LPARAM)&it);
    if (strcmp(old, t) == 0)
        return;                         /* no flicker for what did not change */
    it.pszText = (char *)t;
    SendMessageA(lv, LVM_SETITEMTEXTA, row, (LPARAM)&it);
}

static void set_rows(HWND lv, int n)
{
    int have = (int)SendMessageA(lv, LVM_GETITEMCOUNT, 0, 0);
    LVITEMA it;
    while (have > n)
        SendMessageA(lv, LVM_DELETEITEM, --have, 0);
    while (have < n) {
        memset(&it, 0, sizeof(it));
        it.mask = LVIF_TEXT | LVIF_PARAM;
        it.iItem = have;
        it.pszText = "";
        SendMessageA(lv, LVM_INSERTITEMA, 0, (LPARAM)&it);
        have++;
    }
}

static void set_static(HWND h, const char *t)
{
    char old[1024];
    GetWindowTextA(h, old, sizeof(old));
    if (strcmp(old, t) != 0)
        SetWindowTextA(h, t);
}

static HWND child(const char *cls, const char *text, DWORD style, int id)
{
    HWND h = CreateWindowExA(strcmp(cls, WC_LISTVIEWA) == 0 ? WS_EX_CLIENTEDGE : 0, cls, text,
                             WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, g_main, (HMENU)id, g_inst, NULL);
    SendMessageA(h, WM_SETFONT, (WPARAM)g_font, 0);
    return h;
}

static HWND report_list(int id)
{
    HWND h = child(WC_LISTVIEWA, "", LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL | WS_TABSTOP, id);
    SendMessageA(h, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_FULLROWSELECT, LVS_EX_FULLROWSELECT);
    return h;
}

static void create_controls(void)
{
    g_font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    g_list = report_list(ID_LIST);
    add_column(g_list, 0, "Demo controller", 104, 0);
    add_column(g_list, 1, "Location", 52, 0);
    add_column(g_list, 2, "Type", 42, 0);
    add_column(g_list, 3, "Vector", 46, 1);
    add_column(g_list, 4, "Interrupts", 62, 1);
    add_column(g_list, 5, "Per second", 64, 1);
    add_column(g_list, 6, "Last cause", 116, 0);
    add_column(g_list, 7, "Status", 120, 0);
    g_detail = child("STATIC", "", SS_LEFT, ID_DETAIL);
    g_fire = child("BUTTON", "&Fire interrupt", BS_DEFPUSHBUTTON | WS_TABSTOP, ID_FIRE);
    g_copy = child("BUTTON", "C&opy all", BS_PUSHBUTTON | WS_TABSTOP, ID_COPY);
    g_close = child("BUTTON", "Close", BS_PUSHBUTTON | WS_TABSTOP, ID_CLOSE);
    g_status = child("STATIC", "", SS_LEFTNOWORDWRAP, ID_STATUS);
    g_connLbl = child("STATIC", "msi4nt clients:", SS_LEFT, ID_CONNLBL);
    g_coreInfo = child("STATIC", "", SS_LEFT, ID_COREINFO);
    g_connList = report_list(ID_CONNLIST);
    add_column(g_connList, 0, "Function", 56, 0);
    add_column(g_connList, 1, "Copy", 90, 0);
    add_column(g_connList, 2, "State (as reported)", 110, 0);
    add_column(g_connList, 3, "Source", 80, 0);
    add_column(g_connList, 4, "Type", 42, 0);
    add_column(g_connList, 5, "Vector", 46, 1);
    add_column(g_connList, 6, "IRQL", 36, 1);
    add_column(g_connList, 7, "Last call", 140, 0);
    g_detail2 = child("STATIC", "", SS_LEFT, ID_DETAIL2);
}

static void layout(void)
{
    RECT r;
    int w, h, bw = 100, bh = 24, m = 6, top, rest, demoh;
    GetClientRect(g_main, &r);
    w = r.right - 2 * m;
    h = r.bottom;
    top = m;
    demoh = 64;
    MoveWindow(g_list, m, top, w, demoh, TRUE);
    top += demoh + 2;
    MoveWindow(g_detail, m, top, w, 54, TRUE);              /* four lines: the reason and the counts */
    top += 54 + 2;
    MoveWindow(g_fire, m, top, bw, bh, TRUE);
    MoveWindow(g_copy, m + bw + m, top, 80, bh, TRUE);
    MoveWindow(g_close, m + bw + 80 + 2 * m, top, 60, bh, TRUE);
    MoveWindow(g_status, m + bw + 140 + 3 * m, top + 5, w - bw - 140 - 3 * m, 16, TRUE);
    top += bh + m;
    MoveWindow(g_connLbl, m, top, 90, 16, TRUE);
    MoveWindow(g_coreInfo, m + 92, top, w - 92, 28, TRUE);  /* two lines */
    top += 30;
    rest = h - top - m - 67 - 2;
    if (rest < 80)
        rest = 80;
    MoveWindow(g_connList, m, top, w, rest, TRUE);
    MoveWindow(g_detail2, m, top + rest + 2, w, 67, TRUE);  /* five lines: a 64-bit copy's address is long */
}

/* The selected row (else the first) in full, under the list: the text to
   send back when something does not work. */
static void detail_text(const DEV *d, char *b, int n)
{
    const MSIMON_STATE *s = &d->st;
    char st[200];
    char src[160];
    char lost[40];
    status_text(s, st, sizeof(st));
    _snprintf(lost, sizeof(lost), "; messages lost %lu", s->Lost);
    lost[sizeof(lost) - 1] = 0;
    if (s->NoLine && s->ClaimIrq)
        _snprintf(src, sizeof(src), " No interrupt line from the firmware: msi4nt claimed ISA IRQ %lu; its vector "
                  "entered %lu time(s), %lu not the controller's.", s->ClaimIrq, s->ClaimEntries, s->ClaimStray);
    else if (s->NoLine)
        _snprintf(src, sizeof(src), " No interrupt line from the firmware: no ISA IRQ claimed (%s, %lu).",
                  lib_code(s->ClaimStatus), s->ClaimStatus);
    else
        src[0] = 0;
    src[sizeof(src) - 1] = 0;
    if (s->MessageType)
        _snprintf(b, n, "%s %04lX:%04lX at %lu:%lu.%lu: %s. %s message: address %08lXh, data %04lXh. "
                  "No Ops sent %lu, completed %lu, waiting %lu; interrupts %lu (ISR calls %lu, not for it %lu); "
                  "port changes %lu; other events %lu%s.%s",
                  vendor(s->VendorId), s->VendorId, s->DeviceId, s->Bus, s->Dev, s->Func, st,
                  msg_type(s->MessageType), s->MessageAddress, s->MessageData,
                  s->Fired, s->Commands, s->Fired - s->Commands, s->Interrupts, s->IsrCalls, s->NotOurs,
                  s->PortChanges, s->Others, lost, src);
    else if (src[0])
        _snprintf(b, n, "%s %04lX:%04lX at %lu:%lu.%lu: %s.%s", vendor(s->VendorId), s->VendorId, s->DeviceId,
                  s->Bus, s->Dev, s->Func, st, src);
    else
        _snprintf(b, n, "%s %04lX:%04lX at %lu:%lu.%lu: %s. Capabilities: MSI %lu, MSI-X %lu (flags %02lXh).",
                  vendor(s->VendorId), s->VendorId, s->DeviceId, s->Bus, s->Dev, s->Func, st,
                  s->MsiMessages, s->MsixMessages, s->CapFlags);
    b[n - 1] = 0;
}

/* The copies with a history and no snapshot (one that has only started):
   a row each after the snapshots' rows. */
static int g_solo[MAX_HIST];
static int g_nsolo;

static void nt_find_solo(void)
{
    int i, k;

    g_nsolo = 0;
    for (i = 0; i < g_nhist; i++) {
        for (k = 0; k < g_nrec && strcmp(g_rec[k].copy, g_hist[i].copy) != 0; k++) {
        }
        if (k == g_nrec)
            g_solo[g_nsolo++] = i;
    }
}

static void refresh_nt_view(void)
{
    char b[700];
    char d[2000];
    int i, sel;

    nt_refresh();
    nt_find_solo();
    if (g_ntTree && g_nrec == 0 && g_nhist > 0)
        _snprintf(b, sizeof(b), "No published snapshot yet (normal, not an error): %d copy(ies) of msi4nt have "
                  "started and written only their history.%s%s", g_nhist + g_histOmitted,
                  g_ledger[0] ? " " : "", g_ledger);
    else if (!g_ntTree || g_nrec == 0)
        _snprintf(b, sizeof(b), "No published msi4nt state (normal, not an error): the client's msi4nt is older, "
                  "is built not to publish, or has not connected.%s%s", g_ledger[0] ? " " : "", g_ledger);
    else if (g_omitted)
        _snprintf(b, sizeof(b), "Each client driver's copy of msi4nt, as last reported; %d more snapshot(s) not "
                  "shown.%s%s", g_omitted, g_ledger[0] ? " " : "", g_ledger);
    else
        _snprintf(b, sizeof(b), "Each client driver's copy of msi4nt, as last reported.%s%s",
                  g_ledger[0] ? " " : "", g_ledger);
    b[sizeof(b) - 1] = 0;
    set_static(g_coreInfo, b);
    set_rows(g_connList, g_nrec + g_nsolo);
    for (i = 0; i < g_nsolo; i++) {
        const HIST *hs = &g_hist[g_solo[i]];
        set_cell(g_connList, g_nrec + i, 0, "-");
        set_cell(g_connList, g_nrec + i, 1, hs->copy);
        set_cell(g_connList, g_nrec + i, 2, hs->state < 0 ? "history not readable" : "started (history only)");
        set_cell(g_connList, g_nrec + i, 3, "-");
        set_cell(g_connList, g_nrec + i, 4, "-");
        set_cell(g_connList, g_nrec + i, 5, "-");
        set_cell(g_connList, g_nrec + i, 6, "-");
        sprintf(b, "%lu event(s)", hs->v.n);
        set_cell(g_connList, g_nrec + i, 7, b);
    }
    for (i = 0; i < g_nrec; i++) {
        const MSIMON_NT_SNAPSHOT *s = &g_rec[i].s;
        set_cell(g_connList, i, 0, g_rec[i].func);
        if (s->DriverName[0])
            _snprintf(b, sizeof(b), "%s %s", g_rec[i].copy, s->DriverName);
        else
            _snprintf(b, sizeof(b), "%s", g_rec[i].copy);
        b[sizeof(b) - 1] = 0;
        set_cell(g_connList, i, 1, b);
        _snprintf(b, sizeof(b), "%s%s%s%s", (s->Flags & MSIMON_NT_INCOMPLETE) ? "incomplete: " : "",
                  nt_conn_text(s->ConnState), s->ClaimState ? ", " : "", nt_claim_text(s->ClaimState));
        b[sizeof(b) - 1] = 0;
        set_cell(g_connList, i, 2, b);
        if (s->Source == 2 || s->Source == 3)
            sprintf(b, "%s %lu%s", nt_source_text(s->Source), s->Irq, s->Joinable ? " joinable" : "");
        else if (s->Source == 1)
            sprintf(b, "own line %lXh", s->LineVector);
        else
            strcpy(b, nt_source_text(s->Source));
        set_cell(g_connList, i, 3, b);
        set_cell(g_connList, i, 4, (s->Type == 0 && s->Source == 4) ? "?" : msg_type(s->Type));
        if (s->Vector)
            sprintf(b, "%lXh", s->Vector);
        else
            strcpy(b, "-");
        set_cell(g_connList, i, 5, b);
        sprintf(b, "%lu", s->Irql);
        set_cell(g_connList, i, 6, b);
        sprintf(b, "%s: %s (%lu)", nt_call_text(s->LastCall), lib_code(s->LastStatus), s->LastStatus);
        set_cell(g_connList, i, 7, b);
    }
    sel = (int)SendMessageA(g_connList, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
    if (sel < 0 || sel >= g_nrec + g_nsolo)
        sel = 0;
    if (sel < g_nrec) {
        rec_text(sel, d, sizeof(d));
        nt_hist_tail(&g_rec[sel], nt_hist_of(g_rec[sel].copy), b, sizeof(b), 3);
        if (strlen(d) + strlen(b) + 1 < sizeof(d))
            strcat(d, b);
    } else if (sel - g_nrec < g_nsolo) {
        nt_hist_tail(NULL, &g_hist[g_solo[sel - g_nrec]], d, sizeof(d), 6);   /* history, no snapshot */
    } else
        d[0] = 0;
    set_static(g_detail2, d);
}

static void refresh(void)
{
    int i, row = 0, sel;
    DWORD now = GetTickCount();
    char b[200];
    char det[400];
    static int tries;

    if (++tries % 8 == 1)
        open_devices();                 /* every two seconds: controllers started since */
    for (i = 0; i < MSIMON_MAX_DEVICES; i++)
        if (query(&g_dev[i]))
            row++;
    set_rows(g_list, row);
    row = 0;
    for (i = 0; i < MSIMON_MAX_DEVICES; i++) {
        DEV *d = &g_dev[i];
        MSIMON_STATE *s = &d->st;
        if (!d->have)
            continue;
        if (d->baseTick == 0) {
            d->baseTick = now;
            d->base = s->Interrupts;
        } else if (now - d->baseTick >= 1000) {
            d->rate = (unsigned long)((s->Interrupts - d->base) * 1000.0 / (now - d->baseTick) + 0.5);
            d->base = s->Interrupts;
            d->baseTick = now;
        }
        sprintf(b, "%s %04lX:%04lX", vendor(s->VendorId), s->VendorId, s->DeviceId);
        set_cell(g_list, row, 0, b);
        if (s->VendorId || s->DeviceId)
            sprintf(b, "%lu:%lu.%lu", s->Bus, s->Dev, s->Func);
        else
            strcpy(b, "-");
        set_cell(g_list, row, 1, b);
        set_cell(g_list, row, 2, msg_type(s->MessageType));
        if (s->MessageType)
            sprintf(b, "%02lXh", (s->MessageData & 0xFF) ? (s->MessageData & 0xFF) : s->Vector);  /* the IDT vector the message names */
        else
            strcpy(b, "-");
        set_cell(g_list, row, 3, b);
        sprintf(b, "%lu", s->Interrupts);
        set_cell(g_list, row, 4, b);
        sprintf(b, "%lu", d->rate);
        set_cell(g_list, row, 5, b);
        if (s->LastCause == MSIMON_CAUSE_COMMAND)
            strcpy(b, "Command completion");
        else if (s->LastCause == MSIMON_CAUSE_PORT)
            sprintf(b, "Port change (port %lu)", s->LastPort);
        else if (s->LastCause == MSIMON_CAUSE_OTHER)
            strcpy(b, "Other");
        else
            strcpy(b, "-");
        set_cell(g_list, row, 6, b);
        status_text(s, b, sizeof(b));
        set_cell(g_list, row, 7, b);
        row++;
    }
    sel = (int)SendMessageA(g_list, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
    det[0] = 0;
    for (i = 0, row = 0; i < MSIMON_MAX_DEVICES; i++) {
        if (!g_dev[i].have)
            continue;
        if (row == (sel < 0 ? 0 : sel)) {
            detail_text(&g_dev[i], det, sizeof(det));
            break;
        }
        row++;
    }
    row = g_rows = (int)SendMessageA(g_list, LVM_GETITEMCOUNT, 0, 0);
    if (row == 0)
        strcpy(det, "The demo driver runs on no controller: the view below needs no demo driver.");
    set_static(g_detail, det);
    if (row == 0)
        set_static(g_status, "");
    else if (g_note[0])
        set_static(g_status, g_note);
    else
        set_static(g_status, "Fire interrupt: the controller completes a No Op command and interrupts.");
    EnableWindow(g_fire, row > 0);
    refresh_nt_view();
}

/* ---- Copy all ----------------------------------------------------------------- */

static int g_dropped;                   /* lines Copy all could not fit */

static void add(char *t, int n, const char *s)
{
    int l = (int)strlen(t);
    if (l + (int)strlen(s) + 3 < n) {
        strcpy(t + l, s);
        strcat(t, "\r\n");
    } else
        g_dropped++;
}

static char g_all[1500000];             /* 256 snapshots of 700 bytes, the driver logs, 16 histories of
                                           256 lines of 300 */

/* Each demo driver's own log (IOCTL_MSIMON_LOG). */
static void add_logs(char *t, int n)
{
    static MSIMON_LOG lg;
    char b[120];
    DWORD got;
    unsigned long i;
    int k;

    for (k = 0; k < MSIMON_MAX_DEVICES; k++) {
        if (!g_dev[k].have)
            continue;
        memset(&lg, 0, sizeof(lg));
        got = 0;
        if (!DeviceIoControl(g_dev[k].h, IOCTL_MSIMON_LOG, NULL, 0, &lg, sizeof(lg), &got, NULL) ||
            got < sizeof(lg) || lg.Version != MSIMON_VERSION)
            continue;
        _snprintf(b, sizeof(b), "Driver log of \\\\.\\MSIMON%d (%lu line(s) since it loaded, the last %lu):", k,
                  lg.Total, lg.Count);
        b[sizeof(b) - 1] = 0;
        add(t, n, "");
        add(t, n, b);
        for (i = 0; i < lg.Count && i < MSIMON_LOG_LINES; i++) {
            lg.Line[i][MSIMON_LOG_CHARS - 1] = 0;
            add(t, n, lg.Line[i]);
        }
    }
}

static void all_text(void);

static void copy_all(void)
{
    char *t = g_all;
    HGLOBAL g;
    char *p;

    all_text();
    g = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, strlen(t) + 1);
    if (g == 0)
        return;
    p = (char *)GlobalLock(g);
    strcpy(p, t);
    GlobalUnlock(g);
    if (OpenClipboard(g_main)) {
        EmptyClipboard();
        if (SetClipboardData(CF_TEXT, g))
            g = 0;
        CloseClipboard();
    }
    if (g)
        GlobalFree(g);
    strcpy(g_note, "The whole view is on the clipboard.");
    set_static(g_status, g_note);
}

/* "M4NMON /save <file>": the same text into a file, then exit. */
static int save_all(const char *file)
{
    HANDLE f;
    DWORD w = 0;

    all_text();
    f = CreateFileA(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return 2;
    WriteFile(f, g_all, (DWORD)strlen(g_all), &w, NULL);
    CloseHandle(f);
    return w == strlen(g_all) ? 0 : 3;
}

static void all_text(void)
{
    char *t = g_all;
    const int tn = sizeof(g_all);
    char b[700];
    SYSTEMTIME now;
    OSVERSIONINFOA ov;
    int k;

    t[0] = 0;
    g_dropped = 0;
    GetLocalTime(&now);
    memset(&ov, 0, sizeof(ov));
    ov.dwOSVersionInfoSize = sizeof(ov);
    GetVersionExA(&ov);
    _snprintf(b, sizeof(b), "%s, %04u-%02u-%02u %02u:%02u:%02u, Windows %lu.%lu build %lu %s", MSIMON_NAME,
              now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond,
              ov.dwMajorVersion, ov.dwMinorVersion, ov.dwBuildNumber & 0xFFFF, ov.szCSDVersion);
    b[sizeof(b) - 1] = 0;
    add(t, tn, b);
    add(t, tn, "");
    add(t, tn, "Demo controllers:");
    for (k = 0; k < MSIMON_MAX_DEVICES; k++)
        if (g_dev[k].have) {
            detail_text(&g_dev[k], b, sizeof(b));
            add(t, tn, b);
        }
    add(t, tn, "");
    add(t, tn, "msi4nt clients:");
    GetWindowTextA(g_coreInfo, b, sizeof(b));
    add(t, tn, b);
    for (k = 0; k < g_nrec; k++) {
        rec_text(k, b, sizeof(b));
        add(t, tn, b);
    }
    if (g_histOmitted) {
        _snprintf(b, sizeof(b), "%d more copies have a history this monitor does not show.", g_histOmitted);
        b[sizeof(b) - 1] = 0;
        add(t, tn, b);
    }
    for (k = 0; k < g_nhist; k++) {
        const HIST *hs = &g_hist[k];
        int e;
        if (hs->state < 0) {
            _snprintf(b, sizeof(b), "History of copy %s: a version this monitor does not read.", hs->copy);
            b[sizeof(b) - 1] = 0;
            add(t, tn, b);
            continue;
        }
        msilog_summary(&hs->v, b, sizeof(b));
        _snprintf(b + strlen(b), sizeof(b) - strlen(b), " (history of copy %s, loaded %08lX%08lXh; newest #%lu)",
                  hs->copy, hs->loadHigh, hs->loadLow, hs->v.h.Newest);
        b[sizeof(b) - 1] = 0;
        add(t, tn, b);
        for (e = 0; e < (int)hs->v.n; e++) {
            nt_hist_line(hs, (unsigned long)e, b, sizeof(b));
            add(t, tn, b);
        }
    }
    add_logs(t, tn);
    if (g_dropped) {
        _snprintf(b, sizeof(b), "(%d more line(s) did not fit and are left out.)", g_dropped);
        b[sizeof(b) - 1] = 0;
        if (strlen(t) + strlen(b) + 3 >= (size_t)tn)
            t[tn - strlen(b) - 3] = 0;
        strcat(t, b);
        strcat(t, "\r\n");
    }
}

static void fire(void)
{
    int i, row = 0, sel, sent = 0, busy = 0, idle = 0;
    unsigned long r;
    DWORD got;

    sel = (int)SendMessageA(g_list, LVM_GETNEXTITEM, (WPARAM)-1, LVNI_SELECTED);
    for (i = 0; i < MSIMON_MAX_DEVICES; i++) {
        if (!g_dev[i].have)
            continue;
        if (sel < 0 || sel == row) {
            r = MSIMON_FIRE_NOT_RUNNING;
            got = 0;
            if (DeviceIoControl(g_dev[i].h, IOCTL_MSIMON_FIRE, NULL, 0, &r, sizeof(r), &got, NULL) &&
                got == sizeof(r) && r == MSIMON_FIRE_SENT)
                sent++;
            else if (r == MSIMON_FIRE_BUSY)
                busy++;
            else
                idle++;
        }
        row++;
    }
    if (busy)
        strcpy(g_note, "Busy: earlier commands have not completed yet.");
    else if (idle && !sent)
        strcpy(g_note, "That controller is not running: see its Status.");
    else
        g_note[0] = 0;
    refresh();
}

static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_CREATE:
        g_main = h;
        create_controls();
        SetTimer(h, ID_TIMER, REFRESH_MS, NULL);
        return 0;
    case WM_SIZE:
        layout();
        return 0;
    case WM_SETFOCUS:
        SetFocus(g_fire);               /* Enter and Alt+F fire at once */
        return 0;
    case WM_GETMINMAXINFO:
        ((MINMAXINFO *)l)->ptMinTrackSize.x = 480;
        ((MINMAXINFO *)l)->ptMinTrackSize.y = 360;
        return 0;
    case WM_TIMER:
        refresh();
        return 0;
    case WM_COMMAND:
        if (LOWORD(w) == ID_FIRE || LOWORD(w) == IDOK)
            fire();
        else if (LOWORD(w) == ID_COPY)
            copy_all();
        else if (LOWORD(w) == ID_CLOSE)
            DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        KillTimer(h, ID_TIMER);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show)
{
    WNDCLASSA wc;
    MSG msg;
    int i;
    HWND h;

    (void)prev;
    g_inst = inst;
    for (i = 0; i < MSIMON_MAX_DEVICES; i++)
        g_dev[i].h = INVALID_HANDLE_VALUE;
    InitCommonControls();
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconA(NULL, IDI_APPLICATION);
    wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = "MsiMonitor";
    if (!RegisterClassA(&wc))
        return 1;
    h = CreateWindowExA(0, "MsiMonitor", MSIMON_NAME, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                        632, 450, NULL, NULL, inst, NULL);
    if (h == 0)
        return 1;
    if (cmd && (strncmp(cmd, "/save ", 6) == 0 || strncmp(cmd, "-save ", 6) == 0)) {
        /* the window never shown: one refresh, the text into the file */
        char f[MAX_PATH];
        const char *a = cmd + 6;
        int rc, k = 0;
        while (*a == ' ')
            a++;
        if (*a == '"')                  /* a quoted name: up to the closing quote */
            for (a++; *a && *a != '"' && k < MAX_PATH - 1; a++)
                f[k++] = *a;
        else
            for (; *a && k < MAX_PATH - 1; a++)
                f[k++] = *a;
        while (k > 0 && f[k - 1] == ' ')
            k--;
        f[k] = 0;
        refresh();
        rc = save_all(f);
        DestroyWindow(h);
        return rc;
    }
    ShowWindow(h, show);
    refresh();
    SetFocus(g_fire);
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageA(h, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
    }
    for (i = 0; i < MSIMON_MAX_DEVICES; i++)
        if (g_dev[i].h != INVALID_HANDLE_VALUE)
            CloseHandle(g_dev[i].h);
    return 0;
}
