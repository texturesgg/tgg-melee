/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Starting the game straight into a VS match: tgg_boot_match (tgg/control.h),
 * which mods call from their init, and TGG_BOOT_MATCH in the environment,
 * which is read into the same StartMeleeData and goes through the same call.
 *
 * The game asks host_boot_match() whether a match is pending: the boot
 * scene then goes to VS mode instead of the title, the memory card scene
 * makes a save without a button press, and VS mode loads the match's
 * fighters and stage and enters the match (gmvsmelee.c), where
 * host_boot_rules puts the data in place of what the menus and the saved
 * rules set. It applies to the first VS match only.
 *
 * TGG_BOOT_MATCH=<p1>,<p2>,<stage>[,<p3>[,<p4>]]: a player is a character's
 * name or CharacterKind number, a human on the controller of its number, or
 * a CPU with `:cpu` or `:cpu<level>` (1 to 9, default 9); `:c<n>` (0 to 5)
 * picks costume n (costume 0 past the character's last). The stage is a
 * StKind number, as for TGG_FORCE_STAGE. The rules are a new save's, a
 * two-minute time match with items, with the TGG_VS_* rules (host_vs_rules)
 * on top.
 */
#include <melee/ft/forward.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/types.h>
#include <melee/mn/types.h>
#include <melee/pl/forward.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/control.h"

static struct {
    int pending;
    int started; /* the game has started; tgg_boot_match is too late */
    const char* by; /* who asked, for the log */
    StartMeleeData data;
} boot;

void host_boot_match_set(const StartMeleeData* data, const char* by)
{
    if (boot.started) {
        fprintf(stderr, "boot match: the game has started; tgg_boot_match only works from "
                        "a mod's init\n");
        return;
    }
    if (boot.pending) {
        fprintf(stderr, "boot match: %s replaces the match %s asked for\n", by, boot.by);
    }
    boot.data = *data;
    boot.pending = 1;
    boot.by = by;
    fprintf(stderr, "boot match: stage %d, players", data->rules.stkind);
    for (int i = 0; i < Gm_Player_NumMax; i++) {
        const PlayerInitData* p = &data->players[i];
        if (p->slot_type != Gm_PKind_NA) {
            fprintf(stderr, " P%d %d%s", i + 1, p->ckind, p->slot_type == Gm_PKind_Cpu ? " (cpu)" : "");
        }
    }
    fprintf(stderr, " (%s)\n", by);
}

void tgg_boot_match(const StartMeleeData* data)
{
    host_boot_match_set(data, "a mod");
}

const StartMeleeData* host_boot_match(void)
{
    boot.started = 1;
    return boot.pending ? &boot.data : NULL;
}

void host_boot_rules(StartMeleeData* start)
{
    if (boot.pending) {
        *start = boot.data;
        boot.pending = 0;
    }
}

void host_vs_rules(StartMeleeData* start)
{
    const char* mode = getenv("TGG_VS_MODE");
    const char* stocks = getenv("TGG_VS_STOCKS");
    const char* teams = getenv("TGG_VS_TEAMS");
    const char* items = getenv("TGG_VS_ITEMS");
    const char* time = getenv("TGG_VS_TIME");

    if (mode != NULL) {
        start->rules.match_kind = atoi(mode);
    }
    if (time != NULL) {
        start->rules.time_limit = atoi(time);
    }
    if (items != NULL) {
        start->rules.item_freq = atoi(items);
        start->rules.x20 = -1;
    }
    for (int i = 0; i < Gm_Player_NumMax; i++) {
        if (stocks != NULL) {
            start->players[i].stocks = atoi(stocks);
        }
    }
    if (teams != NULL && atoi(teams) != 0) {
        start->rules.is_teams = 1;
        for (int i = 0; i < Gm_Player_NumMax; i++) {
            start->players[i].team = i & 1;
        }
    }
}

static const struct {
    const char* name;
    CharacterKind ckind;
} char_names[] = {
    { "captain", CKind_Captain }, { "falcon", CKind_Captain },
    { "donkey", CKind_Donkey },   { "dk", CKind_Donkey },
    { "fox", CKind_Fox },         { "gamewatch", CKind_GameWatch },
    { "gw", CKind_GameWatch },    { "kirby", CKind_Kirby },
    { "bowser", CKind_Koopa },    { "koopa", CKind_Koopa },
    { "link", CKind_Link },       { "luigi", CKind_Luigi },
    { "mario", CKind_Mario },     { "marth", CKind_Mars },
    { "mewtwo", CKind_Mewtwo },   { "ness", CKind_Ness },
    { "peach", CKind_Peach },     { "pikachu", CKind_Pikachu },
    { "popo", CKind_PopoNana },   { "iceclimbers", CKind_PopoNana },
    { "puff", CKind_Purin },      { "jigglypuff", CKind_Purin },
    { "samus", CKind_Samus },     { "yoshi", CKind_Yoshi },
    { "zelda", CKind_Zelda },     { "sheik", CKind_Seak },
    { "falco", CKind_Falco },     { "younglink", CKind_CLink },
    { "doc", CKind_DrMario },     { "drmario", CKind_DrMario },
    { "roy", CKind_Emblem },      { "pichu", CKind_Pichu },
    { "ganon", CKind_Ganon },     { "ganondorf", CKind_Ganon },
};

static int parse_player(const char* text, PlayerInitData* player)
{
    char name[32];
    const char* colon = strchr(text, ':');
    const size_t len = colon != NULL ? (size_t) (colon - text) : strlen(text);
    size_t i;

    if (len == 0 || len >= sizeof name) {
        return 0;
    }
    memcpy(name, text, len);
    name[len] = '\0';
    if (name[0] >= '0' && name[0] <= '9') {
        player->ckind = atoi(name);
        if (player->ckind >= CKind_Playable_Count) {
            return 0;
        }
    } else {
        for (i = 0; i < sizeof char_names / sizeof *char_names; i++) {
            if (strcmp(name, char_names[i].name) == 0) {
                player->ckind = char_names[i].ckind;
                break;
            }
        }
        if (i == sizeof char_names / sizeof *char_names) {
            return 0;
        }
    }
    player->slot_type = Gm_PKind_Human;
    while (colon != NULL) {
        if (strncmp(colon, ":cpu", 4) == 0) {
            player->slot_type = Gm_PKind_Cpu;
            player->cpu_level = colon[4] != ':' && colon[4] != '\0' ? atoi(colon + 4) : 9;
            if (player->cpu_level < 1 || player->cpu_level > 9) {
                return 0;
            }
        } else if (colon[1] == 'c' && colon[2] >= '0' && colon[2] <= '5' &&
                   (colon[3] == ':' || colon[3] == '\0'))
        {
            player->color = colon[2] - '0';
        } else {
            return 0;
        }
        colon = strchr(colon + 1, ':');
    }
    return 1;
}

void host_boot_match_env(void)
{
    const char* env = getenv("TGG_BOOT_MATCH");
    if (env == NULL) {
        return;
    }
    StartMeleeData data;
    memset(&data, 0, sizeof data);
    gm_SetupRulesDefaults(&data.rules);
    gm_SetupAllPlayerDefaults(data.players);
    /* A new save's rules: a two-minute time match, three stocks for a stock
     * match, items at their default frequency, a self-destruct costs a point */
    data.rules.match_kind = MatchKind_Time;
    data.rules.timer_enabled = 1;
    data.rules.time_limit = 2 * 60;
    data.rules.sd_penalty = -1;
    for (int i = 0; i < Gm_Player_NumMax; i++) {
        data.players[i].stocks = 3;
    }

    char list[128];
    char* save = NULL;
    int n = 0;
    snprintf(list, sizeof list, "%s", env);
    for (char* token = strtok_r(list, ",", &save); token != NULL;
         token = strtok_r(NULL, ",", &save), n++)
    {
        if (n == 2) {
            data.rules.stkind = atoi(token);
        } else if (n < 5 && !parse_player(token, &data.players[n < 2 ? n : n - 1])) {
            fprintf(stderr, "TGG_BOOT_MATCH: can't read \"%s\"\n", token);
            fflush(stderr);
            _Exit(1);
        }
    }
    if (n < 3 || n > 5) {
        fprintf(stderr, "TGG_BOOT_MATCH: want <p1>,<p2>,<stage>[,<p3>[,<p4>]]\n");
        fflush(stderr);
        _Exit(1);
    }
    host_vs_rules(&data);
    host_boot_match_set(&data, "TGG_BOOT_MATCH");
}
