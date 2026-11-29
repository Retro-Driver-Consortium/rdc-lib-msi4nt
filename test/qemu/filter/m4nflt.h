/* SPDX-License-Identifier: MPL-2.0 */
/*
 * m4nflt.h - what the test filter m4nflt.sys and its program m4nfltc.exe
 * share. TEST SCAFFOLDING for the lifecycle rows of test/qemu: in no
 * release, never installed outside a throwaway guest
 * (docs/contributing/build-and-test.md, "The test filter").
 */

#ifndef M4NFLT_H
#define M4NFLT_H

#define M4NFLT_WIN32_NAME "\\\\.\\M4NFLT"

/* One command, three numbers: the operation and its two values. */
#define IOCTL_M4NFLT_CMD CTL_CODE(FILE_DEVICE_UNKNOWN, 0x900, METHOD_BUFFERED, FILE_ANY_ACCESS)
/* The log: in, one ULONG of M4NFLT_LOG_* flags; out, text. */
#define IOCTL_M4NFLT_LOG CTL_CODE(FILE_DEVICE_UNKNOWN, 0x901, METHOD_BUFFERED, FILE_ANY_ACCESS)

typedef struct {
    ULONG Op;
    ULONG A;
    ULONG B;
} M4NFLT_CMD;

#define M4NFLT_OP_ARM    1      /* A: M4NFLT_ARM_*, B: how many times */
#define M4NFLT_OP_HOLD   2      /* A: milliseconds the next device set-power is held; B: M4NFLT_HOLD_* */
#define M4NFLT_OP_REPORT 3      /* A: M4NFLT_REPORT_* */
#define M4NFLT_OP_MOVE   4      /* A: M4NFLT_MOVE_*, B: the interrupt for M4NFLT_MOVE_IRQ */
#define M4NFLT_OP_POWER  5      /* A: 0 to 3, the device power state the filter asks for */
#define M4NFLT_OP_CUT    6      /* A: M4NFLT_CUT_*: the slot of the port above the device is switched off */
#define M4NFLT_OP_CHAIN  7      /* the filter asks for D0 and, as that request passes it on its way back
                                   up, before the function driver sees it completed, for D3 */

/* Which set-power the filter holds, and what a removal does to the hold.
   DX: the next one below D0; it goes down after its time, or as soon as
   the device's removal reaches the filter, before the removal does.
   D0_LATE: the next one to D0; it goes down after its time, but a remove
   that reaches the filter first goes down first, and the filter then
   completes the held request itself, with success, M4NFLT_LATE_MS after
   the remove: what a lower driver does that completes a request late. It
   says in its log whether the function driver was still attached above
   it at that moment: a driver that has detached has let go of the device
   object and extension its completion routine is about to be given. */
#define M4NFLT_HOLD_DX       0
#define M4NFLT_HOLD_D0_LATE  1
#define M4NFLT_LATE_MS       2000

/* How the slot is switched off: the port's Slot Control, Power Controller
   Control set to off, and the Power Indicator off (GONE: the emulator then
   completes a hot-unplug, and the device is no longer there) or left on
   (DARK: the emulator keeps the device, without power: it reads all ones
   and comes back from reset when the power returns). */
#define M4NFLT_CUT_GONE  1
#define M4NFLT_CUT_DARK  2

/* EJECT, for the i440FX machine, whose root bus has no PCI Express slot:
   the emulator's ACPI PCI hot-plug controller (QEMU's, in the PIIX4 power
   management function, I/O ports AE00h to AE13h) is told to eject the
   device's slot on the root bus, as the firmware's eject method does, and
   the emulator unplugs the device at once; Windows is not asked. */
#define M4NFLT_CUT_EJECT 3
#define M4NFLT_PCIHP_EJECT  0xAE08      /* write: a bit per slot to eject */
#define M4NFLT_PCIHP_SELECT 0xAE10      /* write: the bus the registers act on (0, the root bus) */

/* What the filter fails once it is armed: the request is completed with
   STATUS_UNSUCCESSFUL by the filter, below the function driver, which has
   seen it and passed it down. */
