/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msxhci.c - the monitor demo's minimal xHCI controller code (msxhci.h). Written
 * from the eXtensible Host Controller Interface for Universal Serial Bus
 * specification, revision 1.2; the section of each step is named where it
 * is done.
 */

#include "msimon.h"
#include "msxhci.h"

/* Register access: the driver's mapping, or the host test's model. */
#if defined(MSX_HOST_TEST)
unsigned long MsxTestRead(MSX_HC *hc, unsigned long off);
void MsxTestWrite(MSX_HC *hc, unsigned long off, unsigned long v);
#define RD(hc, off)     MsxTestRead((hc), (off))
#define WR(hc, off, v)  MsxTestWrite((hc), (off), (v))
#else
/* Every register is read as a whole dword into a volatile: a test such as
   (*reg & 1) may otherwise be compiled as a one-byte read (Visual C++ 6
   does), which a controller that allows only dword access answers with
   0 (seen in QEMU's xHCI). */
static unsigned long msx_rd(MSX_HC *hc, unsigned long off)
{
    volatile unsigned long v;
    v = *(volatile unsigned long *)(hc->Regs + off);
    return v;
}
#define RD(hc, off)     msx_rd((hc), (off))
#define WR(hc, off, v)  (*(volatile unsigned long *)((hc)->Regs + (off)) = (v))
#endif

/* Capability registers (5.3) */
#define CAP_LENGTH_VER  0x00            /* CAPLENGTH 7:0, HCIVERSION 31:16 */
#define CAP_HCSPARAMS1  0x04            /* MaxSlots 7:0, MaxIntrs 18:8, MaxPorts 31:24 */
#define CAP_HCSPARAMS2  0x08            /* Max Scratchpad Bufs Hi 25:21, Lo 31:27 */
#define CAP_HCCPARAMS1  0x10            /* PPC bit 3, xECP 31:16 (dwords) */
#define CAP_DBOFF       0x14
#define CAP_RTSOFF      0x18
#define HCC1_PPC        0x00000008UL

/* Operational registers (5.4), from Op */
#define OP_USBCMD       0x00
#define OP_USBSTS       0x04
#define OP_PAGESIZE     0x08
#define OP_CRCR         0x18
#define OP_DCBAAP       0x30
#define OP_CONFIG       0x38
#define OP_PORTSC(n)    (0x400 + 0x10 * ((n) - 1))
#define CMD_RS          0x00000001UL
#define CMD_HCRST       0x00000002UL
#define CMD_INTE        0x00000004UL
#define STS_HCH         0x00000001UL
#define STS_HSE         0x00000004UL
#define STS_EINT        0x00000008UL
#define STS_CNR         0x00000800UL
#define STS_HCE         0x00001000UL
#define CRCR_RCS        0x00000001UL

/* PORTSC (5.4.8): written back with only the bits that keep their value
   when written (PP, PIC, the wake enables), plus the change bits being
   cleared (RW1C). PED (RW1C, a write of 1 disables the port), PR, LWS and
   WPR are always written 0. */
#define PORTSC_PP       0x00000200UL
#define PORTSC_KEEP     0x0E00C200UL    /* PP 9, PIC 15:14, WCE 25, WDE 26, WOE 27 */
#define PORTSC_CHANGES  0x00FE0000UL    /* CSC 17, PEC 18, WRC 19, OCC 20, PRC 21, PLC 22, CEC 23 */

/* Runtime registers (5.5), interrupter 0 at Rt + 20h */
#define IR0_IMAN        0x20
#define IR0_IMOD        0x24
#define IR0_ERSTSZ      0x28
#define IR0_ERSTBA      0x30
#define IR0_ERDP        0x38
#define IMAN_IP         0x00000001UL    /* RW1C */
#define IMAN_IE         0x00000002UL
#define ERDP_EHB        0x00000008UL    /* RW1C */

