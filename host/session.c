/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The session (tgg/session.h): offline a session of one; with a netplay mod's
 * provider, several games in lockstep. A shared screen's frame runs here:
 * offline every displayed frame, in a session once every player's menu input
 * for the tick is in. Each game sends its input DELAY ticks ahead, so a round
 * trip shorter than that never holds a frame; the first DELAY ticks have no
 * input. The tick count lasts the whole session, across matches, so the games
 * stay in step whenever a shared screen is shown.
 */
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
    int matched;        /* tgg_play_match started a match: the screen waits for it */
} ses;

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

uint32_t tgg_session_rand(void)
{
    if (!ses.rand_seeded) {
        ses.rand = (uint32_t) time(NULL) | 1;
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
    if (provider != NULL && ses.provider != NULL && ses.provider != provider) {
        return -1;
    }
    /* Offline mods are off for the whole session (tgg_mods_set_online) */
    if ((provider != NULL) != (ses.provider != NULL)) {
        tgg_mods_set_online(provider != NULL);
    }
    ses.provider = provider;
    ses.tick = 0;
    ses.sent = DELAY;
    memset(ses.input, 0, sizeof ses.input);
    if (provider != NULL) {
        ses.rand = provider->seed() | 1;
        ses.rand_seeded = 1;
    }
    return 0;
}

int tgg_play_match(const tgg_match* match)
{
    if (tgg_screen_shown() == NULL || match == NULL) {
        return -1;
    }
    if (in_session()) {
        /* The games may take a while to agree on it; meanwhile the screen's
         * frames stop on every game at the same tick */
        const int r = ses.provider->play_match(match);
        ses.matched = r == 0;
        return r;
    }
    return tgg_screen_play_match(match);
}

void host_session_screen_entered(void)
{
    ses.matched = 0;
}

void host_session_screen_frame(const tgg_screen* screen)
{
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
