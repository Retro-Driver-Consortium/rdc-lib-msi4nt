/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msimon.h - MSI4NT Monitor: the interface between the demo driver and
 * the program (M4NMON.EXE; docs/using/msi4nt-monitor.md).
 *
 * Each controller the demo driver has started is reached as \\.\MSIMON0
 * to \\.\MSIMON7. Include <windows.h> and <winioctl.h> (a program) or
 * <wdm.h> (a driver) first, for CTL_CODE.
 */

#ifndef MSIMON_H
#define MSIMON_H

#define MSIMON_MAX_DEVICES      8
#define MSIMON_VERSION          2       /* 2: Source, NoLine, the claim, Lost, the log */

#define IOCTL_MSIMON_QUERY  CTL_CODE(FILE_DEVICE_UNKNOWN, 0x900, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MSIMON_FIRE   CTL_CODE(FILE_DEVICE_UNKNOWN, 0x901, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_MSIMON_LOG    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x903, METHOD_BUFFERED, FILE_ANY_ACCESS)

/* MSIMON_STATE.Source: where the controller's MSI comes in */
#define MSIMON_SRC_LINE         0       /* the controller's own line */
#define MSIMON_SRC_CLAIM        1       /* no line from the firmware: an ISA IRQ msi4nt claimed */

/* MSIMON_STATE.Library */
#define MSIMON_LIB_MSI4NT       2

/* MSIMON_STATE.Stage: how far the start got. A stage other than RUNNING
   names the step that stopped it: LibStatus holds the library's status
   (LIBRARY, QUERY, CONNECT), HcError the controller's reason (CONTROLLER). */
#define MSIMON_STAGE_STARTING   0
#define MSIMON_STAGE_LIBRARY    1       /* the library's initialisation: no core, no APIC HAL */
#define MSIMON_STAGE_QUERY      2
#define MSIMON_STAGE_CONNECT    3
#define MSIMON_STAGE_CONTROLLER 4
#define MSIMON_STAGE_RUNNING    5
#define MSIMON_STAGE_STOPPED    6       /* stopped by Windows (stop, removal, standby) */

/* MSIMON_STATE.StopReason, with MSIMON_STAGE_STOPPED */
#define MSIMON_STOP_NONE        0
#define MSIMON_STOP_PNP         1
#define MSIMON_STOP_STANDBY     2
#define MSIMON_STOP_SHUTDOWN    3

/* MSIMON_STATE.HcError: the controller's reason (MSIMON_STAGE_CONTROLLER) */
#define MSX_OK                  0
#define MSX_NO_BAR              1       /* no memory resource matches BAR0 */
#define MSX_MAP                 2       /* BAR0 could not be mapped */
#define MSX_NOT_XHCI            3       /* the class code is not 0C0330 (HcDetail) */
#define MSX_FIRMWARE_KEPT       4       /* the BIOS did not release the controller */
#define MSX_HALT_TIMEOUT        5
#define MSX_RESET_TIMEOUT       6
#define MSX_NOT_READY           7       /* Controller Not Ready stayed set */
#define MSX_NO_MEMORY           8
#define MSX_SCRATCHPADS         9       /* more scratchpad buffers than the demo provides (HcDetail) */
#define MSX_RUN_TIMEOUT         10
#define MSX_HOST_ERROR          11      /* Host System Error or Host Controller Error */
#define MSX_BAD_REGISTERS       12      /* the registers read all ones or make no sense */
#define MSX_PAGESIZE            13      /* the controller has no 4 KB page size */

/* MSIMON_STATE.MessageType */
#define MSIMON_MSG_NONE         0
#define MSIMON_MSG_MSI          1
#define MSIMON_MSG_MSIX         2

/* MSIMON_STATE.CapFlags: the library's capability flags as reported */
#define MSIMON_CAP_MSI          0x01
#define MSIMON_CAP_MSIX         0x02
#define MSIMON_CAP_64BIT        0x04
#define MSIMON_CAP_MSI_ENABLED  0x10    /* found enabled before the connect */
#define MSIMON_CAP_MSIX_ENABLED 0x20

/* MSIMON_STATE.LastCause */
#define MSIMON_CAUSE_NONE       0
#define MSIMON_CAUSE_COMMAND    1       /* Command Completion Event */
#define MSIMON_CAUSE_PORT       2       /* Port Status Change Event */
#define MSIMON_CAUSE_OTHER      3

/* IOCTL_MSIMON_FIRE's result */
#define MSIMON_FIRE_SENT        0
#define MSIMON_FIRE_NOT_RUNNING 1
#define MSIMON_FIRE_BUSY        2