/* USB Legacy Support capability (7.1) */
#define XCAP_LEGACY     1
#define LEG_BIOS_OWNED  0x00010000UL
#define LEG_OS_OWNED    0x01000000UL
#define LEGCTL_SMI_ENABLES 0x0000E011UL /* bits 0, 4, 13, 14, 15 */
#define LEGCTL_SMI_STATUS  0xE0000000UL /* bits 29-31, RW1C */

/* TRBs (6.4): type in dword 3 bits 15:10, cycle bit 0 */
#define TRB_TYPE(t)     ((unsigned long)(t) << 10)
#define TRB_GET_TYPE(d) (((d) >> 10) & 0x3F)
#define TRB_CYCLE       0x00000001UL
#define TRB_TC          0x00000002UL    /* Link TRB: Toggle Cycle */
#define TRB_LINK        6
#define TRB_NOOP_CMD    23
#define TRB_CMD_DONE    33
#define TRB_PORT_CHANGE 34

/* The block's layout (Table 6-1: the DCBAA and the ERST 64-byte aligned,
   neither across a page; each ring a 4 KB page, so never across 64 KB) */
#define BLK_DCBAA       0x0000
#define BLK_ERST        0x0040
#define BLK_CMD         0x1000
#define BLK_EVT         0x2000
#define BLK_BYTES       0x3000

static void wr64(MSX_HC *hc, unsigned long off, unsigned long lo)
{
    WR(hc, off, lo);                    /* the low dword first, then the high (0: below 4 GB) */
    WR(hc, off + 4, 0);
}

static void zero(void *p, unsigned long n)
{
    unsigned char *b = (unsigned char *)p;
    while (n--)
        *b++ = 0;
}

/* Wait up to ms milliseconds, in 10 ms steps, for (USBSTS & mask) == want
   on the operational register at off. */
static int wait_bits(MSX_HC *hc, unsigned long off, unsigned long mask, unsigned long want, unsigned long ms)
{
    unsigned long t;
    for (t = 0;; t += 10) {
        unsigned long v = RD(hc, hc->Op + off);
        if (v == 0xFFFFFFFFUL)
            return 0;
        if ((v & mask) == want)
            return 1;
        if (t >= ms)
            return 0;
        hc->Ops.Sleep(hc->Ops.Context, 10);
    }
}

static unsigned long fail(MSX_HC *hc, unsigned long err, unsigned long detail)
{
    hc->Error = err;
    hc->Detail = detail;
    return err;
}

unsigned long MsxProbe(MSX_HC *hc, volatile unsigned char *regs, unsigned long len)
{
    unsigned long v, caplen, hcs1, hcs2, x, steps;

    hc->Regs = regs;
    hc->RegsLen = len;
    if (len < 0x1000)
        return fail(hc, MSX_BAD_REGISTERS, len);
    v = RD(hc, CAP_LENGTH_VER);
    caplen = v & 0xFF;
    hc->HciVersion = v >> 16;
    hcs1 = RD(hc, CAP_HCSPARAMS1);
    hcs2 = RD(hc, CAP_HCSPARAMS2);
    hc->Hcc1 = RD(hc, CAP_HCCPARAMS1);
    hc->Db = RD(hc, CAP_DBOFF) & ~3UL;
    hc->Rt = RD(hc, CAP_RTSOFF) & ~0x1FUL;
    hc->Op = caplen;
    hc->MaxSlots = hcs1 & 0xFF;
    hc->MaxPorts = hcs1 >> 24;
    if (v == 0xFFFFFFFFUL || caplen < 0x20 || hc->MaxSlots == 0 || hc->MaxPorts == 0 ||
        hc->Op + OP_PORTSC(hc->MaxPorts) + 0x10 > len || hc->Rt + IR0_ERDP + 8 > len ||
        hc->Db + 4 > len || hc->Rt < 0x20 || hc->Db < 0x20)
        return fail(hc, MSX_BAD_REGISTERS, v);
    hc->Scratchpads = (((hcs2 >> 21) & 0x1F) << 5) | ((hcs2 >> 27) & 0x1F);
    if (hc->Scratchpads > MSX_MAX_SCRATCHPADS)
        return fail(hc, MSX_SCRATCHPADS, hc->Scratchpads);
    if ((RD(hc, hc->Op + OP_PAGESIZE) & 1) == 0)   /* bit 0: 4 KB pages */
        return fail(hc, MSX_PAGESIZE, RD(hc, hc->Op + OP_PAGESIZE));
    /* the extended capabilities (7): ID 7:0, next 15:8 in dwords */
    hc->LegSup = 0;
    x = (hc->Hcc1 >> 16) * 4;
    for (steps = 0; x != 0 && x + 8 <= len && steps < 64; steps++) {
        v = RD(hc, x);
        if (v == 0xFFFFFFFFUL)
            break;
        if ((v & 0xFF) == XCAP_LEGACY) {
            hc->LegSup = x;
            break;
        }
        if (((v >> 8) & 0xFF) == 0)
            break;
        x += ((v >> 8) & 0xFF) * 4;
    }
    return MSX_OK;
}

