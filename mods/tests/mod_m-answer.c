/* Replaces what the built-in module test.builtin replaces -> refused whole. */
#include "host.h"
#include "tgg/game/hooks.h"
#include "tgg/mod.h"

static int answer_zero(int x)
{
    return 0;
}
TGG_REPLACE(answer, answer_zero);
