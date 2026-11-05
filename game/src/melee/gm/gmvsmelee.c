#include "gmvsmelee.h"

#ifdef TARGET_PC
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#endif

#include <Runtime/platform.h>

#include <melee/pl/forward.h>

#include "forward.h"
#include "gm_1A3F.h"
#include "gm_unsplit.h"
#include "gmmain_lib.h"
#include "gmresult.h"
#include "gmresultplayer.h"
#include "gmvsmode.h"
#include "types.h"
#include <melee/lb/inlines.h>
#include <melee/lb/lb_00B0.h>
#include <melee/lb/lbaudio_ax.h>
#include <melee/lb/lbdvd.h>
#include <melee/lb/types.h>
#include <melee/lb/lbtime.h>
#include <melee/mn/types.h>
#ifdef TARGET_PC
#include <host.h>
#endif

/* 1A5360 */ static u8 findSmallestLoser(MatchEnd*);
/* 4807B0 */ CSSData gmVsMelee_CssData;
/* 480668 */ SSSData gmVsMelee_SssData;
/* 480530 */ StartMeleeData gmVsMelee_StartData;
/* 479D98 */ MatchExitInfo gmVsMelee_VsExitInfo;
/* 47E2A4 */ MatchExitInfo gmVsMelee_SuddenDeathExitInfo;
/* 47C020 */ ResultsMatchInfo gmVsMelee_ResultsEnterData;
/* 4D6730 */ static u8 ko_counts[GM_MAX_PLAYERS];

VsModeData* gmVsMelee_GetVsData(void)
{
    return &gmMainLib_804D3EE0->modes.table[GmVsMode_Melee];
}

u8* gmVsMelee_GetKOCounts(void)
{
    return ko_counts;
}

void gmVsMelee_UpdateKOCounts(u8* ko_counts, MatchEnd* end)
{
    ssize_t i;
    for (i = 0; i < GM_MAX_PLAYERS; i++) {
        if (end->player_standings[i].pkind == Gm_PKind_Human) {
            ko_counts[i] =
                lbTime_8000AF74(ko_counts[i], end->player_standings[i].x20);
        }
    }
}

bool gmVsMelee_WasAnyPlayerHuman(MatchEnd* end)
{
    ssize_t i;
    for (i = 0; i < GM_MAX_PLAYERS; i++) {
        if (end->player_standings[i].pkind == Gm_PKind_Human) {
            return true;
        }
    }
    return false;
}

/// @returns Player index of the least losing player?
u8 findSmallestLoser(MatchEnd* end)
{
    s32 loser = U16_MAX;
    ssize_t i;
    ssize_t player_idx;
    int losers[GM_MAX_PLAYERS];

    if (end->is_teams == 1) {
        for (i = 0; i < GM_MAX_PLAYERS; i++) {
            losers[i] = end->player_standings[i].is_small_loser +
                        (end->team_standings[end->player_standings[i].team]
                             .is_small_loser
                         << 8);
        }
    } else {
        for (i = 0; i < GM_MAX_PLAYERS; i++) {
            losers[i] = end->player_standings[i].is_small_loser;
        }
    }

    for (i = 0; i < GM_MAX_PLAYERS; i++) {
        if (end->player_standings[i].pkind == Gm_PKind_Human &&
            losers[i] < loser)
        {
            loser = losers[i];
            player_idx = i;
        }
    }

    if (loser != U16_MAX) {
        return player_idx;
    }

    HSD_ASSERT(178, 0);
    return 0;
}

void gmVsMelee_Mode_OnInit(void)
{
    gm_InitVsMode(&gmMainLib_804D3EE0->modes.table[GmVsMode_Melee]);
    gmMainLib_8015CDEC();
}

void gmVsMelee_ResetKOCounts(void)
{
    memzero(&ko_counts, sizeof(ko_counts));
}

