/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The session (tgg/session.h): offline a session of one; with a netplay mod's
 * provider, several games in lockstep. A shared screen's frame runs here:
 * offline every displayed frame, in a session once every player's menu input
 * for the tick is in. Each game sends its input DELAY ticks ahead, so a round
 * trip shorter than that never holds a frame; the first DELAY ticks have no
 * input. The tick count lasts the whole session, across matches, so the games
 * stay in step whenever a shared screen is shown.
 *
 * Every 30 shared ticks, and at every match a shared screen starts, each game
 * posts a hash of each gameplay script's state and of the session's random
 * numbers. A game whose hashes differ from another's ends the mode, naming the
 * mod, as a fault in shared code does.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "host.h"
#include "tgg_mods.h"

#define TGG_RUNTIME 1
#include "tgg/input.h"
#include "tgg/screen.h"
#include "tgg/game/bridge.h"
#include "tgg/session.h"

#define DELAY 4

static struct {
    const tgg_session_provider* provider;
    uint32_t rand;
    int rand_seeded;
    uint32_t tick;      /* the next shared tick to run */
    uint32_t sent;      /* the next tick to send this game's input for */
    uint32_t input[TGG_SESSION_MAX];
    int matched;        /* tgg_match_play started a match: the screen waits for it */
} ses;

/* ---- Checking the games agree ------------------------------------------------ */

#define CHECKS 16
#define CHECK_MODS 10 /* a post is 15 bytes and 8 a mod: under online.c's 96 */
typedef struct Check {
    int used;
    uint8_t kind;  /* 't' every 30 ticks, 'm' a match starting */
    uint32_t seq;  /* the checks in order: a mode can start matches with no tick between */
    uint32_t tick, rand;
    int n;
    int mod[CHECK_MODS]; /* this game's: its mods' numbers */
    uint32_t id[CHECK_MODS], hash[CHECK_MODS];
} Check;

static struct {
    Check own[CHECKS];
    Check theirs[TGG_SESSION_MAX][CHECKS];
    uint32_t seq; /* the next check's */
    char text[160]; /* what the note says */
    int frames;     /* for how many more shown frames */
    int pending;    /* the shown screen closes at its next frame */
    /* A shared screen's tgg_match_play: the match starts once every game's check
     * for the call agrees, so a mode the games disagree on never starts one */
    int waiting;
    int wait_frames;
    uint32_t wait_seq;
    int agreed[TGG_SESSION_MAX];
    tgg_match match;
} chk;

#define CHECK_WAIT_FRAMES 600 /* 10s at 60fps before aborting a stalled match-start sync */

static uint32_t id_hash(const char* id)
{
    if (id == NULL) {
        return 0;
    }
    uint32_t h = 2166136261u;
    for (; *id != '\0'; id++) {
        h = (h ^ (uint8_t) *id) * 16777619u;
    }
    return h;
}

void host_session_stop_mode(const char* name, const char* why)
{
    snprintf(chk.text, sizeof chk.text, "%s stopped (%s)", name, why);
    printf("session: %s\n", chk.text);
    chk.frames = 300;
    chk.pending = 1;
    chk.waiting = 0;
    chk.wait_frames = 0;
    ses.matched = 0;
    host_screen_stop(); /* not the match or the selects it may have asked for this frame */
}

int host_session_stopping(void)
{
    return chk.pending;
}

const char* host_session_note(void)
{
    if (chk.frames == 0) {
        return NULL;
    }
    chk.frames--;
    return chk.text;
}

static void compare(const Check* a, const Check* b, int from)
{
    if (!a->used || !b->used || a->seq != b->seq) {
        return;
    }
    const char* who = NULL;
    for (int i = 0; i < a->n && who == NULL; i++) {
        int matched = 0;
        for (int k = 0; k < b->n; k++) {
            if (a->id[i] == b->id[k]) {
                matched = 1;
                if (a->hash[i] != b->hash[k]) {
                    const char* id = tgg_mods_id(a->mod[i]);
                    who = id != NULL ? id : "a script mod";
                }
                break;
            }
        }
        if (!matched) {
            const char* id = tgg_mods_id(a->mod[i]);
            who = id != NULL ? id : "a script mod";
        }
    }
    if (who == NULL) {
        for (int k = 0; k < b->n && who == NULL; k++) {
            int found = 0;
            for (int i = 0; i < a->n; i++) {
                if (a->id[i] == b->id[k]) {
                    found = 1;
                    break;
                }
            }
            if (!found) {
                who = "the loaded script mods";
            }
        }
    }
    if (who == NULL && a->n != b->n) {
        who = "the loaded script mods";
    }
    if (who == NULL && (a->rand != b->rand || a->kind != b->kind || a->tick != b->tick)) {
        who = "the shared random numbers";
    }
    if (who == NULL) {
        printf("session: check %u (%s, tick %u) agrees, %d script state%s\n", (unsigned) a->seq,
               a->kind == 'm' ? "a match" : "shared ticks", (unsigned) a->tick, a->n, a->n == 1 ? "" : "s");
        if (chk.waiting && a->seq == chk.wait_seq) {
            chk.agreed[from] = 1;
        }
        return;
    }
    const tgg_screen* shown = tgg_screen_shown();
    char why[128];
    snprintf(why, sizeof why, "the games disagree on %s", who);
    host_session_stop_mode(shown != NULL && shown->title != NULL ? shown->title : "The mode", why);
}

