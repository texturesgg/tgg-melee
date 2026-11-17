/* The test game's executable: it loads the mods the way the port's main
 * does, then checks what loaded and how hooks behave. */
#include "host.h"

#include "tgg/internal/emit.h"
#include "tgg_mods.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* AArch64 returns a struct in memory through x8, which no argument uses, so a
 * before or after hook on make_big sees its arguments as they are: s-sret loads,
 * and its after hook runs where make_big is called. On x86-64 the hidden pointer
 * takes the first argument's place, and s-sret is refused. */
#if defined(__aarch64__)
#define SRET_HOOKED 1
#define SRET_AFTER "s.after;"
#else
#define SRET_HOOKED 0
#define SRET_AFTER ""
#endif

extern char g_trace[1024];

static int failures;

static void expect(int ok, const char* what)
{
    if (!ok) {
        fprintf(stderr, "FAIL: %s\n", what);
        failures++;
    }
}

static int index_of(const char* id)
{
    for (int i = 0; i < tgg_mods_count(); i++) {
        if (strcmp(tgg_mods_id(i), id) == 0 && !tgg_mods_refused(i)) {
            return i;
        }
    }
    return -1;
}

static int counted(const char* id)
{
    const int i = index_of(id);
    return i >= 0 && tgg_mods_counted(i);
}

static int loaded(const char* id)
{
    const int* order;
    const int n = tgg_mods_order(&order);
    for (int i = 0; i < n; i++) {
        if (strcmp(tgg_mods_id(order[i]), id) == 0) {
            return i;
        }
    }
    return -1;
}

/* What o-offers offers scripts, called as a script's call would be */
static void check_script_api(void)
{
    const tgg_mods_script_fn* fns;
    const int n = tgg_mods_script_api("test.o-offers", &fns);
    expect(n == 4, "a mod's assets/script-api.json is read: 4 functions");
    if (n != 4) {
        return;
    }
    expect(strcmp(fns[0].name, "mixed") == 0 && fns[0].returns == 'i' &&
               strcmp(fns[0].params, "ifbs") == 0 && strcmp(fns[0].param_names[3], "s") == 0 &&
               fns[3].returns == 'v',
           "the table's names and types are read");
    tgg_native_value a[TGG_SCRIPT_API_PARAMS] = {{0}};
    tgg_native_value out = {0};
    a[0].i = 7;
    a[1].f = 2.5f;
    a[2].i = 1;
    a[3].s = "abc";
    expect(tgg_mods_script_call(&fns[0], a, &out) && out.i == 7000 + 2500 + 10 + 3,
           "an int, float, int and string reach the function in place, and the int comes back");
    a[0].f = 1.5f;
    a[1].i = 3;
    expect(tgg_mods_script_call(&fns[1], a, &out) && out.f == 4.5f, "a float comes back");
    a[0].i = 1;
    expect(tgg_mods_script_call(&fns[2], a, &out) && out.s != NULL && strcmp(out.s, "one") == 0,
           "a string comes back");
    a[0].i = 5;
    expect(tgg_mods_script_call(&fns[2], a, &out) && out.s == NULL, "a NULL string comes back");
    a[0].s = "hi";
    expect(tgg_mods_script_call(&fns[3], a, &out) && strstr(g_trace, "o.note:hi;") != NULL,
           "a function with no result runs");
    expect(tgg_mods_script_api("test.q-badapi", &fns) < 0 && tgg_mods_script_api("test.nobody", &fns) < 0,
           "a mod with a wrong script-api.json is refused, and a missing mod offers nothing");
    expect(tgg_mods_script_api("test.e-core", &fns) == 0 && tgg_mods_script_api("test.0-core", &fns) == 0,
           "a counted mod offers scripts nothing, and a mod without a table offers nothing");
}

int main(int argc, char** argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: tgg-mods-test <mods dir>\n");
        return 2;
    }
#ifdef _WIN32
    _putenv_s("TGG_TEST_OFF", "off");
#else
    setenv("TGG_TEST_OFF", "off", 1);
