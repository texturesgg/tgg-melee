/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The tgg beside the game, and a little JSON for the lines it prints. */
#ifndef TGG_CLI_H
#define TGG_CLI_H

typedef enum { J_NULL, J_BOOL, J_NUM, J_STR, J_ARR, J_OBJ } jtype;

typedef struct jval {
    jtype type;
    double num;
    char* str;          /* J_STR */
    char* key;          /* in an object */
    struct jval* child; /* J_ARR, J_OBJ: the first member */
    struct jval* next;
} jval;

/* Parses one JSON value at *p, advancing it; NULL when it isn't one. Call
 * with depth 0. */
jval* jparse(const char** p, int depth);
void jfree(jval* v);
/* An object's member, NULL when there's none */
const jval* jget(const jval* obj, const char* key);
/* An object's string or number member, NULL or 0 when it isn't one */
const char* jstr(const jval* obj, const char* key);
double jnum(const jval* obj, const char* key);

/* tgg: TGG_CLI, else the one beside the game, else whichever is on PATH.
 * The caller frees it. */
char* tgg_path(void);

#endif