/* 7.1: what the handoff changed, put back - the SMI enables as they were
   found, then OS Owned cleared when the demo set it - so that the firmware
   may take the controller again. */
static void leg_give_back(MSX_HC *hc)
{
    unsigned long v;

    if (hc->LegSup == 0)
        return;
    if (hc->LegSmiCleared) {
        v = RD(hc, hc->LegSup + 4);
        if (v != 0xFFFFFFFFUL)
            WR(hc, hc->LegSup + 4, (v & ~(LEGCTL_SMI_ENABLES | LEGCTL_SMI_STATUS)) |
                                   (hc->LegCtlFound & LEGCTL_SMI_ENABLES));
        hc->LegSmiCleared = 0;
    }
    if (hc->LegTaken) {
        v = RD(hc, hc->LegSup);
        if (v != 0xFFFFFFFFUL)
            WR(hc, hc->LegSup, v & ~LEG_OS_OWNED);
        hc->LegTaken = 0;
    }
}

/* A failure of the acquisition: the handoff's changes undone, nothing
   else written. */
static unsigned long take_failed(MSX_HC *hc, unsigned long err, unsigned long detail)
{
    leg_give_back(hc);
    return fail(hc, err, detail);
}

unsigned long MsxTakeAndReset(MSX_HC *hc)
{
    unsigned long v, t;

    if (hc->LegSup) {
        /* 7.1.1: set the OS Owned semaphore; the firmware releases its own */
        v = RD(hc, hc->LegSup);
        hc->LegTaken = (v & LEG_OS_OWNED) == 0;
        if (v & LEG_BIOS_OWNED) {
            WR(hc, hc->LegSup, v | LEG_OS_OWNED);
            for (t = 0; (RD(hc, hc->LegSup) & LEG_BIOS_OWNED) && t < 1000; t += 10)
                hc->Ops.Sleep(hc->Ops.Context, 10);
            if (RD(hc, hc->LegSup) & LEG_BIOS_OWNED)
                return take_failed(hc, MSX_FIRMWARE_KEPT, RD(hc, hc->LegSup));
        } else {
            WR(hc, hc->LegSup, v | LEG_OS_OWNED);
        }
        /* 7.1.2: no SMI from here on; the status bits written 1 to clear */
        v = RD(hc, hc->LegSup + 4);
        hc->LegCtlFound = v;
        hc->LegSmiCleared = 1;
        WR(hc, hc->LegSup + 4, (v & ~LEGCTL_SMI_ENABLES) | LEGCTL_SMI_STATUS);
    }
    /* 4.2: no operational register is written while Controller Not Ready
       is set; then halt (Run/Stop 0, HCHalted within 16 ms: 5.4.1), and
       only a halted controller is reset */
    if (!wait_bits(hc, OP_USBSTS, STS_CNR, 0, 1000))
        return take_failed(hc, MSX_NOT_READY, RD(hc, hc->Op + OP_USBSTS));
    v = RD(hc, hc->Op + OP_USBCMD);
    if (v == 0xFFFFFFFFUL)
        return take_failed(hc, MSX_BAD_REGISTERS, v);
    if ((RD(hc, hc->Op + OP_USBSTS) & STS_HCH) == 0) {
        WR(hc, hc->Op + OP_USBCMD, v & ~(CMD_RS | CMD_INTE));
        if (!wait_bits(hc, OP_USBSTS, STS_HCH, STS_HCH, 100))
            return take_failed(hc, MSX_HALT_TIMEOUT, RD(hc, hc->Op + OP_USBSTS));
    }
    WR(hc, hc->Op + OP_USBCMD, (RD(hc, hc->Op + OP_USBCMD) & ~(CMD_RS | CMD_INTE)) | CMD_HCRST);
    hc->Ops.Sleep(hc->Ops.Context, 10);
    if (!wait_bits(hc, OP_USBCMD, CMD_HCRST, 0, 1000))
        return take_failed(hc, MSX_RESET_TIMEOUT, RD(hc, hc->Op + OP_USBCMD));
    if (!wait_bits(hc, OP_USBSTS, STS_CNR, 0, 1000))
        return take_failed(hc, MSX_NOT_READY, RD(hc, hc->Op + OP_USBSTS));
    hc->Owned = 1;                              /* halted and reset: the demo's from here */
    return MSX_OK;
}

