/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msnaptest.c - host test of the monitor's reading of msi4nt's published
 * snapshot (msimon_nt_parse in common/msimon.h; design record 07 section
 * 3): the sizes it takes and refuses, Flags only when it is covered, and
 * the offsets the library writes; and of the demo driver's state between
 * the two versions of msimon.h (msimon_state_reply, msimon_state_accept):
 * each of the four pairs of a version 1 or 2 program with a version 1 or 2
 * driver. Built and run by build.cmd host.
 */

#include <stdio.h>
#include <string.h>
#define MSIMON_NT_PARSE
#define MSIMON_STATE_HELPERS
#include "../common/msimon.h"
#define MSILOG_IMPLEMENTATION
#include "../common/msilog.h"

static int checks, failed;
#define CHECK(e) do { checks++; if (!(e)) { failed++; printf("FAIL line %d: %s\n", __LINE__, #e); } } while (0)

static unsigned char buf[300];

static void put(unsigned long off, unsigned long v)
{
    memcpy(buf + off, &v, 4);
}

/* a snapshot of 'size' bytes with every field numbered by its offset */
static void make(unsigned long size, unsigned long version, unsigned long flags)
{
    unsigned long o;
    memset(buf, 0xEE, sizeof(buf));
    for (o = 0; o < 132; o += 4)
        put(o, 0x1000 + o);
    memcpy(buf + 132, "msgdemo\0\0\0\0\0\0\0\0X", 16);
    for (o = 148; o < 180; o += 4)
        put(o, 0x1000 + o);
    memset(buf + 180, 0x21, 16);
    put(0, size);
    put(4, version);
    if (size >= 200)
        put(196, flags);
}

/* The History value (msi4nt record 08, section 5): a header of hsize
   bytes, then n records of rsize bytes, record k numbered k + 1. */
static unsigned char hbuf[4096];

static void put4(unsigned char *p, unsigned long v)
{
    memcpy(p, &v, 4);
}

static unsigned long hmake(unsigned long version, unsigned long hsize, unsigned long rsize, unsigned long n)
{
    unsigned long k, size = hsize + n * rsize;
    unsigned short kind = 2, loc = 0x30;

    memset(hbuf, 0xEE, sizeof(hbuf));
    put4(hbuf + 0, size);
    put4(hbuf + 4, version);
    put4(hbuf + 8, hsize);
    put4(hbuf + 12, rsize);
    put4(hbuf + 16, 64);
    put4(hbuf + 20, n);
    put4(hbuf + 24, n);
    put4(hbuf + 28, 3);
    put4(hbuf + 32, 0);
    put4(hbuf + 36, 100);
    put4(hbuf + 40, 0x1234);
    put4(hbuf + 44, 0);
    if (hsize >= 56) {
        put4(hbuf + 48, 0x11);
        put4(hbuf + 52, 0x22);
    }
    for (k = 0; k < n; k++) {
        unsigned char *r = hbuf + hsize + k * rsize;
        put4(r + 0, k + 1);
        put4(r + 4, 10000000UL * (k + 1));
        put4(r + 8, 0);
        memcpy(r + 12, &kind, 2);
        memcpy(r + 14, &loc, 2);
        put4(r + 16, 0);
        put4(r + 20, 0x1B2);
        put4(r + 24, 10 | (1UL << 8) | (2UL << 16) | (7UL << 24));
        put4(r + 28, 0xB2);
    }
    return size;
}

