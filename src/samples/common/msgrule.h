/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msgrule.h - the samples' decisions that need no system (design record
 * 02, section 5): the check of a run's parameters, the deadline
 * arithmetic, the walk of a PCI function's capability list with its four
 * outcomes, what the Enable bits say after a run, the pass rule, the
 * comparison of a service's image path with a file's, and msgsoak's rules
 * for its rounds and for a whole soak (section 6). Plain C: included
 * by the sample drivers, by the console programs and by the host tests
 * (test/host/test_samples.c). Include msgsmpl.h first.
 */

#ifndef MSGRULE_H
#define MSGRULE_H

#if defined(_MSC_VER)
typedef unsigned __int64 MSGRULE_U64;
#else
typedef unsigned long long MSGRULE_U64;
#endif

/* ---- A run's parameters --------------------------------------------------- */

#define MSGRULE_COUNT_DEFAULT   1000UL
#define MSGRULE_COUNT_MAX       100000UL    /* the programs' /n */
#define MSGRULE_RUN_COUNT_MAX   10000000UL  /* a run as the driver takes it: msgsoak's
                                               longer runs of a sleep's round (/sn; design
                                               record 02, section 6.5) */
#define MSGRULE_TIMEOUT_DEFAULT 1000UL      /* ms for one delivery */
#define MSGRULE_TIMEOUT_MIN     10UL
#define MSGRULE_TIMEOUT_MAX     10000UL
#define MSGRULE_WANTED_MAX      2048UL      /* an MSI-X table's largest size */
#define MSGRULE_RUN_LIMIT_MS    600000UL    /* a whole run */
#define MSGRULE_POLL_MS         10UL        /* the longest single wait of a run */

/* The control call's input, of Length bytes, checked: 1 and the run's
   parameters in Run, each default filled in; 0 for a call the driver
   refuses (a short or wrongly sized structure, an unknown source or flag,
   a count, timeout or message count outside its limits). */
static int MsgRuleCheckPing(const MSGSMPL_PING_IN *In, unsigned long Length, MSGSMPL_PING_IN *Run)
{
    if (Length < sizeof(*In) || In->Size != sizeof(*In))
        return 0;
    if (In->Source != MSGSMPL_SOURCE_REPORTED && In->Source != MSGSMPL_SOURCE_OWN &&
        In->Source != MSGSMPL_SOURCE_ISA)
        return 0;
    if ((In->Flags & ~(unsigned long)(MSGSMPL_PING_NO_FALLBACK | MSGSMPL_PING_SECOND |
                                      MSGSMPL_PING_KEEP | MSGSMPL_PING_NO_ISA)) != 0 ||
        (In->Source == MSGSMPL_SOURCE_ISA && (In->Flags & MSGSMPL_PING_NO_ISA)))
        return 0;
    if (In->Count > MSGRULE_RUN_COUNT_MAX || In->Wanted > MSGRULE_WANTED_MAX)
        return 0;
    if (In->TimeoutMs != 0 && (In->TimeoutMs < MSGRULE_TIMEOUT_MIN || In->TimeoutMs > MSGRULE_TIMEOUT_MAX))
        return 0;
    *Run = *In;
    if (Run->Count == 0)
        Run->Count = MSGRULE_COUNT_DEFAULT;
    if (Run->Wanted == 0)
        Run->Wanted = 1;
    if (Run->TimeoutMs == 0)
        Run->TimeoutMs = MSGRULE_TIMEOUT_DEFAULT;
    return 1;
}

/* The IRQs the library permits an explicit ISA list to name. */
static int MsgRulePingCandidates(const unsigned char *Candidates, unsigned long Count)
{
    unsigned long n, irq, seen = 0;

    if (Count == 0 || Count > MSGSMPL_PING_CANDIDATES)
        return 0;
    for (n = 0; n < Count; n++) {
        irq = Candidates[n];
        if (irq != 3 && irq != 4 && irq != 5 && irq != 6 && irq != 7 && irq != 10 &&
            irq != 11)
            return 0;
        if (seen & (1UL << irq))
            return 0;
        seen |= 1UL << irq;
    }
    return 1;
}

static int MsgRuleCheckPingRequest(const MSGSMPL_PING_IN *In, unsigned long Length,
                                   MSGSMPL_PING_REQUEST *Run)
{
    MSGSMPL_PING_IN base;
    const MSGSMPL_PING_REQUEST *request;
    unsigned long n;

    if (Length < sizeof(*In))
        return 0;
    base = *In;
    Run->CandidateCount = 0;
    if (base.Size == sizeof(*Run)) {
        if (Length < sizeof(*Run) || (base.Flags & MSGSMPL_PING_NO_ISA))
            return 0;
        request = (const MSGSMPL_PING_REQUEST *)In;
        if (!MsgRulePingCandidates(request->Candidates, request->CandidateCount))
            return 0;
        Run->CandidateCount = request->CandidateCount;
        for (n = 0; n < Run->CandidateCount; n++)
            Run->Candidates[n] = request->Candidates[n];
        base.Size = sizeof(base);
    }
    return MsgRuleCheckPing(&base, sizeof(base), &Run->In);
}

