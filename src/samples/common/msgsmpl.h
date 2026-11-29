/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msgsmpl.h - the contract between the sample driver msgsmpl.sys and the
 * console programs msginfo.exe, msgping.exe and msgsoak.exe (design
 * record 02, sections 5 and 6). Every field is 32 bits wide, so that a
 * 32-bit program talks to the amd64 driver.
 *
 * msgsmpl.sys names each test device \\.\MSGSMPL<n>, n from 0, and answers
 * INFO and PING there. msgsmp2.sys, the same source built a second time for
 * msgsoak's two drivers, names its devices \\.\MSGSMPB<n>. msginfod.sys,
 * the driver of msginfo.exe, has no hardware; its device is \\.\MSGINFOD
 * and answers INFO and SCAN.
 */

#ifndef MSGSMPL_H
#define MSGSMPL_H

#define MSGSMPL_MAX_DEVICES 8

#define MSGSMPL_CTL(n) (0x00220000UL | ((0x900UL + (n)) << 2))  /* FILE_DEVICE_UNKNOWN, buffered */
#define IOCTL_MSGSMPL_INFO MSGSMPL_CTL(0)   /* out: MSGSMPL_INFO */
#define IOCTL_MSGSMPL_SCAN MSGSMPL_CTL(1)   /* in and out: MSGSMPL_SCAN */
#define IOCTL_MSGSMPL_PING MSGSMPL_CTL(2)   /* in: MSGSMPL_PING_IN; out: MSGSMPL_PING_OUT */

#define MSGSMPL_BACKEND_NONE   0
#define MSGSMPL_BACKEND_EDU    1
#define MSGSMPL_BACKEND_E1000E 2

/* The driver and its device. */
typedef struct _MSGSMPL_INFO {
    unsigned long Size;
    unsigned long LibraryVersion;       /* MSI4NT_VERSION */
    unsigned long InitStatus;           /* MsgIrqInitialize */
    unsigned long Mode;                 /* MsgIrqGetMode */
    unsigned long Backend;
    unsigned long Location;             /* bus << 8 | dev << 3 | func */
    unsigned long Id;                   /* device ID << 16 | vendor ID */
    unsigned long LineValid;            /* the start gave the device a line */
    unsigned long LineVector;
    unsigned long LineIrql;
    unsigned long LineShare;            /* CmResourceShare* */
    unsigned long LineLatched;
    unsigned long QueryStatus;          /* MsgIrqQuery */
    unsigned long MsiMessages;
    unsigned long MsixMessages;
    unsigned long Processors;           /* the active processors, low 32 bits */
    unsigned long Resident;             /* 1: something may still point into the driver (a
                                           quarantine, a kept claim, a claim or a release
                                           not waited for): loaded until the restart */
    unsigned long Quarantined;          /* 1: a connection was quarantined in this boot: the
                                           driver makes no further run until the restart */
    unsigned long Repeats;              /* 1: the back-end's device may send a message again for
                                           a cause that is still pending, so a run through msi4nt
                                           that meets entries without a cause is QUALIFIED, not
                                           a pass (MSGRULE_VERDICT_QUALIFIED in msgrule.h) */
} MSGSMPL_INFO;

/* One PCI function of the machine, as the driver's scan read it. */
typedef struct _MSGSMPL_FUNCTION {
    unsigned long Location;
    unsigned long Id;
    unsigned long ClassRev;             /* configuration offset 08h */
    unsigned long MsiWalk;              /* MSGRULE_CAP_*: found, absent, malformed, not read */
    unsigned long MsiCap;               /* the capability's offset, when found */
    unsigned long MsiControl;
    unsigned long MsixWalk;
    unsigned long MsixCap;
    unsigned long MsixControl;
} MSGSMPL_FUNCTION;

#define MSGSMPL_SCAN_FUNCTIONS 32

typedef struct _MSGSMPL_SCAN {
    unsigned long Size;
    unsigned long Next;                 /* in: the location to go on from, 0 at first;
                                           out: the next one, 0xFFFFFFFF at the end */
    unsigned long Count;
    MSGSMPL_FUNCTION Function[MSGSMPL_SCAN_FUNCTIONS];
} MSGSMPL_SCAN;

#define MSGSMPL_SOURCE_REPORTED 0       /* default: own line if private, then ISA */
#define MSGSMPL_SOURCE_OWN      1       /* the caller says the line is private */
#define MSGSMPL_SOURCE_ISA      2       /* a claimed ISA interrupt (design record 05) */

/* Flags. 0x1 is reserved for attach mode, which is not in this release:
   the driver refuses it with every other unknown bit. */
#define MSGSMPL_PING_NO_FALLBACK 0x2    /* no INTx run after a refusal */
#define MSGSMPL_PING_SECOND      0x4    /* once connected through msi4nt, connect the same
                                           function a second time, which must be refused with
                                           IN_USE (msgsoak; design record 02, section 6) */
