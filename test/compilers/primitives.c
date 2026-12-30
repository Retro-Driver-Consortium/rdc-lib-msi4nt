/* SPDX-License-Identifier: MPL-2.0 */
/*
 * primitives.c - the parts of msi4nt.h that each compiler has its own
 * form of (inline assembly, atomic operations, device memory access), in
 * an image built exactly as a driver is. DriverEntry fills a PRIM_TABLE
 * with routines that call the header's own; primload.c maps the image in
 * a console program and calls them. Never loaded by a system.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifdef __cplusplus
extern "C" {
#endif
#include <ntddk.h>
#ifdef __cplusplus
}
#endif
#define MSI4NT_IMPLEMENTATION
#include "msi4nt.h"
#include "primitives.h"

static LONG __stdcall PCas(volatile LONG *Target, LONG New, LONG Old)
{
    return MsgIrqpCas(Target, New, Old);
}

static LONG __stdcall PXchg(volatile LONG *Target, LONG New)
{
    return MsgIrqpXchg(Target, New);
}

static ULONG __stdcall PMmioRead(volatile ULONG *Register)
{
    return MSGIRQP_MMIO_READ(Register);
}

static VOID __stdcall PMmioWrite(volatile ULONG *Register, ULONG Value)
{
    MSGIRQP_MMIO_WRITE(Register, Value);
}

static UCHAR __stdcall PInByte(ULONG Port)
{
    return MsgIrqpInByte((USHORT)Port);
}

static ULONG __stdcall PApicBase(ULONG *Low, ULONG *High)
{
    PHYSICAL_ADDRESS base;
    BOOLEAN there;

    base.LowPart = 0;
    base.HighPart = 0;
    there = MsgIrqpApicBase(&base);
    *Low = base.LowPart;
    *High = (ULONG)base.HighPart;
    return there;
}

static ULONG __stdcall PSignatureLength(VOID)
{
    ULONG n = 0;

    while (MsgIrqSignature[n] != 0) {
        n++;
    }
    return n;
}

/* As the header clears its own blocks: a call of memset with some kits. */
static VOID __stdcall PZero(PVOID Block, ULONG Bytes)
{
    RtlZeroMemory(Block, Bytes);
    ((PUCHAR)Block)[Bytes] = 1;
}

#if defined(MSI4NT_X86)
static ULONG __stdcall PHaveCpuid(VOID)
{
    return MsgIrqpHaveCpuid();
}

static VOID __stdcall PCpuid(ULONG Leaf, ULONG *Eax, ULONG *Edx)
{
    MsgIrqpCpuid(Leaf, Eax, Edx);
}

#if defined(MSI4NT_CLASSIC_NT) || MSGIRQP_CLASS4
static ULONG __stdcall PPortIo(ULONG Address, ULONG Port, ULONG Width, ULONG Read, ULONG Value)
{
    return MsgIrqpPortIo(Address, Port, Width, (BOOLEAN)Read, Value);
}
#endif

#if MSGIRQP_PIC
static ULONG __stdcall PPicEnd(PVOID Apic, ULONG Vector, ULONG Write)
{
    ULONG r;

    MsgIrqpG.ApicVa = (PUCHAR)Apic;
    r = MsgIrqpPicEnd(Vector, (BOOLEAN)Write);
    MsgIrqpG.ApicVa = NULL;
    return r;
}
#endif

#if defined(MSI4NT_PIC_ENABLE)
static VOID __stdcall PCliSti(VOID)
{
    MsgIrqpCli();
    MsgIrqpSti();
}
#endif

#if defined(MSI4NT_CLASSIC_NT)
static ULONG __stdcall PProcessors(VOID)
{
    return MSGIRQP_T_ACTIVE();
}
#endif
#endif

#ifdef __cplusplus
extern "C"
#endif
NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    PRIM_TABLE *t = (PRIM_TABLE *)DriverObject;

    UNREFERENCED_PARAMETER(RegistryPath);
    t->Cas = PCas;
    t->Xchg = PXchg;
    t->MmioRead = PMmioRead;
    t->MmioWrite = PMmioWrite;
    t->InByte = PInByte;
    t->ApicBase = PApicBase;
    t->SignatureLength = PSignatureLength;
    t->Zero = PZero;
#if defined(MSI4NT_X86)
    t->HaveCpuid = PHaveCpuid;
    t->Cpuid = PCpuid;
#if defined(MSI4NT_CLASSIC_NT) || MSGIRQP_CLASS4
    t->PortIo = PPortIo;
#endif
#if MSGIRQP_PIC
    t->PicEnd = PPicEnd;
#endif
#if defined(MSI4NT_PIC_ENABLE)
    t->CliSti = PCliSti;
#endif
#if defined(MSI4NT_CLASSIC_NT)
    t->Processors = PProcessors;
#endif
#endif
    return STATUS_SUCCESS;
}
