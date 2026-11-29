/* SPDX-License-Identifier: MPL-2.0 */
/*
 * test_samples.c - host tests for the samples' decisions that need no
 * system (src/samples/common/msgrule.h; design record 02, section 5): the
 * check of a ping run's parameters, the deadline arithmetic, the walk of
 * a capability list with its four outcomes, what the Enable bits say
 * after a run, the pass rule, and the comparison of a service's image
 * path with a file's. They run the samples' own functions.
 *
 * Built and run by test/host/run.cmd with any C compiler for the host.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>

#include "msgsmpl.h"
#include "msgrule.h"

static int failures;
static int checks;

#define CHECK(cond) do { checks++; if (!(cond)) { failures++; \
    printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

/* ---- A run's parameters ---------------------------------------------------- */

static MSGSMPL_PING_IN GoodIn(void)
{
    MSGSMPL_PING_IN in;

    memset(&in, 0, sizeof(in));
    in.Size = sizeof(in);
    return in;
}

static void TestPing(void)
{
    MSGSMPL_PING_IN in, run;

    /* all defaults */
    in = GoodIn();
    memset(&run, 0xEE, sizeof(run));
    CHECK(MsgRuleCheckPing(&in, sizeof(in), &run));
    CHECK(run.Count == 1000 && run.TimeoutMs == 1000 && run.Wanted == 1);
    CHECK(run.Source == MSGSMPL_SOURCE_REPORTED && run.Flags == 0 && run.Size == sizeof(in));

    /* the size: the buffer's and the structure's own */
    CHECK(!MsgRuleCheckPing(&in, sizeof(in) - 1, &run));
    CHECK(!MsgRuleCheckPing(&in, 0, &run));
    CHECK(MsgRuleCheckPing(&in, sizeof(in) + 8, &run));
    in.Size = sizeof(in) - 4;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));
    in.Size = sizeof(in) + 4;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));
    in.Size = 0;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));

    /* the source */
    in = GoodIn();
    in.Source = MSGSMPL_SOURCE_OWN;
    CHECK(MsgRuleCheckPing(&in, sizeof(in), &run) && run.Source == MSGSMPL_SOURCE_OWN);
    in.Source = MSGSMPL_SOURCE_ISA;
    CHECK(MsgRuleCheckPing(&in, sizeof(in), &run) && run.Source == MSGSMPL_SOURCE_ISA);
    in.Source = 3;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));
    in.Source = 0xFFFFFFFFUL;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));

    /* the flags: the one known bit; 0x1 (attach mode, reserved) and the rest refused */
    in = GoodIn();
    in.Flags = MSGSMPL_PING_NO_FALLBACK;
    CHECK(MsgRuleCheckPing(&in, sizeof(in), &run) && run.Flags == MSGSMPL_PING_NO_FALLBACK);
    in.Flags = 0x1;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));
    in.Flags = MSGSMPL_PING_NO_FALLBACK | 0x1;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));
    /* the second connect of msgsoak (design record 02, section 6) */
    in.Flags = MSGSMPL_PING_SECOND;
    CHECK(MsgRuleCheckPing(&in, sizeof(in), &run) && run.Flags == MSGSMPL_PING_SECOND);
    in.Flags = MSGSMPL_PING_SECOND | MSGSMPL_PING_NO_FALLBACK;
    CHECK(MsgRuleCheckPing(&in, sizeof(in), &run));
    in.Flags = MSGSMPL_PING_SECOND | 0x1;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));
    /* the keep-connection mode (design record 02, section 6.2) */
    in.Flags = MSGSMPL_PING_KEEP;
    CHECK(MsgRuleCheckPing(&in, sizeof(in), &run) && run.Flags == MSGSMPL_PING_KEEP);
    in.Flags = MSGSMPL_PING_KEEP | MSGSMPL_PING_NO_FALLBACK | MSGSMPL_PING_SECOND;
    CHECK(MsgRuleCheckPing(&in, sizeof(in), &run));
    in.Flags = MSGSMPL_PING_KEEP | 0x1;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));
    in.Flags = MSGSMPL_PING_NO_ISA;
    CHECK(MsgRuleCheckPing(&in, sizeof(in), &run) && run.Flags == MSGSMPL_PING_NO_ISA);
    in.Source = MSGSMPL_SOURCE_ISA;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));
    in.Source = MSGSMPL_SOURCE_REPORTED;
    in.Flags = 0x20;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));
    in.Flags = 0x80000000UL;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));

    /* the count: the value that used to wrap the token, and the limit */
    in = GoodIn();
    in.Count = 1;
    CHECK(MsgRuleCheckPing(&in, sizeof(in), &run) && run.Count == 1);
    in.Count = MSGRULE_COUNT_MAX;
    CHECK(MsgRuleCheckPing(&in, sizeof(in), &run) && run.Count == MSGRULE_COUNT_MAX);
    /* the driver takes msgsoak's longer runs of a sleep's round (/sn), up to its own limit */
    CHECK(MSGRULE_RUN_COUNT_MAX == 10000000UL && MSGRULE_RUN_COUNT_MAX > MSGRULE_COUNT_MAX);
    in.Count = MSGRULE_COUNT_MAX + 1;
    CHECK(MsgRuleCheckPing(&in, sizeof(in), &run) && run.Count == MSGRULE_COUNT_MAX + 1);
    in.Count = MSGRULE_RUN_COUNT_MAX;
    CHECK(MsgRuleCheckPing(&in, sizeof(in), &run) && run.Count == MSGRULE_RUN_COUNT_MAX);
    in.Count = MSGRULE_RUN_COUNT_MAX + 1;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));
    in.Count = 0xFFFFFFFFUL;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));

    /* the timeout */
    in = GoodIn();
    in.TimeoutMs = MSGRULE_TIMEOUT_MIN;
    CHECK(MsgRuleCheckPing(&in, sizeof(in), &run) && run.TimeoutMs == MSGRULE_TIMEOUT_MIN);
    in.TimeoutMs = MSGRULE_TIMEOUT_MIN - 1;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));
    in.TimeoutMs = 1;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));
    in.TimeoutMs = MSGRULE_TIMEOUT_MAX;
    CHECK(MsgRuleCheckPing(&in, sizeof(in), &run) && run.TimeoutMs == MSGRULE_TIMEOUT_MAX);
    in.TimeoutMs = MSGRULE_TIMEOUT_MAX + 1;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));
    in.TimeoutMs = 0xFFFFFFFFUL;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));
    in.TimeoutMs = 0xFFFFFFF6UL;            /* the value at which a sum in steps of ten wrapped */
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));

    /* the messages wanted */
    in = GoodIn();
    in.Wanted = MSGRULE_WANTED_MAX;
    CHECK(MsgRuleCheckPing(&in, sizeof(in), &run) && run.Wanted == MSGRULE_WANTED_MAX);
    in.Wanted = MSGRULE_WANTED_MAX + 1;
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run));

    /* a refused call leaves Run alone */
    in = GoodIn();
    in.Count = 0xFFFFFFFFUL;
    memset(&run, 0xEE, sizeof(run));
    CHECK(!MsgRuleCheckPing(&in, sizeof(in), &run) && run.Count == 0xEEEEEEEEUL);

    /* the worst admitted run is bounded by the run's own limit, not by count times timeout */
    CHECK(MsgRuleMs(MSGRULE_RUN_LIMIT_MS) < MsgRuleMs(MSGRULE_TIMEOUT_MAX) * MSGRULE_RUN_COUNT_MAX);
}

/* ---- Deadlines -------------------------------------------------------------- */

static void TestDeadline(void)
{
    const MSGRULE_U64 top = ~(MSGRULE_U64)0;
    MSGRULE_U64 start, len;

    CHECK(MsgRuleMs(1) == 10000);
    CHECK(MsgRuleMs(0) == 0);
    /* no 32-bit product: the largest argument does not wrap */
    CHECK(MsgRuleMs(0xFFFFFFFFUL) == (MSGRULE_U64)0xFFFFFFFFUL * 10000);
    CHECK(MsgRuleMs(0xFFFFFFFFUL) / 10000 == 0xFFFFFFFFUL);

    start = 5000000;
    len = MsgRuleMs(1000);
    CHECK(!MsgRuleExpired(start, start, len));
    CHECK(!MsgRuleExpired(start, start + len - 1, len));
    CHECK(MsgRuleExpired(start, start + len, len));
    CHECK(MsgRuleExpired(start, start + len + 1, len));
    CHECK(MsgRuleExpired(start, start, 0));
    CHECK(MsgRuleLeft(start, start, len) == len);
    CHECK(MsgRuleLeft(start, start + 1, len) == len - 1);
    CHECK(MsgRuleLeft(start, start + len, len) == 0);
    CHECK(MsgRuleLeft(start, start + len + 12345, len) == 0);

    /* a start just before the clock's wrap: start + len would wrap, the difference does not */
    start = top - 4999;
    CHECK(!MsgRuleExpired(start, top, len));
    CHECK(!MsgRuleExpired(start, 0, len));                  /* 5000 units later */
    CHECK(!MsgRuleExpired(start, len - 5001, len));
    CHECK(MsgRuleExpired(start, len - 5000, len));
    CHECK(MsgRuleLeft(start, 0, len) == len - 5000);
    CHECK(MsgRuleLeft(start, len - 5000, len) == 0);

    /* the longest lengths the driver uses */
    CHECK(!MsgRuleExpired(0, MsgRuleMs(MSGRULE_RUN_LIMIT_MS) - 1, MsgRuleMs(MSGRULE_RUN_LIMIT_MS)));
    CHECK(MsgRuleExpired(0, MsgRuleMs(MSGRULE_RUN_LIMIT_MS), MsgRuleMs(MSGRULE_RUN_LIMIT_MS)));
    CHECK(MsgRuleExpired(top, MsgRuleMs(MSGRULE_TIMEOUT_MAX) - 1, MsgRuleMs(MSGRULE_TIMEOUT_MAX)));

    /* the next wait: never 0 (which would spin), never more than a poll interval */
    CHECK(MsgRuleWaitMs(0) == 1);
    CHECK(MsgRuleWaitMs(1) == 1);
    CHECK(MsgRuleWaitMs(10000) == 1);
    CHECK(MsgRuleWaitMs(10001) == 2);
    CHECK(MsgRuleWaitMs(MsgRuleMs(MSGRULE_POLL_MS)) == MSGRULE_POLL_MS);
    CHECK(MsgRuleWaitMs(MsgRuleMs(MSGRULE_POLL_MS) + 1) == MSGRULE_POLL_MS);
    CHECK(MsgRuleWaitMs(MsgRuleMs(MSGRULE_TIMEOUT_MAX)) == MSGRULE_POLL_MS);
    CHECK(MsgRuleWaitMs(top) == MSGRULE_POLL_MS);
    CHECK(MsgRuleWaitMs(top - 9998) == MSGRULE_POLL_MS);    /* the rounding does not wrap into 0 */
}