/* Set a route option, refusing conflicting choices in either order. */
static int MsgRulePingRoute(MSGSMPL_PING_REQUEST *Request, unsigned long Source)
{
    if (Request->In.Source != MSGSMPL_SOURCE_REPORTED && Request->In.Source != Source)
        return -1;
    Request->In.Source = Source;
    return 1;
}

static int MsgRulePingIrqs(MSGSMPL_PING_REQUEST *Request, const char *Text)
{
    unsigned char candidates[MSGSMPL_PING_CANDIDATES];
    unsigned long irq, count = 0, n;

    if (Request->CandidateCount != 0)
        return -1;
    for (;;) {
        if (*Text < '0' || *Text > '9' || count == MSGSMPL_PING_CANDIDATES)
            return -1;
        irq = 0;
        do {
            irq = irq * 10 + (unsigned long)(*Text++ - '0');
            if (irq > 15)
                return -1;
        } while (*Text >= '0' && *Text <= '9');
        candidates[count++] = (unsigned char)irq;
        if (*Text == '\0')
            break;
        if (*Text++ != ',')
            return -1;
    }
    if (!MsgRulePingCandidates(candidates, count))
        return -1;
    for (n = 0; n < count; n++)
        Request->Candidates[n] = candidates[n];
    Request->CandidateCount = count;
    Request->In.Size = sizeof(*Request);
    return 1;
}

/* ---- Deadlines -------------------------------------------------------------
   Times are readings of a 64-bit clock in units of 100 ns that only goes
   forward (the interrupt time); a deadline is a start and a length, and
   everything is computed from the difference of two readings, which is
   right even across the clock's wrap. No sum of a reading and a length is
   ever formed. */

static MSGRULE_U64 MsgRuleMs(unsigned long Ms)
{
    return (MSGRULE_U64)Ms * 10000;
}

/* 1 when Length has passed since Start. */
static int MsgRuleExpired(MSGRULE_U64 Start, MSGRULE_U64 Now, MSGRULE_U64 Length)
{
    return (MSGRULE_U64)(Now - Start) >= Length;
}

/* What is left of Length, 0 once it has passed. */
static MSGRULE_U64 MsgRuleLeft(MSGRULE_U64 Start, MSGRULE_U64 Now, MSGRULE_U64 Length)
{
    MSGRULE_U64 gone = Now - Start;

    return gone >= Length ? 0 : Length - gone;
}

/* The next wait of a run, in ms: what is left, rounded up, at least 1 and
   at most one poll interval, so that a request to end is seen in time. */
static unsigned long MsgRuleWaitMs(MSGRULE_U64 Left)
{
    MSGRULE_U64 ms = Left / 10000 + (Left % 10000 != 0 ? 1 : 0);    /* no sum that could wrap */

    if (ms < 1)
        return 1;
    return ms > MSGRULE_POLL_MS ? MSGRULE_POLL_MS : (unsigned long)ms;
}

/* ---- The capability walk ---------------------------------------------------
   The MSI (05h) or MSI-X (11h) capability of a function whose
   configuration space Read gives (PCI Local Bus Specification 3.0,
   sections 6.7 and 6.8). Read returns 0 when it could not read all of
   Length bytes. The four outcomes are kept apart: a capability that was
   not read is not a capability that is off. */

#define MSGRULE_CAP_FOUND       0   /* Offset and Control are the capability's */
#define MSGRULE_CAP_ABSENT      1   /* the list was read to its end and has none */
#define MSGRULE_CAP_MALFORMED   2   /* a pointer into the header, a list that does not end,
                                       a capability that does not fit, an unknown header type */
#define MSGRULE_CAP_READ_FAILED 3   /* a read failed, or no function answered (all ones) */

#define MSGRULE_CAP_MSI   0x05
#define MSGRULE_CAP_MSIX  0x11
#define MSGRULE_CAP_MOST  48        /* (100h - 40h) / 4: the most a list can hold */

typedef int (*MSGRULE_READ)(void *Context, unsigned long Offset, void *Buffer, unsigned long Length);