typedef struct _MSIMON_STATE {
    unsigned long Size;                 /* sizeof(MSIMON_STATE) */
    unsigned long Version;              /* MSIMON_VERSION */
    unsigned long Library;              /* MSIMON_LIB_* */
    unsigned long Stage;                /* MSIMON_STAGE_* */
    unsigned long LibStatus;            /* the library's status of the step that failed */
    unsigned long LibMode;              /* MsgIrqGetMode */
    unsigned long HcError;              /* MSX_* */
    unsigned long HcDetail;
    unsigned long StopReason;           /* MSIMON_STOP_* */
    unsigned long PinPrivate;           /* msi4nt: the driver key's PinPrivate */
    unsigned long Bus, Dev, Func;
    unsigned long VendorId, DeviceId, ClassCode;
    unsigned long MessageType;          /* MSIMON_MSG_* */
    unsigned long MessageCount;
    unsigned long Vector;
    unsigned long MessageAddress, MessageData;
    unsigned long CapFlags;             /* MSIMON_CAP_* */
    unsigned long MsiMessages, MsixMessages;
    unsigned long Interrupts;           /* ISR calls that found the controller's interrupt */
    unsigned long IsrCalls;             /* every ISR call */
    unsigned long NotOurs;              /* ISR calls that found nothing pending */
    unsigned long Commands;             /* Command Completion Events */
    unsigned long PortChanges;          /* Port Status Change Events */
    unsigned long Others;               /* any other event */
    unsigned long LastCause;            /* MSIMON_CAUSE_* */
    unsigned long LastPort;             /* the port of the last Port Status Change Event */
    unsigned long Fired;                /* No Op commands sent */
    unsigned long HciVersion, MaxPorts, Scratchpads;
    unsigned long Source;               /* MSIMON_SRC_* */
    unsigned long NoLine;               /* 1: the firmware gave the controller no interrupt line */
    unsigned long ClaimStatus;          /* MsgIrqIsaClaim's status, when a claim was made */
    unsigned long ClaimIrq;             /* the ISA IRQ claimed; 0: none */
    unsigned long ClaimEntries;         /* entries of the claimed IRQ's vector (MsgIrqIsaQuery) */
    unsigned long ClaimStray;           /* of those, the ones the ISR said were not the controller's */
    unsigned long Lost;                 /* times an event was found waiting in the ring with no
                                           interrupt for it (a message that did not arrive) */
    unsigned long Reserved[4];
} MSIMON_STATE;

/* Version 1's MSIMON_STATE ended with Reserved[4] right after Scratchpads:
   the fields from Source on are version 2's. A program and a driver of the
   two versions work together: the driver answers a buffer of version 1's
   size with version 1's layout (Version 1, Size MSIMON_STATE_V1_SIZE), and
   the program takes a version 1 reply with the fields it lacks as zero.
   Both through these helpers (MSIMON_STATE_HELPERS), which copy byte by
   byte so that a driver links no run-time routine. */
#define MSIMON_STATE_V1_SIZE    ((unsigned long)((char *)&((MSIMON_STATE *)0)->Source - (char *)0) + 16)

#if defined(MSIMON_STATE_HELPERS)
/* The driver's answer to IOCTL_MSIMON_QUERY: version 2 into a buffer that
   holds it, else version 1 into one that holds that; 0 when neither fits. */
static unsigned long msimon_state_reply(const MSIMON_STATE *s, void *out, unsigned long outlen)
{
    unsigned char *o = (unsigned char *)out;
    const unsigned char *i = (const unsigned char *)s;
    unsigned long k, n, v1 = MSIMON_STATE_V1_SIZE;

    if (out == 0)
        return 0;
    if (outlen >= sizeof(MSIMON_STATE)) {
        for (k = 0; k < sizeof(MSIMON_STATE); k++)
            o[k] = i[k];
        ((MSIMON_STATE *)out)->Size = sizeof(MSIMON_STATE);
        ((MSIMON_STATE *)out)->Version = MSIMON_VERSION;
        return sizeof(MSIMON_STATE);
    }
    if (outlen < v1)
        return 0;
    n = v1 - 16;                        /* up to Scratchpads, then version 1's Reserved[4] as zero */
    for (k = 0; k < n; k++)
        o[k] = i[k];
    for (; k < v1; k++)
        o[k] = 0;
    ((MSIMON_STATE *)out)->Size = v1;
    ((MSIMON_STATE *)out)->Version = 1;
    return v1;
}

/* The program's reading of a reply of got bytes: 1 with *s filled (a
   version 1 reply's later fields zero), 0 for a reply it cannot take. */
