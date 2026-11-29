/* SPDX-License-Identifier: MPL-2.0 */
/*
 * m4nevt.c - prints the records of the System event log written since the
 * system last started, for design record 01, section 7.2: the entry the
 * service controller writes when a probe image does not start, with its
 * text and its data. Built by test/build/run.cmd nt4 with Visual C++ 6.0
 * against the NT 4.0 DDK's user-mode import libraries, without the C
 * run-time library (test/build/imports-probe-evt.txt).
 *
 *   m4nevt
 *
 * waits five seconds (the log is written by another process), reads the
 * System log from its oldest record to its newest (again, five seconds
 * later, up to twelve times, while it cannot be opened or reads empty: at
 * a logon the event log service may still be starting), and prints every
 * record
 * after the newest one of the source EventLog with event 6005 (the event
 * log service started: the start of this system), oldest first, as
 *
 *   m4nevt: <source> <event> type <type> category <category>
 *   m4nevt:   text: <the message, its lines joined>
 *   m4nevt:   string <n>: <insertion string n>
 *   m4nevt:   data: <the data's bytes in hexadecimal>
 *
 * <event> is the event's number (the low 16 bits of its identifier). The
 * text is the message of the source's message file (the registry's
 * EventMessageFile of the source) with the record's strings inserted; an
 * insertion string "%%<n>" is first replaced by the system's message <n>,
 * as the event viewer does with its parameter messages. No time and no
 * record number is printed, so that two runs can be compared.
 * Exit code: 0 the log was read; 1 it could not be opened or read.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <windows.h>

static HANDLE Out;
static char Text[4096];
static char Param[16][512];

static void Put(const char *s)
{
    DWORD done;

    (void)WriteFile(Out, s, (DWORD)lstrlenA(s), &done, NULL);
}

static void PutNumber(DWORD v)
{
    char b[12];
    int i = 11;

    b[i] = 0;
    do {
        b[--i] = (char)('0' + v % 10);
        v /= 10;
    } while (v != 0);
    Put(&b[i]);
}

static void PutHexByte(BYTE v)
{
    char b[4];
    static const char hex[] = "0123456789abcdef";

    b[0] = hex[v >> 4];
    b[1] = hex[v & 15];
    b[2] = ' ';
    b[3] = 0;
    Put(b);
}

/* The text with its line ends and tabs as single spaces, trailing ones
 * dropped, so that a message is one line of the output. */
static void PutOneLine(const char *s)
{
    char b[2];
    int pending = 0;

    b[1] = 0;
    for (; *s != 0; s++) {
        if (*s == '\r' || *s == '\n' || *s == '\t' || *s == ' ') {
            pending = 1;
            continue;
        }
        if (pending) {
            Put(" ");
            pending = 0;
        }
        b[0] = *s;
        Put(b);
    }
}

/* The number of a "%%<n>" string, 0 when the string is not one. */
static DWORD ParamNumber(const char *s)
{
    DWORD n = 0;

    if (s[0] != '%' || s[1] != '%' || s[2] == 0) {
        return 0;
    }
    for (s += 2; *s != 0; s++) {
        if (*s < '0' || *s > '9') {
            return 0;
        }
        n = n * 10 + (DWORD)(*s - '0');
    }
    return n;
}

/* The record's message, from the source's message files, into Text; FALSE
 * when there is none. */
static BOOL Message(const char *source, DWORD id, char **strings, WORD count)
{
    char key[300];
    char raw[MAX_PATH];
    char files[MAX_PATH * 2];
    char *args[32];
    char *file;
    char *end;
    HKEY h;
    DWORD type;
    DWORD size;
    HMODULE mod;
    DWORD n;
    WORD i;
    BOOL found = FALSE;

    lstrcpyA(key, "SYSTEM\\CurrentControlSet\\Services\\EventLog\\System\\");
    if (lstrlenA(source) > 200) {
        return FALSE;
    }
    lstrcatA(key, source);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &h) != ERROR_SUCCESS) {
        return FALSE;
    }
    size = sizeof(raw);
    if (RegQueryValueExA(h, "EventMessageFile", NULL, &type, (BYTE *)raw, &size) != ERROR_SUCCESS) {
        RegCloseKey(h);
        return FALSE;
    }
    RegCloseKey(h);
    raw[sizeof(raw) - 1] = 0;
    if (ExpandEnvironmentStringsA(raw, files, sizeof(files)) == 0) {
        return FALSE;
    }
    files[sizeof(files) - 1] = 0;
    for (i = 0; i < 32; i++) {
        args[i] = "";
    }
    for (i = 0; i < count && i < 32; i++) {
        args[i] = strings[i];
        n = ParamNumber(strings[i]);
        if (n != 0 && i < 16 &&
            FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, n, 0,
                           Param[i], sizeof(Param[i]), NULL) != 0) {
            args[i] = Param[i];
        }
    }
    for (file = files; *file != 0 && !found; file = end) {
        for (end = file; *end != 0 && *end != ';'; end++) {
        }
        if (*end == ';') {
            *end++ = 0;
        }
        mod = LoadLibraryExA(file, NULL, LOAD_LIBRARY_AS_DATAFILE);
        if (mod == NULL) {
            continue;
        }
        if (FormatMessageA(FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_ARGUMENT_ARRAY, mod, id, 0,
                           Text, sizeof(Text), (va_list *)args) != 0) {
            found = TRUE;
        }
        FreeLibrary(mod);
    }
    return found;
}

