/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * noname.c - does a file contain a name, as ASCII or as UTF-16 (little
 * endian)? test/build/run.cmd builds it for the host and uses it on every
 * image it links: an image built without MSI4NT_CALLER_AFFINITY must hold
 * no reference to KeRevertToUserAffinityThread, neither as an import nor
 * as a string for a resolver (design record 01, section 11.7), and one
 * built with it must. No image may name WkHostVouch. Default and hosted
 * images hold PsGetVersion as a resolver name; x86 images without
 * MSI4NT_CALLER_AFFINITY also hold KeGetCurrentProcessorNumber, while
 * amd64 and caller-affinity images must not (design record 12, section 3.1).
 *
 *   noname <file> <name> [utf16]      exit 0: absent; 1: present; 2: error
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    FILE *f;
    long size;
    unsigned char *b;
    size_t n, i, k, len;

    if ((argc != 3 && argc != 4) || (len = strlen(argv[2])) == 0) {
        fprintf(stderr, "noname <file> <name> [utf16]\n");
        return 2;
    }
    f = fopen(argv[1], "rb");
    if (f == NULL || fseek(f, 0, SEEK_END) != 0 || (size = ftell(f)) < 0 ||
        fseek(f, 0, SEEK_SET) != 0) {
        fprintf(stderr, "noname: cannot read %s\n", argv[1]);
        return 2;
    }
    b = (unsigned char *)malloc((size_t)size + 1);
    if (b == NULL || fread(b, 1, (size_t)size, f) != (size_t)size) {
        fprintf(stderr, "noname: cannot read %s\n", argv[1]);
        return 2;
    }
    fclose(f);
    n = (size_t)size;
    for (i = 0; i + len <= n; i++) {
        for (k = 0; k < len && b[i + k] == (unsigned char)argv[2][k]; k++) {
        }
        if (k == len && argc == 3) {
            return 1;                           /* ASCII */
        }
        if (i + 2 * len <= n) {
            for (k = 0; k < len && b[i + 2 * k] == (unsigned char)argv[2][k] &&
                        b[i + 2 * k + 1] == 0; k++) {
            }
            if (k == len) {
                return 1;                       /* UTF-16 */
            }
        }
    }
    return 0;
}
