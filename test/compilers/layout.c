/* SPDX-License-Identifier: MPL-2.0 */
/*
 * layout.c - prints the public binary interface of msi4nt.h as one
 * compiler sees it: sizes, offsets and constants, one "name value" line
 * each. check-compilers.py builds it as a console program with every
 * compiler and compares the lines. It includes the header's declarations
 * only and calls no kernel routine.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifdef __cplusplus
extern "C" {
#endif
#include <ntddk.h>
#if defined(__WATCOMC__)
int printf(const char *Format, ...);        /* its library's own convention */
#else
int __cdecl printf(const char *Format, ...);
#endif
#ifdef __cplusplus
}
#endif
#include "msi4nt.h"

#ifndef MSI4NT_POOL_TAG
#define MSI4NT_POOL_TAG 'qIsM'          /* the implementation's default */
#endif

#define SIZE(t)     printf("sizeof " #t " %lu\n", (unsigned long)sizeof(t))
#define OFFS(t, f)  printf("offset " #t "." #f " %lu\n", (unsigned long)(ULONG_PTR)&(((t *)0)->f))
#define VALUE(n)    printf("value " #n " %08lx\n", (unsigned long)(n))
#define TAG         MSI4NT_POOL_TAG

static BOOLEAN __stdcall Message(PKINTERRUPT Interrupt, PVOID Context, ULONG MessageID)
{
    return (BOOLEAN)(Interrupt == NULL && Context != NULL && MessageID == 7);
}

int __cdecl main(void)
{
    MSGIRQ_MESSAGE_SERVICE_ROUTINE message = Message;
    WCHAR wide[] = L"m";

    SIZE(BOOLEAN);
    SIZE(KIRQL);
    SIZE(WCHAR);
    SIZE(PVOID);
    SIZE(KINTERRUPT_MODE);
    SIZE(PHYSICAL_ADDRESS);
    OFFS(DEVICE_OBJECT, DeviceExtension);
    SIZE(MSGIRQ_HOST);
    OFFS(MSGIRQ_HOST, Platform);
    SIZE(MSGIRQ_CONFIG_ACCESS);
    SIZE(MSGIRQ_LINE_RESOURCE);
    SIZE(MSGIRQ_CONNECT_PARAMS);
    OFFS(MSGIRQ_CONNECT_PARAMS, MessageBased);
    SIZE(MSGIRQ_MESSAGE_INFO_ENTRY);
    OFFS(MSGIRQ_MESSAGE_INFO_ENTRY, MessageAddress);
    OFFS(MSGIRQ_MESSAGE_INFO_ENTRY, InterruptObject);
    SIZE(MSGIRQ_MESSAGE_INFO);
    OFFS(MSGIRQ_MESSAGE_INFO, MessageInfo);
    SIZE(MSGIRQ_CAPABILITIES);
    SIZE(MSGIRQ_EVENT);
    OFFS(MSGIRQ_EVENT, Kind);
    OFFS(MSGIRQ_EVENT, Arg);
    SIZE(MSGIRQ_HISTORY);
    SIZE(MSGIRQ_ISA_PARAMS);
    OFFS(MSGIRQ_ISA_PARAMS, Pools);
    SIZE(MSGIRQ_ISA_RESULT);
    OFFS(MSGIRQ_ISA_RESULT, PoolsScanned);
    SIZE(MSGIRQ_ISA_STATE);
    OFFS(MSGIRQ_ISA_STATE, MemberEntries);
    VALUE(MSI4NT_VERSION_NUM);
    VALUE(MSGIRQ_PLATFORM_VMM);
    VALUE(TAG);
    VALUE(wide[0]);
    VALUE(message(NULL, &message, 7));
    return 0;
}