/* ---- The capability walk ------------------------------------------------------ */

typedef struct _SIM {
    unsigned char cfg[256];
    long failAt;                /* a read that covers this offset fails; -1: none */
    int reads;
    int outside;                /* reads beyond the 256 bytes */
} SIM;

static int SimRead(void *Context, unsigned long Offset, void *Buffer, unsigned long Length)
{
    SIM *s = (SIM *)Context;

    s->reads++;
    if (Offset + Length > 256) {
        s->outside++;
        return 0;
    }
    if (s->failAt >= 0 && (unsigned long)s->failAt >= Offset && (unsigned long)s->failAt < Offset + Length)
        return 0;
    memcpy(Buffer, s->cfg + Offset, Length);
    return 1;
}

/* A type 0 function with a capability list: PM at 40h, MSI at 50h, MSI-X at 70h. */
static void SimInit(SIM *s)
{
    memset(s, 0, sizeof(*s));
    s->failAt = -1;
    s->cfg[0] = 0x34; s->cfg[1] = 0x12; s->cfg[2] = 0xE8; s->cfg[3] = 0x11;
    s->cfg[6] = 0x10;                                   /* Status: a capability list */
    s->cfg[0x0E] = 0x00;
    s->cfg[0x34] = 0x40;
    s->cfg[0x40] = 0x01; s->cfg[0x41] = 0x50;           /* power management */
    s->cfg[0x50] = 0x05; s->cfg[0x51] = 0x70;           /* MSI, 32-bit */
    s->cfg[0x52] = 0x00; s->cfg[0x53] = 0x00;
    s->cfg[0x70] = 0x11; s->cfg[0x71] = 0x00;           /* MSI-X, a table of 4 in BAR 1 */
    s->cfg[0x72] = 0x03; s->cfg[0x73] = 0x00;
    s->cfg[0x74] = 0x01;
    s->cfg[0x78] = 0x01; s->cfg[0x79] = 0x08;
}

static unsigned long Walk(SIM *s, unsigned char id, unsigned long *off, unsigned long *ctl)
{
    *off = *ctl = 0xDEAD;
    s->reads = s->outside = 0;
    return MsgRuleCapFind(SimRead, s, id, off, ctl);
}

static void TestWalk(void)
{
    SIM s;
    unsigned long off, ctl, n;
    static const long steps[] = { 0, 1, 6, 0x0E, 0x34, 0x40, 0x41, 0x50, 0x52, 0x53 };

    /* found */
    SimInit(&s);
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_FOUND && off == 0x50 && ctl == 0);
    CHECK(Walk(&s, MSGRULE_CAP_MSIX, &off, &ctl) == MSGRULE_CAP_FOUND && off == 0x70 && ctl == 3);
    s.cfg[0x52] = 0x81; s.cfg[0x53] = 0x01;             /* enabled, 64-bit, per-vector masking */
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_FOUND && off == 0x50 && ctl == 0x0181);
    s.cfg[0x73] = 0x80;
    CHECK(Walk(&s, MSGRULE_CAP_MSIX, &off, &ctl) == MSGRULE_CAP_FOUND && ctl == 0x8003);
    CHECK(s.outside == 0);

    /* the two reserved low bits of a pointer are ignored */
    SimInit(&s);
    s.cfg[0x34] = 0x43;
    s.cfg[0x41] = 0x52;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_FOUND && off == 0x50);

    /* a CardBus bridge keeps its pointer at 14h */
    SimInit(&s);
    s.cfg[0x0E] = 0x82;
    s.cfg[0x34] = 0x00;
    s.cfg[0x14] = 0x50;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_FOUND && off == 0x50);
    /* a multi-function bridge */
    SimInit(&s);
    s.cfg[0x0E] = 0x81;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_FOUND && off == 0x50);

    /* absent: no list; an empty list; a list without it */
    SimInit(&s);
    s.cfg[6] = 0x00;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_ABSENT && off == 0 && ctl == 0);
    SimInit(&s);
    s.cfg[0x34] = 0x00;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_ABSENT);
    SimInit(&s);
    s.cfg[0x51] = 0x00;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_FOUND);
    CHECK(Walk(&s, MSGRULE_CAP_MSIX, &off, &ctl) == MSGRULE_CAP_ABSENT && off == 0 && ctl == 0);
    SimInit(&s);
    s.cfg[0x41] = 0x70;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_ABSENT);

    /* malformed: a pointer into the header */
    SimInit(&s);
    s.cfg[0x34] = 0x3C;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_MALFORMED && off == 0 && ctl == 0);
    SimInit(&s);
    s.cfg[0x41] = 0x04;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_MALFORMED);
    /* a list that does not end, by itself and through a longer cycle: a bounded number of reads */
    SimInit(&s);
    s.cfg[0x41] = 0x40;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_MALFORMED);
    CHECK(s.reads <= 4 + MSGRULE_CAP_MOST);
    SimInit(&s);
    s.cfg[0x50] = 0x09;
    s.cfg[0x71] = 0x40;
    s.cfg[0x70] = 0x09;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_MALFORMED);
    CHECK(s.reads <= 4 + MSGRULE_CAP_MOST);
    /* an unknown header type */
    SimInit(&s);
    s.cfg[0x0E] = 0x05;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_MALFORMED);
    /* a capability that does not fit below 100h: each MSI layout at its last place and one past */
    SimInit(&s);
    s.cfg[0x41] = 0xF4;
    s.cfg[0xF4] = 0x05;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_FOUND && off == 0xF4);  /* 0Ah bytes */
    s.cfg[0xF6] = 0x80;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_MALFORMED);             /* 0Eh */
    SimInit(&s);
    s.cfg[0x41] = 0xF0;
    s.cfg[0xF0] = 0x05;
    s.cfg[0xF2] = 0x80;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_FOUND && off == 0xF0);
    s.cfg[0xF2] = 0x00; s.cfg[0xF3] = 0x01;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_MALFORMED);             /* 14h */
    SimInit(&s);
    s.cfg[0x41] = 0xEC;
    s.cfg[0xEC] = 0x05;
    s.cfg[0xEE] = 0x00; s.cfg[0xEF] = 0x01;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_FOUND && off == 0xEC);
    s.cfg[0xEE] = 0x80;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_MALFORMED);             /* 18h */
    SimInit(&s);
    s.cfg[0x41] = 0xE8;
    s.cfg[0xE8] = 0x05;
    s.cfg[0xEA] = 0x80; s.cfg[0xEB] = 0x01;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_FOUND && off == 0xE8);
    CHECK(s.outside == 0);
    /* MSI-X: its 0Ch bytes, and a BAR indicator that names no BAR */
    SimInit(&s);
    s.cfg[0x41] = 0xF4;
    s.cfg[0xF4] = 0x11;
    CHECK(Walk(&s, MSGRULE_CAP_MSIX, &off, &ctl) == MSGRULE_CAP_FOUND && off == 0xF4);
    s.cfg[0x41] = 0xF8;
    s.cfg[0xF8] = 0x11;
    s.cfg[0xF4] = 0x09; s.cfg[0xF5] = 0xF8;
    CHECK(Walk(&s, MSGRULE_CAP_MSIX, &off, &ctl) == MSGRULE_CAP_MALFORMED);
    CHECK(s.outside == 0);
    SimInit(&s);
    s.cfg[0x74] = 0x06;
    CHECK(Walk(&s, MSGRULE_CAP_MSIX, &off, &ctl) == MSGRULE_CAP_MALFORMED);
    s.cfg[0x74] = 0x05;
    CHECK(Walk(&s, MSGRULE_CAP_MSIX, &off, &ctl) == MSGRULE_CAP_FOUND);
    s.cfg[0x78] = 0x07;
    CHECK(Walk(&s, MSGRULE_CAP_MSIX, &off, &ctl) == MSGRULE_CAP_MALFORMED);

    /* the longest list there can be, 48 entries: read to its end, and found at its end */
    SimInit(&s);
    for (n = 0; n < MSGRULE_CAP_MOST; n++) {
        s.cfg[0x40 + 4 * n] = 0x09;
        s.cfg[0x41 + 4 * n] = (unsigned char)(n + 1 < MSGRULE_CAP_MOST ? 0x44 + 4 * n : 0);
    }
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_ABSENT);
    s.cfg[0xFC] = 0x11;
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_ABSENT);
    s.cfg[0xFD] = 0x40;                                 /* and back to the first: it does not end */
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_MALFORMED);
    CHECK(s.outside == 0);

    /* not read: no function there (all ones), whatever else the bytes say */
    SimInit(&s);
    memset(s.cfg, 0xFF, sizeof(s.cfg));
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_READ_FAILED && off == 0 && ctl == 0);
    CHECK(Walk(&s, MSGRULE_CAP_MSIX, &off, &ctl) == MSGRULE_CAP_READ_FAILED);
    /* not read: a failure at each read of the walk, the control word's included; never found */
    for (n = 0; n < sizeof(steps) / sizeof(steps[0]); n++) {
        SimInit(&s);
        s.failAt = steps[n];
        CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_READ_FAILED);
        CHECK(off == 0 && ctl == 0);
    }
    SimInit(&s);
    s.failAt = 0x72;                                    /* MSI-X Message Control */
    CHECK(Walk(&s, MSGRULE_CAP_MSI, &off, &ctl) == MSGRULE_CAP_FOUND);
    CHECK(Walk(&s, MSGRULE_CAP_MSIX, &off, &ctl) == MSGRULE_CAP_READ_FAILED && off == 0 && ctl == 0);
    s.failAt = 0x74;
    CHECK(Walk(&s, MSGRULE_CAP_MSIX, &off, &ctl) == MSGRULE_CAP_READ_FAILED);
    s.failAt = 0x78;
    CHECK(Walk(&s, MSGRULE_CAP_MSIX, &off, &ctl) == MSGRULE_CAP_READ_FAILED);
}

