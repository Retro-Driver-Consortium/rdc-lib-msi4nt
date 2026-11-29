/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msxtest.c - host test of the monitor demo's xHCI code (../common/msxhci.c)
 * against a model of a controller in host memory: registers that answer
 * as the xHCI specification says for what the code touches, a command ring
 * the model walks at a doorbell, and an event ring it fills. Built with
 * MSX_HOST_TEST by build.cmd and run; exit code 0 when every check passes.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../common/msimon.h"
#include "../common/msxhci.h"

#define CAPLEN   0x40
#define OPB      CAPLEN
#define RTB      0x2000
#define DBB      0x3000
#define LEGB     0x1000                 /* the legacy capability, xECP 400h dwords */
#define NPORTS   4
#define REGS     0x4000

static unsigned long R[REGS / 4];
static int fails, checks;

/* the model's knobs and its view */
static int bios_owned, bios_releases, halt_stuck, reset_stuck, cnr_stuck;
static unsigned long scratch_count;
static int reset_left;                  /* sleeps until a reset completes */
static int wrote_erstba_after_erdp, erdp_written, portsc_ped_written;
static unsigned long last_portsc_write;
static unsigned long cmd_deq, cmd_ccs, evt_enq, evt_pcs, evt_count;
static int ehb, writes_in_reset, interrupts_raised, irq_held;
static unsigned long evt_deq_phys;     /* ERDP as the software last wrote it */

#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static unsigned long *P(unsigned long phys) { return (unsigned long *)phys; }

static void model_init(void)
{
    memset(R, 0, sizeof(R));
    R[0] = CAPLEN | (0x0110UL << 16);
    R[1] = 8 | (1UL << 8) | ((unsigned long)NPORTS << 24);          /* HCSPARAMS1 */
    R[2] = ((scratch_count & 0x1F) << 27) | (((scratch_count >> 5) & 0x1F) << 21);
    R[4] = 0x00000008UL | ((unsigned long)(LEGB / 4) << 16);         /* PPC, xECP */
    R[5] = DBB;
    R[6] = RTB;
    R[(OPB + 0x04) / 4] = 0x00000001UL;                              /* halted */
    R[(OPB + 0x08) / 4] = 1;                                         /* 4 KB pages */
    R[LEGB / 4] = 1 | (bios_owned ? 0x00010000UL : 0);               /* ID 1, next 0 */
    R[LEGB / 4 + 1] = 0x0000E011UL | 0xE0000000UL;
    R[(RTB + 0x24) / 4] = 4000;
    reset_left = 0;
    ehb = 0; writes_in_reset = 0; interrupts_raised = 0; irq_held = 0;
    wrote_erstba_after_erdp = erdp_written = portsc_ped_written = 0;
    evt_count = 0;
}

/* 4.17: IP set; a message only while IE and INTE allow it, else held
   until they do */
static void assert_ip(void)
{
    R[(RTB + 0x20) / 4] |= 1;
    if ((R[(RTB + 0x20) / 4] & 2) && (R[OPB / 4] & 4))
        interrupts_raised++;
    else
        irq_held = 1;
}

static void gates_changed(void)
{
    if (irq_held && (R[(RTB + 0x20) / 4] & 1) && (R[(RTB + 0x20) / 4] & 2) && (R[OPB / 4] & 4)) {
        irq_held = 0;
        interrupts_raised++;
    }
}

static void post_event(MSX_HC *hc, unsigned long d0, unsigned long type)
{
    unsigned long seg = R[(RTB + 0x30) / 4] & ~0x3FUL, *ent = P(seg), base = ent[0], n = ent[2];
    unsigned long *trb = P(base + 16 * evt_enq), next = (evt_enq + 1) % n;
    (void)hc;
    if (base + 16 * next == evt_deq_phys) {
        printf("model: event ring full\n");
        fails++;
        return;
    }
    trb[0] = d0; trb[1] = 0; trb[2] = 1UL << 24;
    trb[3] = (type << 10) | evt_pcs;
    if (++evt_enq == n) { evt_enq = 0; evt_pcs ^= 1; }
    evt_count++;
    if (!ehb) {                         /* 4.17.2: a new interrupt only when not busy */
        ehb = 1;
        R[(OPB + 4) / 4] |= 0x8;        /* EINT */
        assert_ip();
    }
}

