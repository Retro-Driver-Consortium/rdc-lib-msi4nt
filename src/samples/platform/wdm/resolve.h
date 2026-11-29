/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/* NT-only sample services, bound once at PASSIVE_LEVEL after library init.
   No lookup takes place in a run, interrupt routine or dispatch routine.
   Missing services use sample-owned substitutes, allowing INTx operation. */
#define SF_REMOVE
#define SF_CPU
#define SF_PRIVILEGE
#include "../../common/svcfallback.h"

typedef VOID (NTAPI *SM_IoInitializeRemoveLockEx)(PIO_REMOVE_LOCK Lock, ULONG Tag, ULONG Minutes, ULONG HighWater, ULONG Size);
static SM_IoInitializeRemoveLockEx SmIoInitializeRemoveLockEx;
#undef IoInitializeRemoveLockEx
#define IoInitializeRemoveLockEx SmWrapIoInitializeRemoveLockEx
typedef NTSTATUS (NTAPI *SM_IoAcquireRemoveLockEx)(PIO_REMOVE_LOCK Lock, PVOID Tag, PCSTR File, ULONG Line, ULONG Size);
static SM_IoAcquireRemoveLockEx SmIoAcquireRemoveLockEx;
#undef IoAcquireRemoveLockEx
#define IoAcquireRemoveLockEx SmWrapIoAcquireRemoveLockEx
typedef VOID (NTAPI *SM_IoReleaseRemoveLockEx)(PIO_REMOVE_LOCK Lock, PVOID Tag, ULONG Size);
static SM_IoReleaseRemoveLockEx SmIoReleaseRemoveLockEx;
#undef IoReleaseRemoveLockEx
#define IoReleaseRemoveLockEx SmWrapIoReleaseRemoveLockEx
typedef VOID (NTAPI *SM_IoReleaseRemoveLockAndWaitEx)(PIO_REMOVE_LOCK Lock, PVOID Tag, ULONG Size);
static SM_IoReleaseRemoveLockAndWaitEx SmIoReleaseRemoveLockAndWaitEx;
#undef IoReleaseRemoveLockAndWaitEx
#define IoReleaseRemoveLockAndWaitEx SmWrapIoReleaseRemoveLockAndWaitEx
typedef KAFFINITY (NTAPI *SM_KeQueryActiveProcessors)(VOID);
static SM_KeQueryActiveProcessors SmKeQueryActiveProcessors;
#undef KeQueryActiveProcessors
#define KeQueryActiveProcessors SmKeQueryActiveProcessors
typedef VOID (NTAPI *SM_KeSetSystemAffinityThread)(KAFFINITY Affinity);
static SM_KeSetSystemAffinityThread SmKeSetSystemAffinityThread;
#undef KeSetSystemAffinityThread
#define KeSetSystemAffinityThread SmKeSetSystemAffinityThread
typedef LONG (NTAPI *SM_KeReadStateEvent)(PRKEVENT Event);
static SM_KeReadStateEvent SmKeReadStateEvent;
#undef KeReadStateEvent
#define KeReadStateEvent SmKeReadStateEvent
typedef BOOLEAN (NTAPI *SM_SeSinglePrivilegeCheck)(LUID Privilege, KPROCESSOR_MODE Mode);
static SM_SeSinglePrivilegeCheck SmSeSinglePrivilegeCheck;
#undef SeSinglePrivilegeCheck
#define SeSinglePrivilegeCheck SmSeSinglePrivilegeCheck
static BOOLEAN SmNt31Host;
#define MSGCAP_NT31_HOST() SmNt31Host
static VOID NTAPI SmWrapIoInitializeRemoveLockEx(PSF_REMOVE_LOCK Lock, ULONG Tag, ULONG Minutes, ULONG HighWater, ULONG Size)
{
    (VOID)Size;
    if (SmIoInitializeRemoveLockEx != NULL)
        SmIoInitializeRemoveLockEx(&Lock->Native, Tag, Minutes, HighWater, sizeof(Lock->Native));
    else
        SfRemoveInit(Lock);
}
static NTSTATUS NTAPI SmWrapIoAcquireRemoveLockEx(PSF_REMOVE_LOCK Lock, PVOID Tag, PCSTR File, ULONG Line, ULONG Size)
{
    (VOID)Size;
    if (SmIoAcquireRemoveLockEx != NULL)
        return SmIoAcquireRemoveLockEx(&Lock->Native, Tag, File, Line, sizeof(Lock->Native));
    return SfRemoveAcquire(Lock);
}
static VOID NTAPI SmWrapIoReleaseRemoveLockEx(PSF_REMOVE_LOCK Lock, PVOID Tag, ULONG Size)
{
    (VOID)Size;
    if (SmIoReleaseRemoveLockEx != NULL)
        SmIoReleaseRemoveLockEx(&Lock->Native, Tag, sizeof(Lock->Native));
    else
        SfRemoveRelease(Lock);
}
static VOID NTAPI SmWrapIoReleaseRemoveLockAndWaitEx(PSF_REMOVE_LOCK Lock, PVOID Tag, ULONG Size)
{
    (VOID)Size;
    if (SmIoReleaseRemoveLockAndWaitEx != NULL)
        SmIoReleaseRemoveLockAndWaitEx(&Lock->Native, Tag, sizeof(Lock->Native));
    else
        SfRemoveWait(Lock);
}
static BOOLEAN SmServices(VOID)
{
    MSGIRQP_PS_GET_VERSION version;
    ULONG major = 0, minor = 0;

    SmIoInitializeRemoveLockEx = (SM_IoInitializeRemoveLockEx)MsgIrqpResolve(L"IoInitializeRemoveLockEx");
    SmIoAcquireRemoveLockEx = (SM_IoAcquireRemoveLockEx)MsgIrqpResolve(L"IoAcquireRemoveLockEx");
    SmIoReleaseRemoveLockEx = (SM_IoReleaseRemoveLockEx)MsgIrqpResolve(L"IoReleaseRemoveLockEx");
    SmIoReleaseRemoveLockAndWaitEx = (SM_IoReleaseRemoveLockAndWaitEx)MsgIrqpResolve(L"IoReleaseRemoveLockAndWaitEx");
    SmKeQueryActiveProcessors = (SM_KeQueryActiveProcessors)MsgIrqpResolve(L"KeQueryActiveProcessors");
    SmKeSetSystemAffinityThread = (SM_KeSetSystemAffinityThread)MsgIrqpResolve(L"KeSetSystemAffinityThread");
    SmKeReadStateEvent = (SM_KeReadStateEvent)MsgIrqpResolve(L"KeReadStateEvent");
    SmSeSinglePrivilegeCheck = (SM_SeSinglePrivilegeCheck)MsgIrqpResolve(L"SeSinglePrivilegeCheck");
    version = (MSGIRQP_PS_GET_VERSION)MsgIrqpResolve(L"PsGetVersion");
    if (version != NULL)
        (VOID)version(&major, &minor, NULL, NULL);
    SmNt31Host = (BOOLEAN)(major == 3 && minor == 10);
    if (SmIoInitializeRemoveLockEx == NULL || SmIoAcquireRemoveLockEx == NULL || SmIoReleaseRemoveLockEx == NULL || SmIoReleaseRemoveLockAndWaitEx == NULL) {
        SmIoInitializeRemoveLockEx = NULL;
        SmIoAcquireRemoveLockEx = NULL;
        SmIoReleaseRemoveLockEx = NULL;
        SmIoReleaseRemoveLockAndWaitEx = NULL;
    }
    if (SmKeQueryActiveProcessors == NULL) SmKeQueryActiveProcessors = SfActive;
    if (SmSeSinglePrivilegeCheck == NULL) SmSeSinglePrivilegeCheck = SfPrivilege;
    if (SmKeSetSystemAffinityThread == NULL) SmKeSetSystemAffinityThread = SfBind;
    return TRUE;
}
static BOOLEAN SmServicesReady;
