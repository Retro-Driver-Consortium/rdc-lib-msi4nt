/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msilog.h - the event history's reply and its text, for MSI4NT Monitor
 * and for any program that reads a copy's history (msi4nt design record
 * 08). Header-only: one file of a program defines MSILOG_IMPLEMENTATION
 * before including it.
 *
 * ANSI C, Win32 only for GetTickCount (the clock's calibration).
 */

#ifndef MSILOG_H
#define MSILOG_H

#define MSILOG_VERSION          1
#define MSILOG_HEADER_BYTES     48UL
#define MSILOG_RECORD_BYTES     32UL
#define MSILOG_MAX_RECORDS      256            /* what a reader keeps */
#define MSILOG_TIME_NONE        0UL
#define MSILOG_TIME_CYCLES      0xFFFFFFFFUL
#define MSILOG_KIND_MASK        0x00FF         /* Kind: the kind */
#define MSILOG_KIND_OWN         0x8000         /* Kind: the copy's own event; Location 0 */

#pragma pack(push, 4)
typedef struct _MSILOG_RECORD {
    unsigned long  Sequence;
    unsigned long  TimeLow, TimeHigh;
    unsigned short Kind;
    unsigned short Location;
    unsigned long  Arg[4];
} MSILOG_RECORD;

typedef struct _MSILOG_HEADER {         /* the header, without its records */
    unsigned long Size, Version, HeaderSize, RecordSize, Capacity, Count;
    unsigned long Newest, Lost, Dropped, TimeUnit, NowLow, NowHigh;
} MSILOG_HEADER;
#pragma pack(pop)

typedef char msilog_assert_rec[(sizeof(MSILOG_RECORD) == MSILOG_RECORD_BYTES) ? 1 : -1];
typedef char msilog_assert_head[(sizeof(MSILOG_HEADER) == MSILOG_HEADER_BYTES) ? 1 : -1];

/* A reader's copy: the header and up to MSILOG_MAX_RECORDS records, oldest
   first, and what it knows of the clock. */
typedef struct _MSILOG_VIEW {
    MSILOG_HEADER h;
    MSILOG_RECORD r[MSILOG_MAX_RECORDS];
    unsigned long n;                    /* records in r */
    int ok;                             /* h was read */
    /* the rate of a TimeUnit-0FFFFFFFFh clock, from two reads */
    unsigned long tick0;                /* GetTickCount at the first */
    __int64 now0;                       /* Now at the first */
    double perms;                       /* counts per millisecond; 0: not known yet */
    unsigned long reset;                /* the newest clock-restart record seen (its Sequence) */
    __int64 last;                       /* Now at the last read */
} MSILOG_VIEW;

/* Takes a reply of got bytes (header and records as the producer laid
   them out) into v; tick is GetTickCount at the read. A header-only reply
   (Count 0) whose Newest and Lost are what v holds keeps v's records: a
   reader polls with a header-sized buffer and asks for the records only
   when Newest moved. 1 when taken. */
int  msilog_take(MSILOG_VIEW *v, const unsigned char *raw, unsigned long got, unsigned long tick);
/* The text of record i of v. */
void msilog_text(const MSILOG_VIEW *v, unsigned long i, char *b, int n);
/* Its age before the read in seconds, as "12.345", or "" when it cannot be
   told (no clock, not calibrated, a clock that restarted since). */
void msilog_age(const MSILOG_VIEW *v, unsigned long i, char *b, int n);
/* The line above the list. */
void msilog_summary(const MSILOG_VIEW *v, char *b, int n);

#if defined(MSILOG_IMPLEMENTATION)

#include <stdio.h>
#include <string.h>

static __int64 msilog_t(unsigned long lo, unsigned long hi)
{
    return (__int64)(((unsigned __int64)hi << 32) | lo);
}

int msilog_take(MSILOG_VIEW *v, const unsigned char *raw, unsigned long got, unsigned long tick)
{
    const MSILOG_HEADER *h = (const MSILOG_HEADER *)raw;
    unsigned long k, rs, prev = v->ok ? v->h.Newest : 0;
    int restarted = 0, seen = 0;
    unsigned long newest = 0;
    __int64 now;

    /* the sizes checked before any copy, without a sum or a product that
       could wrap: the header and Count records of RecordSize within the
       bytes received. Size is the bytes the whole value needs (msi4nt's
       registry value is that long); a reader bounds its copy by the bytes
       it received, never by Size. */
    if (got < MSILOG_HEADER_BYTES || h->Version < 1 || h->HeaderSize < MSILOG_HEADER_BYTES ||
        h->RecordSize < MSILOG_RECORD_BYTES || h->HeaderSize > got ||
        h->Count > (got - h->HeaderSize) / h->RecordSize) {
        v->ok = 0;
        v->n = 0;
        return 0;
    }
    if (v->ok && h->Count == 0 && h->Newest == v->h.Newest && h->Lost == v->h.Lost) {
        /* a header-only read, nothing new: the records kept, the clock read again */
        v->h.NowLow = h->NowLow;
        v->h.NowHigh = h->NowHigh;
        v->h.TimeUnit = h->TimeUnit;
        goto clock;
    }
    v->n = 0;
    memcpy(&v->h, h, sizeof(v->h));
    rs = h->RecordSize;
    for (k = 0; k < h->Count && v->n < MSILOG_MAX_RECORDS; k++) {
        if (h->HeaderSize + (k + 1) * rs > got)
            break;
        memcpy(&v->r[v->n], raw + h->HeaderSize + k * rs, sizeof(MSILOG_RECORD));
        if ((v->r[v->n].Kind & MSILOG_KIND_MASK) == 75)
            newest = v->r[v->n].Sequence;      /* records are oldest first: the last one is the newest */
        if (v->r[v->n].Sequence == prev)
            seen = 1;
        v->n++;
    }
    /* the last copy's newest record gone from this one: a restart record
       may have come and gone between the two reads */
    if (prev != 0 && h->Newest != prev && !seen)
        restarted = 1;
    if (newest != 0 && newest != v->reset) {
        v->reset = newest;                     /* a restart not seen before: calibrate again */
        restarted = 1;
    }
    v->ok = 1;
clock:
    /* the rate: from the first read with a clock to any read 2 s or more
       later; again from the start when the clock went back or a restart
       record appeared */
    if (h->TimeUnit != MSILOG_TIME_CYCLES)
        return 1;
    now = msilog_t(h->NowLow, h->NowHigh);
    if (v->tick0 == 0 || now < v->last || restarted) {
        v->tick0 = tick ? tick : 1;
        v->now0 = now;
        v->perms = 0;
    } else if (tick - v->tick0 >= 2000 && now > v->now0) {
        v->perms = (double)(now - v->now0) / (double)(tick - v->tick0);
    }
    v->last = now;
    return 1;
}

static const char *msilog_status(unsigned long s)
{
    static const char *n[] = { "OK", "VERSION", "NO_MSI_CAP", "HAL_UNSUPPORTED", "NO_VECTORS",
                               "UNSUPPORTED", "IN_USE", "NOT_INITIALIZED", "NO_MEMORY",
                               "INVALID_PARAMETER", "CONFIG_ACCESS", "RESERVED", "CLAIM_KEPT",
                               "BRAKED", "NO_INPUTS", "NO_THREAD" };
    return s < sizeof(n) / sizeof(n[0]) ? n[s] : "status";
}

static const char *msilog_call(unsigned long c)
{
    switch (c) {
    case 1: return "Connect";
    case 2: return "Disconnect";
    case 3: return "Re-arm";
    case 4: return "ISA claim";
    case 5: return "ISA release";
    case 6: return "Capability query";
    case 7: return "ISA state query";
    case 8: return "History read";
    case 9: return "Initialize";
    case 10: return "Arm";
    case 11: return "Disarm";
    }
    return "Call";
}

/* msi4nt's HAL reasons (its record 07, section 6). */
static const char *msilog_nt_hal(unsigned long r)
{
    switch (r) {
    case 1: return "PIC-mode HAL";
    case 2: return "the HAL's mode not determined";
    case 3: return "x2APIC mode";
    case 4: return "the line's vector is not an APIC-mode HAL's";
    case 5: return "the IDT gate leads elsewhere";
    case 6: return "the claim's line is no longer the HAL's";
    case 7: return "the library's thread could not be created";
    case 9: return "the local APIC is off or changed";
    }
    return "HAL reason";
}

/* msi4nt's own kinds (its record 08, section 3); 0 when kind is not one. */
static int msilog_nt_own(const MSILOG_RECORD *r, const char *loc, char *b, int n)
{
    const unsigned long *a = r->Arg;
    const unsigned char *why = (const unsigned char *)a;
    unsigned long st = a[0] & 0xFFFF;

    switch (r->Kind & MSILOG_KIND_MASK) {
    case 5:
        _snprintf(b, n, "ISA claim for %s: %s (%lu); IRQ %lu, %lu member(s), %s; pools %lXh, sources %lXh, flags %lXh",
                  loc, msilog_status(st), st, a[1] & 0xFFFF, (a[1] >> 16) & 0xFF,
                  (a[1] >> 24) == 1 ? "an ISA IRQ of its own" : (a[1] >> 24) == 2 ? "an upper input" :
                  (a[1] >> 24) == 3 ? "joined" : "none", a[2] & 0xFF, (a[2] >> 8) & 0xFF, a[2] >> 16);
        return 1;
    case 6:
        _snprintf(b, n, "Reasons by IRQ 0-15 for %s: %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u %u", loc,
                  why[0], why[1], why[2], why[3], why[4], why[5], why[6], why[7], why[8], why[9], why[10], why[11],
                  why[12], why[13], why[14], why[15]);
        return 1;
    case 7:
        _snprintf(b, n, "Upper pool for %s: end %lXh, last input %lu (detail %lXh); budget %lu, spent %lu, new %lu",
                  loc, a[0], a[1], a[2], a[3] & 0xFF, (a[3] >> 8) & 0xFF, (a[3] >> 16) & 0xFF);
        return 1;
    case 8:
        _snprintf(b, n, "ISA release for %s: %s (%lu); IRQ %lu, %lu member(s)", loc, msilog_status(st), st, a[1], a[2]);
        return 1;
    case 10:
        _snprintf(b, n, "Claim of %s on %lu kept for the boot: %s; status %08lXh, %lu member(s)", loc, a[0],
                  a[1] == 1 ? "a connection on it quarantined" : a[1] == 2 ? "its withdrawal failed at the claim" :
                  "its withdrawal failed at the release", a[2], a[3]);
        return 1;
    case 14:
        _snprintf(b, n, "Registry write of the %s failed: %08lXh", a[1] == 1 ? "snapshot" : "history", a[0]);
        return 1;
    case 16:
        _snprintf(b, n, "Claim for %s stopped at %lu: NTSTATUS %08lXh", loc, a[0], a[2]);
        return 1;
    case 128:
        _snprintf(b, n, "Absent-only disconnect of %s: %s (%lu); %s (first dword %08lXh)", loc, msilog_status(st), st,
                  a[1] == 0 ? "proven absent, released" : a[1] == 1 ? "the function answered, nothing written" :
                  a[1] == 2 ? "a read failed, nothing written" : "absence not proven, nothing written", a[2]);
        return 1;
    }
    return 0;
}

static const char *msilog_type(unsigned long t)
{
    return t == 1 ? "MSI" : t == 2 ? "MSI-X" : "any";
}

static void msilog_loc(const MSILOG_RECORD *r, char *b)
{
    unsigned long l = r->Location;
    if (r->Kind & MSILOG_KIND_OWN)
        strcpy(b, "-");
    else
        sprintf(b, "%lu:%lu.%lu", l >> 8, (l >> 3) & 31, l & 7);
}

void msilog_text(const MSILOG_VIEW *v, unsigned long i, char *b, int n)
{
    const MSILOG_RECORD *r = &v->r[i];
    const unsigned long *a = r->Arg;
    char loc[16], rep[40], det[160];
    unsigned long st = a[0] & 0xFFFF, kind = r->Kind & MSILOG_KIND_MASK;

    msilog_loc(r, loc);
    rep[0] = det[0] = 0;
    if ((kind == 4 || kind == 9) && (a[0] >> 16))
        sprintf(rep, " (%lu more time(s))", a[0] >> 16);
    switch (kind) {
    case 1:
        _snprintf(b, n, "Started: mode %lu (%s)%s%s; msi4nt %lu, build %lXh", a[0],
                  a[0] == 1 ? "fake IRQ" : a[0] == 2 ? "native" : "none", a[1] ? ", " : "",
                  a[1] ? msilog_nt_hal(a[1]) : "", a[2], a[3]);
        b[n - 1] = 0;
        return;
    case 2:
        _snprintf(b, n, "Connected %s: %s (%lu), %s, vector %lXh IRQL %lu, source %lu, checks %s%s%s, data %04lXh, "
                  "LAPIC %lu", loc, msilog_status(st), st, msilog_type((a[2] >> 8) & 0xFF), a[1], a[2] & 0xFF,
                  (a[2] >> 16) & 0xFF, ((a[2] >> 24) & 1) ? "IDT " : "", ((a[2] >> 24) & 2) ? "line " : "",
                  ((a[2] >> 24) & 4) ? "APIC" : "", a[3] & 0xFFFF, a[3] >> 16);
        b[n - 1] = 0;
        return;
    case 3:
        _snprintf(b, n, "Disconnected %s: %s (%lu), %s; calls %lu, not mine %lu", loc, msilog_status(st), st,
                  st != 0 ? "the connection stays" : a[1] == 1 ? "quarantined" :
                  a[1] == 2 ? "ended, the function absent" : "ended", a[2], a[3]);
        b[n - 1] = 0;
        return;
    case 4:
        _snprintf(b, n, "Re-armed %s: %s (%lu); data %04lXh, LAPIC %lu; calls %lu, not mine %lu%s", loc,
                  msilog_status(st), st, a[1] & 0xFFFF, a[1] >> 16, a[2], a[3], rep);
        b[n - 1] = 0;
        return;
    case 9:
        if (a[2] == 1)
            _snprintf(det, sizeof(det), ": NTSTATUS %08lXh", a[3]);
        else if (a[2] == 2)
            _snprintf(det, sizeof(det), ": configuration offset %02lXh", a[3]);
        else if (a[2] == 3)
            _snprintf(det, sizeof(det), ": physical address %08lXh not mapped", a[3]);
        else if (a[2] == 4)
            _snprintf(det, sizeof(det), ": %s (%lu)", msilog_nt_hal(a[3]), a[3]);
        else if (a[2] == 5)
            _snprintf(det, sizeof(det), ": called at IRQL %lu", a[3]);
        else if (a[2] != 0)
            _snprintf(det, sizeof(det), ": detail %lu, %lu", a[2], a[3]);
        det[sizeof(det) - 1] = 0;
        _snprintf(b, n, "%s refused for %s: %s (%lu)%s%s", msilog_call(a[1]), loc, msilog_status(st), st, det, rep);
        b[n - 1] = 0;
        return;
    default:
        if (msilog_nt_own(r, loc, b, n)) {
            b[n - 1] = 0;
            return;
        }
        break;
    }
    switch (kind) {
    case 11:
        _snprintf(b, n, "Brake on the claim of IRQ %lu, tripped at %s (threshold %lu unclaimed in a row): "
                  "its members are no longer called; %lu entries, %lu unclaimed",
                  a[0], loc, a[3], a[1], a[2]);
        break;
    case 12:
        _snprintf(b, n, "Not mine: %s answered FALSE on vector %02lXh; calls %lu, not mine %lu", loc, a[2], a[0], a[1]);
        break;
    case 13:
        if (a[2] == 3)
            _snprintf(b, n, "A message on vector %02lXh with no driver on it (last %s): %lu so far, %lu stray in all",
                      a[1], loc, a[0], a[3]);
        else if (a[2] == 2)
            _snprintf(b, n, "A message on braked vector %02lXh, answered without its driver: %lu so far",
                      a[1], a[0]);
        else
            _snprintf(b, n, "Messages answered without the driver on vector %02lXh: %lu so far (why %lu)",
                      a[1], a[0], a[2]);
        break;
    case 15:
        _snprintf(b, n, "Driver of %s: device %04lX:%04lX, routine %08lXh, context %08lXh, asked for %s, %lu message(s)",
                  loc, a[0] & 0xFFFF, a[0] >> 16, a[1], a[2], msilog_type(a[3] & 0xFF), a[3] >> 8);
        break;
    default:
        _snprintf(b, n, "Event %lu at %s: %08lXh %08lXh %08lXh %08lXh", kind, loc, a[0], a[1], a[2], a[3]);
        break;
    }
    b[n - 1] = 0;
}

void msilog_age(const MSILOG_VIEW *v, unsigned long i, char *b, int n)
{
    unsigned long k;
    __int64 now, t;
    double s;

    b[0] = 0;
    if (!v->ok || i >= v->n || v->h.TimeUnit == MSILOG_TIME_NONE)
        return;
    /* records before the newest clock restart have another origin */
    for (k = v->n; k-- > i + 1;)
        if ((v->r[k].Kind & MSILOG_KIND_MASK) == 75)
            return;
    now = msilog_t(v->h.NowLow, v->h.NowHigh);
    t = msilog_t(v->r[i].TimeLow, v->r[i].TimeHigh);
    if (v->n && now < msilog_t(v->r[v->n - 1].TimeLow, v->r[v->n - 1].TimeHigh))
        return;                         /* restarted since the newest record */
    if (now < t)
        return;
    if (v->h.TimeUnit == MSILOG_TIME_CYCLES) {
        if (v->perms <= 0)
            return;
        s = (double)(now - t) / v->perms / 1000.0;
    } else {
        s = (double)(now - t) * (double)v->h.TimeUnit / 1e9;
    }
    _snprintf(b, n, "%.3f", s);
    b[n - 1] = 0;
}

void msilog_summary(const MSILOG_VIEW *v, char *b, int n)
{
    if (!v->ok) {
        b[0] = 0;
        return;
    }
    if (v->h.Lost)
        _snprintf(b, n, "Events: the last %lu kept of %lu; %lu older event(s) overwritten.", v->n, v->h.Capacity,
                  v->h.Lost);
    else
        _snprintf(b, n, "Events: %lu kept of %lu.", v->n, v->h.Capacity);
    b[n - 1] = 0;
}

#endif /* MSILOG_IMPLEMENTATION */
#endif /* MSILOG_H */