unsigned long MsxSetup(MSX_HC *hc)
{
    unsigned long i, *erst, *dcbaa;
    volatile unsigned long *link;

    if (hc->Block == 0) {
        hc->Block = (unsigned char *)hc->Ops.Alloc(hc->Ops.Context, BLK_BYTES, &hc->BlockPhys);
        if (hc->Block == 0)
            return fail(hc, MSX_NO_MEMORY, 0);
    }
    zero(hc->Block, BLK_BYTES);
    /* 4.20: the scratchpad buffers, one page each, and their array */
    if (hc->Scratchpads && hc->SpArray == 0) {
        hc->SpArray = (unsigned long *)hc->Ops.Alloc(hc->Ops.Context, MSX_PAGE, &hc->SpArrayPhys);
        if (hc->SpArray == 0)
            return fail(hc, MSX_NO_MEMORY, 1);
    }
    while (hc->SpAllocated < hc->Scratchpads) {
        i = hc->SpAllocated;
        hc->SpPage[i] = hc->Ops.Alloc(hc->Ops.Context, MSX_PAGE, &hc->SpPhys[i]);
        if (hc->SpPage[i] == 0)
            return fail(hc, MSX_NO_MEMORY, 2 + i);
        hc->SpAllocated++;
    }
    if (hc->SpArray) {
        zero(hc->SpArray, MSX_PAGE);
        for (i = 0; i < hc->Scratchpads; i++) {
            zero(hc->SpPage[i], MSX_PAGE);
            hc->SpArray[2 * i] = hc->SpPhys[i];
            hc->SpArray[2 * i + 1] = 0;
        }
    }
    /* 6.1: DCBAA entry 0 is the scratchpad array (0 when there is none);
       entry 1, the one slot enabled, stays 0: no device is addressed */
    dcbaa = (unsigned long *)(hc->Block + BLK_DCBAA);
    dcbaa[0] = hc->Scratchpads ? hc->SpArrayPhys : 0;
    /* 4.9.3 / 6.4.4.1: the command ring, a Link TRB with Toggle Cycle at its end */
    hc->Cmd = (volatile unsigned long *)(hc->Block + BLK_CMD);
    hc->CmdPhys = hc->BlockPhys + BLK_CMD;
    link = hc->Cmd + 4 * (MSX_RING_TRBS - 1);
    link[0] = hc->CmdPhys;
    link[1] = 0;
    link[2] = 0;
    link[3] = TRB_TYPE(TRB_LINK) | TRB_TC;      /* cycle 0: not the controller's yet */
    hc->CmdIndex = 0;
    hc->CmdCycle = 1;
    /* 4.9.4 / 6.5: the event ring, one segment */
    hc->Evt = (volatile unsigned long *)(hc->Block + BLK_EVT);
    hc->EvtPhys = hc->BlockPhys + BLK_EVT;
    hc->EvtIndex = 0;
    hc->EvtCycle = 1;
    erst = (unsigned long *)(hc->Block + BLK_ERST);
    erst[0] = hc->EvtPhys;
    erst[1] = 0;
    erst[2] = MSX_RING_TRBS;
    erst[3] = 0;

    /* 4.2: the registers, the controller halted */
    WR(hc, hc->Op + OP_CONFIG, (RD(hc, hc->Op + OP_CONFIG) & ~0xFFUL) | 1);
    wr64(hc, hc->Op + OP_DCBAAP, hc->BlockPhys + BLK_DCBAA);
    /* CRCR bits 5:4 and ERSTBA bits 5:0 are RsvdP (5.4.5, 5.5.2.3.2) */
    wr64(hc, hc->Op + OP_CRCR, (RD(hc, hc->Op + OP_CRCR) & 0x30UL) | hc->CmdPhys | CRCR_RCS);
    WR(hc, hc->Rt + IR0_IMAN, (RD(hc, hc->Rt + IR0_IMAN) & ~(IMAN_IE | IMAN_IP)) | IMAN_IP);  /* IE clear, IP cleared */
    WR(hc, hc->Rt + IR0_ERSTSZ, (RD(hc, hc->Rt + IR0_ERSTSZ) & ~0xFFFFUL) | 1);
    wr64(hc, hc->Rt + IR0_ERDP, hc->EvtPhys);
    wr64(hc, hc->Rt + IR0_ERSTBA, (RD(hc, hc->Rt + IR0_ERSTBA) & 0x3FUL) | (hc->BlockPhys + BLK_ERST));
    hc->Interrupts = hc->NotOurs = hc->Commands = hc->PortChanges = hc->Others = 0;
    hc->LastCause = MSIMON_CAUSE_NONE;
    hc->LastPort = 0;
    hc->HostErrors = 0;
    hc->Fired = 0;
    return MSX_OK;
}

