/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
/*
 * quotes.c - checks that every code block a guide quotes from a sample
 * is the sample's text, line for line.
 *
 *   quotes <repository root> <guide.md> [<guide.md> ...]
 *
 * In a guide, a quoted block is a line
 *
 *   <!-- sample: <path from the root> <name> -->
 *
 * followed at once by a fenced code block. In the sample, the region
 * <name> is every line between a line holding "guide-begin <name>" and
 * one holding "guide-end <name>" (in a comment: C or assembly), without
 * lines that hold another region's marker. A block that differs from
 * its region, a region that is missing or given twice, or a marker line
 * not followed by a fence fails the run (exit code 1). The build of the
 * guide's samples runs this after compiling them, so a sample that the
 * guide quotes cannot change without the guide.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define QLINE  512
#define QLINES 2000

static char *q_lines[QLINES];
static int q_count;

static void q_trim(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r'))
        s[--n] = 0;
}

static char *q_dup(const char *s)
{
    char *d = (char *)malloc(strlen(s) + 1);
    if (d == 0) {
        fprintf(stderr, "quotes: out of memory\n");
        exit(2);
    }
    strcpy(d, s);
    return d;
}

/* The lines of one file, into q_lines; 0 when it cannot be read. */
static int q_load(const char *path)
{
    FILE *f = fopen(path, "rb");
    char b[QLINE];
    int i;

    for (i = 0; i < q_count; i++)
        free(q_lines[i]);
    q_count = 0;
    if (f == 0)
        return 0;
    while (fgets(b, sizeof(b), f) != 0) {
        if (q_count == QLINES) {
            fprintf(stderr, "quotes: %s has more than %d lines\n", path, QLINES);
            exit(2);
        }
        q_trim(b);
        q_lines[q_count++] = q_dup(b);
    }
    fclose(f);
    return 1;
}

/* Does line s hold the marker word followed by exactly name? */
static int q_marker(const char *s, const char *word, const char *name)
{
    const char *p = strstr(s, word);
    size_t n = strlen(name);

    if (p == 0)
        return 0;
    p += strlen(word);
    if (*p != ' ')
        return 0;
    p++;
    if (strncmp(p, name, n) != 0)
        return 0;
    p += n;
    return *p == 0 || *p == ' ' || *p == '*';
}

/* The region <name> of the sample at root\path, as a list of lines in
   *out (n lines); 0 when the file or the region is missing. */
static int q_region(const char *root, const char *path, const char *name, char ***out, int *n)
{
    char full[QLINE * 2];
    int i, begin = -1, end = -1, k = 0;
    char **r;

    if (strlen(root) + strlen(path) + 2 > sizeof(full))
        return 0;
    sprintf(full, "%s\\%s", root, path);
    for (i = 0; full[i]; i++)
        if (full[i] == '/')
            full[i] = '\\';
    if (!q_load(full))
        return 0;
    for (i = 0; i < q_count; i++) {
        if (q_marker(q_lines[i], "guide-begin", name)) {
            if (begin >= 0)
                return 0;
            begin = i;
        } else if (q_marker(q_lines[i], "guide-end", name)) {
            if (end >= 0)
                return 0;
            end = i;
        }
    }
    if (begin < 0 || end <= begin)
        return 0;
    r = (char **)malloc(sizeof(char *) * (end - begin + 1));
    if (r == 0)
        return 0;
    for (i = begin + 1; i < end; i++)
        if (strstr(q_lines[i], "guide-begin ") == 0 && strstr(q_lines[i], "guide-end ") == 0)
            r[k++] = q_dup(q_lines[i]);
    *out = r;
    *n = k;
    return 1;
}

static int q_guide(const char *root, const char *md)
{
    FILE *f = fopen(md, "rb");
    char b[QLINE], path[QLINE], name[QLINE];
    int line = 0, bad = 0, quotes = 0;

    if (f == 0) {
        fprintf(stderr, "quotes: cannot read %s\n", md);
        return 1;
    }
    while (fgets(b, sizeof(b), f) != 0) {
        char **want;
        int nwant, i, at, differs;

        line++;
        q_trim(b);
        if (strncmp(b, "<!-- sample: ", 13) != 0)
            continue;
        at = line;
        if (sscanf(b + 13, "%511s %511s", path, name) != 2) {
            fprintf(stderr, "%s:%d: a sample line needs a path and a name\n", md, at);
            bad = 1;
            continue;
        }
        if (!q_region(root, path, name, &want, &nwant)) {
            fprintf(stderr, "%s:%d: no single region %s in %s\n", md, at, name, path);
            bad = 1;
            continue;
        }
        if (fgets(b, sizeof(b), f) == 0 || (line++, q_trim(b), strncmp(b, "```", 3) != 0)) {
            fprintf(stderr, "%s:%d: a sample line must be followed by a code fence\n", md, at);
            bad = 1;
            continue;
        }
        differs = 0;
        for (i = 0;; i++) {
            if (fgets(b, sizeof(b), f) == 0) {
                fprintf(stderr, "%s:%d: the code block does not end\n", md, at);
                return 1;
            }
            line++;
            q_trim(b);
            if (strcmp(b, "```") == 0)
                break;
            if (!differs && (i >= nwant || strcmp(b, want[i]) != 0)) {
                fprintf(stderr, "%s:%d: differs from %s region %s at its line %d\n", md, line, path,
                        name, i + 1);
                bad = differs = 1;
            }
        }
        if (!differs && i != nwant) {
            fprintf(stderr, "%s:%d: ends before %s region %s does\n", md, line, path, name);
            bad = 1;
        }
        for (i = 0; i < nwant; i++)
            free(want[i]);
        free(want);
        quotes++;
    }
    fclose(f);
    printf("quotes: %s: %d quoted block(s)%s\n", md, quotes, bad ? ", NOT the samples' text" : ", as in the samples");
    return bad;
}

int main(int argc, char **argv)
{
    int i, bad = 0;

    if (argc < 3) {
        fprintf(stderr, "usage: quotes <repository root> <guide.md> ...\n");
        return 2;
    }
    for (i = 2; i < argc; i++)
        bad |= q_guide(argv[1], argv[i]);
    return bad ? 1 : 0;
}