/* This game's hashes now, posted to the others and kept to compare.
 * Returns 0 on post success, -1 if posting to the session failed. */
static int checkpoint(uint8_t kind)
{
    Check* c = &chk.own[chk.seq % CHECKS];
    memset(c, 0, sizeof *c);
    c->used = 1;
    c->kind = kind;
    c->seq = chk.seq++;
    c->tick = ses.tick;
    c->rand = ses.rand;
    c->n = tgg_scripts_shared_hashes(c->mod, c->hash, CHECK_MODS);
    if (c->n < 0) {
        c->n = 0;
    } else if (c->n > CHECK_MODS) {
        c->n = CHECK_MODS;
    }
    uint8_t msg[15 + 8 * CHECK_MODS];
    msg[0] = 'h';
    msg[1] = kind;
    for (int i = 0; i < 4; i++) {
        msg[2 + i] = (uint8_t) (c->seq >> (24 - 8 * i));
        msg[6 + i] = (uint8_t) (c->tick >> (24 - 8 * i));
        msg[10 + i] = (uint8_t) (c->rand >> (24 - 8 * i));
    }
    msg[14] = (uint8_t) c->n;
    for (int k = 0; k < c->n; k++) {
        const char* mod_id = tgg_mods_id(c->mod[k]);
        c->id[k] = id_hash(mod_id != NULL ? mod_id : "");
        for (int i = 0; i < 4; i++) {
            msg[15 + 8 * k + i] = (uint8_t) (c->id[k] >> (24 - 8 * i));
            msg[19 + 8 * k + i] = (uint8_t) (c->hash[k] >> (24 - 8 * i));
        }
    }
    const int posted = host_session_post(msg, 15 + 8 * c->n);
    if (posted != 0) {
        return -1;
    }
    for (int p = 0; p < TGG_SESSION_MAX; p++) {
        for (int i = 0; i < CHECKS; i++) {
            compare(c, &chk.theirs[p][i], p);
        }
    }
    return 0;
}

static uint32_t be32(const uint8_t* p)
{
    return (uint32_t) p[0] << 24 | (uint32_t) p[1] << 16 | (uint32_t) p[2] << 8 | p[3];
}

void host_session_hashes_posted(int from, const uint8_t* m, int len)
{
    if (len < 15 || from < 0 || from >= TGG_SESSION_MAX || m[14] > CHECK_MODS || len != 15 + 8 * m[14]) {
        return;
    }
    Check c = { 1, m[1], be32(m + 2), be32(m + 6), be32(m + 10), m[14] };
    for (int k = 0; k < c.n; k++) {
        c.id[k] = be32(m + 15 + 8 * k);
        c.hash[k] = be32(m + 19 + 8 * k);
    }
    chk.theirs[from][c.seq % CHECKS] = c;
    for (int i = 0; i < CHECKS; i++) {
        compare(&chk.own[i], &c, from);
    }
}

static int in_session(void)
{
    return ses.provider != NULL && ses.provider->players() > 1;
}

/* Script hot reload (tgg mod dev), once per shown frame: a gameplay script's
 * waits out a netplay session */
void host_scripts_present(void)
{
    tgg_scripts_dev_frame(in_session(), host_replay_enabled());
}

const char* host_scripts_dev_error(void)
{
    return tgg_scripts_dev_error();
}

int tgg_session_players(void)
{
    if (!in_session()) {
        return 1;
    }
    const int n = ses.provider->players();
    return n > TGG_SESSION_MAX ? TGG_SESSION_MAX : n;
}

int tgg_session_me(void)
{
    return in_session() ? ses.provider->me() : 0;
}

uint32_t tgg_session_menu_input(int player)
{
    return player >= 0 && player < TGG_SESSION_MAX ? ses.input[player] : 0;
}

uint32_t tgg_session_random(void)
{
    if (!ses.rand_seeded) {
        /* Offline: new numbers each run, or TGG_RNG_SEED's, as the game's own */
        const char* seed = getenv("TGG_RNG_SEED");
        ses.rand = (seed != NULL ? (uint32_t) strtoul(seed, NULL, 0) : (uint32_t) time(NULL)) | 1;
        ses.rand_seeded = 1;
    }
    /* xorshift32 */
    uint32_t x = ses.rand;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    ses.rand = x;
    return x;
}