static void test_history(void)
{
    static MSILOG_VIEW v;
    unsigned long len;
    unsigned short k;
    char t[300];

    /* version 1 as msi4nt writes it: header 56 (LoadTime after the shared 48) */
    memset(&v, 0, sizeof(v));
    len = hmake(1, 56, 32, 5);
    CHECK(msilog_take(&v, hbuf, len, 1000) && v.n == 5);
    CHECK(v.h.Count == 5 && v.h.Newest == 5 && v.h.Lost == 3 && v.h.TimeUnit == 100 && v.h.NowLow == 0x1234);
    CHECK(v.r[0].Sequence == 1 && v.r[4].Sequence == 5 && v.r[4].Kind == 2 && v.r[4].Location == 0x30 &&
          v.r[4].Arg[1] == 0x1B2);
    msilog_text(&v, 0, t, sizeof(t));
    CHECK(strstr(t, "Connected 0:6.0: OK (0), MSI, vector 1B2h IRQL 10, source 2, checks IDT line APIC") == t);
    /* the shared 48-byte header, and a later one with larger header and records */
    memset(&v, 0, sizeof(v));
    len = hmake(1, 48, 32, 3);
    CHECK(msilog_take(&v, hbuf, len, 1000) && v.n == 3 && v.r[2].Sequence == 3);
    memset(&v, 0, sizeof(v));
    len = hmake(1, 64, 40, 4);
    CHECK(msilog_take(&v, hbuf, len, 1000) && v.n == 4 && v.r[3].Sequence == 4 && v.r[3].Arg[3] == 0xB2);
    /* refused: a header or record size below version 1's, a short value */
    memset(&v, 0, sizeof(v));
    len = hmake(1, 40, 32, 2);
    CHECK(!msilog_take(&v, hbuf, len, 1000));
    len = hmake(1, 56, 24, 2);
    CHECK(!msilog_take(&v, hbuf, len, 1000));
    CHECK(!msilog_take(&v, hbuf, 40, 1000));
    /* Size is what the whole value needs and never bounds the copy: a
       short-buffer reply (Size beyond the bytes received, Count what
       fits) is taken; a Count past the bytes received is refused, as is
       a RecordSize whose product would wrap; a header-only reply
       (48 bytes, Count 0, Size 4144) is taken */
    len = hmake(1, 56, 32, 3);
    put4(hbuf + 20, 2);
    CHECK(msilog_take(&v, hbuf, len - 32, 1000) && v.n == 2 && v.h.Size == len);
    put4(hbuf + 20, 3);
    CHECK(!msilog_take(&v, hbuf, len - 32, 1000));
    put4(hbuf + 20, 4);
    CHECK(!msilog_take(&v, hbuf, len, 1000));
    len = hmake(1, 56, 32, 0);
    put4(hbuf + 20, 1);
    put4(hbuf + 12, 0xFFFFFFE0UL);
    CHECK(!msilog_take(&v, hbuf, len, 1000));
    memset(&v, 0, sizeof(v));
    len = hmake(1, 48, 32, 0);
    put4(hbuf + 0, 4144);
    CHECK(len == 48 && msilog_take(&v, hbuf, len, 1000) && v.n == 0 && v.h.Size == 4144);
    len = hmake(1, 56, 32, 0);
    put4(hbuf + 8, 60);                                 /* a header longer than the bytes received */
    CHECK(!msilog_take(&v, hbuf, len, 1000));
    /* an empty history */
    memset(&v, 0, sizeof(v));
    len = hmake(1, 56, 32, 0);
    CHECK(msilog_take(&v, hbuf, len, 1000) && v.n == 0);
    /* the copy's own event, msi4nt's own kinds, and a kind no table knows */
    memset(&v, 0, sizeof(v));
    len = hmake(1, 56, 32, 1);
    k = 1 | MSILOG_KIND_OWN;
    memcpy(hbuf + 56 + 12, &k, 2);
    put4(hbuf + 56 + 16, 1);
    put4(hbuf + 56 + 20, 0);
    put4(hbuf + 56 + 24, 1);
    put4(hbuf + 56 + 28, 4);
    CHECK(msilog_take(&v, hbuf, len, 1000) && v.n == 1);
    msilog_text(&v, 0, t, sizeof(t));
    CHECK(strstr(t, "Started: mode 1 (fake IRQ); msi4nt 1, build 4h") == t);
    v.r[0].Kind = 9 | MSILOG_KIND_OWN;
    v.r[0].Arg[0] = 9 | (2UL << 16);
    v.r[0].Arg[1] = 6;
    v.r[0].Arg[2] = 5;
    v.r[0].Arg[3] = 2;
    msilog_text(&v, 0, t, sizeof(t));
    CHECK(strstr(t, "Capability query refused for -: INVALID_PARAMETER (9): called at IRQL 2 (2 more time(s))") == t);
    v.r[0].Kind = 11;
    v.r[0].Location = 0x30;
    v.r[0].Arg[0] = 3;
    v.r[0].Arg[1] = 0x3F8;
    v.r[0].Arg[2] = 16;
    v.r[0].Arg[3] = 16;
    msilog_text(&v, 0, t, sizeof(t));
    CHECK(strstr(t, "Brake on the claim of IRQ 3, tripped at 0:6.0 (threshold 16 unclaimed in a row)") == t);
    v.r[0].Kind = 4;
    v.r[0].Arg[0] = 0;
    v.r[0].Arg[1] = 0xB2 | (1UL << 16);
    msilog_text(&v, 0, t, sizeof(t));
    CHECK(strstr(t, "Re-armed 0:6.0: OK (0); data 00B2h, LAPIC 1;") == t);
    v.r[0].Kind = 10;
    v.r[0].Arg[0] = 7;
    v.r[0].Arg[1] = 1;
    v.r[0].Arg[2] = 0;
    v.r[0].Arg[3] = 1;
    msilog_text(&v, 0, t, sizeof(t));
    CHECK(strstr(t, "Claim of 0:6.0 on 7 kept for the boot: a connection on it quarantined") == t);
    v.r[0].Kind = 3;
    v.r[0].Arg[0] = 10;
    msilog_text(&v, 0, t, sizeof(t));
    CHECK(strstr(t, "the connection stays") != NULL);
    v.r[0].Kind = 128;
    v.r[0].Arg[0] = 10;
    v.r[0].Arg[1] = 1;
    v.r[0].Arg[2] = 0x11E81234UL;
    msilog_text(&v, 0, t, sizeof(t));
    CHECK(strstr(t, "Absent-only disconnect of 0:6.0: CONFIG_ACCESS (10); the function answered, nothing written") == t);
    v.r[0].Kind = 99;
    msilog_text(&v, 0, t, sizeof(t));
    CHECK(strstr(t, "Event 99 at 0:6.0:") == t);
    v.h.NowLow = 30000000UL;                            /* 2 s after the record */
    msilog_age(&v, 0, t, sizeof(t));
    CHECK(strcmp(t, "2.000") == 0);                                   /* 100 ns units: an age is told */
}