static unsigned long MsgRuleCapFind(MSGRULE_READ Read, void *Context, unsigned char Id,
                                    unsigned long *Offset, unsigned long *Control)
{
    unsigned char b[4];
    unsigned long ptr, n, size, control;

    *Offset = 0;
    *Control = 0;
    if (!Read(Context, 0, b, 4))
        return MSGRULE_CAP_READ_FAILED;
    if (b[0] == 0xFF && b[1] == 0xFF)
        return MSGRULE_CAP_READ_FAILED;         /* no function there */
    if (!Read(Context, 6, b, 2))
        return MSGRULE_CAP_READ_FAILED;
    if (!(b[0] & 0x10))
        return MSGRULE_CAP_ABSENT;              /* no capability list */
    if (!Read(Context, 0x0E, b, 1))
        return MSGRULE_CAP_READ_FAILED;
    if ((b[0] & 0x7F) > 2)
        return MSGRULE_CAP_MALFORMED;
    if (!Read(Context, (b[0] & 0x7F) == 2 ? 0x14 : 0x34, b, 1))
        return MSGRULE_CAP_READ_FAILED;
    ptr = b[0];
    for (n = 0; ; n++) {
        ptr &= 0xFC;
        if (ptr == 0)
            return MSGRULE_CAP_ABSENT;
        if (ptr < 0x40 || n == MSGRULE_CAP_MOST)
            return MSGRULE_CAP_MALFORMED;
        if (!Read(Context, ptr, b, 2))
            return MSGRULE_CAP_READ_FAILED;
        if (b[0] == Id)
            break;
        ptr = b[1];
    }
    if (!Read(Context, ptr + 2, b, 2))
        return MSGRULE_CAP_READ_FAILED;
    control = b[0] | ((unsigned long)b[1] << 8);
    if (Id == MSGRULE_CAP_MSI) {
        /* 0Ah bytes; 4 more with the upper address; with per-vector masking
           the mask and pending words too (14h, or 18h with both) */
        size = 0x0A;
        if (control & 0x0080)
            size += 4;
        if (control & 0x0100)
            size = (control & 0x0080) ? 0x18 : 0x14;
        if (ptr + size > 0x100)
            return MSGRULE_CAP_MALFORMED;
    } else if (Id == MSGRULE_CAP_MSIX) {
        /* 0Ch bytes; the table and the pending array each in a BAR 0 to 5 */
        if (ptr + 0x0C > 0x100)
            return MSGRULE_CAP_MALFORMED;
        if (!Read(Context, ptr + 4, b, 1))
            return MSGRULE_CAP_READ_FAILED;
        if ((b[0] & 7) > 5)
            return MSGRULE_CAP_MALFORMED;
        if (!Read(Context, ptr + 8, b, 1))
            return MSGRULE_CAP_READ_FAILED;
        if ((b[0] & 7) > 5)
            return MSGRULE_CAP_MALFORMED;
    }
    *Offset = ptr;
    *Control = control;
    return MSGRULE_CAP_FOUND;
}

/* ---- The Enable bits after a run -------------------------------------------- */

#define MSGRULE_ENABLE_CLEAR   0    /* both walks ended, and no Enable bit is set */
#define MSGRULE_ENABLE_SET     1    /* MSI Enable or MSI-X Enable is set */
#define MSGRULE_ENABLE_UNKNOWN 2    /* a walk did not end: nothing is known */

static unsigned long MsgRuleEnable(unsigned long MsiWalk, unsigned long MsiControl,
                                   unsigned long MsixWalk, unsigned long MsixControl)
{
    if (MsiWalk == MSGRULE_CAP_FOUND && (MsiControl & 0x0001))
        return MSGRULE_ENABLE_SET;
    if (MsixWalk == MSGRULE_CAP_FOUND && (MsixControl & 0x8000))
        return MSGRULE_ENABLE_SET;
    if ((MsiWalk != MSGRULE_CAP_FOUND && MsiWalk != MSGRULE_CAP_ABSENT) ||
        (MsixWalk != MSGRULE_CAP_FOUND && MsixWalk != MSGRULE_CAP_ABSENT))
        return MSGRULE_ENABLE_UNKNOWN;
    return MSGRULE_ENABLE_CLEAR;
}

/* ---- The pass rule ----------------------------------------------------------
   The verdict on a run of Count triggers (design record 02, section 5,
   "What passes"). Whatever is not known fails.
   PASS is the whole rule: the delivery checks, and no entry of the routine
   without a cause on the msi4nt path, which is the check that the routine
   was not entered twice for one message.
   QUALIFIED is not a pass. It is the answer for a back-end whose device may
   repeat a message (Repeats) when the delivery checks passed and there
   were entries without a cause, one for each delivery at most: the driver
   cannot tell a message the device sent twice from a routine entered twice
   for one message, so the duplicate-dispatch check is unresolved. Only a
   record of the messages the device sent, kept outside the driver, can
   resolve it. */