static void Print(EVENTLOGRECORD *r)
{
    char *source = (char *)(r + 1);
    char *strings[32];
    char *s;
    BYTE *data;
    WORD i;
    DWORD k;

    Put("m4nevt: ");
    Put(source);
    Put(" ");
    PutNumber(r->EventID & 0xFFFF);
    Put(" type ");
    PutNumber(r->EventType);
    Put(" category ");
    PutNumber(r->EventCategory);
    Put("\r\n");
    s = (char *)r + r->StringOffset;
    for (i = 0; i < r->NumStrings && i < 32; i++) {
        strings[i] = s;
        s += lstrlenA(s) + 1;
    }
    Put("m4nevt:   text: ");
    if (Message(source, r->EventID, strings, (WORD)(r->NumStrings < 32 ? r->NumStrings : 32))) {
        PutOneLine(Text);
    } else {
        Put("(no message)");
    }
    Put("\r\n");
    for (i = 0; i < r->NumStrings && i < 32; i++) {
        Put("m4nevt:   string ");
        PutNumber(i + 1);
        Put(": ");
        PutOneLine(strings[i]);
        Put("\r\n");
    }
    if (r->DataLength != 0) {
        Put("m4nevt:   data: ");
        data = (BYTE *)r + r->DataOffset;
        for (k = 0; k < r->DataLength; k++) {
            PutHexByte(data[k]);
        }
        Put("\r\n");
    }
}

/* Reads every record of the log, oldest first, into all; non-zero, after
 * a line saying why, when the log cannot be read. */
static int ReadAll(HANDLE log, BYTE *all, DWORD room, DWORD *used)
{
    DWORD got;
    DWORD need;

    *used = 0;
    for (;;) {
        if (room - *used < 0x10000) {
            Put("m4nevt: the log is larger than the room for it\r\n");
            return 1;
        }
        if (!ReadEventLogA(log, EVENTLOG_SEQUENTIAL_READ | EVENTLOG_FORWARDS_READ, 0, all + *used,
                           0x10000, &got, &need)) {
            if (GetLastError() == ERROR_HANDLE_EOF) {
                return 0;
            }
            Put("m4nevt: reading the System log: error ");
            PutNumber(GetLastError());
            Put("\r\n");
            return 1;
        }
        *used += got;
    }
}

/* Prints the records from the newest start of the event log service on
 * (all of them when there is no such record). */
static void PrintFrom(BYTE *all, DWORD used)
{
    DWORD at;
    DWORD from = 0;
    EVENTLOGRECORD *r;

    for (at = 0; at < used; at += r->Length) {
        r = (EVENTLOGRECORD *)(all + at);
        if (r->Length == 0) {
            break;
        }
        if ((r->EventID & 0xFFFF) == 6005 && lstrcmpiA((char *)(r + 1), "EventLog") == 0) {
            from = at;
        }
    }
    for (at = from; at < used; at += r->Length) {
        r = (EVENTLOGRECORD *)(all + at);
        if (r->Length == 0) {
            break;
        }
        Print(r);
    }
}

static UINT Run(void)
{
    HANDLE log = NULL;
    BYTE *all;
    DWORD used = 0;
    DWORD room = 4 * 1024 * 1024;
    DWORD error = 0;
    int tries;

    all = (BYTE *)VirtualAlloc(NULL, room, MEM_COMMIT, PAGE_READWRITE);
    if (all == NULL) {
        return 1;
    }
    for (tries = 0; tries < 12 && used == 0; tries++) {
        Sleep(5000);
        log = OpenEventLogA(NULL, "System");
        if (log == NULL) {
            error = GetLastError();
            continue;
        }
        if (ReadAll(log, all, room, &used)) {
            CloseEventLog(log);
            return 1;
        }
        CloseEventLog(log);
    }
    if (log == NULL) {
        Put("m4nevt: the System log: error ");
        PutNumber(error);
        Put("\r\n");
        return 1;
    }
    if (used == 0) {
        Put("m4nevt: the System log holds no record\r\n");
        return 0;
    }
    PrintFrom(all, used);
    return 0;
}

void __cdecl m4nevtStart(void)
{
    Out = GetStdHandle(STD_OUTPUT_HANDLE);
    ExitProcess(Run());
}
