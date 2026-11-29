/* SPDX-License-Identifier: MPL-2.0 */
/*
 * m4nreq.h - TEST SCAFFOLDING, in no release: what a function driver's
 * test build does with IRP_MN_FILTER_RESOURCE_REQUIREMENTS for the rows of
 * the test filter (m4nflt.c; docs/contributing/build-and-test.md, "The
 * test filter"). It is compiled into the samples' driver (msgsmpl.c) and
 * into the test driver (msgtest.c) only when M4NFLT_TEST_REQUIREMENTS is
 * defined, which test/qemu/filter/build.cmd alone does, for the two
 * builds it makes itself (msgsmplt.sys, msgtestt.sys). No sample build,
 * no bench build and nothing a user is given has it; the library
 * (msi4nt.h) has no part in it.
 *
 * Why it is here and not in the filter: a filter driver passes this
 * request down as it came and does not complete it. The driver that may
 * change its device's requirements is the function driver, on the
 * request's way back up. So the function driver's test build passes the
 * request down, waits, and calls M4nReqAfter with what came back. That
 * asks the filter, at its control device, what its program armed
 * ("m4nfltc move ..."), and:
 *
 *   - nothing armed, or no filter loaded: the status and the list stay
 *     as the drivers below left them;
 *   - the drivers below failed the request (any status but success and
 *     STATUS_NOT_SUPPORTED, which is "nobody below handled it"): nothing
 *     is changed and that failure is returned as it is;
 *   - otherwise the list is changed, once: the memory range to "anywhere
 *     below where it is now", or the interrupt to one number. A list a
 *     driver below has made is changed in place; with none, a copy of
 *     the PnP manager's is made and changed.
 *
 * Each step is written into the filter's log by the filter, in a line
 * that names the function driver, so a row's output says who changed
 * what.
 *
 * Written from Microsoft's driver documentation of the request.
 */

#ifndef M4NREQ_H
#define M4NREQ_H

#include "m4nflt.h"

