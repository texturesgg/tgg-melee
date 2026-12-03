
#include "gm_unsplit.h"
#include "gmmain_lib.h"
#include "types.h"
#include <melee/lb/lbcardgame.h>
#include <melee/lb/lbcardnew.h>
#include <melee/lb/lblanguage.h>
#include <melee/ty/toy.h>
#ifdef TARGET_PC
#include "gm_16F1.h"
#include <host_game.h>
#include <melee/lb/lbdvd.h>
#include <stdlib.h>
#endif

/* 1BF948 */ static void bootOnLoad(GameModeState*);
/* 1BF9A8 */ static void bootOnLeave(GameModeState*);
/* 1BFA3C */ static void memcardOnLoad(GameModeState*);

/// @todo Move to toy header
enum TROPHY {
    TROPHY_PIKMIN = 275,
};

struct loadData {
    u32 x0;
    u8 x4;
    u8 mode_id; ///< Copied to ::BootExitData::mode_id to set next mode
};

struct BootExitData {
    u32 x0;
    u8 mode_id;
};

static struct loadData load_data;
static struct BootExitData leave_data;

GameModeState gm_Mode_Boot_States[] = {
    {
        0,
        1,
        0,
        bootOnLoad,
        bootOnLeave,
        GS_MEMCARD,
        &load_data,
        &leave_data,
    },
    {
        -1,
    },
};

void bootOnLoad(GameModeState* scene)
{
    struct loadData* scene_data = gm_GetGameModeStateEnterData(scene);
    scene_data->x4 = 0;
    scene_data->x0 = 0;
#ifdef TARGET_PC
    // TGG_SKIP_INTRO skips the opening movie (off-screen runs).
    // A boot match (tgg_boot_match, TGG_BOOT_MATCH) goes straight to a VS
    // match (gmvsmelee.c).
    if (getenv("TGG_SKIP_INTRO") != NULL || host_boot_match() != NULL) {
        gmMainLib_8046B0F0.skip_intro = true;
    }
#endif
#ifdef TARGET_PC
    // tgg_boot_mode goes to a game mode instead of the opening or title,
    // without skip_intro: that one means a reset, which doesn't count as a
    // power-on (gmMainLib_8015FA34).
    if (host_boot_match() != NULL) {
        scene_data->mode_id = GM_VS;
    } else if (host_boot_mode() >= 0) {
        scene_data->mode_id = host_boot_mode();
    } else
#endif
    if (gmMainLib_8046B0F0.skip_intro == true) {
        scene_data->mode_id = GM_TITLE;
    } else {
        gm_801BF708(0);
        scene_data->mode_id = GM_OPENING_MV;
    }
}

void bootOnLeave(GameModeState* data)
{
    struct BootExitData* scene_data = gm_GetGameModeStateExitData(data);

    if (!Toy_803048C0(TROPHY_PIKMIN)) {
        if (!lb_8001C2D8(0, "01",
                         lbLang_GetLanguageSetting() == LANG_JP ? "GPIJ"
                                                                : "GPIE",
                         "Pikmin dataFile"))
        {
            Toy_803124BC();
            Toy_SetUnlockState(TROPHY_PIKMIN, true);
        }
    }

    gm_SetGameModeOverride(lbCardGame_DecideGameMode);

#ifdef TARGET_PC
    // tgg_boot_mode: leave as the title does on Start (gmtitlemode.c), to the
    // mode asked for in place of the main menu. A waiting challenger comes
    // first and goes on to that mode after.
    if (host_boot_match() == NULL && host_boot_mode() >= 0 &&
        host_boot_mode() != GM_TITLE)
    {
        u8 mode = host_boot_mode();
        lbDvd_SetupVsPreloadCache();
        gm_80173EEC();
        gm_80172898(0x100);
        if (!gm_80173754(mode, 0)) {
            gm_ChangeGameModeAfterCurrentScene(mode);
        }
        return;
    }
#endif

    // Enter mode
    // Gekko "boot to CSS" code changes scene_id to a hardcoded 2 (::GM_VS)
    gm_ChangeGameModeAfterCurrentScene(scene_data->mode_id);
}

GameModeState gm_Mode_MemCard_States[] = {
    {
        0,
        3,
        0,
        memcardOnLoad,
        NULL,
        {
            GS_MEMCARD,
            &load_data,
            &leave_data,
        },
    },
    { -1 },
};

void memcardOnLoad(GameModeState* scene)
{
    struct loadData* temp_r3 = gm_GetGameModeStateEnterData(scene);
    temp_r3->x4 = 0;
    temp_r3->x0 = 1;
}