unsigned long MsxRun(MSX_HC *hc)
{
    unsigned long n, v;

    /* run with interrupter 0 and INTE still masked, so that nothing but
       this code writes PORTSC meanwhile (the ISR touches PORTSC only for
       an event it consumes) */
    hc->Error = MSX_OK;
    WR(hc, hc->Op + OP_USBCMD, (RD(hc, hc->Op + OP_USBCMD) & ~(CMD_HCRST | CMD_INTE)) | CMD_RS);
    if (!wait_bits(hc, OP_USBSTS, STS_HCH, 0, 100))
        return fail(hc, MSX_RUN_TIMEOUT, RD(hc, hc->Op + OP_USBSTS));
    hc->Running = 1;
    /* 4.19.1.1: ports with power control may be off after the reset */
    if (hc->Hcc1 & HCC1_PPC)
        for (n = 1; n <= hc->MaxPorts; n++) {
            v = RD(hc, hc->Op + OP_PORTSC(n));
            if ((v & PORTSC_PP) == 0)
                WR(hc, hc->Op + OP_PORTSC(n), (v & PORTSC_KEEP) | PORTSC_PP);
        }
    return MSX_OK;
}

void MsxUnmask(MSX_HC *hc)
{
    /* IP is written 0: an event that came while masked (a port seen at the
       reset) still interrupts once unmasked, and its handler then clears
       Event Handler Busy; writing IP 1 here would lose it for good */
    WR(hc, hc->Rt + IR0_IMAN, (RD(hc, hc->Rt + IR0_IMAN) & ~IMAN_IP) | IMAN_IE);
    WR(hc, hc->Op + OP_USBCMD, (RD(hc, hc->Op + OP_USBCMD) & ~CMD_HCRST) | CMD_INTE);
}

