/* Offers scripts functions of mixed shapes (assets/script-api.json, written by
 * the test's CMake), which the test calls through the port's typed calls. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

#include <string.h>

/* Every class in one call, the float between ints and the string last; its
 * export is named as TGG_API names one */
static int mixed(int a, float b, int c, const char* s)
{
    return a * 1000 + (int) (b * 10.0f) * 100 + c * 10 + (int) strlen(s);
}
TGG_RECORD_(TGG_KIND_EXPORT, "mixed@1", mixed);

static float scale(float x, int by)
{
    return x * (float) by;
}
TGG_EXPORT(scale, scale);

static const char* pick(int i)
{
    return i == 0 ? "zero" : i == 1 ? "one" : NULL;
}
TGG_EXPORT(pick, pick);

static void note(const char* s)
{
    trace("o.note:%s", s);
}
TGG_EXPORT(note, note);