static void doorbell(MSX_HC *hc)
{
    unsigned long *trb;
    int guard = 0;
    for (;;) {
        trb = P(cmd_deq);
        if ((trb[3] & 1) != cmd_ccs || guard++ > 1000)
            break;
        if (((trb[3] >> 10) & 0x3F) == 6) {     /* Link: follow, toggle when TC */
            if (trb[3] & 2) cmd_ccs ^= 1;
            cmd_deq = trb[0];
            continue;
        }
        if (((trb[3] >> 10) & 0x3F) == 23)
            post_event(hc, cmd_deq, 33);
        cmd_deq += 16;
    }
}

static unsigned long evt_enq_phys(void)
{
    unsigned long *ent = P(R[(RTB + 0x30) / 4] & ~0x3FUL);
    return ent[0] + 16 * evt_enq;
}

unsigned long MsxTestRead(MSX_HC *hc, unsigned long off)
{
    (void)hc;
    if (off >= REGS) return 0xFFFFFFFFUL;
    return R[off / 4];
}

void MsxTestWrite(MSX_HC *hc, unsigned long off, unsigned long v)
{
    unsigned long *r = &R[off / 4];
    if (off >= REGS) return;
    if ((reset_left > 0 || (R[(OPB + 4) / 4] & 0x800)) && off >= OPB && off != OPB + 4)
        writes_in_reset++;                              /* 4.2: nothing while HCRST or CNR */
    if (off == OPB) {                                   /* USBCMD */
        if (v & 2) {                                    /* HCRST */
            *r = 2;
            R[(OPB + 4) / 4] = 0x801;                   /* HCH, CNR */
            reset_left = reset_stuck ? 1000000 : 2;
            return;
        }
        *r = v;
        if ((v & 1) && !halt_stuck) R[(OPB + 4) / 4] &= ~1UL;
        if (!(v & 1) && !halt_stuck) R[(OPB + 4) / 4] |= 1;
        gates_changed();
        return;
    }
    if (off == OPB + 4) { *r &= ~(v & 0x0000041CUL); return; }      /* USBSTS RW1C */
    if (off == OPB + 0x18) { *r = v; cmd_deq = v & ~0x3FUL; cmd_ccs = v & 1; return; }
    if (off >= OPB + 0x400 && off < OPB + 0x400 + 0x10 * NPORTS && (off & 0xF) == 0) {
        last_portsc_write = v;
        if (v & 2) portsc_ped_written = 1;
        /* RW1C change bits; PP, PIC and the wake enables take the value written */
        *r = (*r & ~(v & 0x00FE0000UL) & ~0x0E00C200UL) | (v & 0x0E00C200UL);
        return;
    }
    if (off == RTB + 0x20) { *r = (*r & ~(v & 1) & ~2UL) | (v & 2); gates_changed(); return; }  /* IP RW1C, IE RW */
    if (off == RTB + 0x38) {
        *r = (v & ~8UL); erdp_written = 1;
        evt_deq_phys = v & ~0xFUL;
        if (v & 8) {                                    /* EHB written 1: cleared */
            ehb = 0;
            if (evt_deq_phys != evt_enq_phys()) {       /* events left: interrupt again */
                ehb = 1;
                assert_ip();
            }
        }
        return;
    }
    if (off == RTB + 0x30) {
        if (erdp_written) wrote_erstba_after_erdp = 1;
        *r = v; evt_enq = 0; evt_pcs = 1;
        evt_deq_phys = R[(RTB + 0x38) / 4] & ~0xFUL; return;
    }
    if (off == DBB) { doorbell(hc); return; }
    if (off == LEGB) {
        *r = (*r & 0x00010000UL) | (v & ~0x00010000UL);
        if ((v & 0x01000000UL) && bios_releases) *r &= ~0x00010000UL;
        return;
    }
    if (off == LEGB + 4) { *r = (v & ~0xE0000000UL) & ~(*r & v & 0xE0000000UL); return; }
    *r = v;
}

static void *t_alloc(void *ctx, unsigned long bytes, unsigned long *phys)
{
    unsigned char *p = (unsigned char *)malloc(bytes + 4096);
    unsigned long a;
    (void)ctx;
    if (p == 0) return 0;
    a = ((unsigned long)p + 4095) & ~4095UL;
    memset((void *)a, 0xAA, bytes);     /* the code must zero it */
    *phys = a;
    return (void *)a;
}

