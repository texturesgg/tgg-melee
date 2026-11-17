/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Test only (gate.sh's netplay history check): a game arrives at a netplay
 * session with a history of its own. From the main menu it plays the offline
 * CPU matches TEST_HIST_OFFLINE lists (stage ids, comma separated; each ended
 * after TEST_HIST_FRAMES frames), then opens a session as side TEST_HIST_SIDE
 * (0 hosts on TEST_HIST_PORT, 1 joins TEST_HIST_PEER from TEST_HIST_PORT) and
 * plays a match with a human on each side on each stage TEST_HIST_ONLINE
 * lists, TEST_HIST_SECONDS long, then logs that it is done. Without TEST_HIST_SIDE
 * it does nothing. */
#include "netplay.h"

#include "tgg/control.h"
#include "tgg/events.h"
#include "tgg/match.h"
#include "tgg/mod.h"
#include "tgg/mode.h"
#include "tgg/screen.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_STAGES 8

typedef struct {
    char id[MAX_STAGES][64];
    int n;
} Stages;

static Stages offline, online;
static int on, side, port, frames = 1200, seconds = 30;
static const char* peer;
/* What the screen started: 1 an offline match, 2 an online one */
static int playing, back;
static int played_offline, played_online, opened, offline_frames;

static void read_stages(const char* list, Stages* out)
{
    while (list != NULL && *list != '\0' && out->n < MAX_STAGES) {
        const char* comma = strchr(list, ',');
        const size_t len = comma != NULL ? (size_t) (comma - list) : strlen(list);
        snprintf(out->id[out->n++], sizeof out->id[0], "%.*s", (int) len, list);
        list = comma != NULL ? comma + 1 : NULL;
    }
}

static void init(void)
{
    const char* s = getenv("TEST_HIST_SIDE");
    if (s == NULL) {
        return;
    }
    on = 1;
    side = atoi(s);
    port = getenv("TEST_HIST_PORT") != NULL ? atoi(getenv("TEST_HIST_PORT")) : 0;
    peer = getenv("TEST_HIST_PEER");
    if (getenv("TEST_HIST_FRAMES") != NULL) {
        frames = atoi(getenv("TEST_HIST_FRAMES"));
    }
    if (getenv("TEST_HIST_SECONDS") != NULL) {
        seconds = atoi(getenv("TEST_HIST_SECONDS"));
    }
    read_stages(getenv("TEST_HIST_OFFLINE"), &offline);
    read_stages(getenv("TEST_HIST_ONLINE"), &online);
    tgg_boot_mode(TGG_MODE_MENU);
}
TGG_INIT(init);

static void kirby_link(tgg_match* m, int kind, const char* stage)
{
    tgg_match_defaults(m);
    tgg_match_set_player(m, 0, kind);
    tgg_match_set_character(m, 0, "melee/kirby");
    tgg_match_set_player(m, 1, kind);
    tgg_match_set_character(m, 1, "melee/link");
    tgg_match_set_stage(m, stage);
}

static void enter(int from_match)
{
    back = from_match;
}

static void screen_frame(void)
{
    if (back) {
        back = 0;
        if (playing == 1) {
            played_offline++;
        } else if (playing == 2) {
            played_online++;
            fprintf(stderr, "test.history: online match %d over\n", played_online);
        }
        playing = 0;
    }
    static tgg_match m;
    if (played_offline < offline.n) {
        kirby_link(&m, TGG_PLAYER_CPU, offline.id[played_offline]);
        fprintf(stderr, "test.history: offline match %d on %s\n", played_offline + 1,
                offline.id[played_offline]);
        offline_frames = 0;
        playing = 1;
        tgg_screen_play_match(&m);
        return;
    }
    if (!opened) {
        const char* why = NULL;
        opened = 1;
        if (netplay_open(side, side == 0 ? NULL : peer, port, &why) != 0) {
            fprintf(stderr, "test.history: can't open the session: %s\n", why != NULL ? why : "?");
        }
        return;
    }
    netplay_info info;
    netplay_status(&info);
    if (played_online >= online.n) {
        static int said;
        if (!said) {
            said = 1;
            fprintf(stderr, "test.history: done, %d online matches\n", played_online);
        }
        return;
    }
    if (info.state != NETPLAY_CONNECTED || info.players < 2) {
        return;
    }
    kirby_link(&m, TGG_PLAYER_HUMAN, online.id[played_online]);
    tgg_match_set_time(&m, seconds);
    if (netplay_play(side == 0 ? &m : NULL) == 0) {
        playing = 2;
    }
}

static const tgg_screen screen = { NULL, enter, screen_frame, NULL, NULL, 0 };
TGG_SCREEN("history", screen);

static void on_frame(void)
{
    if (!on) {
        return;
    }
    if (tgg_in_match()) {
        if (playing == 1 && ++offline_frames == frames) {
            tgg_match_finish();
        }
        return;
    }
    if (tgg_screen_shown() != &screen) {
        tgg_screen_open(&screen);
    }
}
TGG_ON(frame, on_frame);