#define MSGSMPL_PING_KEEP        0x8    /* the keep-connection mode: when the device leaves D0
                                           between two trials, keep the connection, re-arm it
                                           with MsgIrqReArm back in D0, and go on with the
                                           trials on it (msgsoak /keep; design record 02,
                                           section 6.2) */

#define MSGSMPL_PING_NO_ISA      0x10   /* use only an acceptable own line */

/* The limits are in msgrule.h (MsgRuleCheckPing); a call outside them is
   refused as a whole. */
typedef struct _MSGSMPL_PING_IN {
    unsigned long Size;
    unsigned long Source;
    unsigned long Count;                /* triggers, 1 to 10000000; 0: 1000 */
    unsigned long Wanted;               /* messages asked for, 1 to 2048; 0: 1 */
    unsigned long TimeoutMs;            /* per trigger, 10 to 10000; 0: 1000 */
    unsigned long Flags;
} MSGSMPL_PING_IN;

/* Optional tail for an ordered ISA candidate list. Ping still accepts
   the original input size and returns the original output structure. */
#define MSGSMPL_PING_CANDIDATES 16
typedef struct _MSGSMPL_PING_REQUEST {
    MSGSMPL_PING_IN In;
    unsigned long CandidateCount;
    unsigned char Candidates[MSGSMPL_PING_CANDIDATES];
} MSGSMPL_PING_REQUEST;

#define MSGSMPL_MODE_NATIVE 2          /* MSGIRQ_MODE_NATIVE */

#define MSGSMPL_PATH_NONE 0
#define MSGSMPL_PATH_MSI  1             /* through msi4nt */
#define MSGSMPL_PATH_INTX 2             /* the fallback: the device's own line */

#define MSGSMPL_STATUS_NOT_CALLED 0xFFFFFFFFUL
/* A claim or a release that the run did not wait for: a stop, a removal
   or a sleep came meanwhile, and the driver finishes the call by itself
   (design record 02, section 5.1, "The claim thread"). */
#define MSGSMPL_STATUS_LEFT       0xFFFFFFFEUL

/* Why a run's trials ended (design record 02, section 5.1). */
#define MSGSMPL_END_COMPLETE 0          /* by itself: every trigger sent, or the first loss */
#define MSGSMPL_END_CANCEL   1          /* the program ended or cancelled, or its handle closed */
#define MSGSMPL_END_POWER    2          /* the device is leaving D0 */
#define MSGSMPL_END_STOP     3          /* a stop or a removal was asked or made */
#define MSGSMPL_END_REMOVAL  4          /* Windows reported the device removed */
#define MSGSMPL_END_TIME     5          /* the limit for a whole run */
#define MSGSMPL_END_NOT_IDLE 6          /* the device's own engines did not come to rest:
                                           nothing was connected */
#define MSGSMPL_END_REARM    7          /* MSGSMPL_PING_KEEP: back in D0, the re-arm failed */

#define MSGSMPL_NOT_READ 0xFFFFFFFFUL   /* a value of the function that was not read */