/* Version 1 of MSIMON_STATE, as a driver or program of that version has it. */
typedef struct V1_STATE {
    unsigned long Size, Version, Library, Stage, LibStatus, LibMode, HcError, HcDetail, StopReason, PinPrivate;
    unsigned long Bus, Dev, Func, VendorId, DeviceId, ClassCode, MessageType, MessageCount, Vector;
    unsigned long MessageAddress, MessageData, CapFlags, MsiMessages, MsixMessages, Interrupts, IsrCalls;
    unsigned long NotOurs, Commands, PortChanges, Others, LastCause, LastPort, Fired;
    unsigned long HciVersion, MaxPorts, Scratchpads;
    unsigned long Reserved[4];
} V1_STATE;

/* A version 1 driver's IOCTL_MSIMON_QUERY: its own size, or too small. */
static unsigned long v1_reply(const V1_STATE *s, void *out, unsigned long outlen)
{
    if (outlen < sizeof(V1_STATE))
        return 0;
    memcpy(out, s, sizeof(V1_STATE));
    return sizeof(V1_STATE);
}

/* A version 1 program's check: exactly its size and Version 1. */
static int v1_accept(const void *buf, unsigned long got, V1_STATE *s)
{
    if (got < sizeof(V1_STATE) || ((const V1_STATE *)buf)->Version != 1)
        return 0;
    memcpy(s, buf, sizeof(V1_STATE));
    return 1;
}