unsigned long MsxStop(MSX_HC *hc)
{
    unsigned long v;

    hc->Running = 0;
    if (hc->Regs == 0 || !hc->Owned)
        return MSX_OK;                          /* never the demo's: nothing is written */
    v = RD(hc, hc->Op + OP_USBCMD);
    if (v == 0xFFFFFFFFUL) {
        hc->MemoryKept = hc->Block != 0;
        return fail(hc, MSX_BAD_REGISTERS, v);
    }
    WR(hc, hc->Op + OP_USBCMD, v & ~(CMD_RS | CMD_INTE | CMD_HCRST));
    WR(hc, hc->Rt + IR0_IMAN, (RD(hc, hc->Rt + IR0_IMAN) & ~(IMAN_IE | IMAN_IP)) | IMAN_IP);  /* IE clear */
    if (!wait_bits(hc, OP_USBSTS, STS_HCH, STS_HCH, 100)) {
        hc->MemoryKept = hc->Block != 0 || hc->SpArray != 0;    /* not halted: no reset; it may still use the memory */
        return fail(hc, MSX_HALT_TIMEOUT, RD(hc, hc->Op + OP_USBSTS));
    }
    WR(hc, hc->Op + OP_USBCMD, (RD(hc, hc->Op + OP_USBCMD) & ~(CMD_RS | CMD_INTE)) | CMD_HCRST);
    hc->Ops.Sleep(hc->Ops.Context, 10);
    if (!wait_bits(hc, OP_USBCMD, CMD_HCRST, 0, 1000)) {
        hc->Owned = 0;                          /* a reset that does not end: left alone */
        hc->MemoryKept = hc->Block != 0 || hc->SpArray != 0;
        return fail(hc, MSX_RESET_TIMEOUT, RD(hc, hc->Op + OP_USBCMD));
    }
    if (!wait_bits(hc, OP_USBSTS, STS_CNR, 0, 1000)) {
        /* not ready after the reset: no register is written again */
        hc->Owned = 0;
        hc->MemoryKept = hc->Block != 0 || hc->SpArray != 0;
        return fail(hc, MSX_NOT_READY, RD(hc, hc->Op + OP_USBSTS));
    }
    return MSX_OK;
}

void MsxAbandon(MSX_HC *hc)
{
    hc->Running = 0;
    hc->Owned = 0;
    hc->MemoryKept = hc->Block != 0 || hc->SpArray != 0;
}

void MsxRelease(MSX_HC *hc)
{
    if (hc->Regs)
        leg_give_back(hc);
    hc->Owned = 0;
}

void MsxFree(MSX_HC *hc)
{
    unsigned long i;

    if (hc->MemoryKept)
        return;
    for (i = 0; i < hc->SpAllocated; i++)
        hc->Ops.Free(hc->Ops.Context, hc->SpPage[i], hc->SpPhys[i], MSX_PAGE);
    hc->SpAllocated = 0;
    if (hc->SpArray)
        hc->Ops.Free(hc->Ops.Context, hc->SpArray, hc->SpArrayPhys, MSX_PAGE);
    hc->SpArray = 0;
    if (hc->Block)
        hc->Ops.Free(hc->Ops.Context, hc->Block, hc->BlockPhys, BLK_BYTES);
    hc->Block = 0;
    hc->Cmd = hc->Evt = 0;
}