/* One M4NFLT_ASK sent to the filter's control device, and waited for. */
static NTSTATUS M4nReqSend(PDEVICE_OBJECT Control, M4NFLT_ASK *Ask)
{
    KEVENT ev;
    IO_STATUS_BLOCK io;
    PIRP irp;
    NTSTATUS st;

    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    irp = IoBuildDeviceIoControlRequest(IOCTL_M4NFLT_ASK, Control, Ask, sizeof(*Ask), NULL, 0, TRUE, &ev, &io);
    if (irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    st = IoCallDriver(Control, irp);
    if (st == STATUS_PENDING) {
        KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
        st = io.Status;
    }
    return st;
}

static VOID M4nReqNote(PDEVICE_OBJECT Control, const char *Who, ULONG Note, ULONG A, ULONG B, ULONG C)
{
    M4NFLT_ASK a;
    ULONG n;

    RtlZeroMemory(&a, sizeof(a));
    a.Op = M4NFLT_ASK_NOTE;
    a.Note = Note;
    a.A = A;
    a.B = B;
    a.C = C;
    for (n = 0; n + 1 < sizeof(a.Who) && Who[n] != 0; n++)
        a.Who[n] = Who[n];
    (VOID)M4nReqSend(Control, &a);
}

/* What was armed, applied to the list. Returns the status the request is
   completed with. */
static NTSTATUS M4nReqChange(PDEVICE_OBJECT Control, const M4NFLT_ASK *t, PIRP Irp,
                             PIO_RESOURCE_REQUIREMENTS_LIST Given, NTSTATUS Status, const char *Who)
{
    PIO_RESOURCE_REQUIREMENTS_LIST l = (PIO_RESOURCE_REQUIREMENTS_LIST)Irp->IoStatus.Information;
    PIO_RESOURCE_REQUIREMENTS_LIST copy = NULL;
    PIO_RESOURCE_LIST r;
    PIO_RESOURCE_DESCRIPTOR d;
    ULONG a, n, irq = t->Irq, want, changed = 0;
    LONGLONG mem = ((LONGLONG)t->MemHigh << 32) | t->MemLow;

    if (!NT_SUCCESS(Status) && Status != STATUS_NOT_SUPPORTED) {
        /* a failure of the drivers below is theirs to report */
        M4nReqNote(Control, Who, M4NFLT_NOTE_FAILED, (ULONG)Status, 0, 0);
        return Status;
    }
    if (NT_SUCCESS(Status) && l != NULL && l != Given) {
        /* a driver below has made a list of its own: that one, in place */
    } else if (l == NULL || l == Given) {
        /* nobody below has: a copy of the PnP manager's, which is given
           to the request only if something in it is changed */
        l = Given;
        if (l == NULL || l->ListSize < sizeof(*l)) {
            M4nReqNote(Control, Who, M4NFLT_NOTE_NO_LIST, 0, 0, 0);
            return Status;
        }
        copy = (PIO_RESOURCE_REQUIREMENTS_LIST)ExAllocatePoolWithTag(PagedPool, l->ListSize, 'qrNM');
        if (copy == NULL) {
            M4nReqNote(Control, Who, M4NFLT_NOTE_NO_MEMORY, 0, 0, 0);
            return Status;
        }
        RtlCopyMemory(copy, l, l->ListSize);
        l = copy;
    } else {
        /* not handled below, and yet a list that is not the PnP manager's:
           nobody's to change */
        M4nReqNote(Control, Who, M4NFLT_NOTE_NO_LIST, 0, 0, 0);
        return Status;
    }
    if (t->Mode == M4NFLT_MOVE_MEM && (!t->HaveMem || mem < 0x200000)) {
        M4nReqNote(Control, Who, M4NFLT_NOTE_NO_RANGE, 0, 0, 0);
        if (copy != NULL)
            ExFreePool(copy);
        return Status;
    }
    if (t->Mode == M4NFLT_MOVE_IRQ) {
        /* what the list offers, for the log; and for "another than the
           present one" an interrupt the list names that a PCI line of
           these machines can be on: 10 or 11 for one below 16, the
           neighbouring I/O APIC input for one from 16 up; failing that
           the first other interrupt the list names */
        r = &l->List[0];
        for (a = 0; a < l->AlternativeLists; a++) {
            for (n = 0; n < r->Count; n++) {
                d = &r->Descriptors[n];
                if (d->Type != CmResourceTypeInterrupt)
                    continue;
                M4nReqNote(Control, Who, M4NFLT_NOTE_OFFER, d->u.Interrupt.MinimumVector,
                           d->u.Interrupt.MaximumVector, (d->Option & IO_RESOURCE_PREFERRED) ? 1 : 0);
                if (irq != M4NFLT_IRQ_OTHER || !t->HaveIrq)
                    continue;
                want = t->PresentIrq >= 16 ? (t->PresentIrq ^ 1) : t->PresentIrq == 10 ? 11 : 10;
                if (d->u.Interrupt.MinimumVector <= want && want <= d->u.Interrupt.MaximumVector)
                    irq = want;
                else if (d->u.Interrupt.MinimumVector != t->PresentIrq)
                    irq = d->u.Interrupt.MinimumVector;
                else if (d->u.Interrupt.MaximumVector != t->PresentIrq)
                    irq = t->PresentIrq + 1;
            }
            r = (PIO_RESOURCE_LIST)&r->Descriptors[r->Count];
        }
        if (irq == M4NFLT_IRQ_OTHER) {
            M4nReqNote(Control, Who, M4NFLT_NOTE_NO_OTHER, 0, 0, 0);
            if (copy != NULL)
                ExFreePool(copy);
            return Status;
        }
    }
    r = &l->List[0];
    for (a = 0; a < l->AlternativeLists; a++) {
        for (n = 0; n < r->Count; n++) {
            d = &r->Descriptors[n];
            if (t->Mode == M4NFLT_MOVE_MEM && d->Type == CmResourceTypeMemory &&
                d->u.Memory.Length == t->MemLength && d->u.Memory.MaximumAddress.QuadPart >= mem) {
                /* anywhere below the present range, aligned as a base
                   address register is; the exact range the bus driver
                   prefers becomes the 256 MB below it */
                if (d->u.Memory.MinimumAddress.QuadPart >= mem)
                    d->u.Memory.MinimumAddress.QuadPart = mem > 0x10000000 ? mem - 0x10000000 : 0x100000;
                d->u.Memory.MaximumAddress.QuadPart = mem - 1;
                if (d->u.Memory.Alignment < d->u.Memory.Length)
                    d->u.Memory.Alignment = d->u.Memory.Length;
                changed++;
            } else if (t->Mode == M4NFLT_MOVE_IRQ && d->Type == CmResourceTypeInterrupt) {
                d->u.Interrupt.MinimumVector = d->u.Interrupt.MaximumVector = irq;
                changed++;
            }
        }
        r = (PIO_RESOURCE_LIST)&r->Descriptors[r->Count];
    }
    if (changed == 0) {
        M4nReqNote(Control, Who, M4NFLT_NOTE_NOTHING, 0, 0, 0);
        if (copy != NULL)
            ExFreePool(copy);
        return Status;
    }
    if (copy != NULL)
        Irp->IoStatus.Information = (ULONG_PTR)copy;    /* the PnP manager's own list stays its own */
    if (t->Mode == M4NFLT_MOVE_MEM)
        M4nReqNote(Control, Who, M4NFLT_NOTE_MEM, t->MemLow, changed, 0);
    else
        M4nReqNote(Control, Who, M4NFLT_NOTE_IRQ, irq, changed, 0);
    return STATUS_SUCCESS;
}

/* IRP_MN_FILTER_RESOURCE_REQUIREMENTS in a function driver's test build,
   after the drivers below have completed it: Status is what they
   completed it with, Given the list of the request's own parameters
   (the PnP manager's). The caller completes the request with what this
   returns and with Irp->IoStatus.Information as it then is. At
   PASSIVE_LEVEL, as the request arrives. */
static NTSTATUS M4nReqAfter(PIRP Irp, PIO_RESOURCE_REQUIREMENTS_LIST Given, NTSTATUS Status, const char *Who)
{
    UNICODE_STRING name;
    PFILE_OBJECT file;
    PDEVICE_OBJECT control;
    M4NFLT_ASK t;

    RtlInitUnicodeString(&name, M4NFLT_NT_NAME);
    if (!NT_SUCCESS(IoGetDeviceObjectPointer(&name, FILE_READ_ATTRIBUTES, &file, &control)))
        return Status;                          /* no filter is loaded: nothing can be armed */
    RtlZeroMemory(&t, sizeof(t));
    t.Op = M4NFLT_ASK_TAKE;
    if (NT_SUCCESS(M4nReqSend(control, &t)) && t.Mode != M4NFLT_MOVE_OFF)
        Status = M4nReqChange(control, &t, Irp, Given, Status, Who);
    ObDereferenceObject(file);
    return Status;
}

#endif /* M4NREQ_H */