static void test_state_pairs(void)
{
    MSIMON_STATE d2, p2;
    V1_STATE d1, p1;
    unsigned char out[512];
    unsigned long n;

    CHECK(MSIMON_STATE_V1_SIZE == sizeof(V1_STATE));
    CHECK(sizeof(MSIMON_STATE) == sizeof(V1_STATE) + 7 * 4);

    /* a version 2 driver's state */
    memset(&d2, 0, sizeof(d2));
    d2.Size = sizeof(d2);
    d2.Version = MSIMON_VERSION;
    d2.Library = MSIMON_LIB_MSI4NT;
    d2.Stage = MSIMON_STAGE_RUNNING;
    d2.Vector = 0x183;
    d2.Interrupts = 5;
    d2.Fired = 5;
    d2.Scratchpads = 2;
    d2.Source = MSIMON_SRC_CLAIM;
    d2.NoLine = 1;
    d2.ClaimIrq = 6;
    d2.Lost = 1;
    /* a version 1 driver's */
    memset(&d1, 0, sizeof(d1));
    d1.Size = sizeof(d1);
    d1.Version = 1;
    d1.Library = MSIMON_LIB_MSI4NT;
    d1.Stage = MSIMON_STAGE_RUNNING;
    d1.Vector = 0x45;
    d1.Interrupts = 3;
    d1.Scratchpads = 4;

    /* 1. version 2 program, version 2 driver: everything */
    memset(out, 0xEE, sizeof(out));
    n = msimon_state_reply(&d2, out, sizeof(MSIMON_STATE));
    CHECK(n == sizeof(MSIMON_STATE));
    CHECK(msimon_state_accept(out, n, &p2) && p2.Version == 2 && p2.ClaimIrq == 6 && p2.Lost == 1 &&
          p2.Vector == 0x183 && p2.Interrupts == 5);

    /* 2. version 2 program, version 1 driver: taken, the version 2 fields 0 */
    memset(out, 0xEE, sizeof(out));
    n = v1_reply(&d1, out, sizeof(MSIMON_STATE));
    CHECK(n == sizeof(V1_STATE));
    memset(&p2, 0xEE, sizeof(p2));
    CHECK(msimon_state_accept(out, n, &p2));
    CHECK(p2.Version == 1 && p2.Vector == 0x45 && p2.Interrupts == 3 && p2.Scratchpads == 4);
    CHECK(p2.Source == 0 && p2.NoLine == 0 && p2.ClaimIrq == 0 && p2.Lost == 0 && p2.Reserved[3] == 0);

    /* 3. version 1 program, version 2 driver: version 1's layout and version */
    memset(out, 0xEE, sizeof(out));
    n = msimon_state_reply(&d2, out, sizeof(V1_STATE));
    CHECK(n == sizeof(V1_STATE));
    CHECK(v1_accept(out, n, &p1));
    CHECK(p1.Size == sizeof(V1_STATE) && p1.Version == 1 && p1.Vector == 0x183 && p1.Interrupts == 5 &&
          p1.Scratchpads == 2 && p1.Reserved[0] == 0 && p1.Reserved[3] == 0);
    CHECK(out[sizeof(V1_STATE)] == 0xEE);                /* nothing written past its buffer */

    /* 4. version 1 program, version 1 driver: as before */
    n = v1_reply(&d1, out, sizeof(V1_STATE));
    CHECK(n == sizeof(V1_STATE) && v1_accept(out, n, &p1) && p1.Vector == 0x45);

    /* refusals: too small, a wrong version or size */
    CHECK(msimon_state_reply(&d2, out, sizeof(V1_STATE) - 1) == 0);
    CHECK(msimon_state_reply(&d2, 0, sizeof(MSIMON_STATE)) == 0);
    n = msimon_state_reply(&d2, out, sizeof(MSIMON_STATE));
    CHECK(!msimon_state_accept(out, sizeof(V1_STATE) - 1, &p2));
    ((MSIMON_STATE *)out)->Version = 3;
    CHECK(!msimon_state_accept(out, n, &p2));
    ((MSIMON_STATE *)out)->Version = 1;                  /* version 1 with version 2's size */
    CHECK(!msimon_state_accept(out, n, &p2));
    ((MSIMON_STATE *)out)->Version = 2;
    CHECK(!msimon_state_accept(out, sizeof(V1_STATE), &p2));   /* version 2, cut short */
}

