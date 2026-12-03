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
 * picks costume n (costume 0 past the character's last), and `:a<n>` the
 * character's nth added costume (mods' "costumes", from 0). The stage is a
 * StKind number, as for TGG_FORCE_STAGE. The rules are a new save's, a
 * two-minute time match with items, with the TGG_VS_* rules (host_vs_rules)
 * on top.
 *
 * tgg_boot_mode starts the game in a game mode instead (the main menu, a
 * character select): host_boot_mode() makes the boot scene skip the opening
 * and the title and go there as the title's Start would, and the memory
 * card scene make a save without a button press. A boot match wins over it.
 *
 * Also here: the start of every match's setup (host_match_setup, the
 * match_setup event), and host_match_from_console and host_match_to_console,
 * which read and write a match's setup as the console holds it in memory
 * (a tgg_match holds those bytes).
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
#include "tgg/internal/emit.h"
#include "tgg/game/bridge.h"

static struct {
    int pending;
    int started; /* the game has started; tgg_boot_match is too late */
    const char* by; /* who asked, for the log */
    StartMeleeData data;
} boot;

void host_boot_match_set(const StartMeleeData* data, const char* by)
{
    if (boot.started) {
        fprintf(stderr, "boot match: the game has already started. tgg_boot_match only works "
                        "from a mod's init.\n");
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

void tgg_boot_match(const tgg_match* match)
{
    StartMeleeData data;
    tgg_match_to_game(match, &data);
    host_boot_match_set(&data, "a mod");
}

/* The game mode tgg_boot_mode asked for, or -1. It applies to every boot,
 * a reset's too. */
static int boot_mode = -1;

void tgg_boot_mode(int mode)
{
    if (boot.started) {
        fprintf(stderr, "boot mode: the game has already started. tgg_boot_mode only works "
                        "from a mod's init.\n");
        return;
    }
    if (mode < 0 || mode >= GM_COUNT || mode == GM_BOOT || mode == GM_MEMCARD) {
        fprintf(stderr, "boot mode: %d isn't a game mode to start in\n", mode);
        return;
    }
    if (boot_mode >= 0) {
        fprintf(stderr, "boot mode: %d replaces %d\n", mode, boot_mode);
    }
    boot_mode = mode;
    fprintf(stderr, "boot mode: %d\n", mode);
}

int host_boot_mode(void)
{
    boot.started = 1;
    return boot_mode;
}

static u16 be16(const u8* p)
{
    return (u16) (p[0] << 8 | p[1]);
}

static u32 be32(const u8* p)
{
    return (u32) p[0] << 24 | (u32) p[1] << 16 | (u32) p[2] << 8 | p[3];
}

static float bef(const u8* p)
{
    const u32 bits = be32(p);
    float f;
    memcpy(&f, &bits, sizeof f);
    return f;
}

/* Bit k of a byte, most significant first, as the console lays out bitfields */
#define BIT(byte, k) (((byte) >> (7 - (k))) & 1)

void host_match_from_console(StartMeleeData* data, const void* console)
{
    const u8* b = console;
    StartMeleeRules* r = &data->rules;
    gm_SetupRulesDefaults(r);
    gm_SetupAllPlayerDefaults(data->players);

    r->match_kind = b[0] >> 5;
    r->x0_3 = (b[0] >> 2) & 7;
    r->timer_enabled = BIT(b[0], 6);
    r->timer_counts_up = BIT(b[0], 7);
    r->x1_0 = BIT(b[1], 0);
    r->x1_1 = BIT(b[1], 1);
    r->x1_2 = BIT(b[1], 2);
    r->x1_3 = BIT(b[1], 3);
    r->x1_4 = BIT(b[1], 4);
    r->x1_5 = BIT(b[1], 5);
    r->timer_shows_hours = BIT(b[1], 6);
    r->friendly_fire = BIT(b[1], 7);
    r->is_stock = BIT(b[2], 0);
    r->x2_1 = BIT(b[2], 1);
    r->x2_2 = BIT(b[2], 2);
    r->single_button = BIT(b[2], 3);
    r->disable_pausing = BIT(b[2], 4);
    r->x2_5 = BIT(b[2], 5);
    r->x2_6 = BIT(b[2], 6);
    r->x2_7 = BIT(b[2], 7);
    r->x3_0 = BIT(b[3], 0);
    r->x3_1 = BIT(b[3], 1);
    r->x3_2 = BIT(b[3], 2);
    r->x3_3 = BIT(b[3], 3);
    r->x3_4 = BIT(b[3], 4);
    r->x3_5 = BIT(b[3], 5);
    r->x3_6 = BIT(b[3], 6);
    r->x3_7 = BIT(b[3], 7);
    r->x4_0 = BIT(b[4], 0);
    r->is_vs = BIT(b[4], 1);
    r->x4_2 = BIT(b[4], 2);
    r->x4_3 = BIT(b[4], 3);
    r->x4_4 = BIT(b[4], 4);
    r->x4_5 = BIT(b[4], 5);
    r->x4_6 = BIT(b[4], 6);
    r->x4_7 = BIT(b[4], 7);
    r->x5_0 = BIT(b[5], 0);
    r->x5_1 = BIT(b[5], 1);
    r->x5_2 = BIT(b[5], 2);
    r->x5_3 = BIT(b[5], 3);
    r->x5_4 = BIT(b[5], 4);
    r->x5_5 = BIT(b[5], 5);
    r->x5_6 = BIT(b[5], 6);
    r->x5_7 = BIT(b[5], 7);
    r->x6 = b[0x6];
    r->x7 = b[0x7];
    r->is_teams = b[0x8];
    r->x9 = b[0x9];
    r->xA = b[0xA];
    r->item_freq = (s8) b[0xB];
    r->sd_penalty = (s8) b[0xC];
    r->xD = b[0xD];
    r->stkind = be16(b + 0xE);
    r->time_limit = be32(b + 0x10);
    r->x14 = b[0x14];
    r->x18 = be32(b + 0x18);
    r->x1C_pad[0] = be32(b + 0x1C);
    r->x20 = (u64) be32(b + 0x20) << 32 | be32(b + 0x24);
    r->it_kind = (ItemKind) be32(b + 0x28);
    r->x2C = bef(b + 0x2C);
    r->x30 = bef(b + 0x30);
    r->game_speed = bef(b + 0x34);
    /* 0x38 to 0x5F are the console's callbacks and pointers */

    for (int i = 0; i < Gm_Player_NumMax; i++) {
        const u8* p = b + 0x60 + 0x24 * i;
        PlayerInitData* pl = &data->players[i];
        pl->ckind = (s8) p[0x0];
        pl->slot_type = p[0x1];
        pl->stocks = (s8) p[0x2];
        pl->color = p[0x3];
        pl->slot = p[0x4];
        pl->spawn_pos = (s8) p[0x5];
        pl->spawn_dir = (s8) p[0x6];
        pl->sub_color = p[0x7];
        pl->handicap = (s8) p[0x8];
        pl->team = p[0x9];
        pl->nametag = p[0xA];
        pl->xB = p[0xB];
        pl->rumble_enabled = BIT(p[0xC], 0);
        pl->xC_b1 = BIT(p[0xC], 1);
        pl->vs_metal = BIT(p[0xC], 2);
        pl->xC_b3 = BIT(p[0xC], 3);
        pl->vs_invisible = BIT(p[0xC], 4);
        pl->xC_b5 = BIT(p[0xC], 5);
        pl->xC_b6 = BIT(p[0xC], 6);
        pl->xC_b7 = BIT(p[0xC], 7);
        pl->xD_b0 = BIT(p[0xD], 0);
        pl->xD_b1 = BIT(p[0xD], 1);
        pl->xD_b2 = BIT(p[0xD], 2);
        pl->xD_b3 = BIT(p[0xD], 3);
        pl->xD_b4 = BIT(p[0xD], 4);
        pl->xD_b5 = BIT(p[0xD], 5);
        pl->xD_b6 = BIT(p[0xD], 6);
        pl->xD_b7 = BIT(p[0xD], 7);
        pl->cpu_kind = p[0xE];
        pl->cpu_level = p[0xF];
        pl->damage = be16(p + 0x10);
        pl->damage1 = be16(p + 0x12);
        pl->hp = be16(p + 0x14);
        pl->attack_ratio = bef(p + 0x18);
        pl->defense_ratio = bef(p + 0x1C);
        pl->model_scale = bef(p + 0x20);
    }
}

static void put16(u8* p, u16 v)
{
    p[0] = (u8) (v >> 8);
    p[1] = (u8) v;
}

static void put32(u8* p, u32 v)
{
    p[0] = (u8) (v >> 24);
    p[1] = (u8) (v >> 16);
    p[2] = (u8) (v >> 8);
    p[3] = (u8) v;
}

static void putf(u8* p, float f)
{
    u32 bits;
    memcpy(&bits, &f, sizeof bits);
    put32(p, bits);
}

/* Eight one-bit fields into a byte, the first the most significant */
#define BITS8(a, b, c, d, e, f, g, h)                                          \
    (u8) ((a) << 7 | (b) << 6 | (c) << 5 | (d) << 4 | (e) << 3 | (f) << 2 | (g) << 1 | (h))

void host_match_to_console(const StartMeleeData* data, void* console)
{
    u8* b = console;
    const StartMeleeRules* r = &data->rules;
    memset(b, 0, TGG_CONSOLE_MATCH_SIZE);

    b[0] = (u8) (r->match_kind << 5 | r->x0_3 << 2 | r->timer_enabled << 1 | r->timer_counts_up);
    b[1] = BITS8(r->x1_0, r->x1_1, r->x1_2, r->x1_3, r->x1_4, r->x1_5, r->timer_shows_hours,
                 r->friendly_fire);
    b[2] = BITS8(r->is_stock, r->x2_1, r->x2_2, r->single_button, r->disable_pausing, r->x2_5,
                 r->x2_6, r->x2_7);
    b[3] = BITS8(r->x3_0, r->x3_1, r->x3_2, r->x3_3, r->x3_4, r->x3_5, r->x3_6, r->x3_7);
    b[4] = BITS8(r->x4_0, r->is_vs, r->x4_2, r->x4_3, r->x4_4, r->x4_5, r->x4_6, r->x4_7);
    b[5] = BITS8(r->x5_0, r->x5_1, r->x5_2, r->x5_3, r->x5_4, r->x5_5, r->x5_6, r->x5_7);
    b[0x6] = r->x6;
    b[0x7] = r->x7;
    b[0x8] = r->is_teams;
    b[0x9] = r->x9;
    b[0xA] = r->xA;
    b[0xB] = (u8) r->item_freq;
    b[0xC] = (u8) r->sd_penalty;
    b[0xD] = r->xD;
    put16(b + 0xE, r->stkind);
    put32(b + 0x10, r->time_limit);
    b[0x14] = r->x14;
    put32(b + 0x18, r->x18);
    put32(b + 0x1C, r->x1C_pad[0]);
    put32(b + 0x20, (u32) (r->x20 >> 32));
    put32(b + 0x24, (u32) r->x20);
    put32(b + 0x28, (u32) r->it_kind);
    putf(b + 0x2C, r->x2C);
    putf(b + 0x30, r->x30);
    putf(b + 0x34, r->game_speed);
    /* 0x38 to 0x5F, the callbacks and pointers, stay zero */

    for (int i = 0; i < Gm_Player_NumMax; i++) {
        u8* p = b + 0x60 + 0x24 * i;
        const PlayerInitData* pl = &data->players[i];
        p[0x0] = (u8) pl->ckind;
        p[0x1] = pl->slot_type;
        p[0x2] = (u8) pl->stocks;
        p[0x3] = pl->color;
        p[0x4] = pl->slot;
        p[0x5] = (u8) pl->spawn_pos;
        p[0x6] = (u8) pl->spawn_dir;
        p[0x7] = pl->sub_color;
        p[0x8] = (u8) pl->handicap;
        p[0x9] = pl->team;
        p[0xA] = pl->nametag;
        p[0xB] = pl->xB;
        p[0xC] = BITS8(pl->rumble_enabled, pl->xC_b1, pl->vs_metal, pl->xC_b3, pl->vs_invisible,
                       pl->xC_b5, pl->xC_b6, pl->xC_b7);
        p[0xD] = BITS8(pl->xD_b0, pl->xD_b1, pl->xD_b2, pl->xD_b3, pl->xD_b4, pl->xD_b5,
                       pl->xD_b6, pl->xD_b7);
        p[0xE] = pl->cpu_kind;
        p[0xF] = pl->cpu_level;
        put16(p + 0x10, pl->damage);
        put16(p + 0x12, pl->damage1);
        put16(p + 0x14, pl->hp);
        putf(p + 0x18, pl->attack_ratio);
        putf(p + 0x1C, pl->defense_ratio);
        putf(p + 0x20, pl->model_scale);
    }
}

void host_match_setup(StartMeleeData* data)
{
    host_snapshots_match_setup();
    host_replay_match_setup();
    host_items_match_setup();
    for (int i = 0; i < Gm_Player_NumMax; i++) {
        data->players[i].ckind = (u8) host_registry_swap_character(i, data->players[i].ckind);
    }
    tgg_emit_match_setup(data);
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

static int parse_player(const char* text, PlayerInitData* player, int port)
{
    char name[200];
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
    } else if (strchr(name, '/') != NULL) {
        /* A character a mod added, by its content id */
        const int ckind = host_registry_character(name);
        if (ckind < 0) {
            return 0;
        }
        player->ckind = (u8) ckind;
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
        } else if (colon[1] == 'a' && colon[2] >= '0' && colon[2] <= '9') {
            const int like = host_costume_pick(port, player->ckind, atoi(colon + 2));
            if (like < 0) {
                return 0;
            }
            player->color = (u8) like;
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

    host_costume_clear();
    char list[1024];
    char* save = NULL;
    int n = 0;
    snprintf(list, sizeof list, "%s", env);
    for (char* token = strtok_r(list, ",", &save); token != NULL;
         token = strtok_r(NULL, ",", &save), n++)
    {
        if (n == 2) {
            data.rules.stkind = atoi(token);
        } else if (n < 5 && !parse_player(token, &data.players[n < 2 ? n : n - 1], n < 2 ? n : n - 1)) {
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
