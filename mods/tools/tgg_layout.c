/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg-layout <list>: a SHA-256 of each file `list` names (one path a line), as
 * "<64 hex digits> <path>" lines on stdout, for the game's layout id and the
 * mod API lock (TggSdk.cmake).
 *
 * A C source or header (.h, .c) is hashed as code: its comments taken out
 * and its whitespace collapsed, so a comment or a reformatted line that
 * changes no token keeps its hash. Every token, preprocessor lines included,
 * still counts: a changed name, number or macro is a new hash. Any other file
 * is hashed byte for byte.
 */
#include "internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct buf {
    char* s;
    size_t len, cap;
} buf;

static void put(buf* b, char c)
{
    if (b->len + 1 >= b->cap) {
        b->cap = b->cap ? b->cap * 2 : 4096;
        b->s = realloc(b->s, b->cap);
        if (b->s == NULL) {
            fputs("tgg-layout: out of memory\n", stderr);
            exit(1);
        }
    }
    b->s[b->len++] = c;
}

/* `in` as code: comments become a space; a run of whitespace with a newline
 * in it becomes one newline (a preprocessor line ends there), any other run
 * one space; blank lines and the space at a line's ends go. String and
 * character literals are kept as they are. */
static void normalize(const char* in, size_t n, buf* out)
{
    int pending = 0; /* 0 nothing, ' ' or '\n' */
    for (size_t i = 0; i < n;) {
        const char c = in[i];
        if (c == '/' && i + 1 < n && in[i + 1] == '*') {
            i += 2;
            while (i + 1 < n && !(in[i] == '*' && in[i + 1] == '/')) {
                pending = in[i] == '\n' ? '\n' : (pending ? pending : ' ');
                i++;
            }
            i += 2;
            pending = pending ? pending : ' ';
            continue;
        }
        if (c == '/' && i + 1 < n && in[i + 1] == '/') {
            while (i < n && in[i] != '\n') {
                i++;
            }
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v' || c == '\n') {
            if (c == '\n') {
                pending = '\n';
            } else if (!pending) {
                pending = ' ';
            }
            i++;
            continue;
        }
        if (pending) {
            /* No space at the start of the file or of a line */
            if (out->len > 0 && !(pending == ' ' && out->s[out->len - 1] == '\n')) {
                put(out, (char) pending);
            }
            pending = 0;
        }
        if (c == '"' || c == '\'') {
            put(out, in[i++]);
            while (i < n && in[i] != c && in[i] != '\n') {
                if (in[i] == '\\' && i + 1 < n) {
                    put(out, in[i++]);
                }
                put(out, in[i++]);
            }
            if (i < n && in[i] == c) {
                put(out, in[i++]);
            }
            continue;
        }
        put(out, in[i++]);
    }
}

static int is_code(const char* path)
{
    const size_t n = strlen(path);
    return n > 2 && path[n - 2] == '.' && (path[n - 1] == 'h' || path[n - 1] == 'c');
}

static int hash_file(const char* path, char hex[65])
{
    FILE* f = fopen(path, "rb");
    if (f == NULL) {
        return -1;
    }
    buf raw = {0};
    char chunk[65536];
    size_t got;
    while ((got = fread(chunk, 1, sizeof chunk, f)) > 0) {
        for (size_t i = 0; i < got; i++) {
            put(&raw, chunk[i]);
        }
    }
    fclose(f);
    tgg_sha256 s;
    tgg_sha256_init(&s);
    if (is_code(path)) {
        buf code = {0};
        normalize(raw.s != NULL ? raw.s : "", raw.len, &code);
        tgg_sha256_update(&s, code.s != NULL ? code.s : "", code.len);
        free(code.s);
    } else {
        tgg_sha256_update(&s, raw.s != NULL ? raw.s : "", raw.len);
    }
    free(raw.s);
    uint8_t digest[32];
    tgg_sha256_final(&s, digest);
    for (int i = 0; i < 32; i++) {
        snprintf(hex + 2 * i, 3, "%02x", digest[i]);
    }
    return 0;
}

int main(int argc, char** argv)
{
    if (argc != 2) {
        fputs("usage: tgg-layout <file listing one path a line>\n", stderr);
        return 2;
    }
    FILE* list = fopen(argv[1], "r");
    if (list == NULL) {
        fprintf(stderr, "tgg-layout: can't read %s\n", argv[1]);
        return 1;
    }
    char path[4096];
    int failed = 0;
    while (fgets(path, sizeof path, list) != NULL) {
        path[strcspn(path, "\r\n")] = '\0';
        if (path[0] == '\0') {
            continue;
        }
        char hex[65];
        if (hash_file(path, hex) != 0) {
            fprintf(stderr, "tgg-layout: can't read %s\n", path);
            failed = 1;
            continue;
        }
        printf("%s %s\n", hex, path);
    }
    fclose(list);
    return failed;
}