/* ---- The Enable bits after a run ------------------------------------------------ */

static void TestEnable(void)
{
    unsigned long a, b;

    /* clear: both walks ended, by a capability with its bit clear or by none */
    CHECK(MsgRuleEnable(MSGRULE_CAP_FOUND, 0x0080, MSGRULE_CAP_FOUND, 0x0003) == MSGRULE_ENABLE_CLEAR);
    CHECK(MsgRuleEnable(MSGRULE_CAP_FOUND, 0x0080, MSGRULE_CAP_ABSENT, 0) == MSGRULE_ENABLE_CLEAR);
    CHECK(MsgRuleEnable(MSGRULE_CAP_ABSENT, 0, MSGRULE_CAP_FOUND, 0x7FFF) == MSGRULE_ENABLE_CLEAR);
    CHECK(MsgRuleEnable(MSGRULE_CAP_ABSENT, 0, MSGRULE_CAP_ABSENT, 0) == MSGRULE_ENABLE_CLEAR);
    /* set */
    CHECK(MsgRuleEnable(MSGRULE_CAP_FOUND, 0x0001, MSGRULE_CAP_ABSENT, 0) == MSGRULE_ENABLE_SET);
    CHECK(MsgRuleEnable(MSGRULE_CAP_ABSENT, 0, MSGRULE_CAP_FOUND, 0x8000) == MSGRULE_ENABLE_SET);
    CHECK(MsgRuleEnable(MSGRULE_CAP_FOUND, 0x0001, MSGRULE_CAP_READ_FAILED, 0) == MSGRULE_ENABLE_SET);
    CHECK(MsgRuleEnable(MSGRULE_CAP_MALFORMED, 0, MSGRULE_CAP_FOUND, 0x8000) == MSGRULE_ENABLE_SET);
    /* the other capability's bit position means nothing */
    CHECK(MsgRuleEnable(MSGRULE_CAP_FOUND, 0x8000, MSGRULE_CAP_FOUND, 0x0001) == MSGRULE_ENABLE_CLEAR);
    /* a walk that did not end: not known, never clear - the control word of a failed read is 0 */
    for (a = MSGRULE_CAP_MALFORMED; a <= MSGRULE_CAP_READ_FAILED + 1; a++) {
        for (b = MSGRULE_CAP_FOUND; b <= MSGRULE_CAP_READ_FAILED + 1; b++) {
            CHECK(MsgRuleEnable(a, 0, b, 0) == MSGRULE_ENABLE_UNKNOWN);
            CHECK(MsgRuleEnable(b, 0, a, 0) == MSGRULE_ENABLE_UNKNOWN);
        }
    }
    /* a control word is believed only with FOUND */
    CHECK(MsgRuleEnable(MSGRULE_CAP_READ_FAILED, 0x0001, MSGRULE_CAP_ABSENT, 0) == MSGRULE_ENABLE_UNKNOWN);
    CHECK(MsgRuleEnable(MSGRULE_CAP_ABSENT, 0x0001, MSGRULE_CAP_ABSENT, 0x8000) == MSGRULE_ENABLE_CLEAR);
}

/* ---- The pass rule ----------------------------------------------------------------- */

static MSGSMPL_PING_OUT GoodMsi(void)
{
    MSGSMPL_PING_OUT o;

    memset(&o, 0, sizeof(o));
    o.Size = sizeof(o);
    o.Path = MSGSMPL_PATH_MSI;
    o.End = MSGSMPL_END_COMPLETE;
    o.ClaimStatus = MSGSMPL_STATUS_NOT_CALLED;
    o.ConnectStatus = 0;
    o.IntxDisable = 2;                      /* not looked at on this path */
    o.BusMaster = 1;
    o.Sent = o.Delivered = 1000;
    o.Entries = o.Owned = 1000;
    o.DisconnectStatus = 0;
    o.ReleaseStatus = MSGSMPL_STATUS_NOT_CALLED;
    o.MsiWalk = MSGRULE_CAP_FOUND;
    o.MsixWalk = MSGRULE_CAP_ABSENT;
    o.EnableAfter = MSGRULE_ENABLE_CLEAR;
    o.SecondStatus = MSGSMPL_STATUS_NOT_CALLED;
    return o;
}

static MSGSMPL_PING_OUT GoodIntx(void)
{
    MSGSMPL_PING_OUT o = GoodMsi();

    o.Path = MSGSMPL_PATH_INTX;
    o.ConnectStatus = 4;                    /* NO_VECTORS: the refusal that led here */
    o.DisconnectStatus = MSGSMPL_STATUS_NOT_CALLED;
    o.IntxDisable = 0;
    o.Entries = 1500;                       /* a shared line: others' interrupts too */
    o.Empty = 500;
    o.QuietEntries = 7;                     /* and in the window: reported, not judged */
    return o;
}

static void TestPass(void)
{
    MSGSMPL_PING_OUT o;
    unsigned long end;

    o = GoodMsi();
    CHECK(MsgRulePass(&o, 1000));
    o = GoodIntx();
    CHECK(MsgRulePass(&o, 1000));
    o = GoodMsi();
    o.Sent = o.Delivered = 1;
    CHECK(MsgRulePass(&o, 1));

    /* the path */
    o = GoodMsi(); o.Path = MSGSMPL_PATH_NONE; CHECK(!MsgRulePass(&o, 1000));
    o = GoodMsi(); o.Path = 3; CHECK(!MsgRulePass(&o, 1000));
    /* why it ended: anything but by itself */
    for (end = MSGSMPL_END_CANCEL; end <= MSGSMPL_END_NOT_IDLE + 1; end++) {
        o = GoodMsi(); o.End = end; CHECK(!MsgRulePass(&o, 1000));
        o = GoodIntx(); o.End = end; CHECK(!MsgRulePass(&o, 1000));
    }
    /* the counts */
    o = GoodMsi(); o.Delivered = 999; CHECK(!MsgRulePass(&o, 1000));
    o = GoodMsi(); o.Delivered = 999; o.Lost = 1; CHECK(!MsgRulePass(&o, 1000));
    o = GoodMsi(); o.Sent = 999; o.Delivered = 999; CHECK(!MsgRulePass(&o, 1000));
    o = GoodMsi(); o.Sent = 1001; CHECK(!MsgRulePass(&o, 1000));
    o = GoodMsi(); o.Lost = 1; CHECK(!MsgRulePass(&o, 1000));
    o = GoodMsi(); CHECK(!MsgRulePass(&o, 999));
    o = GoodMsi(); o.Sent = o.Delivered = 0; CHECK(!MsgRulePass(&o, 0));
    o = GoodMsi(); o.Duplicates = 1; CHECK(!MsgRulePass(&o, 1000));
    o = GoodMsi(); o.Late = 1; CHECK(!MsgRulePass(&o, 1000));
    /* the window before the disconnect: the device's own cause fails, a shared line's traffic does not */
    o = GoodMsi(); o.QuietOwned = 1; CHECK(!MsgRulePass(&o, 1000));
    o = GoodIntx(); o.QuietOwned = 1; CHECK(!MsgRulePass(&o, 1000));
    o = GoodIntx(); o.QuietEntries = 100000; CHECK(MsgRulePass(&o, 1000));
    o = GoodIntx(); o.Empty = 0xFFFFFFFFUL; o.Entries = 0xFFFFFFFFUL; CHECK(MsgRulePass(&o, 1000));
    /* the verdict is the rule; MsgRulePass is its plain pass and nothing else */
    o = GoodMsi(); CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_PASS);
    o = GoodIntx(); CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_PASS);
    o = GoodMsi(); o.Lost = 1; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_FAIL);
    /* the msi4nt path, an entry without a cause. On a device that sends one message for a
       trigger it fails, however the driver reported it */
    o = GoodMsi(); o.Empty = 1; o.Entries = 1001; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.Empty = 1; o.Entries = 1001; o.Repeats = 2; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_FAIL);
    /* on a device that may repeat a message it is never a pass: qualified up to one for each
       delivery, failed beyond */
    o = GoodMsi(); o.Repeats = 1; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_PASS);  /* none: the strict rule held */
    o = GoodMsi(); o.Repeats = 1; o.Empty = 1; o.Entries = 1001;
    CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_QUALIFIED && !MsgRulePass(&o, 1000));
    o = GoodMsi(); o.Repeats = 1; o.Empty = 22; o.Entries = 1022;
    CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_QUALIFIED && !MsgRulePass(&o, 1000));
    /* the counterexample: a path that entered the routine twice for every message gives every
       trigger delivered, as many entries without a cause, and no duplicate by the tokens. That
       must not be a pass */
    o = GoodMsi(); o.Repeats = 1; o.Empty = 1000; o.Entries = 2000;
    CHECK(o.Delivered == 1000 && o.Duplicates == 0);
    CHECK(!MsgRulePass(&o, 1000));
    CHECK(MsgRuleVerdict(&o, 1000) != MSGRULE_VERDICT_PASS);
    CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_QUALIFIED);
    o = GoodMsi(); o.Repeats = 1; o.Empty = 1001; o.Entries = 2001; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_FAIL);
    /* qualified is the last step: every other failure stays a failure on such a device */
    o = GoodMsi(); o.Repeats = 1; o.Empty = 22; o.Duplicates = 1; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.Repeats = 1; o.Empty = 22; o.Late = 1; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.Repeats = 1; o.Empty = 22; o.Delivered = 999; o.Lost = 1; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.Repeats = 1; o.Empty = 22; o.End = MSGSMPL_END_STOP; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.Repeats = 1; o.Empty = 22; o.DisconnectStatus = 10; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.Repeats = 1; o.Empty = 22; o.Quarantined = 1; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.Repeats = 1; o.Empty = 22; o.EnableAfter = MSGRULE_ENABLE_UNKNOWN; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_FAIL);
    /* the fallback of such a device: a shared line's entries are no part of this */
    o = GoodIntx(); o.Repeats = 1; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_PASS);
    /* Bus Master Enable: clear, and not read */
    o = GoodMsi(); o.BusMaster = 0; CHECK(!MsgRulePass(&o, 1000));
    o = GoodMsi(); o.BusMaster = 2; CHECK(!MsgRulePass(&o, 1000));
    /* the msi4nt path: the connect, the disconnect, a quarantine, the capability gone */
    o = GoodMsi(); o.ConnectStatus = 10; CHECK(!MsgRulePass(&o, 1000));
    o = GoodMsi(); o.DisconnectStatus = 10; CHECK(!MsgRulePass(&o, 1000));
    o = GoodMsi(); o.DisconnectStatus = MSGSMPL_STATUS_NOT_CALLED; CHECK(!MsgRulePass(&o, 1000));
    o = GoodMsi(); o.Quarantined = 1; CHECK(!MsgRulePass(&o, 1000));
    o = GoodMsi(); o.MsiWalk = MSGRULE_CAP_ABSENT; CHECK(!MsgRulePass(&o, 1000));
    o = GoodMsi(); o.MsiWalk = MSGRULE_CAP_ABSENT; o.MsixWalk = MSGRULE_CAP_FOUND; CHECK(MsgRulePass(&o, 1000));
    /* the fallback: Interrupt Disable set, and not known */
    o = GoodIntx(); o.IntxDisable = 1; CHECK(!MsgRulePass(&o, 1000));
    o = GoodIntx(); o.IntxDisable = 2; CHECK(!MsgRulePass(&o, 1000));
    o = GoodIntx(); o.MsiWalk = MSGRULE_CAP_ABSENT; CHECK(MsgRulePass(&o, 1000));   /* a device without MSI */
    /* the Enable bits: set, and not known */
    o = GoodMsi(); o.EnableAfter = MSGRULE_ENABLE_SET; CHECK(!MsgRulePass(&o, 1000));
    o = GoodMsi(); o.EnableAfter = MSGRULE_ENABLE_UNKNOWN; CHECK(!MsgRulePass(&o, 1000));
    o = GoodIntx(); o.EnableAfter = MSGRULE_ENABLE_SET; CHECK(!MsgRulePass(&o, 1000));
    o = GoodIntx(); o.EnableAfter = MSGRULE_ENABLE_UNKNOWN; CHECK(!MsgRulePass(&o, 1000));
    o = GoodMsi(); o.EnableAfter = 3; CHECK(!MsgRulePass(&o, 1000));
    /* the case this rule exists for: the control word's read failed after the run */
    o = GoodMsi();
    o.MsiWalk = MSGRULE_CAP_READ_FAILED;
    o.EnableAfter = MsgRuleEnable(o.MsiWalk, 0, o.MsixWalk, 0);
    CHECK(o.EnableAfter == MSGRULE_ENABLE_UNKNOWN && !MsgRulePass(&o, 1000));
}