#ifdef TARGET_PC
/// TGG_BOOT_MATCH=<p1>,<p2>,<stage>[,<p3>[,<p4>]] starts a VS match without
/// the menus, as the character and stage selects would leave it, with the
/// TGG_VS_* rules on top. A player is a character's name or CharacterKind
/// number, and `:cpu` or `:cpu<level>` (1 to 9, default 9) makes it a CPU
/// instead of a human on the controller of its number. `:c<n>` (0 to 5) picks
/// costume n (costume 0 past the character's last), before or after `:cpu`.
/// The stage is a StKind number, as for TGG_FORCE_STAGE.
static const struct {
    const char* name;
    CharacterKind ckind;
} boot_match_chars[] = {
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

static bool gmVsMelee_ParseBootPlayer(const char* text,
                                      struct PlayerInitData* player)
{
    char name[32];
    const char* colon = strchr(text, ':');
    size_t len = colon != NULL ? (size_t) (colon - text) : strlen(text);
    size_t i;

    if (len == 0 || len >= sizeof name) {
        return false;
    }
    memcpy(name, text, len);
    name[len] = '\0';
    if (name[0] >= '0' && name[0] <= '9') {
        player->ckind = atoi(name);
        if (player->ckind >= CKind_Playable_Count) {
            return false;
        }
    } else {
        for (i = 0; i < sizeof boot_match_chars / sizeof *boot_match_chars; i++) {
            if (strcmp(name, boot_match_chars[i].name) == 0) {
                player->ckind = boot_match_chars[i].ckind;
                break;
            }
        }
        if (i == sizeof boot_match_chars / sizeof *boot_match_chars) {
            return false;
        }
    }
    player->slot_type = Gm_PKind_Human;
    while (colon != NULL) {
        if (strncmp(colon, ":cpu", 4) == 0) {
            player->slot_type = Gm_PKind_Cpu;
            player->cpu_level =
                colon[4] != ':' && colon[4] != '\0' ? atoi(colon + 4) : 9;
            if (player->cpu_level < 1 || player->cpu_level > 9) {
                return false;
            }
        } else if (colon[1] == 'c' && colon[2] >= '0' && colon[2] <= '5' &&
                   (colon[3] == ':' || colon[3] == '\0'))
        {
            player->color = colon[2] - '0';
        } else {
            return false;
        }
        colon = strchr(colon + 1, ':');
    }
    return true;
}

static void gmVsMelee_BootMatch(void)
{
    static bool booted;
    const char* env = getenv("TGG_BOOT_MATCH");
    VsModeData* vs = gmVsMelee_GetVsData();
    char list[128];
    char* token;
    char* save = NULL;
    int n = 0;
    u64 mask = 0;
    struct GameCache* cache;
    ssize_t i;

    if (env == NULL || booted) {
        return;
    }
    booted = true;
    snprintf(list, sizeof list, "%s", env);
    for (token = strtok_r(list, ",", &save); token != NULL;
         token = strtok_r(NULL, ",", &save), n++)
    {
        if (n == 2) {
            vs->start.rules.stkind = atoi(token);
        } else if (n < 5) {
            i = n < 2 ? n : n - 1;
            if (!gmVsMelee_ParseBootPlayer(token, &vs->start.players[i])) {
                fprintf(stderr, "TGG_BOOT_MATCH: can't read \"%s\"\n", token);
                fflush(stderr);
                _Exit(1);
            }
        }
    }
    if (n < 3 || n > 5) {
        fprintf(stderr, "TGG_BOOT_MATCH: want <p1>,<p2>,<stage>[,<p3>[,<p4>]]\n");
        fflush(stderr);
        _Exit(1);
    }
    host_replay_rules(&vs->start);

    /* What the character and stage selects do when they leave */
    cache = &lbDvd_GetPreloadCacheScene()->game_cache;
    for (i = 0; i < 4; i++) {
        mask |= lbAudioAx_80026E84(vs->start.players[i].ckind);
        cache->entries[i].char_id = vs->start.players[i].ckind;
        cache->entries[i].color = vs->start.players[i].color;
    }
    lbAudioAx_80026F2C(20);
    lbAudioAx_8002702C(4, mask);
    lbAudioAx_80027168();
    cache->stkind = vs->start.rules.stkind;
    lbDvd_80018254();
    lbAudioAx_80026F2C(24);
    lbAudioAx_8002702C(8, lbAudioAx_80026EBC(vs->start.rules.stkind));
    lbAudioAx_80027168();

    gm_SetGameModeStateId(gmVsMode_State_Vs);
}
#endif

void gmVsMelee_Mode_OnLoad(void)
{
    gmVsMelee_ResetKOCounts();
#ifdef TARGET_PC
    gmVsMelee_BootMatch();
#endif
}

void gm_Mode_Vs_OnUnload(void) {}

void gmVsMelee_EnterCss(GameModeState* state, VsModeData* vs,
                        CSSMatchType match_type)
{
    CSSData* css = gm_GetGameModeStateEnterData(state);
    css->match_type = match_type;
    css->ko_counts = ko_counts;
    css->vs = *vs;
    lbDvd_SetupVsPreloadCache();
}

void gmVsMelee_ExitCss(GameModeState* state, VsModeData* vs)
{
    CSSData* css = gm_GetGameModeStateExitData(state);
    if (css->pending_scene_change == CSSPendingSceneChange_2) {
        gm_ChangeGameModeAfterCurrentScene(GM_MENU);
        return;
    }

    *vs = css->vs;
    {
        u64 mask = 0;
        ssize_t i;
        for (i = 0; i < GM_MAX_PLAYERS; i++) {
            mask |= lbAudioAx_80026E84(css->vs.start.players[i].ckind);
        }
        lbAudioAx_80026F2C(20);
        lbAudioAx_8002702C(4, mask);
        lbAudioAx_80027168();
    }
}

void gmVsMelee_EnterSss(GameModeState* state, VsModeData* vs)
{
    SSSData* sss = gm_GetGameModeStateEnterData(state);
    sss->vs = *vs;
    gm_80167FC4(sss);
}

void gmVsMelee_ExitSss(GameModeState* state, VsModeData* vs,
                       u8 cancel_state_id)
{
    SSSData* sss = gm_GetGameModeStateExitData(state);
    if (sss->start_game) {
        *vs = sss->vs;
        lbAudioAx_80026F2C(24);
        lbAudioAx_8002702C(8, lbAudioAx_80026EBC(vs->start.rules.stkind));
        lbAudioAx_80027168();
    } else {
        gm_SetNextGameModeStateId(cancel_state_id);
    }
}

#ifdef TARGET_PC
/// Off-screen runs pick the rules without the menus: TGG_VS_MODE=<MatchKind>
/// (1 is stock), TGG_VS_STOCKS=<n>, TGG_VS_TEAMS=1 (even slots against odd),
/// TGG_VS_ITEMS=<frequency> (4 is very high, every item enabled),
/// TGG_VS_TIME=<minutes> (the time limit of a time match).
static void gmVsMelee_ApplyHostRules(VsModeData* vs)
{
    const char* mode = getenv("TGG_VS_MODE");
    const char* stocks = getenv("TGG_VS_STOCKS");
    const char* teams = getenv("TGG_VS_TEAMS");
    const char* items = getenv("TGG_VS_ITEMS");
    const char* time = getenv("TGG_VS_TIME");
    ssize_t i;

    if (mode != NULL) {
        vs->start.rules.match_kind = atoi(mode);
    }
    if (time != NULL) {
        vs->start.rules.time_limit = atoi(time);
    }
    if (items != NULL) {
        vs->start.rules.item_freq = atoi(items);
        vs->start.rules.x20 = -1;
    }
    if (stocks != NULL) {
        for (i = 0; i < Gm_Player_NumMax; i++) {
            vs->start.players[i].stocks = atoi(stocks);
        }
    }
    if (teams != NULL && atoi(teams) != 0) {
        vs->start.rules.is_teams = 1;
        for (i = 0; i < Gm_Player_NumMax; i++) {
            vs->start.players[i].team = i & 1;
        }
    }
}
#endif

void gmVsMelee_EnterVs(GameModeState* state, VsModeData* vs,
                       gm_StartMeleeCallback start_cb,
                       gm_PlayerInitCallback player_cb)
{
    StartMeleeData* start = gm_GetGameModeStateEnterData(state);

    gm_80167BC8(vs);
#ifdef TARGET_PC
    gmVsMelee_ApplyHostRules(vs);
    host_replay_rules(&vs->start);
#endif
    start->rules = vs->start.rules;

    if (start->rules.match_kind == MatchKind_Stock) {
        start->rules.is_stock = true;
    }
    start->rules.is_vs = true;

    if (start_cb != NULL) {
        start_cb(start, &vs->start);
    }

    {
        ssize_t i;
        for (i = 0; i < Gm_Player_NumMax; i++) {
            start->players[i] = vs->start.players[i];
        }

        if (player_cb != NULL) {
            for (i = 0; i < Gm_Player_NumMax; i++) {
                player_cb(&start->players[i], &vs->start.players[i]);
            }
        }
    }

    gm_SetupSubColors(start);
    gm_LoadRumbleEnabled(start);
    gm_LoadAnnouncer();
}

/// @param id0 Next state id if one or zero winners
/// @param id1 Next state id if multiple winners
void gmVsMelee_ExitVs(GameModeState* state, u8 id0, u8 id1)
{
    MatchExitInfo* exit = gm_GetGameModeStateExitData(state);
    ssize_t i;

    for (i = 0; i < GM_MAX_PLAYERS; i++) {
        if (exit->match_end.player_standings[i].pkind == Gm_PKind_Human) {
            gm_80162574(exit->match_end.player_standings[i].ckind,
                        exit->match_end.outcome);
        }
    }

    if (gmVsMelee_WasAnyPlayerHuman(&exit->match_end)) {
        gm_SetupHumanResultsScreen(exit->match_end.match_kind,
                                   exit->match_end.outcome);
        gm_SetupResultsScreenPlayTime(exit->match_end.frame_count / GM_FPS,
                                      gm_80162800(&exit->match_end));
    }

    if (!gm_MatchHasMultipleWinners(&exit->match_end)) {
        gm_SetNextGameModeStateId(id0);
    } else {
        gm_SetNextGameModeStateId(id1);
    }
}

void gmVsMelee_EnterSuddenDeath(GameModeState* state, VsModeData* vs,
                                gm_StartMeleeCallback start_cb,
                                gm_PlayerInitCallback player_cb)
{
    StartMeleeData* start = gm_GetGameModeStateEnterData(state);
    start->rules = vs->start.rules;

    if (start_cb != NULL) {
        start_cb(start, &vs->start);
    }

    {
        ssize_t i;
        for (i = 0; i < GM_MAX_PLAYERS; i++) {
            start->players[i] = vs->start.players[i];
        }

        if (player_cb != NULL) {
            for (i = 0; i < GM_MAX_PLAYERS; i++) {
                player_cb(&start->players[i], &vs->start.players[i]);
            }
        }
    }

    gm_SetupSubColors(start);
    gm_LoadRumbleEnabled(start);
    gm_SetupSuddenDeath(start, &gmVsMelee_VsExitInfo.match_end);
}

void gmVsMelee_ExitSuddenDeath(GameModeState* state)
{
    MatchExitInfo* exit_data = gm_GetGameModeStateExitData(state);
    gm_80166CCC(&gmVsMelee_VsExitInfo.match_end, &exit_data->match_end);
}

void gmVsMelee_EnterResults(GameModeState* state)
{
    ResultsMatchInfo* enter_data = gm_GetGameModeStateEnterData(state);
    gm_80177724(enter_data);
    enter_data->match_end = gmVsMelee_VsExitInfo.match_end;
}

void gmVsMelee_ExitResults(GameModeState* state, VsModeData* vs, u8 state_id)
{
    MatchEnd* match_end;
    u8* ko = ko_counts;
    bool unk_bool;
    int idx;
    u8 unk;
    u16 foo;

    match_end = &gmVsMelee_VsExitInfo.match_end;
    if (!gm_WasMatchCanceled(match_end->outcome)) {
        gm_80168638(match_end);
        gm_80168710(match_end, vs);
    }

    gmVsMelee_UpdateKOCounts(ko, match_end);

    if (gmVsMelee_WasAnyPlayerHuman(match_end)) {
        gm_8016247C(gm_801688AC(match_end));
        if (state[1].id != GM_GAMEMODESTATE_TERMINATE) {
            gm_GetVsPlayMatchTotal();
            unk_bool = false;
            idx = findSmallestLoser(match_end);
            unk = gm_80172DD4(gmMainLib_8015ED98()->x0);
            if (unk != ChKind_None) {
                gm_InitChallengerData(
                    match_end->player_standings[idx].ckind,
                    (match_end->player_standings[idx].x3_u.x0.x3_b0), idx,
                    match_end->player_standings[idx].x4, unk, 0);
                gm_SetNextGameModeStateId(gmVsMode_State_Approach);
                unk_bool = true;
            } else if ((unk = gm_80172D78()) != ChKind_None) {
                gm_InitChallengerData(
                    match_end->player_standings[idx].ckind,
                    (match_end->player_standings[idx].x3_u.x0.x3_b0), idx,
                    match_end->player_standings[idx].x4, unk, 0);
                gm_SetNextGameModeStateId(gmVsMode_State_Approach);
                unk_bool = true;
            } else if ((unk = gm_80172E74()) != ChKind_None) {
                gm_InitChallengerData(
                    match_end->player_standings[idx].ckind,
                    (match_end->player_standings[idx].x3_u.x0.x3_b0), idx,
                    match_end->player_standings[idx].x4, unk, 0);
                gm_SetNextGameModeStateId(gmVsMode_State_Approach);
                unk_bool = true;
            }
            foo = gm_80172F00(gmMainLib_8015EDB0()->x0);
            if (foo != 328) {
                gm_80164504(foo);
            }
            gm_80173DE4(&gmVsMelee_VsExitInfo.match_end);
            gm_80172898(1);
            gm_80173EEC();
            if (!unk_bool && gm_801721EC()) {
                gm_InitChallengerData(ChKind_None, 0, idx, 120, unk, 0);
                gm_SetNextGameModeStateId(gmVsMode_State_Prize);
                unk_bool = true;
            }
            if (unk_bool) {
                lbCardGame_SetupArchive();
                return;
            }
        }
    }

    lbCardGame_SetupArchive();
    gm_SetNextGameModeStateId(state_id);
}