static void t_free(void *ctx, void *va, unsigned long phys, unsigned long bytes)
{
    (void)ctx; (void)va; (void)phys; (void)bytes;   /* leaked: a test */
}

static void t_sleep(void *ctx, unsigned long ms)
{
    (void)ctx; (void)ms;
    if (reset_left > 0 && --reset_left == 0) {
        R[OPB / 4] &= ~2UL;
        if (!cnr_stuck) R[(OPB + 4) / 4] &= ~0x800UL;
    } else if (reset_left == 0 && !cnr_stuck) {
        R[(OPB + 4) / 4] &= ~0x800UL;
    }
}

static unsigned long start(MSX_HC *hc)
{
    unsigned long st;
    memset(hc, 0, sizeof(*hc));
    hc->Ops.Alloc = t_alloc;
    hc->Ops.Free = t_free;
    hc->Ops.Sleep = t_sleep;
    model_init();
    st = MsxProbe(hc, (volatile unsigned char *)R, REGS);
    if (st == MSX_OK) st = MsxTakeAndReset(hc);
    if (st == MSX_OK) st = MsxSetup(hc);
    return st;
}

static void defaults(void)
{
    bios_owned = 0; bios_releases = 1; halt_stuck = 0; reset_stuck = 0; cnr_stuck = 0; scratch_count = 0;
}