/* ---- A service's image path ---------------------------------------------------------- */

static void TestPath(void)
{
    static const char win[] = "C:\\WINDOWS";
    static const char file[] = "C:\\tools\\msi4nt\\msginfod.sys";
    static const char quoted[] = { '"', 'C', ':', '\\', 'x', '.', 's', 'y', 's', '"', 0 };
    char out[64], small[12], big[600];

    /* the forms the service control manager stores */
    CHECK(MsgRuleImagePath("C:\\tools\\msi4nt\\msginfod.sys", win, out, sizeof(out)) && !strcmp(out, file));
    CHECK(MsgRuleImagePath("\\??\\C:\\tools\\msi4nt\\msginfod.sys", win, out, sizeof(out)) && !strcmp(out, file));
    CHECK(MsgRuleImagePath("\\\\?\\C:\\tools\\msi4nt\\msginfod.sys", win, out, sizeof(out)) && !strcmp(out, file));
    CHECK(MsgRuleImagePath("\\SystemRoot\\System32\\drivers\\msginfod.sys", win, out, sizeof(out)) &&
          !strcmp(out, "C:\\WINDOWS\\System32\\drivers\\msginfod.sys"));
    CHECK(MsgRuleImagePath("\\systemroot\\x.sys", "D:\\WINNT\\", out, sizeof(out)) && !strcmp(out, "D:\\WINNT\\x.sys"));
    CHECK(MsgRuleImagePath("System32\\drivers\\msginfod.sys", win, out, sizeof(out)) &&
          !strcmp(out, "C:\\WINDOWS\\System32\\drivers\\msginfod.sys"));
    /* other forms are nobody's */
    CHECK(!MsgRuleImagePath("\\Device\\HarddiskVolume1\\tools\\msi4nt\\msginfod.sys", win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath("\\\\server\\share\\msginfod.sys", win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath("\\tools\\msi4nt\\msginfod.sys", win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath("\\??\\UNC\\server\\share\\msginfod.sys", win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath("\\??\\\\??\\C:\\x.sys", win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath("", win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath(NULL, win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath("C:\\x.sys", NULL, out, sizeof(out)));
    CHECK(!MsgRuleImagePath(quoted, win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath("C:/tools/msi4nt/msginfod.sys", win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath("C:tools\\msginfod.sys", win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath("C:\\", win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath("C:\\tools\\\\msginfod.sys", win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath("C:\\tools\\msginfod.sys\\", win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath("C:\\tools\\..\\msginfod.sys", win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath("C:\\tools\\.\\msginfod.sys", win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath("C:\\tools\\msginfod.sys:stream", win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath("..\\msginfod.sys", win, out, sizeof(out)));
    CHECK(!MsgRuleImagePath("System32\\x.sys", "WINDOWS", out, sizeof(out)));   /* a Windows folder that is no drive path */
    /* a name that only begins with dots is a name */
    CHECK(MsgRuleImagePath("C:\\tools\\.hidden\\..x\\msginfod.sys", win, out, sizeof(out)));
    /* what does not fit is refused, and never written past the buffer */
    memset(small, 0x55, sizeof(small));
    CHECK(!MsgRuleImagePath("C:\\tools\\x.sys", win, small, 8));
    CHECK(small[8] == 0x55 && small[11] == 0x55);
    CHECK(MsgRuleImagePath("C:\\a.sys", win, small, 9) && !strcmp(small, "C:\\a.sys"));
    CHECK(!MsgRuleImagePath("C:\\a.sys", win, small, 8));
    CHECK(!MsgRuleImagePath("C:\\a.sys", win, small, 0));
    CHECK(!MsgRuleImagePath("\\SystemRoot\\a.sys", win, small, sizeof(small)));

    /* the same path: the whole string, letters without regard to case */
    CHECK(MsgRuleSamePath(file, file));
    CHECK(MsgRuleSamePath("c:\\TOOLS\\Msi4nt\\MSGINFOD.SYS", file));
    CHECK(!MsgRuleSamePath("C:\\tools\\msi4nt\\msginfod.sy", file));
    CHECK(!MsgRuleSamePath(file, "C:\\tools\\msi4nt\\msginfod.sy"));
    CHECK(!MsgRuleSamePath("C:\\tools\\msi4nt\\msginfod.sys2", file));
    CHECK(!MsgRuleSamePath("", file));
    CHECK(MsgRuleSamePath("", ""));

    /* whose image: this file's, in each stored form */
    CHECK(MsgRuleOwnImage("\\??\\C:\\tools\\msi4nt\\msginfod.sys", win, file));
    CHECK(MsgRuleOwnImage("\\??\\c:\\Tools\\MSI4NT\\MsgInfoD.sys", win, file));
    CHECK(MsgRuleOwnImage("C:\\tools\\msi4nt\\msginfod.sys", win, file));
    CHECK(MsgRuleOwnImage("\\SystemRoot\\msginfod.sys", win, "C:\\WINDOWS\\msginfod.sys"));
    /* another copy's, in another folder or on another drive */
    CHECK(!MsgRuleOwnImage("\\??\\C:\\tools\\other\\msginfod.sys", win, file));
    CHECK(!MsgRuleOwnImage("\\??\\D:\\tools\\msi4nt\\msginfod.sys", win, file));
    /* a path that only ends as this file's does: a comparison of tails took these for it */
    CHECK(!MsgRuleOwnImage("\\??\\D:\\x\\C:\\tools\\msi4nt\\msginfod.sys", win, file));
    CHECK(!MsgRuleOwnImage("\\??\\C:\\evil\\tools\\msi4nt\\msginfod.sys", win, "C:\\tools\\msi4nt\\msginfod.sys"));
    CHECK(!MsgRuleOwnImage("\\??\\C:\\xtools\\msi4nt\\msginfod.sys", win, "C:\\tools\\msi4nt\\msginfod.sys"));
    CHECK(!MsgRuleOwnImage("\\Device\\Evil\\C:\\tools\\msi4nt\\msginfod.sys", win, file));
    CHECK(!MsgRuleOwnImage("msginfod.sys", win, file));
    /* the file itself must be a plain drive path */
    CHECK(!MsgRuleOwnImage("\\\\server\\share\\msginfod.sys", win, "\\\\server\\share\\msginfod.sys"));
    CHECK(!MsgRuleOwnImage("C:\\tools\\..\\msginfod.sys", win, "C:\\tools\\..\\msginfod.sys"));
    /* an image path longer than the comparison's room is not this file's */
    memset(big, 'a', sizeof(big));
    memcpy(big, "C:\\", 3);
    big[sizeof(big) - 1] = 0;
    CHECK(!MsgRuleOwnImage(big, win, file));

    /* whose service: this program's, another copy's, or foreign */
    CHECK(MsgRuleService(1, file, file, "msginfod.sys") == MSGRULE_SERVICE_OURS);
    CHECK(MsgRuleService(1, "c:\\TOOLS\\msi4nt\\MSGINFOD.SYS", file, "msginfod.sys") == MSGRULE_SERVICE_OURS);
    CHECK(MsgRuleService(1, "D:\\other\\msginfod.sys", file, "msginfod.sys") == MSGRULE_SERVICE_COPY);
    CHECK(MsgRuleService(1, "C:\\tools\\MsgInfoD.SYS", file, "msginfod.sys") == MSGRULE_SERVICE_COPY);
    CHECK(MsgRuleService(1, "C:\\msginfod.sys", file, "msginfod.sys") == MSGRULE_SERVICE_COPY);
    /* a kernel driver of another name, or a name that only ends alike, is nobody's to take over */
    CHECK(MsgRuleService(1, "C:\\WINDOWS\\System32\\drivers\\disk.sys", file, "msginfod.sys") == MSGRULE_SERVICE_FOREIGN);
    CHECK(MsgRuleService(1, "C:\\tools\\xmsginfod.sys", file, "msginfod.sys") == MSGRULE_SERVICE_FOREIGN);
    CHECK(MsgRuleService(1, "C:\\tools\\msginfod.sys.bak", file, "msginfod.sys") == MSGRULE_SERVICE_FOREIGN);
    CHECK(MsgRuleService(1, "C:\\msginfod.sys\\other.sys", file, "msginfod.sys") == MSGRULE_SERVICE_FOREIGN);
    /* not a kernel driver: never, whatever its image */
    CHECK(MsgRuleService(0, file, file, "msginfod.sys") == MSGRULE_SERVICE_FOREIGN);
    CHECK(MsgRuleService(0, "D:\\other\\msginfod.sys", file, "msginfod.sys") == MSGRULE_SERVICE_FOREIGN);
    /* an image or a file that is no plain drive path */
    CHECK(MsgRuleService(1, "\\??\\C:\\tools\\msi4nt\\msginfod.sys", file, "msginfod.sys") == MSGRULE_SERVICE_FOREIGN);
    CHECK(MsgRuleService(1, "msginfod.sys", file, "msginfod.sys") == MSGRULE_SERVICE_FOREIGN);
    CHECK(MsgRuleService(1, "C:\\tools\\..\\msginfod.sys", file, "msginfod.sys") == MSGRULE_SERVICE_FOREIGN);
    CHECK(MsgRuleService(1, file, "msginfod.sys", "msginfod.sys") == MSGRULE_SERVICE_FOREIGN);
}

static void TestArb(void)
{
    MSGRULE_ARB a;

    memset(&a, 0, sizeof(a));
    /* a claim answered: posted, taken once, published once, collected */
    CHECK(MsgRuleArbPost(&a, 0) && a.State == MSGRULE_ARB_POSTED);
    CHECK(!MsgRuleArbPost(&a, 0));                      /* one call at a time */
    CHECK(MsgRuleArbTake(&a) && !MsgRuleArbTake(&a));   /* not begun twice */
    CHECK(MsgRuleArbReturn(&a, 1) == MSGRULE_ARB_ANSWER && a.State == MSGRULE_ARB_DONE);
    CHECK(!MsgRuleArbPost(&a, 0));                      /* not reused before the answer is taken */
    CHECK(!MsgRuleArbTake(&a));
    CHECK(MsgRuleArbCollect(&a) && a.State == MSGRULE_ARB_FREE);
    /* a claim left while the call runs, then granted: given back, and only then free */
    CHECK(MsgRuleArbPost(&a, 0) && MsgRuleArbTake(&a));
    CHECK(!MsgRuleArbCollect(&a) && a.State == MSGRULE_ARB_LEFT);
    CHECK(!MsgRuleArbPost(&a, 1));
    CHECK(MsgRuleArbReturn(&a, 1) == MSGRULE_ARB_GIVE_BACK && a.State == MSGRULE_ARB_LEFT);
    CHECK(!MsgRuleArbPost(&a, 0) && !MsgRuleArbTake(&a));   /* occupied through the release */
    MsgRuleArbFinish(&a);
    CHECK(a.State == MSGRULE_ARB_FREE);
    /* a claim left while the call runs, then refused: nothing to give back */
    CHECK(MsgRuleArbPost(&a, 0) && MsgRuleArbTake(&a) && !MsgRuleArbCollect(&a));
    CHECK(MsgRuleArbReturn(&a, 0) == MSGRULE_ARB_WAS_LEFT);
    MsgRuleArbFinish(&a);
    CHECK(a.State == MSGRULE_ARB_FREE);
    /* a claim left before the claim thread began it: never made */
    CHECK(MsgRuleArbPost(&a, 0) && !MsgRuleArbCollect(&a));
    CHECK(!MsgRuleArbTake(&a) && a.State == MSGRULE_ARB_FREE);
    /* a release left before it was begun: made all the same, never given back */
    CHECK(MsgRuleArbPost(&a, 1) && !MsgRuleArbCollect(&a));
    CHECK(MsgRuleArbTake(&a) && a.State == MSGRULE_ARB_LEFT);
    CHECK(MsgRuleArbReturn(&a, 1) == MSGRULE_ARB_WAS_LEFT);
    MsgRuleArbFinish(&a);
    CHECK(a.State == MSGRULE_ARB_FREE);
    /* the answer and the leaving at once: whoever comes first under the lock owns it */
    CHECK(MsgRuleArbPost(&a, 1) && MsgRuleArbTake(&a));
    CHECK(MsgRuleArbReturn(&a, 1) == MSGRULE_ARB_ANSWER && MsgRuleArbCollect(&a));
    CHECK(a.State == MSGRULE_ARB_FREE);
    /* finishing does not free a record that a worker waits on, nor an answer */
    CHECK(MsgRuleArbPost(&a, 0));
    MsgRuleArbFinish(&a);
    CHECK(a.State == MSGRULE_ARB_POSTED);
    CHECK(MsgRuleArbTake(&a) && MsgRuleArbReturn(&a, 0) == MSGRULE_ARB_ANSWER);
    MsgRuleArbFinish(&a);
    CHECK(a.State == MSGRULE_ARB_DONE && MsgRuleArbCollect(&a));
    /* a second collect of a free record takes nothing and leaves nothing */
    CHECK(!MsgRuleArbCollect(&a) && a.State == MSGRULE_ARB_FREE);
}

/* msgsoak's rules (design record 02, section 6): the second connect in the
   verdict, a round cut by a sleep, and a whole soak. */
static MSGRULE_SOAK GoodSoak(void)
{
    MSGRULE_SOAK s;

    memset(&s, 0, sizeof(s));
    s.Rounds = 10;
    return s;
}

/* A run asked to keep its connection that one sleep crossed, as it should
   be: 500 trials before the sleep, the rest after the re-arm, the vector
   and data of the connect, the function holding what Info reports. */
static MSGSMPL_PING_OUT GoodKept(void)
{
    MSGSMPL_PING_OUT o = GoodMsi();

    o.Keep = 1;
    o.Sleeps = 1;
    o.SentAtSleep = o.DeliveredAtSleep = 500;
    o.Vector = o.VectorAfter = 0x183;
    o.Address = o.AddressAfter = o.ArmedAddress = 0xFEE00000UL;
    o.Data = o.DataAfter = o.ArmedData = 0x4183;
    o.ReArmStatus = 0;
    o.WakeControl = 0x0080;                 /* reported, not judged */
    o.ArmedControl = 0x0081;
    return o;
}

static void TestKeep(void)
{
    MSGSMPL_PING_OUT o;
    MSGRULE_SOAK s;

    /* kept across a sleep, held to the whole pass rule */
    o = GoodKept(); CHECK(MsgRuleRound(&o, 1000) == MSGRULE_ROUND_KEPT);
    o = GoodKept(); o.Sleeps = 2; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_ROUND_KEPT);
    o = GoodKept(); o.WakeControl = MSGSMPL_NOT_READ; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_ROUND_KEPT);
    o = GoodKept(); o.AddressAfter = o.ArmedAddress = 0xFEE01000UL;   /* another LAPIC ID: reported */
    CHECK(MsgRuleRound(&o, 1000) == MSGRULE_ROUND_KEPT);
    o = GoodKept(); o.Delivered = 999; o.Lost = 1; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.Delivered = 999; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.Sent = o.Delivered = 999; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.Duplicates = 1; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.Late = 1; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.Empty = 1; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.Empty = 1; o.Repeats = 1; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_ROUND_KEPT);
    o = GoodKept(); o.DisconnectStatus = 10; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.EnableAfter = MSGRULE_ENABLE_SET; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    /* the re-arm, and what it left */
    o = GoodKept(); o.ReArmStatus = 10; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.ReArmStatus = MSGSMPL_STATUS_NOT_CALLED; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.VectorAfter = 0x173; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.DataAfter = o.ArmedData = 0x4173; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.ArmedControl = 0x0080; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.ArmedControl = MSGSMPL_NOT_READ; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.ArmedAddress = 0; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.ArmedData = 0; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    /* the trials before the sleep: all delivered, and no more than were sent */
    o = GoodKept(); o.DeliveredAtSleep = 499; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.SentAtSleep = o.DeliveredAtSleep = 1001; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    /* the run's end: a failed re-arm, a cut, a removal */
    o = GoodKept(); o.End = MSGSMPL_END_REARM; o.ReArmStatus = 10; o.Sent = o.Delivered = 500;
    CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.End = MSGSMPL_END_POWER; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.End = MSGSMPL_END_REMOVAL; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodKept(); o.Path = MSGSMPL_PATH_INTX; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    /* asked to keep, no sleep crossed it: as any run; the power request
       outside the trials: a cut */
    o = GoodMsi(); o.Keep = 1; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_PASS);
    o = GoodMsi(); o.Keep = 1; o.End = MSGSMPL_END_POWER; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_ROUND_CUT);
    o = GoodMsi(); o.Keep = 1; o.Lost = 1; o.Delivered = 999; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);

    /* a soak: a sleep asked for with the connection kept is answered by a kept round */
    s = GoodSoak(); s.SleepsAsked = 1; s.KeepAsked = 1; s.Kept = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_PASS);
    s = GoodSoak(); s.SleepsAsked = 1; s.KeepAsked = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_INCOMPLETE);
    s = GoodSoak(); s.SleepsAsked = 1; s.KeepAsked = 1; s.Cut = 1; s.Resumed = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_INCOMPLETE);
    s = GoodSoak(); s.SleepsAsked = 1; s.KeepAsked = 1; s.SleepsRefused = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_INCOMPLETE);
    s = GoodSoak(); s.SleepsAsked = 1; s.KeepAsked = 1; s.Kept = 1; s.Qualified = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_QUALIFIED);
    s = GoodSoak(); s.SleepsAsked = 1; s.KeepAsked = 1; s.Kept = 1; s.Failed = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    /* the drop mode is as it was */
    s = GoodSoak(); s.SleepsAsked = 1; s.Cut = 1; s.Resumed = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_PASS);
    /* counts that cannot be: kept with no sleep asked, kept more than asked,
       keep asked more than sleeps, a cut and a kept round for one sleep, a
       refused sleep that kept */
    s = GoodSoak(); s.Kept = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.SleepsAsked = 1; s.Kept = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.KeepAsked = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.SleepsAsked = 1; s.KeepAsked = 1; s.Kept = 1; s.Cut = 1; s.Resumed = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.SleepsAsked = 1; s.SleepsRefused = 1; s.KeepAsked = 1; s.Kept = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);

    /* a FAIL names the first check the run failed; another answer leaves
       the name alone (design record 02, section 6.4) */
    {
        const char *why;

        why = "unset"; o = GoodMsi(); CHECK(MsgRuleRoundWhy(&o, 1000, &why) == MSGRULE_VERDICT_PASS && strcmp(why, "unset") == 0);
        why = "unset"; o = GoodMsi(); o.Lost = 1; o.Delivered = 999;
        CHECK(MsgRuleRoundWhy(&o, 1000, &why) == MSGRULE_VERDICT_FAIL && strcmp(why, "delivered") == 0);
        why = "unset"; o = GoodMsi(); o.End = MSGSMPL_END_STOP;
        CHECK(MsgRuleRoundWhy(&o, 1000, &why) == MSGRULE_VERDICT_FAIL && strcmp(why, "the run's end reason") == 0);
        why = "unset"; o = GoodMsi(); o.BusMaster = 0;
        CHECK(MsgRuleRoundWhy(&o, 1000, &why) == MSGRULE_VERDICT_FAIL && strcmp(why, "bus master") == 0);
        why = "unset"; o = GoodMsi(); o.EnableAfter = MSGRULE_ENABLE_UNKNOWN;
        CHECK(MsgRuleRoundWhy(&o, 1000, &why) == MSGRULE_VERDICT_FAIL
              && strcmp(why, "the Enable bits after the disconnect") == 0);
        why = "unset"; o = GoodMsi(); o.Keep = 1; o.End = MSGSMPL_END_POWER; o.Lost = 1;
        CHECK(MsgRuleRoundWhy(&o, 1000, &why) == MSGRULE_VERDICT_FAIL && strcmp(why, "lost") == 0);
        why = "unset"; o = GoodMsi(); o.Keep = 1; o.End = MSGSMPL_END_POWER;
        CHECK(MsgRuleRoundWhy(&o, 1000, &why) == MSGRULE_ROUND_CUT && strcmp(why, "unset") == 0);
        why = NULL; o = GoodMsi(); o.Lost = 1;
        CHECK(MsgRuleVerdictWhy(&o, 1000, NULL) == MSGRULE_VERDICT_FAIL);
        why = "unset"; o = GoodKept(); CHECK(MsgRuleRoundWhy(&o, 1000, &why) == MSGRULE_ROUND_KEPT && strcmp(why, "unset") == 0);
        why = "unset"; o = GoodKept(); o.ReArmStatus = 1;
        CHECK(MsgRuleRoundWhy(&o, 1000, &why) == MSGRULE_VERDICT_FAIL && strcmp(why, "the re-arm's status") == 0);
        why = "unset"; o = GoodKept(); o.DeliveredAtSleep = o.SentAtSleep + 1;
        CHECK(MsgRuleRoundWhy(&o, 1000, &why) == MSGRULE_VERDICT_FAIL && strcmp(why, "the trials before the sleep") == 0);
        why = "unset"; o = GoodKept(); o.End = MSGSMPL_END_POWER;
        CHECK(MsgRuleRoundWhy(&o, 1000, &why) == MSGRULE_VERDICT_FAIL && strcmp(why, "the run's end reason") == 0);
    }

    /* a keep sleep that missed the run's trials with nothing lost is asked
       for again; only the sleeps that crossed trials count, and a kept
       round is still needed (design record 02, section 6.4) */
    CHECK(MSGRULE_SLEEP_TRIES == 3);
    s = GoodSoak(); s.SleepsAsked = 2; s.KeepAsked = 2; s.Missed = 1; s.Kept = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_PASS);
    s = GoodSoak(); s.SleepsAsked = 3; s.KeepAsked = 3; s.Missed = 2; s.Kept = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_PASS);
    /* every try missed: the last one is a cut (resumed) or untouched */
    s = GoodSoak(); s.SleepsAsked = 3; s.KeepAsked = 3; s.Missed = 2; s.Cut = 1; s.Resumed = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_INCOMPLETE);
    s = GoodSoak(); s.SleepsAsked = 3; s.KeepAsked = 3; s.Missed = 2;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_INCOMPLETE);
    s = GoodSoak(); s.SleepsAsked = 3; s.KeepAsked = 3; s.Missed = 3;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_INCOMPLETE);
    /* a miss with a qualified round, or with a failure */
    s = GoodSoak(); s.SleepsAsked = 2; s.KeepAsked = 2; s.Missed = 1; s.Kept = 1; s.Qualified = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_QUALIFIED);
    s = GoodSoak(); s.SleepsAsked = 2; s.KeepAsked = 2; s.Missed = 1; s.Kept = 1; s.Failed = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    /* counting errors: more misses than keep sleeps, misses beside every
       sleep's other answer, a miss in the drop mode */
    s = GoodSoak(); s.SleepsAsked = 2; s.KeepAsked = 1; s.Missed = 1; s.Kept = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.SleepsAsked = 2; s.KeepAsked = 2; s.Missed = 1; s.Kept = 1; s.Cut = 1; s.Resumed = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.SleepsAsked = 2; s.Missed = 1; s.Cut = 1; s.Resumed = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.SleepsAsked = 2; s.KeepAsked = 2; s.SleepsRefused = 1; s.Missed = 1; s.Kept = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
}