#define M4NFLT_ARM_QUERY_STOP    0
#define M4NFLT_ARM_QUERY_REMOVE  1
#define M4NFLT_ARM_QUERY_SYSTEM  2      /* IRP_MN_QUERY_POWER for a system state */
#define M4NFLT_ARM_QUERY_DEVICE  3      /* IRP_MN_QUERY_POWER for a device state */
#define M4NFLT_ARM_COUNT         4

/* What the filter reports at the next IRP_MN_QUERY_PNP_DEVICE_STATE, which
   it asks for with IoInvalidateDeviceState. */
#define M4NFLT_REPORT_FAILED   1        /* PNP_DEVICE_FAILED */
#define M4NFLT_REPORT_CHANGED  2        /* PNP_DEVICE_RESOURCE_REQUIREMENTS_CHANGED */
#define M4NFLT_REPORT_BOTH     3

/* What the program arms for the next resource requirements
   (IRP_MN_FILTER_RESOURCE_REQUIREMENTS), once. The filter changes nothing
   in that request and passes it down as it came: it keeps what was armed
   until the function driver above it, in its test build (m4nreq.h), asks
   for it and changes the list itself on the request's way back up. */
#define M4NFLT_MOVE_OFF  0
#define M4NFLT_MOVE_MEM  1      /* the memory range: anywhere below where it is now */
#define M4NFLT_MOVE_IRQ  2      /* the interrupt: the one given, and no other */
#define M4NFLT_IRQ_OTHER 0xFFFFFFFFUL   /* for M4NFLT_MOVE_IRQ: another one that the list names */

#define M4NFLT_HOLD_MAX_MS 60000 /* the longest hold the filter accepts */

#define M4NFLT_LOG_KEEP  1      /* do not empty the log after reading it */

#define M4NFLT_LOG_SIZE  16384

/* Between a function driver's test build (m4nreq.h) and the filter: an
   IRP_MJ_INTERNAL_DEVICE_CONTROL to the filter's control device, which
   only kernel code can send. METHOD_NEITHER: the stack location's
   Type3InputBuffer points to an M4NFLT_ASK of the caller's, read and
   written in place. */
#define M4NFLT_NT_NAME L"\\Device\\M4nFlt"
#define IOCTL_M4NFLT_ASK CTL_CODE(FILE_DEVICE_UNKNOWN, 0x910, METHOD_NEITHER, FILE_ANY_ACCESS)

typedef struct {
    ULONG Op;                   /* in: M4NFLT_ASK_* */
    /* M4NFLT_ASK_TAKE, out: what was armed, which is armed no longer after
       this, and the raw resources of the device's last start as the
       filter saw them */
    ULONG Mode;                 /* M4NFLT_MOVE_* */
    ULONG Irq;                  /* for M4NFLT_MOVE_IRQ: the interrupt asked for, or M4NFLT_IRQ_OTHER */
    ULONG HaveMem, HaveIrq;
    ULONG MemLow, MemHigh, MemLength;
    ULONG PresentIrq;
    /* M4NFLT_ASK_NOTE, in: one line for the filter's log, which names the
       driver that had it written */
    ULONG Note;                 /* M4NFLT_NOTE_* */
    ULONG A, B, C;
    char Who[16];               /* the function driver's name */
} M4NFLT_ASK;

#define M4NFLT_ASK_TAKE  1
#define M4NFLT_ASK_NOTE  2

#define M4NFLT_NOTE_OFFER     1 /* the list offers interrupt A to B; C: preferred */
#define M4NFLT_NOTE_NO_OTHER  2 /* the list names no other interrupt than the present one */
#define M4NFLT_NOTE_NO_LIST   3 /* there is no list to change */
#define M4NFLT_NOTE_NO_MEMORY 4 /* no memory for a copy of the list */
#define M4NFLT_NOTE_NO_RANGE  5 /* no memory range of a start to move away from */
#define M4NFLT_NOTE_FAILED    6 /* the request failed below, status A: nothing changed */
#define M4NFLT_NOTE_NOTHING   7 /* nothing in the list was of the kind to change */
#define M4NFLT_NOTE_MEM       8 /* changed: memory only below A, B descriptors */
#define M4NFLT_NOTE_IRQ       9 /* changed: interrupt A only, B descriptors */

#endif /* M4NFLT_H */
