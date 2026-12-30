/* SPDX-License-Identifier: MPL-2.0 */
/*
 * primload.c - primload <image>: maps the driver image primitives.c makes
 * into this console program (sections, base relocations, import slots)
 * and calls its routines. The privileged instructions they execute fault
 * here; an exception handler records each one, with its port, width and
 * value, supplies the answer and goes on after it. Prints one FAIL line
 * for each check that does not hold and a count; exit code 0 when all
 * hold. No driver is loaded and no hardware is touched.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "primitives.h"

typedef LONG (__stdcall *VECTORED)(EXCEPTION_POINTERS *);
typedef PVOID (__stdcall *ADD_VECTORED)(ULONG, VECTORED);

typedef struct { char Op; ULONG Port, Width, Value; } EVENT;

static EVENT events[32];
static ULONG eventCount;
static int checks, failures;
static signed char processors = 3;

#define CHECK(c) do { checks++; if (!(c)) { failures++; \
    printf("FAIL primload.c:%d: %s\n", __LINE__, #c); } } while (0)

static void Note(char Op, ULONG Port, ULONG Width, ULONG Value)
{
    if (eventCount < 32) {
        events[eventCount].Op = Op;
        events[eventCount].Port = Port;
        events[eventCount].Width = Width;
        events[eventCount].Value = Value;
    }
    eventCount++;
}

static BOOL Event(ULONG k, char Op, ULONG Port, ULONG Width, ULONG Value)
{
    return k < eventCount && events[k].Op == Op && events[k].Port == Port &&
           events[k].Width == Width && events[k].Value == Value;
}

#if defined(_M_AMD64) || defined(_AMD64_)
#define RIP Rip
#define RAX Rax
#define RCX Rcx
#define RDX Rdx
typedef ULONG64 REGISTER;
#else
#define RIP Eip
#define RAX Eax
#define RCX Ecx
#define RDX Edx
typedef ULONG REGISTER;
#endif

#define IN_ANSWER 0x84838281UL
#define MSR_LOW   0xFEE00900UL
#define MSR_HIGH  0x00000005UL

static LONG __stdcall Handler(EXCEPTION_POINTERS *P)
{
    static const ULONG mask[5] = { 0, 0xFF, 0xFFFF, 0, 0xFFFFFFFF };
    CONTEXT *c = P->ContextRecord;
    unsigned char *p = (unsigned char *)c->RIP;
    ULONG width = 4, n = 0;

    if (P->ExceptionRecord->ExceptionCode != EXCEPTION_PRIV_INSTRUCTION &&
        P->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    if (P->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION &&
        P->ExceptionRecord->ExceptionInformation[1] == (REGISTER)(size_t)p) {
        return EXCEPTION_CONTINUE_SEARCH;       /* the code itself cannot be read */
    }
    if (p[n] == 0x66) {
        width = 2;
        n++;
    }
    switch (p[n]) {
    case 0xEE:
        width = 1;
    case 0xEF:
        Note('o', (ULONG)c->RDX & 0xFFFF, width, (ULONG)c->RAX & mask[width]);
        n++;
        break;
    case 0xEC:
        width = 1;
    case 0xED:
        Note('i', (ULONG)c->RDX & 0xFFFF, width, 0);
        c->RAX = (c->RAX & ~(REGISTER)mask[width]) | (IN_ANSWER & mask[width]);
        n++;
        break;
    case 0xFA:
        Note('c', 0, 0, 0);
        n++;
        break;
    case 0xFB:
        Note('s', 0, 0, 0);
        n++;
        break;
    case 0x0F:
        if (p[n + 1] == 0x32) {
            Note('m', (ULONG)c->RCX, 0, 0);
            c->RAX = MSR_LOW;
            c->RDX = MSR_HIGH;
            n += 2;
            break;
        }
    default:
        return EXCEPTION_CONTINUE_SEARCH;
    }
    c->RIP += n;
    return EXCEPTION_CONTINUE_EXECUTION;
}