static void TestSoak(void)
{
    MSGSMPL_PING_OUT o;
    MSGRULE_SOAK s;

    /* the second connect: not asked, or IN_USE, passes; anything else fails */
    o = GoodMsi(); CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_PASS);
    o = GoodMsi(); o.SecondStatus = MSGSMPL_STATUS_IN_USE; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_PASS);
    o = GoodMsi(); o.SecondStatus = 0; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.SecondStatus = 4; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodIntx(); o.SecondStatus = MSGSMPL_STATUS_NOT_CALLED; CHECK(MsgRuleVerdict(&o, 1000) == MSGRULE_VERDICT_PASS);

    /* a round: as the verdict when it ended by itself */
    o = GoodMsi(); CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_PASS);
    o = GoodMsi(); o.Lost = 1; o.Delivered = 999; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.Empty = 3; o.Repeats = 1; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_QUALIFIED);
    /* cut by the device's leaving D0: the trial in flight neither delivered nor lost */
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.Sent = 500; o.Delivered = 500;
    CHECK(MsgRuleRound(&o, 100000) == MSGRULE_ROUND_CUT);
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.Sent = 500; o.Delivered = 499;
    CHECK(MsgRuleRound(&o, 100000) == MSGRULE_ROUND_CUT);
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.Sent = 500; o.Delivered = 498;
    CHECK(MsgRuleRound(&o, 100000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.Sent = 0; o.Delivered = 0;
    CHECK(MsgRuleRound(&o, 100000) == MSGRULE_ROUND_CUT);
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.Sent = 501; o.Delivered = 501;
    CHECK(MsgRuleRound(&o, 500) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.Delivered = 1001;
    CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    /* a cut round is otherwise held to the pass rule */
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.Lost = 1; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.Duplicates = 1; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.Late = 1; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.QuietOwned = 1; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.BusMaster = 2; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.DisconnectStatus = 10; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.Quarantined = 1; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.EnableAfter = MSGRULE_ENABLE_SET; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.MsiWalk = MSGRULE_CAP_READ_FAILED; o.MsixWalk = MSGRULE_CAP_READ_FAILED;
    CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.SecondStatus = 0; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.Empty = 1; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.End = MSGSMPL_END_POWER; o.Empty = 1; o.Repeats = 1; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_ROUND_CUT);
    /* only the device's leaving D0 cuts; the other ends fail, and the fallback is no soak's */
    o = GoodMsi(); o.End = MSGSMPL_END_STOP; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodMsi(); o.End = MSGSMPL_END_CANCEL; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);
    o = GoodIntx(); o.End = MSGSMPL_END_POWER; CHECK(MsgRuleRound(&o, 1000) == MSGRULE_VERDICT_FAIL);

    /* a soak */
    s = GoodSoak(); CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_PASS);
    s = GoodSoak(); s.Rounds = 0; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_INCOMPLETE);
    s = GoodSoak(); s.Failed = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.Qualified = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_QUALIFIED);
    s = GoodSoak(); s.Qualified = 1; s.Failed = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    /* the sleep: asked, cut a round, a round passed after it */
    s = GoodSoak(); s.SleepsAsked = 1; s.Cut = 1; s.Resumed = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_PASS);
    s = GoodSoak(); s.SleepsAsked = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_INCOMPLETE);
    s = GoodSoak(); s.SleepsAsked = 1; s.SleepsRefused = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_INCOMPLETE);
    s = GoodSoak(); s.SleepsAsked = 1; s.Cut = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_INCOMPLETE);
    s = GoodSoak(); s.SleepsAsked = 1; s.Cut = 1; s.Resumed = 1; s.Qualified = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_QUALIFIED);
    s = GoodSoak(); s.SleepsAsked = 1; s.Cut = 1; s.Resumed = 1; s.Failed = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    /* counts that cannot be: a cut with no sleep, more resumed than cut, a refused sleep that cut */
    s = GoodSoak(); s.Cut = 1; s.Resumed = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.SleepsAsked = 1; s.Cut = 1; s.Resumed = 2; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.SleepsAsked = 1; s.SleepsRefused = 1; s.Cut = 1; s.Resumed = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.SleepsRefused = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    /* the cycles */
    s = GoodSoak(); s.CyclesAsked = 9; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_PASS);
    s = GoodSoak(); s.CyclesAsked = 9; s.CyclesRefused = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_INCOMPLETE);
    s = GoodSoak(); s.CyclesAsked = 9; s.CyclesLost = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.CyclesAsked = 1; s.CyclesLost = 1; s.CyclesRefused = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    /* the load */
    s = GoodSoak(); s.LoadAsked = 1; s.LoadOps = 100; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_PASS);
    s = GoodSoak(); s.LoadAsked = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_INCOMPLETE);
    s = GoodSoak(); s.LoadAsked = 1; s.LoadOps = 100; s.LoadErrors = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    /* two drivers: their rounds must have overlapped */
    s = GoodSoak(); s.PairAsked = 1; s.PairOverlapMs = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_PASS);
    s = GoodSoak(); s.PairAsked = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_INCOMPLETE);
    /* the second connect: asked and made */
    s = GoodSoak(); s.SecondAsked = 1; s.SecondSeen = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_PASS);
    s = GoodSoak(); s.SecondAsked = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_INCOMPLETE);
    s = GoodSoak(); s.SecondSeen = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    /* a failure before an incomplete leg, an incomplete leg before a qualified round */
    s = GoodSoak(); s.LoadAsked = 1; s.Failed = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.LoadAsked = 1; s.Qualified = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_INCOMPLETE);
    /* an error: the soak stopped and is not judged, ERROR before every other verdict */
    s = GoodSoak(); s.Error = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_ERROR);
    s = GoodSoak(); s.Error = 1; s.Failed = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_ERROR);
    s = GoodSoak(); s.Error = 1; s.LoadAsked = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_ERROR);
    s = GoodSoak(); s.Error = 1; s.Qualified = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_ERROR);
    s = GoodSoak(); s.Error = 1; s.Rounds = 0; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_ERROR);
    /* but the driver's refusal after a round that lost a trial and was
       quarantined is that loss: FAIL (design record 02, section 6.6), and
       before an incomplete leg: the load leg and the second connect of NT
       3.51's cell, with the rounds that came before the loss */
    s = GoodSoak(); s.Error = 1; s.Failed = 1; s.RefusedAfterLoss = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.Rounds = 1; s.Error = 1; s.Failed = 1; s.RefusedAfterLoss = 1; s.LoadAsked = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.Rounds = 3; s.Error = 1; s.Failed = 1; s.RefusedAfterLoss = 1; s.SecondAsked = 1;
    s.SecondSeen = 1; s.Qualified = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.Error = 1; s.Failed = 1; s.RefusedAfterLoss = 1; s.SleepsAsked = 1;
    CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    /* a refusal after a loss with no failed round is no loss: ERROR; and
       one with no error is a counting error: FAIL */
    s = GoodSoak(); s.Error = 1; s.RefusedAfterLoss = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_ERROR);
    s = GoodSoak(); s.RefusedAfterLoss = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
    s = GoodSoak(); s.RefusedAfterLoss = 1; s.Failed = 1; CHECK(MsgRuleSoak(&s) == MSGRULE_SOAK_FAIL);
}

