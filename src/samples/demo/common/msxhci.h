/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msxhci.h - the monitor demo's minimal xHCI controller code: just enough of the
 * eXtensible Host Controller Interface specification (revision 1.2) to make
 * a controller raise interrupts on request - the BIOS handoff, halt, reset,
 * a device context base address array with its scratchpad buffers, a
 * command ring, an event ring of one segment and interrupter 0 - and to
 * count what it raises. No device is enumerated and nothing is transferred.
 * Written from the specification (the monitor page, "How
 * the demo drives the controller").
 *
 * OS-neutral: the driver maps BAR0 and supplies memory and delays through
 * MSX_OPS. Every routine but MsxIsr runs at PASSIVE_LEVEL; MsxIsr runs in
 * the library's ISR and touches only the registers and this structure.
 */

#ifndef MSXHCI_H
#define MSXHCI_H

#define MSX_RING_TRBS       256         /* TRBs per ring: one 4 KB page */
#define MSX_MAX_SCRATCHPADS 256         /* the array then fits one 4 KB page */
#define MSX_MAX_OUTSTANDING 192         /* No Op commands not yet completed */
#define MSX_PAGE            4096UL

typedef struct _MSX_OPS {
    void *Context;
    /* Page-aligned, physically contiguous, below 4 GB, at least Bytes long;
       returns the virtual address and puts the physical one in *Phys, or 0. */
    void *(*Alloc)(void *Context, unsigned long Bytes, unsigned long *Phys);
    void (*Free)(void *Context, void *Va, unsigned long Phys, unsigned long Bytes);
    void (*Sleep)(void *Context, unsigned long Milliseconds);
} MSX_OPS;

typedef struct _MSX_HC {
    volatile unsigned char *Regs;       /* BAR0, mapped by the driver */
    unsigned long RegsLen;
    MSX_OPS Ops;

    /* from the capability registers */
    unsigned long Op, Rt, Db;           /* offsets of the operational, runtime, doorbell registers */
    unsigned long HciVersion, MaxSlots, MaxPorts, Hcc1, Scratchpads;
    unsigned long LegSup;               /* offset of the USB Legacy Support capability, 0: none */
    unsigned long LegCtlFound;          /* USBLEGCTLSTS as found */
    int LegTaken;                       /* OS Owned was set by the demo */
    int LegSmiCleared;                  /* the SMI enables were cleared by the demo */
    int Owned;                          /* halted and reset by the demo: it may write the registers */

    /* memory the controller reads and writes */
    unsigned char *Block;               /* 3 pages: DCBAA + ERST, command ring, event ring */
    unsigned long BlockPhys;
    unsigned long *SpArray;             /* the scratchpad buffer array */
    unsigned long SpArrayPhys;
    void *SpPage[MSX_MAX_SCRATCHPADS];
    unsigned long SpPhys[MSX_MAX_SCRATCHPADS];
    unsigned long SpAllocated;
    int MemoryKept;                     /* the controller could not be stopped: never freed */

    volatile unsigned long *Cmd;        /* the command ring, 4 dwords a TRB */
    unsigned long CmdPhys, CmdIndex, CmdCycle;
    volatile unsigned long *Evt;        /* the event ring segment */
    unsigned long EvtPhys, EvtIndex, EvtCycle;

    int Running;
    unsigned long Error, Detail;        /* MSX_* of msimon.h, and a number */

    /* counted by MsxIsr */
    volatile unsigned long Interrupts, NotOurs, Commands, PortChanges, Others;
    volatile unsigned long LastCause, LastPort, HostErrors;
    volatile unsigned long Fired;       /* by MsxNoOp */
} MSX_HC;

/* Reads the capability registers and checks them. MSX_OK or the reason. */
unsigned long MsxProbe(MSX_HC *hc, volatile unsigned char *regs, unsigned long len);
/* The BIOS handoff (USB Legacy Support capability), then halt and reset. */
unsigned long MsxTakeAndReset(MSX_HC *hc);
/* After a reset: the memory and the registers, the controller still
   halted with its interrupts masked. */
unsigned long MsxSetup(MSX_HC *hc);
/* Run, interrupter 0 and INTE still masked, and power the ports. */
unsigned long MsxRun(MSX_HC *hc);
/* Unmask interrupter 0 and INTE: interrupts from here on. */
void MsxUnmask(MSX_HC *hc);
/* Mask, halt and reset (the controller then neither interrupts nor reads
   memory). MSX_OK, or the reason, with the memory then kept. */
unsigned long MsxStop(MSX_HC *hc);
/* The controller is to be left alone (a surprise removal): no register is
   touched again and the memory is kept for the boot. */
void MsxAbandon(MSX_HC *hc);
/* After a successful MsxStop: the handoff undone - the SMI enables put
   back as found, OS Owned cleared when the demo set it. */
void MsxRelease(MSX_HC *hc);
/* Free the memory unless it must be kept. */
void MsxFree(MSX_HC *hc);
/* The ISR's work: 1 when the controller had something pending (handled
   and acknowledged), 0 when it had nothing. */
int MsxIsr(MSX_HC *hc);
/* At PASSIVE_LEVEL: a running controller that has halted or reports an
   error stops being running (MSX_HOST_ERROR). Returns hc->Error. */
unsigned long MsxCheck(MSX_HC *hc);
/* 1 when an event waits in the event ring for the ISR (its cycle bit is
   the consumer's): read only, no register touched. Two looks a while
   apart that both find one, with no interrupt between them, mean a
   message that did not arrive. */
int MsxEventWaiting(MSX_HC *hc);
/* Send one No Op command: MSIMON_FIRE_*. The caller serialises calls. */
unsigned long MsxNoOp(MSX_HC *hc);

#endif
