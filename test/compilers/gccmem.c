/* SPDX-License-Identifier: MPL-2.0 */
/*
 * gccmem.c - memset and memcpy for a driver that has no C library:
 * MinGW-w64's kernel headers make RtlZeroMemory and RtlCopyMemory of them.
 * They declare both __cdecl, so with -mrtd, which makes every routine
 * without a convention stdcall, these need the attribute: without it the
 * stack is off by 12 bytes after each call.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#if defined(__i386__)
#define CDECL __attribute__((cdecl))
#else
#define CDECL
#endif

void *CDECL memset(void *To, int Value, __SIZE_TYPE__ Count)
{
    unsigned char *t = (unsigned char *)To;

    while (Count-- != 0) {
        *t++ = (unsigned char)Value;
    }
    return To;
}

void *CDECL memcpy(void *To, const void *From, __SIZE_TYPE__ Count)
{
    unsigned char *t = (unsigned char *)To;
    const unsigned char *f = (const unsigned char *)From;

    while (Count-- != 0) {
        *t++ = *f++;
    }
    return To;
}
