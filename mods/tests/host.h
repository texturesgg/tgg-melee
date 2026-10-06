/* The test host's "game": functions mods hook, and a trace they append to. */
#ifndef TGG_TEST_HOST_H
#define TGG_TEST_HOST_H

/* Ten integer arguments: four of them travel on the stack. The weights
 * catch any argument that arrives in the wrong place. */
long add_many(long a, long b, long c, long d, long e, long f, long g, long h, long i, long j);
/* Mixed float, double and integer arguments and a double result. */
double mix(float a, double b, int c, float d);

void trace(const char* fmt, ...);

/* A variable of the game, which mods read and write. */
extern int g_counter;

/* More than 16 bytes: returned through a hidden pointer. */
typedef struct {
    long v[5];
} big;
big make_big(long x);

/* Calls game.c's static bump(x) twice, one call inlined. */
int call_bump(int x);

/* Returns x + 1. */
int answer(int x);
/* Not hooked by any test mod; the game stores a pointer to it, and a function takes a callback. */
int plain(int x);
extern int (*g_stored)(int);
int apply(int (*cb)(int), int x);

/* Calls game.c's static scaled(x), which multiplies by game.c's static
 * level. */
int call_static(int x);
/* game2.c's own static level. */
int game2_level(void);

#define WEIGHTED(a, b, c, d, e, f, g, h, i, j)                                 \
    ((a) + 2 * (b) + 3 * (c) + 4 * (d) + 5 * (e) + 6 * (f) + 7 * (g) +         \
        8 * (h) + 9 * (i) + 10 * (j))

#endif
