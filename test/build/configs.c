/* SPDX-License-Identifier: MPL-2.0 */
/*
 * configs.c - the library compiled and linked in one supported
 * configuration, chosen by the command line (test/build/run.cmd builds it
 * once per configuration and architecture): the default build, hosted,
 * with and without MSI4NT_NO_NATIVE, MSI4NT_NO_PUBLISH, MSI4NT_NO_HISTORY,
 * and the classic NT build; the hosted ones after ntddk.h and again after
 * wdm.h (CONFIGS_WDM_H), which is all a hosted build needs (the others
 * call HAL routines only ntddk.h declares). It does nothing when loaded; it exists so that
 * a configuration that does not compile or link fails the build. run.cmd
 * compiles it as C and again as C++ (/TP), and once more in both languages
 * with CONFIGS_DECLARATIONS_ONLY, the header's declarations without its
 * code, compiled and not linked.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

/* The 2000 DDK's ntddk.h and wdm.h do not declare the kernel's routines
 * extern "C", so a C++ file includes them inside such a block (WDK 7.1's
 * do; the block is harmless there). msi4nt.h declares its own. */
#ifdef __cplusplus
extern "C" {
#endif
/* CONFIGS_WDM_H selects wdm.h only for a hosted build: a default
 * build needs ntddk.h's HAL declarations, and the two kit headers cannot
 * be included together. */
#if defined(CONFIGS_WDM_H) && (defined(MSI4NT_LOADS_ON_9X) || defined(MSI4NT_HOSTED))
#include <wdm.h>                    /* enough for a hosted build */
#else
#include <ntddk.h>
#endif
#ifdef __cplusplus
}
#endif

#if !defined(CONFIGS_DECLARATIONS_ONLY)
#define MSI4NT_IMPLEMENTATION
#endif
#include "msi4nt.h"

/* Every configuration, including declarations-only builds, exposes ISA. */
typedef char CONFIGS_ISA_API[(sizeof(&MsgIrqIsaClaim) && sizeof(&MsgIrqIsaRelease) &&
                              sizeof(&MsgIrqIsaQuery) && MSGIRQ_CONNECT_FLAG_ISA_LINE == 0x4 &&
                              MSGIRQ_CONNECT_FLAG_NO_ISA == 0x8) ? 1 : -1];

#ifdef __cplusplus
extern "C"
#endif
NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(RegistryPath);
    return STATUS_UNSUCCESSFUL;
}