#define MSGRULE_VERDICT_FAIL      0
#define MSGRULE_VERDICT_PASS      1
#define MSGRULE_VERDICT_QUALIFIED 2

/* The first check a run failed, for the program's own line ("FAIL (the
   check)"): each FAIL below names it through Why when Why is not NULL;
   Why is left alone when the answer is not FAIL. The names are part of
   the samples' output (design record 02, section 6.4). */
#define MSGRULE_FAILS(w) ((Why != NULL ? (*Why = (w)) : (const char *)0), MSGRULE_VERDICT_FAIL)

static unsigned long MsgRuleVerdictWhy(const MSGSMPL_PING_OUT *o, unsigned long Count, const char **Why)
{
    if (o->Path != MSGSMPL_PATH_MSI && o->Path != MSGSMPL_PATH_INTX)
        return MSGRULE_FAILS("no path");
    if (o->End != MSGSMPL_END_COMPLETE)
        return MSGRULE_FAILS("the run's end reason");
    if (Count == 0 || o->Sent != Count)
        return MSGRULE_FAILS("sent");
    if (o->Delivered != Count)
        return MSGRULE_FAILS("delivered");
    if (o->Lost != 0)
        return MSGRULE_FAILS("lost");
    if (o->Duplicates != 0)
        return MSGRULE_FAILS("duplicate");
    if (o->Late != 0)
        return MSGRULE_FAILS("late");
    if (o->QuietOwned != 0)
        return MSGRULE_FAILS("the device's cause in the quiet window");
    if (o->BusMaster != 1)
        return MSGRULE_FAILS("bus master");
    if (o->Path == MSGSMPL_PATH_MSI) {
        if (o->ConnectStatus != 0)
            return MSGRULE_FAILS("connect");
        if (o->DisconnectStatus != 0)
            return MSGRULE_FAILS("disconnect");
        if (o->Quarantined != 0)
            return MSGRULE_FAILS("quarantined");
        /* a second connect on the function, where one was asked for: only
           IN_USE is right (one connection per function) */
        if (o->SecondStatus != MSGSMPL_STATUS_NOT_CALLED && o->SecondStatus != MSGSMPL_STATUS_IN_USE)
            return MSGRULE_FAILS("second connect");
        /* the capability the messages came through must still be there to read */
        if (o->MsiWalk != MSGRULE_CAP_FOUND && o->MsixWalk != MSGRULE_CAP_FOUND)
            return MSGRULE_FAILS("the capability not found after the run");
    } else if (o->IntxDisable != 0) {
        return MSGRULE_FAILS("INTx disabled");
    }
    if (o->EnableAfter != MSGRULE_ENABLE_CLEAR)
        return MSGRULE_FAILS("the Enable bits after the disconnect");
    if (o->Path == MSGSMPL_PATH_MSI && o->Empty != 0) {
        /* entries without a cause on a vector of the device's own. A device
           that sends one message for a trigger has no innocent source for
           one. A device that repeats has, once for a delivery at most (a
           sanity bound on that mechanism, not evidence about the path):
           within the bound the run is qualified, never passed. */
        if (o->Repeats != 1 || o->Empty > o->Delivered)
            return MSGRULE_FAILS("entries without a cause");
        return MSGRULE_VERDICT_QUALIFIED;
    }
    return MSGRULE_VERDICT_PASS;
}

static unsigned long MsgRuleVerdict(const MSGSMPL_PING_OUT *o, unsigned long Count)
{
    return MsgRuleVerdictWhy(o, Count, NULL);
}

/* 1 for a plain pass only: a qualified run is not one. */
static int MsgRulePass(const MSGSMPL_PING_OUT *o, unsigned long Count)
{
    return MsgRuleVerdict(o, Count) == MSGRULE_VERDICT_PASS;
}

/* ---- msgsoak: a round, and a whole soak (design record 02, section 6) -------
   A round is one run through msi4nt (the fallback is never asked for). It
   is judged by MsgRuleVerdict, with one more answer: CUT, a round that the
   device's leaving D0 ended (a sleep) with nothing wrong in it. In such a
   round the trial in flight when the run was asked to end is sent and
   neither delivered nor lost, so at most one sent trial is not delivered;
   everything else is the pass rule's. Whether a cut is allowed at all is
   the soak's to say: only a round in which the program asked for a sleep
   may be cut.
   KEPT (section 6.2): a run asked to keep its connection across a sleep
   (MSGSMPL_PING_KEEP) that a sleep crossed, held to the whole pass rule
   (every trigger delivered, nothing lost, duplicated or late, the
   disconnect OK and the Enable bits clear: a qualified run is kept as
   well, and the soak counts it qualified), and besides: the re-arm OK;
   the vector and the data after it those of the connect; the function
   holding, read back, MSI Enable and the address and data Info reports;
   every trial sent before the sleep delivered. Anything else in such a
   run fails it. A run asked to keep that no sleep crossed is judged as
   any run; one that the device's power request ended all the same
   (before its first trial or after its last) as a cut. */