static void __stdcall Unexpected(void)
{
    printf("FAIL an imported routine was called\n");
    fflush(stdout);
    ExitProcess(3);
}

/* The image as a loader lays it out, or NULL. */
static unsigned char *Map(const char *Path, PIMAGE_NT_HEADERS *Headers)
{
    FILE *f = fopen(Path, "rb");
    unsigned char *file, *image;
    long size;
    PIMAGE_NT_HEADERS nt;
    PIMAGE_SECTION_HEADER s;
    IMAGE_DATA_DIRECTORY d;
    unsigned i;

    if (f == NULL) {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    file = (unsigned char *)malloc(size);
    if (file == NULL || fread(file, 1, size, f) != (size_t)size) {
        fclose(f);
        return NULL;
    }
    fclose(f);
    nt = (PIMAGE_NT_HEADERS)(file + ((PIMAGE_DOS_HEADER)file)->e_lfanew);
    image = (unsigned char *)VirtualAlloc(NULL, nt->OptionalHeader.SizeOfImage,
                                          MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (image == NULL) {
        return NULL;
    }
    memcpy(image, file, nt->OptionalHeader.SizeOfHeaders);
    s = IMAGE_FIRST_SECTION(nt);
    for (i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        ULONG n = s[i].SizeOfRawData;

        if (s[i].Misc.VirtualSize != 0 && s[i].Misc.VirtualSize < n) {
            n = s[i].Misc.VirtualSize;
        }
        if (s[i].PointerToRawData != 0) {
            memcpy(image + s[i].VirtualAddress, file + s[i].PointerToRawData, n);
        }
    }
    d = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC];
    if (d.Size == 0 && sizeof(PVOID) == 4) {     /* amd64 code may need none */
        printf("FAIL the image has no base relocations\n");
        return NULL;
    }
    for (i = 0; i + 8 <= d.Size; ) {
        unsigned char *b = image + d.VirtualAddress + i;
        ULONG page = *(ULONG *)b, bytes = *(ULONG *)(b + 4), k;

        if (bytes < 8) {
            break;
        }
        for (k = 8; k + 2 <= bytes; k += 2) {
            USHORT e = *(USHORT *)(b + k);
            unsigned char *at = image + page + (e & 0xFFF);

            if ((e >> 12) == 3) {
                *(ULONG *)at += (ULONG)((REGISTER)(size_t)image - (REGISTER)nt->OptionalHeader.ImageBase);
            } else if ((e >> 12) == 10) {
                *(REGISTER *)at += (REGISTER)(size_t)image - (REGISTER)nt->OptionalHeader.ImageBase;
            } else if ((e >> 12) != 0) {
                printf("FAIL base relocation type %u\n", e >> 12);
                return NULL;
            }
        }
        i += bytes;
    }
    d = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (d.Size != 0) {
        PIMAGE_IMPORT_DESCRIPTOR m = (PIMAGE_IMPORT_DESCRIPTOR)(image + d.VirtualAddress);

        for (; m->Name != 0; m++) {
            REGISTER *names = (REGISTER *)(image + (m->OriginalFirstThunk ? m->OriginalFirstThunk : m->FirstThunk));
            REGISTER *slots = (REGISTER *)(image + m->FirstThunk);

            for (; *names != 0; names++, slots++) {
                const char *name = (const char *)(image + (ULONG)*names + 2);
                PVOID to = (PVOID)Unexpected;

                if (strcmp(name, "KeNumberProcessors") == 0) {
                    to = &processors;
                }
                *slots = (REGISTER)(size_t)to;
            }
        }
    }
    *Headers = (PIMAGE_NT_HEADERS)(image + ((PIMAGE_DOS_HEADER)image)->e_lfanew);
    return image;
}

#if !defined(_M_AMD64) && !defined(_AMD64_)
/* A call with known values in the registers a __stdcall routine keeps:
 * FALSE when it changed one of them or left the stack at another place. */
static ULONG result;
static BOOL Kept(PVOID Routine, int Count, const ULONG *Arguments)
{
    static ULONG at, after, savedEbp;
    static ULONG b, s, d;
    static PVOID routine;
    static int count;
    static const ULONG *arguments;

    routine = Routine;
    count = Count;
    arguments = Arguments;
    __asm {
        push ebx
        push esi
        push edi
        mov savedEbp, ebp
        mov at, esp
        mov ecx, count
        mov eax, arguments
    more:
        dec ecx
        js go
        push dword ptr [eax + ecx * 4]
        jmp more
    go:
        mov ebx, 11111111h
        mov esi, 22222222h
        mov edi, 33333333h
        call routine
        mov after, esp
        mov esp, at
        mov result, eax
        mov b, ebx
        mov s, esi
        mov d, edi
        cmp ebp, savedEbp
        je good
        mov b, 0
    good:
        mov ebp, savedEbp
        pop edi
        pop esi
        pop ebx
    }
    return at == after && b == 0x11111111 && s == 0x22222222 && d == 0x33333333;
}
#endif

int main(int argc, char **argv)
{
    PIMAGE_NT_HEADERS nt = NULL;
    unsigned char *image;
    PRIM_TABLE t;
    LONG v;
    ULONG low, high, r;
    volatile ULONG reg[4];
    ADD_VECTORED add;
    size_t one = 1;

    if (argc != 2) {
        printf("usage: primload <image>\n");
        return 2;
    }
    image = Map(argv[1], &nt);
    if (image == NULL) {
        printf("FAIL %s cannot be mapped\n", argv[1]);
        return 2;
    }
    add = (ADD_VECTORED)GetProcAddress(GetModuleHandleA("kernel32.dll"), "AddVectoredExceptionHandler");
    if (add == NULL || add(1, Handler) == NULL) {
        printf("FAIL no vectored exception handler here\n");
        return 2;
    }
    SetThreadAffinityMask(GetCurrentThread(), (DWORD)one);
    memset(&t, 0, sizeof(t));
    r = ((ULONG (__stdcall *)(PVOID, PVOID))(image + nt->OptionalHeader.AddressOfEntryPoint))(&t, NULL);
    CHECK(r == 0);

    v = 5;
    CHECK(t.Cas(&v, 9, 5) == 5 && v == 9);
    CHECK(t.Cas(&v, 11, 5) == 9 && v == 9);
    CHECK(t.Cas(&v, -2, 9) == 9 && v == -2);
    CHECK(t.Xchg(&v, 0x12345678) == -2 && v == 0x12345678);
    reg[0] = 0x11111111; reg[1] = 0xA1B2C3D4; reg[2] = 0x22222222; reg[3] = 0;
    CHECK(t.MmioRead(&reg[1]) == 0xA1B2C3D4);
    t.MmioWrite(&reg[1], 0x01020304);
    CHECK(reg[0] == 0x11111111 && reg[1] == 0x01020304 && reg[2] == 0x22222222);
    CHECK(t.SignatureLength() == strlen("msi4nt 1 (c) 2026 Yeo Kheng Meng"));

    memset((void *)reg, 0xFF, sizeof(reg));
    t.Zero((PVOID)reg, 12);
    CHECK(reg[0] == 0 && reg[1] == 0 && reg[2] == 0 && reg[3] == 0xFFFFFF01);

    eventCount = 0;
    CHECK(t.InByte(0x4D0) == 0x81);
    CHECK(eventCount == 1 && Event(0, 'i', 0x4D0, 1, 0));

    eventCount = 0;
    low = high = 0;
    CHECK(t.ApicBase(&low, &high) == 1);
    CHECK(low == 0xFEE00000UL && high == MSR_HIGH);
    CHECK(eventCount == 1 && Event(0, 'm', 0x1B, 0, 0));

    if (t.HaveCpuid != NULL) {
        CHECK(t.HaveCpuid() == 1);
    }
#if !defined(_M_AMD64) && !defined(_AMD64_)
    if (t.Cpuid != NULL) {
        ULONG a = 0, dd = 0, a2 = 0, d2 = 0, args[5];

        __asm {
            push ebx
            mov eax, 1
            xor ecx, ecx
            _emit 0x0F
            _emit 0xA2
            mov a, eax
            mov dd, edx
            pop ebx
        }
        t.Cpuid(1, &a2, &d2);
        CHECK(a == a2 && dd == d2);
        args[0] = 1; args[1] = (ULONG)&a2; args[2] = (ULONG)&d2;
        CHECK(Kept((PVOID)t.Cpuid, 3, args));
        CHECK(Kept((PVOID)t.HaveCpuid, 0, args) && result == 1);
        args[0] = (ULONG)&reg[0]; args[1] = 12;
        CHECK(Kept((PVOID)t.Zero, 2, args));
        v = 1;
        args[0] = (ULONG)&v; args[1] = 2; args[2] = 1;
        CHECK(Kept((PVOID)t.Cas, 3, args) && v == 2 && result == 1);
        args[0] = (ULONG)&v; args[1] = 3;
        CHECK(Kept((PVOID)t.Xchg, 2, args) && v == 3 && result == 2);
        args[0] = (ULONG)&a2; args[1] = (ULONG)&d2;
        CHECK(Kept((PVOID)t.ApicBase, 2, args));
        if (t.PortIo != NULL) {
            args[0] = 0x80001000; args[1] = 0xCFC; args[2] = 4; args[3] = 1; args[4] = 0;
            CHECK(Kept((PVOID)t.PortIo, 5, args) && result == IN_ANSWER);
        }
    }
#endif
    if (t.PortIo != NULL) {
        static const ULONG widths[3] = { 4, 2, 1 };
        static const ULONG masks[3] = { 0xFFFFFFFF, 0xFFFF, 0xFF };
        int k;

        for (k = 0; k < 3; k++) {
            eventCount = 0;
            r = t.PortIo(0x80001844, 0xCFE, widths[k], 1, 0x55555555);
            CHECK(r == (IN_ANSWER & masks[k]));
            CHECK(eventCount == 2 && Event(0, 'o', 0xCF8, 4, 0x80001844) &&
                  Event(1, 'i', 0xCFE, widths[k], 0));
            eventCount = 0;
            t.PortIo(0x80001848, 0xCFD, widths[k], 0, 0xCAFEF00D);
            CHECK(eventCount == 2 && Event(0, 'o', 0xCF8, 4, 0x80001848) &&
                  Event(1, 'o', 0xCFD, widths[k], 0xCAFEF00D & masks[k]));
        }
    }
    if (t.PicEnd != NULL) {
        ULONG *apic = (ULONG *)calloc(1, 4096);

        /* vector B1h: ISR register 5 (APIC offset 150h), bit 17 */
        CHECK(apic != NULL);
        apic[0xB0 / 4] = 0x77777777;
        eventCount = 0;
        r = t.PicEnd(apic, 0xB1, 1);
        CHECK(apic[0xB0 / 4] == 0x77777777);    /* nothing in service: no EOI */
        CHECK(eventCount == 1 && Event(0, 'c', 0, 0, 0));
        apic[0x150 / 4] = 1UL << 17;
        CHECK(t.PicEnd(apic, 0xB1, 0) != r);
        CHECK(apic[0xB0 / 4] == 0x77777777);    /* asked to read only */
        CHECK(t.PicEnd(apic, 0xB1, 1) != r);
        CHECK(apic[0xB0 / 4] == 0);
        free(apic);
    }
    if (t.CliSti != NULL) {
        eventCount = 0;
        t.CliSti();
        CHECK(eventCount == 2 && Event(0, 'c', 0, 0, 0) && Event(1, 's', 0, 0, 0));
    }
    if (t.Processors != NULL) {
        CHECK(t.Processors() == 7);             /* three processors */
        processors = 32;
        CHECK(t.Processors() == 0xFFFFFFFF);
    }
    printf("primload: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
