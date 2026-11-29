/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msgbe.h - the samples' device back-ends (design record 02, section 1.1):
 * what makes a test device interrupt on demand, behind one interface, so
 * that no sample is tied to one piece of hardware. Included by the sample
 * driver after ntddk.h. Every routine here reads or writes the device's
 * registers: the driver decides when that is allowed (design record 02,
 * section 5.1).
 *
 * edu: QEMU's test device (1234:11E8), from its specification,
 * docs/specs/edu.rst in the QEMU tree
 * (https://www.qemu.org/docs/master/specs/edu.html): BAR0 MMIO, 20h
 * status (bit 0: a factorial is being computed, read only; bit 7: raise
 * an interrupt when it is done), 24h interrupt status, 60h interrupt
 * raise (the value written is ORed into the status), 64h interrupt
 * acknowledge (the bits written are cleared), 98h DMA command (bit 0: a
 * transfer runs; bit 2: raise an interrupt when it is done). It has no
 * interrupt enable: its mask is the back-end not raising.
 *
 * e1000e: the Intel 82574L (8086:10D3), from its datasheet (Intel 82574
 * GbE Controller Family Datasheet, sections 7.4, 10.2.4, 10.2.5 and
 * 10.2.6): STATUS 00008h, ICR 000C0h, ICS 000C8h, IMS 000D0h, IMC
 * 000D8h, EIAC 000DCh, IAM 000E0h, RCTL 00100h and TCTL 00400h (bit 1 of
 * each: the receiver, the transmitter enabled). MSI only: a read of ICR
 * takes and clears the pending causes. The cause used is bit 0 (TXDW),
 * which nothing raises while the transmitter is off.
 *
 * One trigger is not always one message there. The device spaces its
 * interrupts (ITR, 000C4h), and QEMU's model of it, whose interval the
 * guest cannot bring to zero, sends a message at the interval's end
 * whenever an enabled cause is still pending, also when it sent one for
 * that cause when the cause was set: a routine that reads ICR only after
 * the interval has passed is entered a second time and finds no cause
 * (design record 02, section 5.2). MsgBeRepeats says which back-end's
 * device may do that, the emulated one and a real one alike; edu sends one
 * message for each write to its raise register.
 */

#ifndef MSGBE_H
#define MSGBE_H

#define MSGBE_EDU_ID      0x11E81234UL
#define MSGBE_E1000E_ID   0x10D38086UL

#define MSGBE_EDU_FACT    0x20
#define MSGBE_EDU_STATUS  0x24
#define MSGBE_EDU_RAISE   0x60
#define MSGBE_EDU_ACK     0x64
#define MSGBE_EDU_DMA     0x98

#define MSGBE_E1K_STATUS  0x08
#define MSGBE_E1K_ICR     0xC0
#define MSGBE_E1K_ICS     0xC8
#define MSGBE_E1K_IMS     0xD0
#define MSGBE_E1K_IMC     0xD8
#define MSGBE_E1K_EIAC    0xDC
#define MSGBE_E1K_IAM     0xE0
#define MSGBE_E1K_RCTL    0x100
#define MSGBE_E1K_TCTL    0x400
#define MSGBE_E1K_CAUSE   0x1UL
#define MSGBE_E1K_ENABLE  0x2UL

typedef struct _MSGBE {
    ULONG Kind;                         /* MSGSMPL_BACKEND_* */
    PUCHAR Reg;                         /* BAR0, mapped */
    volatile BOOLEAN Masked;
#if defined(MSGSMPL_TRACE)
    volatile ULONG Last;                /* what the last acknowledge read, for the driver's trace */
#endif
} MSGBE;

static ULONG MsgBeRead(MSGBE *b, ULONG off)
{
    return READ_REGISTER_ULONG((PULONG)(b->Reg + off));
}

static VOID MsgBeWrite(MSGBE *b, ULONG off, ULONG v)
{
    WRITE_REGISTER_ULONG((PULONG)(b->Reg + off), v);
}

/* probe: the back-end for a vendor and device ID, or NONE. */
static ULONG MsgBeProbe(ULONG Id)
{
    if (Id == MSGBE_EDU_ID)
        return MSGSMPL_BACKEND_EDU;
    if (Id == MSGBE_E1000E_ID)
        return MSGSMPL_BACKEND_E1000E;
    return MSGSMPL_BACKEND_NONE;
}

/* repeats: TRUE when the device may send a message again for a cause that
   is still pending, so that an entry of the routine without a cause, on a
   vector that is the device's own, need not be a second entry for one
   message. The answer is for the whole back-end: QEMU's model of the 82574
   was seen to repeat (design record 02, section 5.2), and an 82574 on a
   board, which the same back-end drives, was not examined at all. So the
   driver does not excuse such entries: it reports them apart, and a run
   that has any is qualified, not passed (MsgRuleVerdict in msgrule.h). */
static BOOLEAN MsgBeRepeats(ULONG Kind)
{
    return (BOOLEAN)(Kind == MSGSMPL_BACKEND_E1000E);
}

/* The bytes of BAR0 the back-end needs mapped. */
static ULONG MsgBeSpan(ULONG Kind)
{
    return Kind == MSGSMPL_BACKEND_E1000E ? 0x800 : 0x100;
}

/* ack: whatever is pending is taken; TRUE when the test's cause was. */
static BOOLEAN MsgBeAck(MSGBE *b)
{
    ULONG v;

    if (b->Kind == MSGSMPL_BACKEND_EDU) {
        v = MsgBeRead(b, MSGBE_EDU_STATUS);
#if defined(MSGSMPL_TRACE)
        b->Last = v;
#endif
        if (v != 0)
            MsgBeWrite(b, MSGBE_EDU_ACK, v);
        return (BOOLEAN)(v != 0);
    }
    v = MsgBeRead(b, MSGBE_E1K_ICR);
#if defined(MSGSMPL_TRACE)
    b->Last = v;
#endif
    if (v & MSGBE_E1K_CAUSE)
        MsgBeWrite(b, MSGBE_E1K_ICR, MSGBE_E1K_CAUSE);
    return (BOOLEAN)((v & MSGBE_E1K_CAUSE) != 0);
}

/* mask: the device quiet, and nothing left pending. */
static VOID MsgBeMask(MSGBE *b)
{
    b->Masked = TRUE;
    if (b->Kind == MSGSMPL_BACKEND_E1000E) {
        MsgBeWrite(b, MSGBE_E1K_IMC, 0xFFFFFFFFUL);
        MsgBeWrite(b, MSGBE_E1K_EIAC, 0);
        MsgBeWrite(b, MSGBE_E1K_IAM, 0);
    }
    (VOID)MsgBeAck(b);
}

/* quiet: read back after a mask, TRUE when the device shows that nothing
   of its own can interrupt: edu, no cause pending (and it raises none by
   itself); e1000e, an empty interrupt mask. A register that reads all
   ones is a device that is not there, and is not quiet. */
static BOOLEAN MsgBeQuiet(MSGBE *b)
{
    if (b->Kind == MSGSMPL_BACKEND_EDU)
        return (BOOLEAN)(MsgBeRead(b, MSGBE_EDU_STATUS) == 0);
    return (BOOLEAN)(MsgBeRead(b, MSGBE_E1K_IMS) == 0);
}

/* unmask: the test's cause may interrupt again. */
static VOID MsgBeUnmask(MSGBE *b)
{
    if (b->Kind == MSGSMPL_BACKEND_E1000E)
        MsgBeWrite(b, MSGBE_E1K_IMS, MSGBE_E1K_CAUSE);
    b->Masked = FALSE;
}

/* trigger: one interrupt, unless masked. */
static VOID MsgBeTrigger(MSGBE *b)
{
    if (b->Masked)
        return;
    if (b->Kind == MSGSMPL_BACKEND_EDU)
        MsgBeWrite(b, MSGBE_EDU_RAISE, 1);
    else
        MsgBeWrite(b, MSGBE_E1K_ICS, MSGBE_E1K_CAUSE);
}

/* rest: the device's own engines, which could raise an interrupt the test
   did not ask for, told to stop, with the causes masked; TRUE when they
   are at rest now. A previous driver, or the firmware, may have left one
   running, so the driver calls this until it answers TRUE (or gives up)
   when it takes the device over, and once more before every run.
   edu: the interrupt at the end of a factorial is turned off; a
   computation or a DMA transfer in flight cannot be stopped and is waited
   for. e1000e: the receiver and the transmitter are turned off and read
   back. */
static BOOLEAN MsgBeRest(MSGBE *b)
{
    ULONG v;

    MsgBeMask(b);
    if (b->Kind == MSGSMPL_BACKEND_EDU) {
        v = MsgBeRead(b, MSGBE_EDU_FACT);
        if (v & 0x80)
            MsgBeWrite(b, MSGBE_EDU_FACT, 0);
        if ((MsgBeRead(b, MSGBE_EDU_FACT) & 0x81) != 0 || (MsgBeRead(b, MSGBE_EDU_DMA) & 1) != 0)
            return FALSE;
        (VOID)MsgBeAck(b);                      /* what an engine raised as it finished */
        return TRUE;
    }
    v = MsgBeRead(b, MSGBE_E1K_RCTL);
    if (v & MSGBE_E1K_ENABLE)
        MsgBeWrite(b, MSGBE_E1K_RCTL, v & ~MSGBE_E1K_ENABLE);
    v = MsgBeRead(b, MSGBE_E1K_TCTL);
    if (v & MSGBE_E1K_ENABLE)
        MsgBeWrite(b, MSGBE_E1K_TCTL, v & ~MSGBE_E1K_ENABLE);
    (VOID)MsgBeRead(b, MSGBE_E1K_STATUS);       /* the writes have arrived */
    if (((MsgBeRead(b, MSGBE_E1K_RCTL) | MsgBeRead(b, MSGBE_E1K_TCTL)) & MSGBE_E1K_ENABLE) != 0)
        return FALSE;
    (VOID)MsgBeAck(b);
    return TRUE;
}

#endif /* MSGBE_H */
