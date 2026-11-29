/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/* Resolve NT-only sample services at PASSIVE_LEVEL before any device work. */
#if defined(MSI4NT_X86)
#define SF_CPU
#define SF_PRIVILEGE
#define SF_BUS
#include "../common/svcfallback.h"

typedef ULONG (NTAPI *SN_HalGetBusDataByOffset)(BUS_DATA_TYPE Type, ULONG Bus, ULONG Slot, PVOID Buffer, ULONG Offset, ULONG Length);
static SN_HalGetBusDataByOffset SnHalGetBusDataByOffset;
#undef HalGetBusDataByOffset
#define HalGetBusDataByOffset SnHalGetBusDataByOffset
typedef BOOLEAN (NTAPI *SN_SeSinglePrivilegeCheck)(LUID Privilege, KPROCESSOR_MODE Mode);
static SN_SeSinglePrivilegeCheck SnSeSinglePrivilegeCheck;
#undef SeSinglePrivilegeCheck
#define SeSinglePrivilegeCheck SnSeSinglePrivilegeCheck
typedef KAFFINITY (NTAPI *SN_KeQueryActiveProcessors)(VOID);
static SN_KeQueryActiveProcessors SnKeQueryActiveProcessors;
#undef KeQueryActiveProcessors
#define KeQueryActiveProcessors SnKeQueryActiveProcessors
static BOOLEAN SnServices(VOID)
{
    SnHalGetBusDataByOffset = (SN_HalGetBusDataByOffset)MsgIrqpResolve(L"HalGetBusDataByOffset");
    SnSeSinglePrivilegeCheck = (SN_SeSinglePrivilegeCheck)MsgIrqpResolve(L"SeSinglePrivilegeCheck");
    SnKeQueryActiveProcessors = (SN_KeQueryActiveProcessors)MsgIrqpResolve(L"KeQueryActiveProcessors");
    if (SnKeQueryActiveProcessors == NULL) SnKeQueryActiveProcessors = SfActive;
    if (SnSeSinglePrivilegeCheck == NULL) SnSeSinglePrivilegeCheck = SfPrivilege;
    if (SnHalGetBusDataByOffset == NULL) SnHalGetBusDataByOffset = SfBus;
    return TRUE;
}
#endif