static int msimon_state_accept(const void *buf, unsigned long got, MSIMON_STATE *s)
{
    const unsigned char *i = (const unsigned char *)buf;
    unsigned char *o = (unsigned char *)s;
    const MSIMON_STATE *r = (const MSIMON_STATE *)buf;
    unsigned long k, n;

    if (buf == 0 || got < MSIMON_STATE_V1_SIZE)
        return 0;
    if (r->Version == MSIMON_VERSION && r->Size == sizeof(MSIMON_STATE) && got >= sizeof(MSIMON_STATE))
        n = sizeof(MSIMON_STATE);
    else if (r->Version == 1 && r->Size == MSIMON_STATE_V1_SIZE)
        n = MSIMON_STATE_V1_SIZE - 16;
    else
        return 0;
    for (k = 0; k < n; k++)
        o[k] = i[k];
    for (; k < sizeof(MSIMON_STATE); k++)
        o[k] = 0;
    return 1;
}
#endif

/* IOCTL_MSIMON_LOG (msi4nt): the driver's own log, the last lines in
   order (Line[0] the oldest), each a zero-ended "hh:mm:ss.mmm what value". */
#define MSIMON_LOG_LINES        64
#define MSIMON_LOG_CHARS        72

typedef struct _MSIMON_LOG {
    unsigned long Size;                 /* sizeof(MSIMON_LOG) */
    unsigned long Version;              /* MSIMON_VERSION */
    unsigned long Total;                /* lines written since the driver loaded */
    unsigned long Count;                /* lines in Line, at most MSIMON_LOG_LINES */
    char Line[MSIMON_LOG_LINES][MSIMON_LOG_CHARS];
} MSIMON_LOG;

/* What the monitor reads without the demo driver: msi4nt's published state (design record 07): one volatile key
   per copy of the library and function,
   HKLM\HARDWARE\msi4nt-state\<copy>\<bus>_<dev>_<func>, holding one
   REG_BINARY value "Snapshot" of this layout (fields only appended; a
   reader reads those its Size covers: a Size of 196, before Flags, reads
   Flags as 0). */
#define MSIMON_NT_STATE         "HARDWARE\\msi4nt-state"
#define MSIMON_NT_LEDGERS       "HARDWARE\\msi4nt"
#define MSIMON_NT_SNAPSHOT_VERSION 1
#define MSIMON_NT_INCOMPLETE    0x1     /* Flags: earlier calls of the function may be missing */

typedef struct _MSIMON_NT_SNAPSHOT {
    unsigned long Size, Version, Header, Build, LoadTimeLow, LoadTimeHigh, Generation;
    unsigned long ConnState, ClaimState, LastCall, LastStatus, DetailKind, Detail;
    unsigned long Mode, InitReason, Type, Messages, Vector, Irql, Affinity;
    unsigned long MessageAddress, MessageData, Source, LineVector, LineIrql, Irq;
    unsigned long Joinable, Members, Budget, BudgetUsed, Counted, Calls, NotMine;
    char DriverName[16];
    unsigned long IsaIrq, IsaSci, IsaSources, IsaMembers, IsaPoolsScanned, IsaHighEnd;
    unsigned long IsaHighLastInput, IsaHighDetail;
    unsigned char IsaReason[16];
    unsigned long Flags;                /* MSIMON_NT_INCOMPLETE */
} MSIMON_NT_SNAPSHOT;
#define MSIMON_NT_SNAPSHOT_BYTES 200UL
#define MSIMON_NT_SNAPSHOT_MIN   196UL   /* every field but Flags */
typedef char msimon_nt_assert[(sizeof(MSIMON_NT_SNAPSHOT) == MSIMON_NT_SNAPSHOT_BYTES) ? 1 : -1];

#if defined(MSIMON_NT_PARSE)
/* One "Snapshot" value's bytes, as read whole from the registry, into *s.
   Version 1 defines every field of the layout, so a snapshot of version 1
   or later must cover all of it but Flags (both the value and its Size at
   least MSIMON_NT_SNAPSHOT_MIN, 196); a shorter one, or one of version 0,
   is not one. Flags is taken only when both cover it whole, else it reads
   0 (record 07: a Size of 196 has no Flags); no field is taken in part.
   Returns the bytes both cover (the value's length and Size), or 0. The
   program and the host test (test/msnaptest.c) use it; include <string.h>
   first. */
static unsigned long msimon_nt_parse(const void *buf, unsigned long len, MSIMON_NT_SNAPSHOT *s)
{
    const unsigned long *u = (const unsigned long *)buf;
    unsigned long eff;

    if (buf == 0 || len < MSIMON_NT_SNAPSHOT_MIN)
        return 0;
    eff = u[0] < len ? u[0] : len;
    if (eff < MSIMON_NT_SNAPSHOT_MIN || u[1] == 0)
        return 0;
    memset(s, 0, sizeof(*s));
    memcpy(s, buf, eff >= MSIMON_NT_SNAPSHOT_BYTES ? MSIMON_NT_SNAPSHOT_BYTES : MSIMON_NT_SNAPSHOT_MIN);
    s->DriverName[15] = 0;
    return eff;
}
#endif

#endif