#define MSGRULE_ROUND_CUT  3
#define MSGRULE_ROUND_KEPT 4

static unsigned long MsgRuleKeptWhy(const MSGSMPL_PING_OUT *o, unsigned long Count, const char **Why)
{
    unsigned long v = MsgRuleVerdictWhy(o, Count, Why);

    if (v == MSGRULE_VERDICT_FAIL)
        return MSGRULE_VERDICT_FAIL;
    if (o->ReArmStatus != 0)
        return MSGRULE_FAILS("the re-arm's status");
    if (o->VectorAfter != o->Vector || o->DataAfter != o->Data)
        return MSGRULE_FAILS("the vector or data after the re-arm");
    if (o->ArmedControl == MSGSMPL_NOT_READ || !(o->ArmedControl & 0x0001) ||
        o->ArmedAddress != o->AddressAfter || o->ArmedData != (o->DataAfter & 0xFFFF))
        return MSGRULE_FAILS("the function read back after the re-arm");
    if (o->SentAtSleep > o->Sent || o->DeliveredAtSleep != o->SentAtSleep)
        return MSGRULE_FAILS("the trials before the sleep");
    return MSGRULE_ROUND_KEPT;
}

static unsigned long MsgRuleKept(const MSGSMPL_PING_OUT *o, unsigned long Count)
{
    return MsgRuleKeptWhy(o, Count, NULL);
}

static unsigned long MsgRuleRoundWhy(const MSGSMPL_PING_OUT *o, unsigned long Count, const char **Why)
{
    if (o->Keep && o->Sleeps != 0)
        return o->Path == MSGSMPL_PATH_MSI ? MsgRuleKeptWhy(o, Count, Why) : MSGRULE_FAILS("kept off the MSI path");
    if (o->Path != MSGSMPL_PATH_MSI || o->End != MSGSMPL_END_POWER)
        return MsgRuleVerdictWhy(o, Count, Why);
    if (o->Sent > Count || o->Delivered > o->Sent || o->Sent - o->Delivered > 1)
        return MSGRULE_FAILS("delivered");
    if (o->Lost != 0)
        return MSGRULE_FAILS("lost");
    if (o->Duplicates != 0)
        return MSGRULE_FAILS("duplicate");
    if (o->Late != 0)
        return MSGRULE_FAILS("late");
    if (o->QuietOwned != 0)
        return MSGRULE_FAILS("the device's cause in the quiet window");
    if (o->BusMaster != 1)
        return MSGRULE_FAILS("bus master");
    if (o->ConnectStatus != 0)
        return MSGRULE_FAILS("connect");
    if (o->DisconnectStatus != 0)
        return MSGRULE_FAILS("disconnect");
    if (o->Quarantined != 0)
        return MSGRULE_FAILS("quarantined");
    if (o->SecondStatus != MSGSMPL_STATUS_NOT_CALLED && o->SecondStatus != MSGSMPL_STATUS_IN_USE)
        return MSGRULE_FAILS("second connect");
    if (o->MsiWalk != MSGRULE_CAP_FOUND && o->MsixWalk != MSGRULE_CAP_FOUND)
        return MSGRULE_FAILS("the capability not found after the run");
    if (o->EnableAfter != MSGRULE_ENABLE_CLEAR)
        return MSGRULE_FAILS("the Enable bits after the disconnect");
    if (o->Empty != 0 && (o->Repeats != 1 || o->Empty > o->Delivered))
        return MSGRULE_FAILS("entries without a cause");
    return MSGRULE_ROUND_CUT;
}

static unsigned long MsgRuleRound(const MSGSMPL_PING_OUT *o, unsigned long Count)
{
    return MsgRuleRoundWhy(o, Count, NULL);
}

