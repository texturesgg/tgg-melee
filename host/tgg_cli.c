/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Running the tgg beside the game and reading the JSON lines it prints with
 * --machine: restart.c (tgg profile prepare) and account.c (tgg account
 * ticket).
 */
#include "tgg_cli.h"

#include "host.h"
#include "platform.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define EXE_SUFFIX ".exe"
#else
#define EXE_SUFFIX ""
#endif

/* ---- A little JSON, enough for tgg's lines ------------------------------------ */

void jfree(jval* v)
{
    while (v != NULL) {
        jval* next = v->next;
        jfree(v->child);
        free(v->str);
        free(v->key);
        free(v);
        v = next;
    }
}

static void jws(const char** p)
{
    while (isspace((unsigned char) **p)) {
        (*p)++;
    }
}

static char* jstring(const char** p)
{
    if (**p != '"') {
        return NULL;
    }
    (*p)++;
    size_t cap = 32, n = 0;
    char* s = malloc(cap);
    while (s != NULL && **p != '"' && **p != '\0') {
        char c = *(*p)++;
        if (c == '\\') {
            c = *(*p)++;
            switch (c) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'u': {
                unsigned code = 0;
                for (int i = 0; i < 4 && isxdigit((unsigned char) **p); i++) {
                    const char h = *(*p)++;
                    code = code * 16 + (unsigned) (isdigit((unsigned char) h) ? h - '0' : (tolower(h) - 'a' + 10));
                }
                c = code < 0x80 ? (char) code : '?';
                break;
            }
            case '\0': free(s); return NULL;
            default: break; /* \" \\ \/ */
            }
        }
        if (n + 2 > cap) {
            cap *= 2;
            char* grown = realloc(s, cap);
            if (grown == NULL) {
                free(s);
                return NULL;
            }
            s = grown;
        }
        s[n++] = c;
    }
    if (s == NULL || **p != '"') {
        free(s);
        return NULL;
    }
    (*p)++;
    s[n] = '\0';
    return s;
}

jval* jparse(const char** p, int depth)
{
    jws(p);
    if (depth > 16) {
        return NULL;
    }
    jval* v = calloc(1, sizeof *v);
    if (v == NULL) {
        return NULL;
    }
    if (**p == '{' || **p == '[') {
        const int obj = **p == '{';
        v->type = obj ? J_OBJ : J_ARR;
        (*p)++;
        jws(p);
        jval** tail = &v->child;
        if (**p == (obj ? '}' : ']')) {
            (*p)++;
            return v;
        }
        for (;;) {
            char* key = NULL;
            if (obj) {
                jws(p);
                key = jstring(p);
                jws(p);
                if (key == NULL || **p != ':') {
                    free(key);
                    jfree(v);
                    return NULL;
                }
                (*p)++;
            }
            jval* member = jparse(p, depth + 1);
            if (member == NULL) {
                free(key);
                jfree(v);
                return NULL;
            }
            member->key = key;
            *tail = member;
            tail = &member->next;
            jws(p);
            if (**p == ',') {
                (*p)++;
                continue;
            }
            if (**p == (obj ? '}' : ']')) {
                (*p)++;
                return v;
            }
            jfree(v);
            return NULL;
        }
    }
    if (**p == '"') {
        v->type = J_STR;
        v->str = jstring(p);
        if (v->str == NULL) {
            free(v);
            return NULL;
        }
        return v;
    }
    if (strncmp(*p, "true", 4) == 0 || strncmp(*p, "false", 5) == 0) {
        v->type = J_BOOL;
        v->num = **p == 't';
        *p += **p == 't' ? 4 : 5;
        return v;
    }
    if (strncmp(*p, "null", 4) == 0) {
        *p += 4;
        return v;
    }
    char* end;
    v->num = strtod(*p, &end);
    if (end == *p) {
        free(v);
        return NULL;
    }
    v->type = J_NUM;
    *p = end;
    return v;
}

const jval* jget(const jval* obj, const char* key)
{
    if (obj == NULL || obj->type != J_OBJ) {
        return NULL;
    }
    for (const jval* m = obj->child; m != NULL; m = m->next) {
        if (strcmp(m->key, key) == 0) {
            return m;
        }
    }
    return NULL;
}

const char* jstr(const jval* obj, const char* key)
{
    const jval* v = jget(obj, key);
    return v != NULL && v->type == J_STR ? v->str : NULL;
}

double jnum(const jval* obj, const char* key)
{
    const jval* v = jget(obj, key);
    return v != NULL && v->type == J_NUM ? v->num : 0;
}

/* ---- Running tgg ---------------------------------------------------------------- */

/* tgg: TGG_CLI, else the one beside the game, else whichever is on PATH */
char* tgg_path(void)
{
    const char* env = getenv("TGG_CLI");
    if (env != NULL && env[0] != '\0') {
        return strdup(env);
    }
    char* dir = host_exe_dir();
    if (dir != NULL) {
        const size_t n = strlen(dir) + sizeof "tgg" EXE_SUFFIX;
        char* path = malloc(n);
        if (path != NULL) {
            snprintf(path, n, "%stgg" EXE_SUFFIX, dir);
            FILE* f = fopen(path, "rb");
            if (f != NULL) {
                fclose(f);
                free(dir);
                return path;
            }
            free(path);
        }
        free(dir);
    }
    return strdup("tgg");
}