int main(void)
{
    MSIMON_NT_SNAPSHOT s;

    test_state_pairs();

    /* the layout is record 07's */
    CHECK(sizeof(MSIMON_NT_SNAPSHOT) == 200);
    CHECK((char *)&s.Generation - (char *)&s == 24);
    CHECK((char *)&s.InitReason - (char *)&s == 56);
    CHECK((char *)&s.LineVector - (char *)&s == 92);
    CHECK((char *)&s.Calls - (char *)&s == 124);
    CHECK((char *)&s.NotMine - (char *)&s == 128);
    CHECK((char *)&s.DriverName[0] - (char *)&s == 132);
    CHECK((char *)&s.IsaIrq - (char *)&s == 148);
    CHECK((char *)&s.IsaReason[0] - (char *)&s == 180);
    CHECK((char *)&s.Flags - (char *)&s == 196);

    /* Size 200 with Flags: every field, Flags taken */
    make(200, 1, MSIMON_NT_INCOMPLETE);
    CHECK(msimon_nt_parse(buf, 200, &s) == 200);
    CHECK(s.Size == 200 && s.Version == 1 && s.Header == 0x1008 && s.Generation == 0x1018);
    CHECK(s.NotMine == 0x1080 && s.IsaHighDetail == 0x1000 + 176 && s.IsaReason[15] == 0x21);
    CHECK((s.Flags & MSIMON_NT_INCOMPLETE) != 0);
    CHECK(strcmp(s.DriverName, "msgdemo") == 0);

    /* a complete one */
    make(200, 1, 0);
    CHECK(msimon_nt_parse(buf, 200, &s) == 200 && s.Flags == 0);

    /* Size 196 (before Flags): read, Flags 0 even when bytes follow */
    make(196, 1, 0);
    put(196, MSIMON_NT_INCOMPLETE);
    CHECK(msimon_nt_parse(buf, 200, &s) == 196 && s.Flags == 0 && s.NotMine == 0x1080);
    CHECK(msimon_nt_parse(buf, 196, &s) == 196 && s.Flags == 0);

    /* a value shorter than its Size: only what both cover */
    make(200, 1, MSIMON_NT_INCOMPLETE);
    CHECK(msimon_nt_parse(buf, 198, &s) == 198 && s.Flags == 0);
    CHECK(msimon_nt_parse(buf, 196, &s) == 196 && s.Flags == 0);
    CHECK(msimon_nt_parse(buf, 195, &s) == 0);

    /* too short, version 0, no buffer */
    make(195, 1, 0);
    CHECK(msimon_nt_parse(buf, 200, &s) == 0);
    make(24, 1, 0);
    CHECK(msimon_nt_parse(buf, 200, &s) == 0);
    make(200, 0, 0);
    CHECK(msimon_nt_parse(buf, 200, &s) == 0);
    CHECK(msimon_nt_parse(0, 200, &s) == 0);

    /* a later, longer snapshot: the known fields, Flags among them */
    make(260, 2, MSIMON_NT_INCOMPLETE);
    put(196, MSIMON_NT_INCOMPLETE);
    CHECK(msimon_nt_parse(buf, 260, &s) == 260 && s.Version == 2 && (s.Flags & MSIMON_NT_INCOMPLETE));

    /* a driver name of 16 characters is cut, never unterminated */
    make(200, 1, 0);
    memcpy(buf + 132, "ABCDEFGHIJKLMNOP", 16);
    CHECK(msimon_nt_parse(buf, 200, &s) == 200 && strlen(s.DriverName) == 15);

    test_history();
    printf("msnaptest: %d checks, %d failed\n", checks, failed);
    return failed != 0;
}