int MsxIsr(MSX_HC *hc)
{
    unsigned long sts, iman, n, d0, d3, type, port, v;
    volatile unsigned long *trb;
    int pending;

    if (hc->Evt == 0)
        return 0;
    sts = RD(hc, hc->Op + OP_USBSTS);
    if (sts == 0xFFFFFFFFUL)
        return 0;
    iman = RD(hc, hc->Rt + IR0_IMAN);
    trb = hc->Evt + 4 * hc->EvtIndex;
    pending = (trb[3] & TRB_CYCLE) == hc->EvtCycle;
    /* 4.17.2: with MSI the controller may clear IP itself once the message
       is written, so the event ring decides as much as IP and EINT do */
    if (!(sts & STS_EINT) && !(iman & IMAN_IP) && !pending) {
        hc->NotOurs++;
        return 0;
    }
    if (sts & STS_EINT)
        WR(hc, hc->Op + OP_USBSTS, STS_EINT);   /* RW1C: only EINT written 1 */
    if (iman & IMAN_IP)
        WR(hc, hc->Rt + IR0_IMAN, iman);        /* IP written 1 clears it; IE and the rest kept */
    if (sts & (STS_HSE | STS_HCE)) {
        /* 4.10.2.6, 4.24.1: the controller has stopped; no more commands */
        hc->HostErrors++;
        hc->Running = 0;
        hc->Error = MSX_HOST_ERROR;
        hc->Detail = sts;
    }
    for (n = 0; n < MSX_RING_TRBS; n++) {
        trb = hc->Evt + 4 * hc->EvtIndex;
        d3 = trb[3];
        if ((d3 & TRB_CYCLE) != hc->EvtCycle)
            break;
        d0 = trb[0];
        type = TRB_GET_TYPE(d3);
        if (type == TRB_CMD_DONE) {
            hc->Commands++;
            hc->LastCause = MSIMON_CAUSE_COMMAND;
        } else if (type == TRB_PORT_CHANGE) {
            hc->PortChanges++;
            hc->LastCause = MSIMON_CAUSE_PORT;
            port = d0 >> 24;
            hc->LastPort = port;
            if (port >= 1 && port <= hc->MaxPorts) {
                /* 4.19.2: clear the change bits, or no further event comes */
                v = RD(hc, hc->Op + OP_PORTSC(port));
                if (v != 0xFFFFFFFFUL)
                    WR(hc, hc->Op + OP_PORTSC(port), (v & PORTSC_KEEP) | (v & PORTSC_CHANGES));
            }
        } else {
            hc->Others++;
            hc->LastCause = MSIMON_CAUSE_OTHER;
        }
        if (++hc->EvtIndex == MSX_RING_TRBS) {
            hc->EvtIndex = 0;
            hc->EvtCycle ^= 1;
        }
    }
    /* 4.9.4 / 5.5.2.3.3: the new dequeue pointer, Event Handler Busy cleared */
    wr64(hc, hc->Rt + IR0_ERDP, (hc->EvtPhys + 16 * hc->EvtIndex) | ERDP_EHB);
    hc->Interrupts++;
    return 1;
}

unsigned long MsxCheck(MSX_HC *hc)
{
    unsigned long sts;

    if (!hc->Running)
        return hc->Error;
    sts = RD(hc, hc->Op + OP_USBSTS);
    if (sts == 0xFFFFFFFFUL || (sts & (STS_HCH | STS_HSE | STS_HCE))) {
        hc->Running = 0;
        return fail(hc, sts == 0xFFFFFFFFUL ? MSX_BAD_REGISTERS : MSX_HOST_ERROR, sts);
    }
    return MSX_OK;
}

int MsxEventWaiting(MSX_HC *hc)
{
    volatile unsigned long *trb;

    if (!hc->Running || hc->Evt == 0)
        return 0;
    trb = hc->Evt + 4 * hc->EvtIndex;
    return (trb[3] & TRB_CYCLE) == hc->EvtCycle;
}

unsigned long MsxNoOp(MSX_HC *hc)
{
    volatile unsigned long *trb;

    if (!hc->Running || hc->Cmd == 0)
        return MSIMON_FIRE_NOT_RUNNING;
    if (hc->Fired - hc->Commands >= MSX_MAX_OUTSTANDING)
        return MSIMON_FIRE_BUSY;
    /* 6.4.3.1: a No Op Command TRB; the cycle bit written last (4.9.2) */
    trb = hc->Cmd + 4 * hc->CmdIndex;
    trb[0] = 0;
    trb[1] = 0;
    trb[2] = 0;
    trb[3] = TRB_TYPE(TRB_NOOP_CMD) | hc->CmdCycle;
    if (++hc->CmdIndex == MSX_RING_TRBS - 1) {
        /* 4.11.5.1: hand the Link TRB over with the current cycle, then toggle */
        trb = hc->Cmd + 4 * hc->CmdIndex;
        trb[3] = TRB_TYPE(TRB_LINK) | TRB_TC | hc->CmdCycle;
        hc->CmdIndex = 0;
        hc->CmdCycle ^= 1;
    }
    hc->Fired++;
    WR(hc, hc->Db, 0);                          /* 5.6: doorbell 0, target 0: the command ring */
    return MSIMON_FIRE_SENT;
}