/* What a soak did, counted by the program as it goes. */
typedef struct _MSGRULE_SOAK {
    unsigned long Rounds;               /* rounds the driver answered */
    unsigned long Failed;               /* rounds judged FAIL, and cut rounds no sleep explains */
    unsigned long Qualified;            /* rounds judged QUALIFIED, or cut with entries without a
                                           cause on a device that may repeat */
    unsigned long SleepsAsked;          /* sleeps the program asked for */
    unsigned long SleepsRefused;        /* of them, refused by the system (SetSuspendState) */
    unsigned long Cut;                  /* rounds cut by a sleep that was asked for */
    unsigned long KeepAsked;            /* of the sleeps asked for, those asked for with the
                                           connection kept (msgsoak /keep; section 6.2) */
    unsigned long Kept;                 /* rounds kept across a sleep that was asked for */
    unsigned long Missed;               /* of the sleeps asked for with the connection kept,
                                           those that came while no run's trials were going (in
                                           a run's tail or between runs) with nothing lost, after
                                           which the program asked again (design record 02,
                                           section 6.4) */
    unsigned long Resumed;              /* cut rounds followed by a round that passed */
    unsigned long CyclesAsked;          /* disables and enables of the device asked for */
    unsigned long CyclesRefused;        /* of them, refused by the system: not made */
    unsigned long CyclesLost;           /* of them, the device not back and answering after */
    unsigned long LoadAsked;            /* 1: the disk load was asked for */
    unsigned long LoadOps;              /* its writes and reads that completed and compared */
    unsigned long LoadErrors;           /* its writes or reads that failed or compared wrong */
    unsigned long PairAsked;            /* 1: two drivers at once */
    unsigned long PairOverlapMs;        /* the time both drivers had a round in progress */
    unsigned long SecondAsked;          /* second connects asked for (MSGSMPL_PING_SECOND) */
    unsigned long SecondSeen;           /* of them, made and answered IN_USE (any other answer
                                           fails its round) */
    unsigned long Error;                /* 1: the soak stopped on an error (a run the driver
                                           refused, a device not opened again, a thread not
                                           made) */
    unsigned long RefusedAfterLoss;     /* 1: that error was the driver's refusal of the run
                                           that followed a round which lost a trial and whose
                                           connection was quarantined at its disconnect: the
                                           quarantine holds until the restart (design record 02,
                                           section 6.6) */
} MSGRULE_SOAK;

/* The soak's verdict: an error first (ERROR: the soak stopped and was not
   judged), but for an error that is only the refusal that follows a lost
   trial and its quarantine, which is the loss and so FAIL; then a failure
   of any kind; then INCOMPLETE, a leg
   that was asked for and could not be made (a sleep refused, or asked and
   cutting no round, or a cut round with no round after it; a cycle
   refused; a load that completed nothing; two drivers whose rounds never
   overlapped; a second connect asked for and not made; a sleep asked for
   with the connection kept that kept no round), which is not a pass;
   then QUALIFIED; then PASS. A soak of no round is INCOMPLETE. A sleep
   that was asked for is answered by one round, cut or kept, or, asked
   for with the connection kept, it missed the run's trials with nothing
   lost and is counted Missed: such a sleep is asked for again (up to
   MSGRULE_SLEEP_TRIES in all), and only the sleeps that crossed a run's
   trials count; a keep soak passes only with a kept round. */
#define MSGRULE_SLEEP_TRIES     3
#define MSGRULE_SOAK_FAIL       MSGRULE_VERDICT_FAIL
#define MSGRULE_SOAK_PASS       MSGRULE_VERDICT_PASS
#define MSGRULE_SOAK_QUALIFIED  MSGRULE_VERDICT_QUALIFIED
#define MSGRULE_SOAK_INCOMPLETE 3
#define MSGRULE_SOAK_ERROR      4

static unsigned long MsgRuleSoak(const MSGRULE_SOAK *s)
{
    if (s->Error)                               /* the refusal after a loss is the loss */
        return s->RefusedAfterLoss && s->Failed != 0 ? MSGRULE_SOAK_FAIL : MSGRULE_SOAK_ERROR;
    if (s->RefusedAfterLoss)
        return MSGRULE_SOAK_FAIL;               /* a counting error: a refusal with no error */
    if (s->Failed != 0 || s->CyclesLost != 0 || s->LoadErrors != 0)
        return MSGRULE_SOAK_FAIL;
    if (s->SleepsRefused > s->SleepsAsked || s->Cut > s->SleepsAsked - s->SleepsRefused ||
        s->Resumed > s->Cut || s->KeepAsked > s->SleepsAsked || s->Kept + s->Missed > s->KeepAsked ||
        s->Cut + s->Kept + s->Missed > s->SleepsAsked - s->SleepsRefused ||
        s->CyclesRefused + s->CyclesLost > s->CyclesAsked ||
        s->SecondSeen > s->SecondAsked)
        return MSGRULE_SOAK_FAIL;               /* a counting error is no pass */
    if (s->Rounds == 0)
        return MSGRULE_SOAK_INCOMPLETE;
    if (s->SleepsRefused != 0 || s->Cut + s->Kept + s->Missed != s->SleepsAsked || s->Resumed != s->Cut ||
        s->Kept + s->Missed != s->KeepAsked || (s->KeepAsked != 0 && s->Kept == 0))
        return MSGRULE_SOAK_INCOMPLETE;
    if (s->CyclesRefused != 0)
        return MSGRULE_SOAK_INCOMPLETE;
    if (s->LoadAsked && s->LoadOps == 0)
        return MSGRULE_SOAK_INCOMPLETE;
    if (s->PairAsked && s->PairOverlapMs == 0)
        return MSGRULE_SOAK_INCOMPLETE;
    if (s->SecondSeen != s->SecondAsked)
        return MSGRULE_SOAK_INCOMPLETE;
    if (s->Qualified != 0)
        return MSGRULE_SOAK_QUALIFIED;
    return MSGRULE_SOAK_PASS;
}

