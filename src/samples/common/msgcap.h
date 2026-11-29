/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msgcap.h - what the samples' two drivers share and only a driver can
 * do: the check of who may open their devices (design record 02, section
 * 5). Included after ntddk.h. The walk of a capability list, which needs
 * no system, is in msgrule.h.
 */

#ifndef MSGCAP_H
#define MSGCAP_H

/* Require an enabled privilege from the caller of IRP_MJ_CREATE. */
static BOOLEAN MsgCapMayOpen(PIRP Irp)
{
#if defined(MSGCAP_ADMIT_ALL)
    /* NT 3.1's administrator token lacks this privilege. */
    if (MSGCAP_ADMIT_ALL())
        return TRUE;
#endif
#if defined(MSGCAP_NT31_HOST)
    /* NT 3.1 administrators can hold the security privilege even when
       their tokens lack the load-driver privilege. */
    if (MSGCAP_NT31_HOST() &&
        SeSinglePrivilegeCheck(RtlConvertLongToLuid(SE_SECURITY_PRIVILEGE),
                               Irp->RequestorMode))
        return TRUE;
#endif
    return SeSinglePrivilegeCheck(RtlConvertLongToLuid(SE_LOAD_DRIVER_PRIVILEGE),
                                  Irp->RequestorMode);
}

#endif /* MSGCAP_H */