/* Exercise the actual sample substitutes with a small kernel model. The
   model records ownership and scheduling; it does not model a Windows ABI. */
#include <stdlib.h>
#include <wchar.h>
#define NTAPI __stdcall
#define FASTCALL __fastcall
#define VOID void
#define TRUE 1
#define FALSE 0
#define STATUS_SUCCESS 0
#define STATUS_DELETE_PENDING (-1)
#define IO_NO_INCREMENT 0
#define NotificationEvent 0
#define Executive 0
#define KernelMode 0
#define UserMode 1
#define NonPagedPool 0
#define SE_SECURITY_PRIVILEGE 8
#define SE_LOAD_DRIVER_PRIVILEGE 10
typedef long LONG, NTSTATUS;
typedef unsigned long ULONG, KAFFINITY;
typedef unsigned char BOOLEAN, KIRQL;
typedef void *PVOID;
typedef const char *PCSTR;
typedef const unsigned short *PCWSTR;
typedef ULONG *PULONG;
typedef LONG *PLONG;
typedef int KPROCESSOR_MODE, BUS_DATA_TYPE, WORK_QUEUE_TYPE;
typedef struct { int unused; } IO_REMOVE_LOCK, *PIO_REMOVE_LOCK;
typedef struct { int signaled; } KEVENT;
typedef KEVENT *PRKEVENT;
typedef int KSPIN_LOCK;
typedef struct { int references; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { int unused; } *PIO_WORKITEM;
typedef VOID (NTAPI *PIO_WORKITEM_ROUTINE)(PDEVICE_OBJECT, PVOID);
typedef struct { ULONG low; LONG high; } LUID;
typedef struct { unsigned short Length; } *PUNICODE_STRING;
typedef BOOLEAN (NTAPI *MSGIRQP_PS_GET_VERSION)(PULONG, PULONG, PULONG, PUNICODE_STRING);
typedef struct { KPROCESSOR_MODE RequestorMode; } IRP, *PIRP;
typedef struct { long value; } LARGE_INTEGER, *PLARGE_INTEGER;
typedef struct { void (__stdcall *routine)(PVOID); PVOID context; } WORK_QUEUE_ITEM;
static int SfTestGuard;
static int SfTestAllocFail;
static WORK_QUEUE_ITEM *SfTestQueued;
static void (__stdcall *SfTestDuringWait)(void);
static void __stdcall KeInitializeSpinLock(KSPIN_LOCK *Lock) { *Lock = 0; }
static void __stdcall KeAcquireSpinLock(KSPIN_LOCK *Lock, KIRQL *Irql)
{ CHECK(!*Lock); *Lock = 1; *Irql = 0; SfTestGuard++; }
static void __stdcall KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL Irql)
{ (void)Irql; CHECK(*Lock); *Lock = 0; SfTestGuard--; }
static void __stdcall KeInitializeEvent(KEVENT *Event, int Type, int State)
{ (void)Type; Event->signaled = State; }
static void __stdcall KeSetEvent(KEVENT *Event, int Increment, int Wait)
{ (void)Increment; (void)Wait; Event->signaled = 1; }
static void __stdcall KeWaitForSingleObject(KEVENT *Event, int Reason, int Mode, int Alert, void *Timeout)
{
    (void)Reason; (void)Mode; (void)Alert; (void)Timeout;
    CHECK(SfTestGuard == 0);
    if (SfTestDuringWait != NULL) SfTestDuringWait();
    CHECK(Event->signaled);
}
static PVOID __stdcall ExAllocatePoolWithTag(int Pool, size_t Size, ULONG Tag)
{ (void)Pool; (void)Tag; return SfTestAllocFail ? NULL : malloc(Size); }
static void __stdcall ExFreePool(PVOID Buffer) { free(Buffer); }
static void __stdcall ObReferenceObject(PDEVICE_OBJECT Device) { Device->references++; }
static void __stdcall ObDereferenceObject(PDEVICE_OBJECT Device) { Device->references--; }
#define ExInitializeWorkItem(w, r, c) ((w)->routine = (r), (w)->context = (c))
static void __stdcall ExQueueWorkItem(WORK_QUEUE_ITEM *Work, WORK_QUEUE_TYPE Queue)
{ (void)Queue; CHECK(SfTestQueued == NULL); SfTestQueued = Work; }
static LONG __stdcall InterlockedCompareExchange(PLONG Target, LONG Value, LONG Compare)
{ LONG old = *Target; if (old == Compare) *Target = Value; return old; }
static PVOID __stdcall MsgIrqpResolve(PCWSTR Name);
/* The shared platform resolver also exercises all-or-none remove services. */
#define SF_WORK
#define SF_BUS
#define SF_VERSION
#define SF_TIME
#define SF_EXCHANGE
#include "svcfallback.h"
#include "../../src/samples/platform/wdm/resolve.h"
static LUID RtlConvertLongToLuid(LONG value)
{
    LUID luid;
    luid.low = value;
    luid.high = 0;
    return luid;
}
#include "msgcap.h"
static unsigned int SfTestServices;
static ULONG SfTestMajor, SfTestMinor;
static ULONG SfTestPrivilege;
static BOOLEAN NTAPI SfTestVersion(PULONG major, PULONG minor, PULONG build, PUNICODE_STRING csd)
{
    (void)build;
    (void)csd;
    *major = SfTestMajor;
    *minor = SfTestMinor;
    return FALSE; /* Free build, with valid version fields. */
}
static BOOLEAN NTAPI SfTestOpenPrivilege(LUID privilege, KPROCESSOR_MODE mode)
{
    return (BOOLEAN)(mode == KernelMode || privilege.low == SfTestPrivilege);
}
static PVOID __stdcall MsgIrqpResolve(PCWSTR Name)
{
    if (wcscmp((const wchar_t *)Name, L"PsGetVersion") == 0 && SfTestMajor)
        return (PVOID)SfTestVersion;
    if (wcscmp((const wchar_t *)Name, L"SeSinglePrivilegeCheck") == 0 && SfTestMajor)
        return (PVOID)SfTestOpenPrivilege;
    /* Native function tokens are only tested for selection, never called. */
    if (wcscmp((const wchar_t *)Name, L"IoInitializeRemoveLockEx") == 0 && (SfTestServices & 1)) return (PVOID)1;
    if (wcscmp((const wchar_t *)Name, L"IoAcquireRemoveLockEx") == 0 && (SfTestServices & 2)) return (PVOID)1;
    if (wcscmp((const wchar_t *)Name, L"IoReleaseRemoveLockEx") == 0 && (SfTestServices & 4)) return (PVOID)1;
    if (wcscmp((const wchar_t *)Name, L"IoReleaseRemoveLockAndWaitEx") == 0 && (SfTestServices & 8)) return (PVOID)1;
    return NULL;
}
static void TestHostedOpen(void)
{
    static const ULONG versions[][2] = {{3, 10}, {3, 50}, {3, 51}, {4, 0}, {5, 0}};
    IRP irp;
    unsigned int i;

    irp.RequestorMode = UserMode;
    for (i = 0; i < sizeof(versions) / sizeof(versions[0]); i++) {
        SfTestMajor = versions[i][0];
        SfTestMinor = versions[i][1];
        CHECK(SmServices());
        SfTestPrivilege = 0;
        CHECK(!MsgCapMayOpen(&irp));
        SfTestPrivilege = SE_LOAD_DRIVER_PRIVILEGE;
        CHECK(MsgCapMayOpen(&irp));
        SfTestPrivilege = SE_SECURITY_PRIVILEGE;
        CHECK(MsgCapMayOpen(&irp) == (i == 0));
    }
    irp.RequestorMode = KernelMode;
    SfTestPrivilege = 0;
    CHECK(MsgCapMayOpen(&irp));
    SfTestMajor = 0;
}
static SF_REMOVE_LOCK SfTestRemove;
static void __stdcall SfTestDrain(void)
{
    CHECK(SfTestRemove.Removing);
    CHECK(SfRemoveAcquire(&SfTestRemove) == STATUS_DELETE_PENDING);
    CHECK(SfTestRemove.Count == 1);
    SfRemoveRelease(&SfTestRemove);
}
static void __stdcall SfTestCallback(PDEVICE_OBJECT Device, PVOID Context)
{
    CHECK(Device->references == 1);
    SfWorkFree((PIO_WORKITEM)Context); /* thunk must not access freed item */
}
static void __stdcall SfTestRequeue(PDEVICE_OBJECT Device, PVOID Context)
{
    CHECK(Device->references == 1);
    SfWorkQueue((PIO_WORKITEM)Context, SfTestCallback, 0, Context);
    CHECK(Device->references == 2);
}
static void TestServiceFallbacks(void)
{
    unsigned int mask;
    DEVICE_OBJECT device;
    PIO_WORKITEM item;
    WORK_QUEUE_ITEM *queued;
    LUID privilege = {0, 0};
    ULONG major = 5, minor = 1, build = 2600;
    LONG value = 7;
    LARGE_INTEGER system, local;
    for (mask = 0; mask < 16; mask++) {
        SfTestServices = mask;
        CHECK(SmServices());
        CHECK((SmIoInitializeRemoveLockEx != NULL) == (mask == 15));
        CHECK((SmIoAcquireRemoveLockEx != NULL) == (mask == 15));
        CHECK((SmIoReleaseRemoveLockEx != NULL) == (mask == 15));
        CHECK((SmIoReleaseRemoveLockAndWaitEx != NULL) == (mask == 15));
        CHECK(SmKeQueryActiveProcessors() == 1);
        SmKeSetSystemAffinityThread(1);
        CHECK(SmSeSinglePrivilegeCheck(privilege, KernelMode));
    }
    SfTestServices = 0;
    CHECK(SmServices());
    SmWrapIoInitializeRemoveLockEx(&SfTestRemove, 0, 0, 0, sizeof(SfTestRemove));
    CHECK(SfTestRemove.Count == 1 && !SfTestRemove.Idle.signaled);
    CHECK(SmWrapIoAcquireRemoveLockEx(&SfTestRemove, NULL, NULL, 0, 0) == STATUS_SUCCESS);
    SmWrapIoReleaseRemoveLockEx(&SfTestRemove, NULL, 0);
    CHECK(SfTestRemove.Count == 1 && !SfTestRemove.Idle.signaled);
    CHECK(SfRemoveAcquire(&SfTestRemove) == STATUS_SUCCESS); /* remove IRP */
    CHECK(SfRemoveAcquire(&SfTestRemove) == STATUS_SUCCESS); /* in-flight IRP */
    SfTestDuringWait = SfTestDrain;
    SmWrapIoReleaseRemoveLockAndWaitEx(&SfTestRemove, NULL, 0);
    SfTestDuringWait = NULL;
    CHECK(SfTestRemove.Count == 0 && SfTestRemove.Idle.signaled);
    CHECK(SfRemoveAcquire(&SfTestRemove) == STATUS_DELETE_PENDING);
    SfRemoveInit(&SfTestRemove);
    CHECK(SfRemoveAcquire(&SfTestRemove) == STATUS_SUCCESS);
    SfRemoveWait(&SfTestRemove); /* no other request */
    device.references = 0;
    item = SfWorkAllocate(&device);
    CHECK(item != NULL);
    SfWorkQueue(item, SfTestCallback, 0, item);
    CHECK(device.references == 1);
    queued = SfTestQueued;
    SfTestQueued = NULL;
    queued->routine(queued->context);
    CHECK(device.references == 0);
    item = SfWorkAllocate(&device);
    SfWorkQueue(item, SfTestRequeue, 0, item);
    queued = SfTestQueued;
    SfTestQueued = NULL;
    queued->routine(queued->context);
    CHECK(device.references == 1);
    queued = SfTestQueued;
    SfTestQueued = NULL;
    queued->routine(queued->context);
    CHECK(device.references == 0);
    SfTestAllocFail = 1;
    CHECK(SfWorkAllocate(&device) == NULL);
    SfTestAllocFail = 0;
    CHECK(SfBus(0, 0, 0, NULL, 0, 4) == 0);
    CHECK(!SfVersion(&major, &minor, &build, NULL));
    CHECK(major == 0 && minor == 0 && build == 0);
    system.value = 123;
    SfLocalTime(&system, &local);
    CHECK(local.value == 123);
    CHECK(SfExchangeAdd(&value, 3) == 7 && value == 10);
    CHECK(SfExchangeAdd(&value, -12) == 10 && value == -2);
    SfRevert();
}