#endif
    tgg_mods_scan(argv[1]);
    /* What the port's host does for a file that can affect play */
    for (int i = 0; i < tgg_mods_count(); i++) {
        if (strcmp(tgg_mods_id(i), "test.n-stage") == 0) {
            tgg_mods_mark_counted(i, "files that can affect play");
        }
    }
    tgg_mods_resolve();
    tgg_mods_allow_skip(true);
    tgg_mods_load();
    tgg_mods_init();

    fprintf(stderr, "init trace: %s\n", g_trace);
    expect(strcmp(g_trace, "core.init;e.init;aa.init:42;" SRET_AFTER "x:eq=0,game=1,cb=15,sf=6;") == 0,
        "a mod loads after the mod it depends on, its import set before its init; a refused "
        "mod's library never loads; the mod first by id inits first");
    expect(loaded("test.e-core") >= 0 && loaded("test.e-core") < loaded("test.aa-user"),
        "a dependency loads first");
    expect(loaded("test.a-stack") == 1 && loaded("test.d-stack") > loaded("test.a-stack"),
        "mods load in id order");
    expect(loaded("test.b-conflict") < 0 && loaded("test.c-layout") < 0 &&
               loaded("test.f-orphan") < 0 && loaded("test.h-ambiguous") < 0 &&
               loaded("test.i-dependent") < 0 && loaded("test.l-noevent") < 0 &&
               loaded("test.m-answer") < 0,
        "conflicting mods, mods built for another layout, mods with a missing import or an "
        "unknown event, and mods depending on a refused mod are refused");
    expect(loaded("test.j-skin") >= 0, "a mod of files alone loads, with no library");
    expect(loaded("test.y-stable") >= 0,
        "a stable-tier mod, with no game layout, loads into a game with any layout");
    expect(counted("test.0-core") && counted("test.a-stack") && counted("test.k-events") &&
               counted("test.e-core"),
        "every mod with code is counted, whatever it does");
    expect(!counted("test.j-skin"), "a mod of files alone that can't affect play is free");
    expect(counted("test.n-stage"), "a mod of files alone with a file that affects play is counted");
    expect(counted("test.p-art"), "a mod a counted mod depends on is counted");
    int refused_netplay = 0;
    for (int i = 0; i < tgg_mods_count(); i++) {
        refused_netplay += strcmp(tgg_mods_id(i), "test.r-netplay") == 0 && tgg_mods_refused(i);
    }
    expect(refused_netplay == 1, "a manifest with the removed netplay field is refused");
    int sret_mod = -1;
    for (int i = 0; i < tgg_mods_count(); i++) {
        if (strcmp(tgg_mods_id(i), "test.s-sret") == 0) {
            sret_mod = i;
        }
    }
    if (SRET_HOOKED) {
        expect(sret_mod >= 0 && !tgg_mods_refused(sret_mod) && loaded("test.s-sret") >= 0,
            "an after hook on a function returning a struct in memory loads where that "
            "doesn't shift its arguments");
    } else {
        expect(sret_mod >= 0 && tgg_mods_refused(sret_mod) && loaded("test.s-sret") < 0 &&
                   strstr(tgg_mods_refusal(sret_mod), "make_big") != NULL &&
                   strstr(tgg_mods_refusal(sret_mod), "hidden pointer") != NULL &&
                   strstr(tgg_mods_refusal(sret_mod), "TGG_REPLACE") != NULL,
            "an after hook on a function returning a struct through a hidden pointer is "
            "refused, naming the function and TGG_REPLACE");
    }
    expect(loaded("test.t-sretrep") >= 0, "a replacement of such a function loads");
    const int inlined_mod = index_of("test.u-inlined");
    expect(inlined_mod >= 0 && tgg_mods_warning(inlined_mod) != NULL &&
               strstr(tgg_mods_warning(inlined_mod), "game.c:bump has 1 call site") != NULL,
        "a hook on a function with an inlined call site loads, with a warning that counts them");
    expect(tgg_mods_warning(index_of("test.a-stack")) == NULL,
        "a hook on a function nothing inlined gets no warning");
    int gone_mod = -1;
    for (int i = 0; i < tgg_mods_count(); i++) {
        if (strcmp(tgg_mods_id(i), "test.v-gone") == 0) {
            gone_mod = i;
        }
    }
    expect(gone_mod >= 0 && tgg_mods_refused(gone_mod) &&
               strstr(tgg_mods_refusal(gone_mod), "game.c:twice") != NULL &&
               strstr(tgg_mods_refusal(gone_mod), "no out-of-line body") != NULL,
        "a hook on a function the compiler inlined everywhere is refused, with the reason");
    expect(g_counter == 122,
        "a mod reaches a game function through a static initializer, and a game variable by "
        "value and by address, through slots the loader filled");
    expect(strstr(g_trace, "x:eq=0,game=1,cb=15,sf=6;") != NULL,
        "a game function in a mod is its jump: == against the game's pointer fails, TGG_GAME_FN "
        "matches; a callback reaches the game");
    g_trace[0] = '\0';

    long (*volatile through_pointer)(long, long, long, long, long, long, long, long, long, long) =
        add_many;

    const long sum = add_many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10);
    expect(sum == 385, "add_many returns the original's result");
    expect(strcmp(g_trace, "a.before:385;d.before:385;orig:385;a.after:385;") == 0,
        "before hooks in mod order, the original, then after hooks, each with every argument");
    fprintf(stderr, "trace: %s\n", g_trace);

    g_trace[0] = '\0';
    through_pointer(10, 9, 8, 7, 6, 5, 4, 3, 2, 1);
    expect(strcmp(g_trace, "a.before:220;d.before:220;orig:220;a.after:220;") == 0,
        "a call through a function pointer is hooked too");

    const double m = mix(1.5f, 2.25, 3, 4.5f);
    expect(answer(5) == 16, "a replacement runs and calls the original");
    expect(m == 1759.75, "the replacement runs, calls the original, and its result returns");

    g_trace[0] = '\0';
    expect(call_static(5) == 15 && strcmp(g_trace, "scaled:15;g.after:5;") == 0,
        "a static function is hooked and static data written, by file:name");
    expect(game2_level() == 7, "a static named in another file is left alone");

    g_trace[0] = '\0';
    expect(make_big(7).v[0] == 0 && make_big(7).v[4] == 0,
        "the replacement of a struct-returning function runs");
    expect(call_bump(5) == 12 && strcmp(g_trace, SRET_AFTER SRET_AFTER "u.before:5;") == 0,
        "a hook on a partly inlined function sees the calls that reach it, not the inlined one");

    expect(strlen(tgg_mods_set_id()) == 16, "the counted mods give a mod-set id");
    const char* profile = tgg_mod_set_profile();
    expect(strstr(profile, "\"game\": {\"name\": \"test-game\", \"version\": \"1.0.0\"") != NULL &&
               strstr(profile, "{\"id\": \"test.a-stack\"") != NULL &&
               strstr(profile, "\"id\": \"test.0-core\"") != NULL &&
               strstr(profile, "\"id\": \"test.j-skin\"") == NULL,
        "the profile names the game and the counted mods");

    g_trace[0] = '\0';
    tgg_damage dmg = {5.0f, TGG_NO_FIGHTER};
    tgg_run_fighter_damage(TGG_NO_FIGHTER, &dmg);
    expect(dmg.amount == 10.0f && strcmp(g_trace, "k.damage:5;") == 0,
        "an event reaches its subscriber, which can change what it's given");
    g_trace[0] = '\0';
    tgg_mods_set_resim(true);
    tgg_emit_frame();
    tgg_mods_set_resim(false);
    tgg_emit_frame();
    expect(strcmp(g_trace, "k.frame;") == 0, "a PRESENT event doesn't run while frames are re-run");
    tgg_run_match_start(NULL);
    const int during = tgg_in_match();
    tgg_emit_match_end();
    expect(during && !tgg_in_match(), "tgg_in_match is set from match_start to match_end");

    const tgg_state_region* state;
    const int n_state = tgg_mods_state(&state);
    expect(n_state == 4 && strcmp(state[0].name, "tgg:in_match") == 0 &&
               strcmp(state[1].name, "test.0-core:calls") == 0 &&
               *(const long*) state[1].ptr == 2 &&
               strcmp(state[2].name, "test.a-stack:calls") == 0 &&
               state[2].len == sizeof(long) && *(const long*) state[2].ptr == 2 &&
               strcmp(state[3].name, "test.y-stable:frames") == 0,
        "an accepted mod's declared state is listed, a refused mod's is not");

    /* The synctest's per-mod check: one mod's hooks and handlers are skipped */
    g_trace[0] = '\0';
    tgg_mods_set_skip(index_of("test.a-stack"));
    add_many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10);
    expect(strcmp(g_trace, "d.before:385;orig:385;") == 0,
        "a skipped mod's before and after hooks are not called, the others' are");
    expect(mix(1.5f, 2.25, 3, 4.5f) == 1759.5,
        "a skipped mod's replacement is not called: the original runs");
    expect(*(const long*) state[2].ptr == 2, "a skipped mod's state is left alone");
    tgg_mods_set_skip(index_of("test.0-core"));
    expect(answer(5) == 6, "a skipped mod's replacement of another function is not called either");
    tgg_mods_set_skip(index_of("test.k-events"));
    tgg_damage skipped = {5.0f, TGG_NO_FIGHTER};
    tgg_run_fighter_damage(TGG_NO_FIGHTER, &skipped);
    expect(skipped.amount == 5.0f, "a skipped mod's event handler is not called");
    tgg_mods_set_skip(-1);
    expect(answer(5) == 16 && mix(1.5f, 2.25, 3, 4.5f) == 1759.75,
        "everything is called again once no mod is skipped");
    check_script_api();

    if (failures == 0) {
        fprintf(stderr, "PASS\n");
    }
    return failures == 0 ? 0 : 1;
}

/* tgg/mod.h: the build the game reports; the game's host gives the real one */
const char* tgg_game_build(void)
{
    return "test-game 1.0.0 0123456789abcdef";
}