int main(void)
{
    static MSX_HC hc;
    unsigned long i, *sp;
    int k;

    /* 1. the ordinary start */
    defaults();
    CHECK(start(&hc) == MSX_OK);
    CHECK(hc.MaxPorts == NPORTS && hc.HciVersion == 0x110 && hc.LegSup == LEGB);
    CHECK((R[(OPB + 0x38) / 4] & 0xFF) == 1);                     /* MaxSlotsEn */
    CHECK(R[(OPB + 0x30) / 4] == hc.BlockPhys && R[(OPB + 0x34) / 4] == 0);
    CHECK((R[(OPB + 0x18) / 4] & 1) == 1 && (R[(OPB + 0x18) / 4] & ~0x3FUL) == hc.CmdPhys);
    CHECK(wrote_erstba_after_erdp);
    CHECK((R[(RTB + 0x20) / 4] & 2) == 0);                         /* IE clear before the run */
    CHECK(R[(OPB + 4) / 4] & 1);                                   /* still halted */
    CHECK(R[LEGB / 4] & 0x01000000UL);                             /* OS Owned */
    CHECK((R[LEGB / 4 + 1] & 0xE011UL) == 0);                      /* no SMI enables */
    CHECK(P(hc.BlockPhys)[0] == 0);                                /* no scratchpads: DCBAA[0] 0 */
    CHECK(MsxNoOp(&hc) == MSIMON_FIRE_NOT_RUNNING);
    CHECK(MsxRun(&hc) == MSX_OK);
    CHECK((R[(RTB + 0x20) / 4] & 2) == 0 && (R[OPB / 4] & 5) == 1 && !(R[(OPB + 4) / 4] & 1));
    MsxUnmask(&hc);
    CHECK((R[(RTB + 0x20) / 4] & 2) && (R[OPB / 4] & 5) == 5);
    CHECK(writes_in_reset == 0);

    /* 2. nothing pending: not ours */
    CHECK(MsxIsr(&hc) == 0 && hc.NotOurs == 1);
    CHECK(MsxEventWaiting(&hc) == 0);

    /* 3. 300 No Ops across the Link TRB, one interrupt each */
    for (i = 0; i < 300; i++) {
        CHECK(MsxNoOp(&hc) == MSIMON_FIRE_SENT);
        CHECK(MsxIsr(&hc) == 1);
    }
    CHECK(hc.Commands == 300 && hc.Fired == 300 && hc.LastCause == MSIMON_CAUSE_COMMAND);
    CHECK((R[(RTB + 0x38) / 4] & ~0xFUL) == hc.EvtPhys + 16 * hc.EvtIndex);
    CHECK(!(R[(OPB + 4) / 4] & 8) && !(R[(RTB + 0x20) / 4] & 1));  /* EINT and IP cleared */

    /* 4. several events in one call, and the event ring's wrap */
    for (k = 0; k < 3; k++) {
        for (i = 0; i < 100; i++)
            CHECK(MsxNoOp(&hc) == MSIMON_FIRE_SENT);
        CHECK(MsxIsr(&hc) == 1);
    }
    CHECK(hc.Commands == 600 && hc.Interrupts == 303);
    CHECK(evt_count == 600);
    CHECK(ehb == 0 && interrupts_raised == 303);        /* one per ISR call: EHB coalesced the rest */

    /* 5. a port change: change bits cleared, PED never written 1 */
    R[(OPB + 0x400 + 0x10) / 4] = 0x00020203UL;                    /* CCS, PED, PP, CSC on port 2 */
    post_event(&hc, 2UL << 24, 34);
    CHECK(MsxIsr(&hc) == 1);
    CHECK(hc.PortChanges == 1 && hc.LastCause == MSIMON_CAUSE_PORT && hc.LastPort == 2);
    CHECK(!portsc_ped_written && (last_portsc_write & 0x00020000UL) && (last_portsc_write & 0x200));
    CHECK((R[(OPB + 0x400 + 0x10) / 4] & 0x00020000UL) == 0);
    post_event(&hc, 9UL << 24, 34);                                /* no such port: nothing written */
    last_portsc_write = 0;
    CHECK(MsxIsr(&hc) == 1 && last_portsc_write == 0);
    post_event(&hc, 0, 37);                                        /* another event type */
    CHECK(MsxIsr(&hc) == 1 && hc.Others == 1 && hc.LastCause == MSIMON_CAUSE_OTHER);

    /* 6. busy: no ISR, so nothing completes */
    for (i = 0; i < MSX_MAX_OUTSTANDING; i++)
        CHECK(MsxNoOp(&hc) == MSIMON_FIRE_SENT);
    CHECK(MsxNoOp(&hc) == MSIMON_FIRE_BUSY);
    CHECK(MsxEventWaiting(&hc) == 1);                              /* completed, not yet taken */
    CHECK(MsxIsr(&hc) == 1 && MsxEventWaiting(&hc) == 0 && MsxNoOp(&hc) == MSIMON_FIRE_SENT);
    CHECK(MsxEventWaiting(&hc) == 1 && MsxIsr(&hc) == 1 && MsxEventWaiting(&hc) == 0);

    /* 6b. a host system error stops Fire */
    R[(OPB + 4) / 4] |= 0x4;
    CHECK(MsxCheck(&hc) == MSX_HOST_ERROR && !hc.Running && MsxNoOp(&hc) == MSIMON_FIRE_NOT_RUNNING);
    R[(OPB + 4) / 4] &= ~0x4UL;

    /* 7. stop: halted, masked, reset */
    CHECK(MsxStop(&hc) == MSX_OK && !hc.Running && !hc.MemoryKept);
    CHECK(MsxEventWaiting(&hc) == 0);                              /* not running: never */
    CHECK((R[OPB / 4] & 7) == 0 && (R[(OPB + 4) / 4] & 1) && (R[(RTB + 0x20) / 4] & 2) == 0);
    CHECK(MsxNoOp(&hc) == MSIMON_FIRE_NOT_RUNNING);
    CHECK(writes_in_reset == 0);

    /* 8. the firmware keeps it / releases it; a controller never owned is
       not written by a stop; the release puts the SMI enables back */
    defaults(); bios_owned = 1; bios_releases = 0;
    CHECK(start(&hc) == MSX_FIRMWARE_KEPT && !hc.Owned);
    CHECK((R[LEGB / 4] & 0x01000000UL) == 0);                     /* the request taken back */
    defaults(); cnr_stuck = 1; model_init(); R[(OPB + 4) / 4] |= 0x800;
    memset(&hc, 0, sizeof(hc)); hc.Ops.Alloc = t_alloc; hc.Ops.Free = t_free; hc.Ops.Sleep = t_sleep;
    CHECK(MsxProbe(&hc, (volatile unsigned char *)R, REGS) == MSX_OK && MsxTakeAndReset(&hc) == MSX_NOT_READY);
    CHECK((R[LEGB / 4] & 0x01000000UL) == 0 && (R[LEGB / 4 + 1] & 0xE011UL) == 0xE011UL);  /* undone */
    cnr_stuck = 0;
    defaults(); bios_owned = 1; bios_releases = 0;
    CHECK(start(&hc) == MSX_FIRMWARE_KEPT && !hc.Owned);
    R[OPB / 4] = 0x5;
    CHECK(MsxStop(&hc) == MSX_OK && R[OPB / 4] == 0x5);
    defaults(); bios_owned = 1; bios_releases = 1;
    CHECK(start(&hc) == MSX_OK && hc.Owned && hc.LegTaken);
    CHECK(MsxStop(&hc) == MSX_OK);
    MsxRelease(&hc);
    CHECK((R[LEGB / 4] & 0x01000000UL) == 0 && (R[LEGB / 4 + 1] & 0xE011UL) == 0xE011UL && !hc.Owned);

    /* 9. halt, reset and ready time-outs */
    defaults();
    model_init();
    memset(&hc, 0, sizeof(hc));
    hc.Ops.Alloc = t_alloc; hc.Ops.Free = t_free; hc.Ops.Sleep = t_sleep;
    CHECK(MsxProbe(&hc, (volatile unsigned char *)R, REGS) == MSX_OK);
    R[OPB / 4] = 1; R[(OPB + 4) / 4] = 0; halt_stuck = 1;
    CHECK(MsxTakeAndReset(&hc) == MSX_HALT_TIMEOUT);
    defaults(); reset_stuck = 1;
    CHECK(start(&hc) == MSX_RESET_TIMEOUT);
    defaults(); cnr_stuck = 1;
    CHECK(start(&hc) == MSX_NOT_READY);
    defaults();
    CHECK(start(&hc) == MSX_OK && MsxRun(&hc) == MSX_OK);
    halt_stuck = 1;
    CHECK(MsxStop(&hc) == MSX_HALT_TIMEOUT && hc.MemoryKept);
    MsxFree(&hc);
    CHECK(hc.Block != 0);                                          /* kept */
    /* a stop whose reset leaves CNR set: never written again */
    defaults();
    CHECK(start(&hc) == MSX_OK && MsxRun(&hc) == MSX_OK);
    cnr_stuck = 1;
    CHECK(MsxStop(&hc) == MSX_NOT_READY && !hc.Owned && hc.MemoryKept);
    k = writes_in_reset;
    CHECK(MsxStop(&hc) == MSX_OK && writes_in_reset == k);
    cnr_stuck = 0;
    /* an event while masked is held until the unmask */
    defaults();
    CHECK(start(&hc) == MSX_OK && MsxRun(&hc) == MSX_OK);
    post_event(&hc, 1UL << 24, 34);
    CHECK(interrupts_raised == 0 && irq_held);
    MsxUnmask(&hc);
    CHECK(interrupts_raised == 1 && MsxIsr(&hc) == 1);
    CHECK(writes_in_reset == 0);

    /* 10. scratchpads */
    defaults(); scratch_count = 3;
    CHECK(start(&hc) == MSX_OK && hc.Scratchpads == 3 && hc.SpAllocated == 3);
    sp = P(P(hc.BlockPhys)[0]);
    CHECK(P(hc.BlockPhys)[0] == hc.SpArrayPhys && P(hc.BlockPhys)[1] == 0);
    CHECK(sp[0] == hc.SpPhys[0] && sp[2] == hc.SpPhys[1] && sp[4] == hc.SpPhys[2] && sp[1] == 0 && sp[6] == 0);
    defaults(); scratch_count = 40;
    CHECK(start(&hc) == MSX_OK && hc.Scratchpads == 40);
    defaults(); scratch_count = 300;
    CHECK(start(&hc) == MSX_SCRATCHPADS && hc.Detail == 300);

    /* 11. registers that make no sense */
    defaults();
    model_init();
    memset(&hc, 0, sizeof(hc));
    R[0] = 0xFFFFFFFFUL;
    CHECK(MsxProbe(&hc, (volatile unsigned char *)R, REGS) == MSX_BAD_REGISTERS);
    model_init();
    CHECK(MsxProbe(&hc, (volatile unsigned char *)R, 0x800) == MSX_BAD_REGISTERS);
    model_init();
    R[(OPB + 0x08) / 4] = 2;
    CHECK(MsxProbe(&hc, (volatile unsigned char *)R, REGS) == MSX_PAGESIZE);

    printf("msxtest: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