/* ---- A service's image path --------------------------------------------------
   The path of a kernel driver's image as the service control manager
   returns it, brought to a drive path (X:\...) in Out: 1, or 0 for a form
   that is not one of these, or a path that does not fit or is not plain:
     X:\dir\file          \??\X:\dir\file          \\?\X:\dir\file
     \SystemRoot\rest     rest (relative to the Windows folder, WinDir)
   A plain path has backslashes only, no empty component, no "." or ".."
   component and no quotation mark. */

static int MsgRuleLower(int c)
{
    return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
}

static int MsgRulePrefix(const char *s, const char *prefix)
{
    while (*prefix != 0) {
        if (MsgRuleLower((unsigned char)*s) != MsgRuleLower((unsigned char)*prefix))
            return 0;
        s++;
        prefix++;
    }
    return 1;
}

static int MsgRuleDrivePath(const char *s)
{
    unsigned long n, start;

    if (!(((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z')) && s[1] == ':' && s[2] == '\\'))
        return 0;
    for (n = 3, start = 3; ; n++) {
        if (s[n] == '/' || s[n] == '"' || s[n] == ':')
            return 0;
        if (s[n] == '\\' || s[n] == 0) {
            if (n == start)
                return 0;                       /* an empty component, or nothing after X:\ */
            if (s[start] == '.' && (n == start + 1 || (n == start + 2 && s[start + 1] == '.')))
                return 0;
            if (s[n] == 0)
                return 1;
            start = n + 1;
        }
    }
}

static int MsgRuleImagePath(const char *Image, const char *WinDir, char *Out, unsigned long Size)
{
    const char *rest = Image, *base = "";
    unsigned long n = 0, i;

    if (Image == NULL || WinDir == NULL || Size == 0)
        return 0;
    if (MsgRulePrefix(Image, "\\??\\") || MsgRulePrefix(Image, "\\\\?\\")) {
        rest = Image + 4;
    } else if (MsgRulePrefix(Image, "\\SystemRoot\\")) {
        rest = Image + 12;
        base = WinDir;
    } else if (Image[0] == '\\' || Image[0] == 0) {
        return 0;                               /* another object path, or nothing */
    } else if (Image[1] != ':') {
        base = WinDir;                          /* relative: under the Windows folder */
    }
    for (i = 0; base[i] != 0; i++) {
        if (n + 1 >= Size)
            return 0;
        Out[n++] = base[i];
    }
    if (n != 0 && Out[n - 1] != '\\') {
        if (n + 1 >= Size)
            return 0;
        Out[n++] = '\\';
    }
    for (i = 0; rest[i] != 0; i++) {
        if (n + 1 >= Size)
            return 0;
        Out[n++] = rest[i];
    }
    Out[n] = 0;
    return MsgRuleDrivePath(Out);
}

/* 1 when two drive paths are the same: the whole strings, letters without
   regard to case. */
static int MsgRuleSamePath(const char *A, const char *B)
{
    while (*A != 0 && MsgRuleLower((unsigned char)*A) == MsgRuleLower((unsigned char)*B)) {
        A++;
        B++;
    }
    return *A == 0 && *B == 0;
}

/* 1 when a service's image path names File, a drive path. */
static int MsgRuleOwnImage(const char *Image, const char *WinDir, const char *File)
{
    char path[520];

    return MsgRuleDrivePath(File) && MsgRuleImagePath(Image, WinDir, path, sizeof(path)) &&
           MsgRuleSamePath(path, File);
}

/* Whose service is it, for a program that owns the service of the driver
   file File (a drive path) and shares the service's name with other
   copies of itself in other folders. Image is the service's image as
   MsgRuleImagePath gave it; Name is the driver's file name.
   OURS: a kernel driver whose image is File, the whole path. COPY: a
   kernel driver whose image is a file called Name somewhere else,
   another copy's, which this copy may take over once it is not loaded.
   FOREIGN: anything else, which is left alone. */
#define MSGRULE_SERVICE_FOREIGN 0
#define MSGRULE_SERVICE_OURS    1
#define MSGRULE_SERVICE_COPY    2

static unsigned long MsgRuleService(int KernelDriver, const char *Image, const char *File, const char *Name)
{
    const char *last = NULL, *p;

    if (!KernelDriver || !MsgRuleDrivePath(Image) || !MsgRuleDrivePath(File))
        return MSGRULE_SERVICE_FOREIGN;
    if (MsgRuleSamePath(Image, File))
        return MSGRULE_SERVICE_OURS;
    for (p = Image; *p != 0; p++)
        if (*p == '\\')
            last = p + 1;
    return (last != NULL && MsgRuleSamePath(last, Name)) ? MSGRULE_SERVICE_COPY : MSGRULE_SERVICE_FOREIGN;
}

/* ---- The claim thread's record (design record 02, section 5.1, "The claim
   thread"): who owns a claim or a release at each moment. The driver
   calls each of these under its driver-wide lock; they wait for nothing.
   FREE: no call. POSTED: a worker waits for the answer. DONE: the answer
   is there, not yet taken. LEFT: the worker went on without it, and the
   claim thread finishes the matter alone. The record is FREE again only
   when the call, and the release that follows a left claim that was
   granted, have returned. */
#define MSGRULE_ARB_FREE   0
#define MSGRULE_ARB_POSTED 1
#define MSGRULE_ARB_DONE   2
#define MSGRULE_ARB_LEFT   3

typedef struct _MSGRULE_ARB {
    unsigned long State;
    int Release;                        /* the call is a release, not a claim */
    int Begun;                          /* the claim thread has taken the call */
} MSGRULE_ARB;

/* A worker posts a call. 1: posted (the caller resets its done event in
   the same step). 0: the record is not free; nothing changed. */
static int MsgRuleArbPost(MSGRULE_ARB *a, int Release)
{
    if (a->State != MSGRULE_ARB_FREE)
        return 0;
    a->State = MSGRULE_ARB_POSTED;
    a->Release = Release ? 1 : 0;
    a->Begun = 0;
    return 1;
}

/* The claim thread looks at the record. 1: it makes the call now. 0:
   nothing to do (a claim that was left before it was begun is dropped
   and the record freed; a release is made whoever waits). */
static int MsgRuleArbTake(MSGRULE_ARB *a)
{
    if (a->Begun || (a->State != MSGRULE_ARB_POSTED && a->State != MSGRULE_ARB_LEFT))
        return 0;
    if (a->State == MSGRULE_ARB_LEFT && !a->Release) {
        a->State = MSGRULE_ARB_FREE;
        return 0;
    }
    a->Begun = 1;
    return 1;
}

/* The call has returned in the claim thread. Granted: a claim that
   returned OK. ANSWER: a worker still waits; the answer is published
   (the caller sets its done event in the same step), once. LEFT: the
   call was left, nothing more to do but MsgRuleArbFinish. GIVE_BACK: it
   was left and is a granted claim nobody has: release it, then
   MsgRuleArbFinish. */
#define MSGRULE_ARB_ANSWER    0
#define MSGRULE_ARB_WAS_LEFT  1
#define MSGRULE_ARB_GIVE_BACK 2

static int MsgRuleArbReturn(MSGRULE_ARB *a, int Granted)
{
    if (a->State == MSGRULE_ARB_POSTED) {
        a->State = MSGRULE_ARB_DONE;
        return MSGRULE_ARB_ANSWER;
    }
    return (!a->Release && Granted) ? MSGRULE_ARB_GIVE_BACK : MSGRULE_ARB_WAS_LEFT;
}

/* The claim thread has finished a call that was left. */
static void MsgRuleArbFinish(MSGRULE_ARB *a)
{
    if (a->State == MSGRULE_ARB_LEFT)
        a->State = MSGRULE_ARB_FREE;
}

/* The worker after its wait (the answer, or a request behind its run).
   1: the answer is the worker's and the record is free. 0: the call is
   left to the claim thread (the caller sets the residency latch). */
static int MsgRuleArbCollect(MSGRULE_ARB *a)
{
    if (a->State == MSGRULE_ARB_DONE) {
        a->State = MSGRULE_ARB_FREE;
        return 1;
    }
    if (a->State == MSGRULE_ARB_POSTED)
        a->State = MSGRULE_ARB_LEFT;
    return 0;
}

#endif /* MSGRULE_H */
