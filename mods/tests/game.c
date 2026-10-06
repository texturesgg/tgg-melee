/* The test port's game: functions mods hook, and a trace they append to.
 * tgg_mod_game gives these functions their entry pads. */
#include "host.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

char g_trace[1024];
int g_counter = 100;

void trace(const char* fmt, ...)
{
    char item[128];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(item, sizeof item, fmt, ap);
    va_end(ap);
    strncat(g_trace, item, sizeof g_trace - strlen(g_trace) - 2);
    strcat(g_trace, ";");
}

int answer(int x)
{
    return x + 1;
}

long add_many(
    long a, long b, long c, long d, long e, long f, long g, long h, long i, long j)
{
    const long sum = WEIGHTED(a, b, c, d, e, f, g, h, i, j);
    trace("orig:%ld", sum);
    return sum;
}

double mix(float a, double b, int c, float d)
{
    return a * 1000 + b * 100 + c * 10 + d;
}

/* Statics: reached by "game.c:name". noipa keeps scaled out of line and
 * under its own name, as a hookable static has to be. */
static int level = 2;

static __attribute__((noipa)) int scaled(int x)
{
    trace("scaled:%d", x * level);
    return x * level;
}

int call_static(int x)
{
    return scaled(x);
}

/* Written somewhere, like real game state, so the compiler keeps level. */
void set_level(int value)
{
    level = value;
}

/* Returns a struct through a hidden pointer: five longs. */
big make_big(long x)
{
    big b = {{x, x + 1, x + 2, x + 3, x + 4}};
    return b;
}

/* Always inlined into call_bump, but its address is taken too, so it keeps
 * an out-of-line body a hook can reach. */
static inline __attribute__((always_inline)) int bump(int x)
{
    return x + 1;
}

int (*volatile g_bump)(int) = bump;

/* Inlined everywhere: no body, so no symbol. */
static inline __attribute__((always_inline)) int twice(int x)
{
    return 2 * x;
}

static volatile int g_sink;

int call_bump(int x)
{
    g_sink = twice(x);
    return bump(x) + g_bump(x);
}

/* A pointer the game stores, and a function that takes a callback. */
int plain(int x)
{
    return x + 5;
}

int (*g_stored)(int) = plain;

int apply(int (*cb)(int), int x)
{
    return cb(x);
}