int tgg_session_provide(const tgg_session_provider* provider)
{
    if (provider != NULL &&
        (provider->players == NULL || provider->me == NULL || provider->seed == NULL ||
         provider->send_input == NULL || provider->inputs == NULL || provider->play_match == NULL))
    {
        return -1;
    }
    if (provider != NULL && ses.provider != NULL && ses.provider != provider) {
        return -1;
    }
    /* Offline mods are off for the whole session (tgg_mods_set_online) */
    if ((provider != NULL) != (ses.provider != NULL)) {
        tgg_mods_set_online(provider != NULL);
    }
    ses.provider = provider;
    memset(&chk, 0, sizeof chk);
    ses.tick = 0;
    ses.sent = DELAY;
    ses.matched = 0;
    memset(ses.input, 0, sizeof ses.input);
    if (provider != NULL) {
        ses.rand = provider->seed() | 1;
        ses.rand_seeded = 1;
    }
    return 0;
}

static int screen_shared(void)
{
    const tgg_screen* shown = tgg_screen_shown();
    return shown != NULL && shown->shared;
}

int tgg_match_play(const tgg_match* match)
{
    if (tgg_screen_shown() == NULL || match == NULL || ses.matched || chk.waiting) {
        return -1;
    }
    if (in_session()) {
        /* The games may take a while to agree on it; meanwhile the screen's
         * frames stop on every game at the same tick */
        if (screen_shared()) {
            chk.waiting = 1;
            chk.wait_frames = 0;
            chk.wait_seq = chk.seq;
            memset(chk.agreed, 0, sizeof chk.agreed);
            chk.match = *match;
            ses.matched = 1;
            if (checkpoint('m') != 0) {
                const tgg_screen* shown = tgg_screen_shown();
                host_session_stop_mode(shown != NULL && shown->title != NULL ? shown->title : "The mode",
                                       "couldn't sync match start");
                return -1;
            }
            return 0;
        }
        const int r = ses.provider->play_match(match);
        ses.matched = r == 0;
        return r;
    }
    /* Offline as online: the screen's frames stop until it comes back */
    const int r = tgg_screen_play_match(match);
    ses.matched = r == 0;
    return r;
}

void host_session_screen_entered(void)
{
    ses.matched = 0;
    chk.waiting = 0;
    chk.wait_frames = 0;
}

void host_session_screen_frame(const tgg_screen* screen)
{
    if (chk.pending) {
        /* The mode stopped: back to the menu, on every game at the same tick */
        chk.pending = 0;
        tgg_screen_close();
        return;
    }
    if (chk.waiting) {
        if (!in_session()) {
            host_session_stop_mode(screen->title != NULL ? screen->title : "The mode",
                                   "the session ended");
            return;
        }
        /* The match starts when every other game's check agrees */
        for (int p = 0; p < tgg_session_players(); p++) {
            if (p != tgg_session_me() && !chk.agreed[p]) {
                if (++chk.wait_frames >= CHECK_WAIT_FRAMES) {
                    host_session_stop_mode(screen->title != NULL ? screen->title : "The mode",
                                           "timed out waiting for the other games");
                }
                return;
            }
        }
        chk.waiting = 0;
        chk.wait_frames = 0;
        if (!in_session() || ses.provider->play_match(&chk.match) != 0) {
            host_session_stop_mode(screen->title != NULL ? screen->title : "The mode",
                                   "the match couldn't start");
        }
        return;
    }
    if (screen->frame == NULL || ses.matched) {
        return;
    }
    if (!screen->shared || !in_session()) {
        memset(ses.input, 0, sizeof ses.input);
        ses.input[0] = tgg_menu_input();
        screen->frame();
        return;
    }
    /* This game's input for a tick DELAY ahead, one per displayed frame */
    if (ses.sent < ses.tick + DELAY + 1) {
        ses.provider->send_input(ses.sent, tgg_menu_input());
        ses.sent++;
    }
    uint32_t in[TGG_SESSION_MAX] = { 0 };
    if (ses.tick >= DELAY && !ses.provider->inputs(ses.tick, in)) {
        return; /* someone's input for this tick isn't here yet: hold */
    }
    memcpy(ses.input, in, sizeof ses.input);
    ses.tick++;
    screen->frame();
    if (ses.tick % 30 == 0) {
        checkpoint('t');
    }
}

int host_session_post(const void* data, int len)
{
    if (!in_session() || ses.provider->post == NULL) {
        return -1;
    }
    return ses.provider->post(data, len);
}

int host_session_offer_match(const StartMeleeData* data)
{
    if (!in_session() || ses.provider->offer_match == NULL) {
        return -1;
    }
    tgg_match match;
    tgg_match_from_game(&match, data);
    return ses.provider->offer_match(&match);
}

int host_session_match_seed(uint32_t* seed)
{
    if (!in_session() || ses.provider->match_seed == NULL) {
        return -1;
    }
    *seed = ses.provider->match_seed();
    return 0;
}
