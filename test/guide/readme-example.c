/* SPDX-License-Identifier: MPL-2.0 */
/*
 * readme-example.c - the example in README.md, "In short", with what a
 * driver has around it, so that every compiler checks it. The regions named
 * readme-... are the README's text, line for line
 * (test/compilers/check-compilers.py, "example"). It is built, never
 * loaded: the complete driver that runs is src/samples/guide/msgguide.c.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifdef __cplusplus
extern "C" {
#endif
/* guide-begin readme-start */
#include <ntddk.h>
#define MSI4NT_IMPLEMENTATION               /* in one .c file of the driver only */
#include "msi4nt.h"

typedef struct _MY_DEVICE {
    PDEVICE_OBJECT Pdo;
    ULONG Bus, Dev, Func;                   /* from IoGetDeviceProperty */
    MSGIRQ_LINE_RESOURCE Line;              /* the translated interrupt resource */
    PMSGIRQ_MESSAGE_INFO Info;              /* the MSI connection, or NULL */
    PKINTERRUPT LineObject;                 /* the INTx connection, or NULL */
} MY_DEVICE;

static PDRIVER_OBJECT MyDriver;

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    MyDriver = DriverObject;
    (VOID)MsgIrqInitializeForDriver(NULL, DriverObject);
    /* your dispatch routines; DriverUnload calls MsgIrqUninitialize() last */
    return STATUS_SUCCESS;
}
/* guide-end readme-start */
#ifdef __cplusplus
}
#endif

/* The reader's own parts, which the example only names. */
static BOOLEAN MyTakeInterrupt(MY_DEVICE *x)
{
    UNREFERENCED_PARAMETER(x);
    return FALSE;
}

static VOID MyMaskCauses(MY_DEVICE *x)
{
    UNREFERENCED_PARAMETER(x);
}

/* guide-begin readme-connect */
static BOOLEAN __stdcall MyMessageIsr(PKINTERRUPT Interrupt, PVOID Context, ULONG MessageID)
{
    UNREFERENCED_PARAMETER(Interrupt);
    UNREFERENCED_PARAMETER(MessageID);
    return MyTakeInterrupt((MY_DEVICE *)Context);
}

static BOOLEAN NTAPI MyLineIsr(PKINTERRUPT Interrupt, PVOID Context)
{
    UNREFERENCED_PARAMETER(Interrupt);
    return MyTakeInterrupt((MY_DEVICE *)Context);
}

static VOID MyParams(MY_DEVICE *x, MSGIRQ_CONNECT_PARAMS *p)
{
    RtlZeroMemory(p, sizeof(*p));
    p->Version = MSGIRQ_CONNECT_MESSAGE_BASED;
    p->MessageBased.PhysicalDeviceObject = x->Pdo;
    p->MessageBased.Bus = x->Bus;
    p->MessageBased.Dev = x->Dev;
    p->MessageBased.Func = x->Func;
    p->MessageBased.LineInterrupt = x->Line;
    p->MessageBased.MessageType = MSGIRQ_MESSAGE_ANY;
    p->MessageBased.MessagesWanted = 1;
    p->MessageBased.MessageServiceRoutine = MyMessageIsr;
    p->MessageBased.ServiceContext = x;
}

/* IRP_MN_START_DEVICE, after the lower drivers, the device's causes masked */
static NTSTATUS MyConnect(MY_DEVICE *x)
{
    MSGIRQ_CONNECT_PARAMS p;
    ULONG status;

    MyParams(x, &p);
    status = MsgIrqConnect(&p, &x->Info);   /* may wait until Windows grants a free IRQ */
    if (status == MSGIRQ_STATUS_OK)
        return STATUS_SUCCESS;              /* now unmask the causes */
    if (status == MSGIRQ_STATUS_CLAIM_KEPT)
        MyDriver->DriverUnload = NULL;      /* stay loaded until the restart */
    if (status == MSGIRQ_STATUS_CLAIM_KEPT || status == MSGIRQ_STATUS_CONFIG_ACCESS ||
        status == MSGIRQ_STATUS_IN_USE || status == MSGIRQ_STATUS_BRAKED || x->Line.Vector == 0)
        return STATUS_DEVICE_CONFIGURATION_ERROR;       /* no INTx: call MyDisconnect */
    return IoConnectInterrupt(&x->LineObject, MyLineIsr, x, NULL, x->Line.Vector, x->Line.Irql, x->Line.Irql,
                              x->Line.Mode, (BOOLEAN)(x->Line.ShareDisposition == CmResourceShareShared),
                              x->Line.Affinity, FALSE);
}
/* guide-end readme-connect */

/* guide-begin readme-disconnect */
/* The causes masked, your DPC finished. Flags: 0 at a stop,
   MSGIRQ_DISCONNECT_ABSENT_OK when the device is removed. */
static VOID MyDisconnect(MY_DEVICE *x, ULONG Flags)
{
    MSGIRQ_CONNECT_PARAMS p;

    if (x->Info != NULL && MsgIrqDisconnect(x->Info, Flags) != MSGIRQ_STATUS_OK) {
        /* MSI is not proven off: msi4nt keeps the vector until the restart */
        (VOID)MsgIrqDisconnect(x->Info, MSGIRQ_DISCONNECT_QUARANTINE);
        MyDriver->DriverUnload = NULL;
    } else if (x->Info != NULL) {
        MyParams(x, &p);
        if (MsgIrqIsaRelease(&p) == MSGIRQ_STATUS_CLAIM_KEPT)
            MyDriver->DriverUnload = NULL;  /* the free IRQ could not be given back */
    }
    x->Info = NULL;
    if (x->LineObject != NULL)
        IoDisconnectInterrupt(x->LineObject);
    x->LineObject = NULL;
}
/* guide-end readme-disconnect */

/* A caller, so that every routine above is used. */
NTSTATUS NTAPI ReadmeExample(MY_DEVICE *x, BOOLEAN Start)
{
    NTSTATUS status = STATUS_SUCCESS;

    MyMaskCauses(x);
    if (Start) {
        status = MyConnect(x);
    }
    if (!Start || !NT_SUCCESS(status)) {
        MyDisconnect(x, Start ? 0 : MSGIRQ_DISCONNECT_ABSENT_OK);
    }
    return status;
}
