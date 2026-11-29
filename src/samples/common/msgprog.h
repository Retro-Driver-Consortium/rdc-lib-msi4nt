/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * msgprog.h - what the samples' console programs share: enabling the
 * privilege the samples' devices ask for at an open (design
 * record 02, section 5), and opening a device by name, shared, so that
 * two diagnostic runs at once both get in.
 */

#ifndef MSGPROG_H
#define MSGPROG_H

static BOOL MsgProgEnablePrivilege(HANDLE token, const char *name)
{
    TOKEN_PRIVILEGES tp;

    tp.PrivilegeCount = 1;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    return LookupPrivilegeValueA(NULL, name, &tp.Privileges[0].Luid) &&
           AdjustTokenPrivileges(token, FALSE, &tp, 0, NULL, NULL) &&
           GetLastError() == ERROR_SUCCESS;
}

static BOOL MsgProgPrivilege(void)
{
    HANDLE token;
    BOOL ok;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return FALSE;
    ok = MsgProgEnablePrivilege(token, "SeLoadDriverPrivilege");
    /* GetVersion packs NT 3.1 as major 3, minor 10, with bit 31 clear. */
    if (!ok && (GetVersion() & 0x8000FFFFUL) == 0x0A03UL)
        ok = MsgProgEnablePrivilege(token, "SeSecurityPrivilege");
#if defined(MSGPING_DIAG)
    /* the NT 3.1 build's diagnosis (design record 11, section 11) */
    printf("msgprog: privilege: lookup and adjust %s, last error %lu\n", ok ? "held" : "not held",
           GetLastError());
#endif
    CloseHandle(token);
    return ok;
}

static HANDLE MsgProgOpen(const char *name)
{
    return CreateFileA(name, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                       OPEN_EXISTING, 0, NULL);
}

#endif /* MSGPROG_H */
