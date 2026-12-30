/* SPDX-License-Identifier: MPL-2.0 */
/*
 * primitives.h - the table primitives.c fills and primload.c calls.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef PRIMITIVES_H
#define PRIMITIVES_H

typedef struct _PRIM_TABLE {
    LONG (__stdcall *Cas)(volatile LONG *Target, LONG New, LONG Old);
    LONG (__stdcall *Xchg)(volatile LONG *Target, LONG New);
    ULONG (__stdcall *MmioRead)(volatile ULONG *Register);
    VOID (__stdcall *MmioWrite)(volatile ULONG *Register, ULONG Value);
    UCHAR (__stdcall *InByte)(ULONG Port);
    ULONG (__stdcall *ApicBase)(ULONG *Low, ULONG *High);
    ULONG (__stdcall *SignatureLength)(VOID);
    VOID (__stdcall *Zero)(PVOID Block, ULONG Bytes);
    /* x86 only from here; NULL where the build has none */
    ULONG (__stdcall *HaveCpuid)(VOID);
    VOID (__stdcall *Cpuid)(ULONG Leaf, ULONG *Eax, ULONG *Edx);
    ULONG (__stdcall *PortIo)(ULONG Address, ULONG Port, ULONG Width, ULONG Read, ULONG Value);
    ULONG (__stdcall *PicEnd)(PVOID Apic, ULONG Vector, ULONG Write);
    VOID (__stdcall *CliSti)(VOID);
    ULONG (__stdcall *Processors)(VOID);
} PRIM_TABLE;

#endif