static void TestPingRoute(void)
{
    MSGSMPL_PING_REQUEST req, run;

    memset(&req, 0, sizeof(req));
    req.In = GoodIn();
    CHECK(MsgRuleCheckPingRequest(&req.In, sizeof(req.In), &run));
    CHECK(run.In.Source == MSGSMPL_SOURCE_REPORTED && run.CandidateCount == 0);
    CHECK(MsgRulePingRoute(&req, MSGSMPL_SOURCE_OWN) == 1);
    req.In.Flags = MSGSMPL_PING_NO_ISA;
    CHECK(MsgRuleCheckPingRequest(&req.In, sizeof(req.In), &run));
    CHECK(run.In.Source == MSGSMPL_SOURCE_OWN && run.In.Flags == MSGSMPL_PING_NO_ISA);
    CHECK(MsgRulePingRoute(&req, MSGSMPL_SOURCE_ISA) < 0);
    req.In.Flags = 0;
    req.In.Source = MSGSMPL_SOURCE_REPORTED;
    CHECK(MsgRulePingRoute(&req, MSGSMPL_SOURCE_ISA) == 1);
    CHECK(MsgRulePingRoute(&req, MSGSMPL_SOURCE_OWN) < 0);
    CHECK(MsgRulePingIrqs(&req, "") < 0);
    CHECK(MsgRulePingIrqs(&req, "3,") < 0);
    CHECK(MsgRulePingIrqs(&req, "3,,4") < 0);
    CHECK(MsgRulePingIrqs(&req, "+3") < 0);
    CHECK(MsgRulePingIrqs(&req, "4,4") < 0);
    CHECK(MsgRulePingIrqs(&req, "8") < 0);
    CHECK(MsgRulePingIrqs(&req, "12") < 0);
    CHECK(MsgRulePingIrqs(&req, "3000000000000000") < 0);
    CHECK(MsgRulePingIrqs(&req, "11,3,10") == 1 && req.In.Size == sizeof(req));
    CHECK(MsgRulePingIrqs(&req, "4") < 0);
    CHECK(!MsgRuleCheckPingRequest(&req.In, sizeof(req) - 1, &run));
    CHECK(MsgRuleCheckPingRequest(&req.In, sizeof(req), &run));
    CHECK(run.In.Source == MSGSMPL_SOURCE_ISA && run.CandidateCount == 3);
    CHECK(run.Candidates[0] == 11 && run.Candidates[1] == 3 && run.Candidates[2] == 10);
    req.In.Flags = MSGSMPL_PING_NO_ISA;
    CHECK(!MsgRuleCheckPingRequest(&req.In, sizeof(req), &run));
    req.In.Flags = 0;
    req.In.Source = MSGSMPL_SOURCE_REPORTED;
    req.Candidates[2] = 11;
    CHECK(!MsgRuleCheckPingRequest(&req.In, sizeof(req), &run));
}

int main(void)
{
    TestHostedOpen();
    TestServiceFallbacks();
    TestPing();
    TestPingRoute();
    TestDeadline();
    TestWalk();
    TestEnable();
    TestPass();
    TestPath();
    TestArb();
    TestSoak();
    TestKeep();
    printf("msi4nt samples host tests: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