typedef struct _MSGSMPL_PING_OUT {
    unsigned long Size;
    unsigned long Path;
    unsigned long End;                  /* MSGSMPL_END_* */
    unsigned long ClaimStatus;          /* msi4nt statuses; NOT_CALLED where a call was not made */
    unsigned long ClaimIrq;
    unsigned long ConnectStatus;
    unsigned long FallbackNtStatus;     /* IoConnectInterrupt, on the fallback */
    unsigned long IntxDisable;          /* the command register's Interrupt Disable before the
                                           fallback's connect: 0 read clear, 1 still set, 2 not
                                           read or not written (and nothing was connected) */
    unsigned long Granted;              /* MessageCount */
    unsigned long Vector;
    unsigned long Irql;
    unsigned long Address;
    unsigned long Data;
    unsigned long Affinity;             /* the low 32 bits */
    unsigned long Processor;            /* the processor the run was bound to */
    unsigned long BusMaster;            /* Bus Master Enable before the first trigger: 0, 1, or
                                           2 for not read */
    unsigned long Sent;
    unsigned long Delivered;
    unsigned long Lost;
    unsigned long Duplicates;           /* entries for a token already reported, or, on the MSI
                                           path of a device that sends one message for a
                                           trigger, with nothing pending at the device */
    unsigned long Late;                 /* the device's cause found pending with no trigger
                                           outstanding: after a loss, or after the mask */
    unsigned long Empty;                /* entries with nothing pending that are not counted as
                                           duplicates: on the INTx path a shared line's; on the
                                           MSI path of a back-end with Repeats set, entries the
                                           driver cannot tell apart: a message the device
                                           repeated, or the routine entered twice for one */
    unsigned long Entries;              /* every entry of the routine: on a shared line the
                                           other devices' interrupts too */
    unsigned long Owned;                /* the entries at which the device's own cause was pending */
    unsigned long OtherProcessor;       /* deliveries the routine took on another processor than
                                           the one the run was bound to */
    unsigned long TimeValid;            /* 1: the trigger and every delivery were on one
                                           processor, so the times below mean something */
    unsigned long CalTicks[2];          /* PIT channel 2 ticks, before and after the run */
    unsigned long CalTscLow[2];         /* the time-stamp counter's advance over them */
    unsigned long CalTscHigh[2];
    unsigned long MinTsc;               /* trigger to routine, in time-stamp counts */
    unsigned long MaxTsc;
    unsigned long SumTscLow;
    unsigned long SumTscHigh;
    unsigned long QuietOwned;           /* in the 100 ms after the mask and BEFORE the disconnect:
                                           the entries with the device's own cause pending */
    unsigned long QuietEntries;         /* and every entry in that window (a shared line's
                                           traffic; reported, not judged) */
    unsigned long DisconnectStatus;     /* the last MsgIrqDisconnect before any quarantine */
    unsigned long Quarantined;          /* 1: MSI was not proven off, the vector is held */
    unsigned long ReleaseStatus;
    unsigned long MsiWalk;              /* MSGRULE_CAP_*, after the disconnect */
    unsigned long MsixWalk;
    unsigned long EnableAfter;          /* MSGRULE_ENABLE_*: MSI and MSI-X Enable after the
                                           disconnect: 0 both clear, 1 one set, 2 not known */
    unsigned long Pass;                 /* MsgRuleVerdict: MSGRULE_VERDICT_* (0 fail, 1 pass,
                                           2 qualified, which is not a pass) */
    unsigned long Repeats;              /* MSGSMPL_INFO's Repeats, for the rule */
    unsigned long SecondStatus;         /* MSGSMPL_PING_SECOND: the second connect's status
                                           (MSGSMPL_STATUS_IN_USE is the only right answer);
                                           NOT_CALLED without the flag or without a connection */
    /* MSGSMPL_PING_KEEP (design record 02, section 6.2) */
    unsigned long Keep;                 /* 1: the run was asked to keep its connection across a sleep */
    unsigned long Sleeps;               /* the times the device left D0 and came back that the
                                           connection was kept across */
    unsigned long SentAtSleep;          /* the trials sent and delivered when the device first
                                           left D0 (the trial in flight was waited for) */
    unsigned long DeliveredAtSleep;
    unsigned long WakeControl;          /* the function as the first wake left it, before the
                                           re-arm: MSI Message Control (MSGSMPL_NOT_READ: not
                                           read, or no MSI capability), */
    unsigned long WakeAddress;          /* the address (low 32 bits), */
    unsigned long WakeData;             /* the data, */
    unsigned long WakeCommand;          /* and the command register */
    unsigned long ReArmStatus;          /* the last MsgIrqReArm; NOT_CALLED when none was made */
    unsigned long VectorAfter;          /* the connection's Info after the last re-arm */
    unsigned long AddressAfter;
    unsigned long DataAfter;
    unsigned long ArmedControl;         /* the function read back after the last re-arm: MSI
                                           Message Control (MSGSMPL_NOT_READ: not read), */
    unsigned long ArmedAddress;         /* the address (low 32 bits) */
    unsigned long ArmedData;            /* and the data */
} MSGSMPL_PING_OUT;

#define MSGSMPL_STATUS_IN_USE 6UL       /* MSGIRQ_STATUS_IN_USE, for the programs and the rule */

/* The names the console programs print. */
#if defined(MSGSMPL_NAMES)
static const char *MsgSmplStatusName(unsigned long st)
{
    static const char *const name[] = {
        "OK", "VERSION", "NO_MSI_CAP", "HAL_UNSUPPORTED", "NO_VECTORS", "UNSUPPORTED", "IN_USE",
        "NOT_INITIALIZED", "NO_MEMORY", "INVALID_PARAMETER", "CONFIG_ACCESS", "11", "CLAIM_KEPT",
        "BRAKED", "NO_INPUTS", "NO_THREAD"
    };

    if (st == MSGSMPL_STATUS_NOT_CALLED)
        return "not called";
    if (st == MSGSMPL_STATUS_LEFT)
        return "not waited for";
    return st < sizeof(name) / sizeof(name[0]) ? name[st] : "?";
}

static const char *MsgSmplModeName(unsigned long mode)
{
    return mode == 1 ? "fake IRQ" : mode == 2 ? "native" : "none";
}

static const char *MsgSmplEndName(unsigned long end)
{
    static const char *const name[] = {
        "complete", "cancelled", "the device left D0", "a stop was asked", "the device was removed",
        "the run's time limit", "the device's engines did not come to rest",
        "the re-arm after the wake failed"
    };

    return end < sizeof(name) / sizeof(name[0]) ? name[end] : "?";
}

static const char *MsgSmplWalkName(unsigned long walk)
{
    return walk == 0 ? "found" : walk == 1 ? "absent" : walk == 2 ? "malformed" : "not read";
}
#endif

#endif /* MSGSMPL_H */
