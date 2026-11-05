#ifndef MELEE_IT_ITEMATTRS_H
#define MELEE_IT_ITEMATTRS_H

#include <Runtime/platform.h>

#include <melee/it/forward.h>

#include <dat_macros.h>

#include <dolphin/mtx.h>
#include <melee/ft/kinds/ftCommon/types.h>
#include <melee/ft/kinds/ftSeak/types.h>
#include <melee/it/itCharItems.h>
#include <melee/it/itCommonItems.h>
#include <melee/it/itPKFlash.h>
#include <melee/it/itPKThunder.h>
#include <melee/it/itYoyo.h>

typedef struct ArwingLaserAttr {
    /* +0 */ ItemAttrHead* x0;
    /* +4 */ f32 x4;
    /* +8 */ f32 x8;
} ArwingLaserAttr;

typedef struct itCerebiAttributes {
    /* +0 */ f32 scale;
    /* +4 */ Vec2 velocity;
    /* +C */ f32 vertical_acceleration;
} itCerebiAttributes;

typedef struct itFFlowerFlameAttributes {
    /* +0 */ f32 lifetime;
} itFFlowerFlameAttributes;

typedef struct itMarioFireballAttributes {
    /*  +0 */ f32 x0;
    /*  +4 */ f32 x4;
    /*  +8 */ f32 x8;
    /*  +C */ f32 xC;
    /* +10 */ f32 x10;
} itMarioFireballAttributes;

typedef struct itLuigiFireballAttributes {
    /* +0 */ f32 x0;
    /* +4 */ f32 x4;
    /* +8 */ f32 x8;
    /* +C */ f32 xC;
} itLuigiFireballAttributes;

typedef struct itHeihoAttributes {
    /*  +0 */ s32* x0;
    /*  +4 */ f32 speed[3];
    /* +10 */ u8 x10[4];
    /* +14 */ f32 x14;
} itHeihoAttributes;

typedef struct itLugiaAeroblastAttributes {
    /* +0 */ f32 lifetime;
    /* +4 */ f32 x4;
    /* +8 */ f32 x8;
    /* +C */ f32 xC;
} itLugiaAeroblastAttributes;

typedef struct itParasolAttributes {
    /* +0 */ f32 x0;
    /* +4 */ f32 x4;
    /* +8 */ f32 x8;
    /* +C */ f32 xC;
} itParasolAttributes;

typedef struct itRabbitCAttributes {
    /* +0 */ f32 x0;
} itRabbitCAttributes;

typedef struct itMetalBAttributes {
    /* +0 */ f32 x0;
    /* +4 */ f32 x4;
} itMetalBAttributes;

typedef struct {
    f32 x0;
} ItMetamonVars;

typedef struct {
    f32 x0;
    f32 x4;
    f32 x8;
    f32 xC;
    f32 x10;
    f32 x14;
    f32 x18;
    f32 x1C;
    f32 x20;
    f32 x24;
    f32 x28;
    f32 x2C;
} ItZeldaDinFire_ItemVars;

typedef struct KinokoAttrs {
    /* +0 */ f32 x0;
    /* +4 */ f32 x4;
    /* +8 */ HSD_AnimJoint* x8[2];
} KinokoAttrs;

typedef struct {
    f32 speed;
    f32 accel;
} StarAttrs;

typedef struct StarRodAttributes {
    s32 x0;
    Vec x4;
} StarRodAttributes;

typedef struct StarRodStarAttrs {
    f32 x0;
    f32 x4;
    f32 x8;
    f32 xC;
    f32 x10;
    s32 x14;
    s32 x18;
    f32 x1C;
} StarRodStarAttrs;

typedef struct itDoseiAttributes {
    f32 unk0;
    s32 unk4;
    f32 unk8;
    s32 unkC;
    s32 unk10;
    s32 unk14;
} itDoseiAttributes;

typedef struct itGShell_Attrs {
    f32 x0;
    f32 x4;
    f32 x8;
    f32 xC;
    f32 x10;
    f32 x14;
    char pad18[0x1C - 0x18];
    f32 x1C;
    f32 x20;
    f32 x24;
    f32 x28;
    f32 x2C;
    f32 x30;
    Vec x34;
} itGShell_Attrs;

typedef struct itHammerData {
    u32 x0;
    u32 x4;
    f32 x8;
} itHammerData;

typedef struct itKirbyCutterBeamAttributes {
    f32 x0_speed;
    f32 x4_vel;
    f32 x8_lifetime;
    f32 xC_decel;
} itKirbyCutterBeamAttributes;

typedef struct itKoopaFlame_Attributes {
    f32 x0_lifetime;        // 28.0
    f32 x4_hitbox_lifetime; // 20.0
    f32 x8_min_speed;       // 1.9
    f32 xC_max_speed;       // 2.2
    f32 x10_min_angle;      // 2.1816616
    f32 x14_max_angle;      // 2.5307274
} itKoopaFlame_Attributes;

typedef struct itLipstickSporeAttributes {
    f32 x0;
    f32 x4;
    f32 x8;
    f32 xC;
    f32 x10;
    s32 x14;
    s32 x18;
} itLipstickSporeAttributes;

typedef struct {
    f32 x0;
    f32 x4;
    itECB x8;
} itMsBomb_Attrs;

typedef struct itRShell_Attrs {
    f32 x0;
    f32 x4;
    f32 x8;
    f32 xC;
    f32 x10;
    Vec3 x14;
    f32 x20;
    f32 x24;
    f32 x28;
    f32 x2C;
    char pad30[0x38 - 0x30];
    f32 x38; // rotation multiplier (gshell x20)
    f32 x3C;
    f32 x40;
    f32 x44;
    Vec x48;
    s32 x54;
} itRShell_Attrs;

typedef struct itSeakNeedleThrownAttributes {
    f32 x0;
    f32 x4;
    f32 x8;
} itSeakNeedleThrownAttributes;

typedef struct itZGShell_Attrs {
    ItemAttrHead* x0;
    f32 x4;
    f32 x8;
    f32 xC;
    f32 x10;
    f32 x14;
    f32 x18;
    f32 x1C;
    f32 x20;
    f32 x24;
    f32 x28;
    f32 x2C;
    f32 x30;
    f32 x34;
    f32 x38;
    Vec x3C;
} itZGShell_Attrs;

/// Layouts and shared views of #Article::x4_specialAttributes.
/// The annotated variants use @c Article::kind (see #it_804D6D20_t and
/// #GroundItemData).
/// @todo Bind and annotate the remaining variants for the DAT walk.
union ItemSpecialAttributes {
    ItCapsuleAttr capsule DAT_IF(Article::kind == It_Kind_Capsule);
    itBoxAttributes box DAT_IF(Article::kind == It_Kind_Box);
    itTaruAttributes taru DAT_IF(Article::kind == It_Kind_Taru);
    itEgg_ItemVars egg DAT_IF(Article::kind == It_Kind_Egg);
    itKusudamaAttributes kusudama DAT_IF(Article::kind == It_Kind_Kusudama);
    itTaruCann_DatAttrs tarucann DAT_IF(Article::kind == It_Kind_TaruCann);
    itBombHeiAttributes bombhei DAT_IF(Article::kind == It_Kind_BombHei);
    HeartContainerAttr heart DAT_IF(Article::kind == It_Kind_Heart);
    MaximTomatoSpecialAttr tomato DAT_IF(Article::kind == It_Kind_Tomato);
    itStar_ItemVars star DAT_IF(Article::kind == It_Kind_Star);
    itBatAttributes bat DAT_IF(Article::kind == It_Kind_Bat);
    ItLGunAttr l_gun DAT_IF(Article::kind == It_Kind_L_Gun);
    itFreezeAttributes freeze DAT_IF(Article::kind == It_Kind_Freeze);
    itFlipper_DatAttrs flipper DAT_IF(Article::kind == It_Kind_Flipper);
    itSScopeAttributes s_scope DAT_IF(Article::kind == It_Kind_S_Scope);
    itLipstickAttributes lipstick DAT_IF(Article::kind == It_Kind_LipStick);
    itHarisen_DatAttrs harisen DAT_IF(Article::kind == It_Kind_Harisen);
    FFlowerAttr f_flower DAT_IF(Article::kind == It_Kind_F_Flower);
    itWstarAttributes wstar DAT_IF(Article::kind == It_Kind_WStar);
    itMBallAttributes m_ball DAT_IF(Article::kind == It_Kind_M_Ball);
    ItLGunRayAttr l_gun_ray DAT_IF(Article::kind == It_Kind_L_Gun_Ray);
    ScopeBeamAttrs s_scope_beam DAT_IF(Article::kind == It_Kind_S_Scope_Beam);
    ItLGunBeamAttr l_gun_beam DAT_IF(Article::kind == It_Kind_L_Gun_Beam);
    itHammerheadAttributes hammer_head DAT_IF(Article::kind ==
                                              It_Kind_Hammer_Head);
    itEvYoshiEgg_DatAttrs evyoshiegg DAT_IF(Article::kind ==
                                            It_Kind_EvYoshiEgg);

    // Other layouts and shared views used by item callers.
    ArwingLaserAttr arwing_laser DAT_IF(Article::kind == 234);
    itCerebiAttributes cerebi DAT_IF(Article::kind == 184);
    /// A view of #itSeakChain_Attrs (kind 97) that the chain's segments use.
    struct itChainSegment chain_segment DAT_IF(0);
    itChicoritaAttr chicorita DAT_IF(Article::kind == 162);
    itChicoritaLeafAttr chicorita_leaf DAT_IF(Article::kind == 191);
    itClimbersBlizzardAttributes climbers_blizzard DAT_IF(Article::kind ==
                                                          107);
    itClimbersIceAttributes climbers_ice DAT_IF(Article::kind == 106 ||
                                                Article::kind == 133);
    itClimbersStringAttributes climbers_string DAT_IF(Article::kind == 113);
    itCoinAttributes coin DAT_IF(Article::kind == 159);
    itCrazyHandBombAttributes crazy_hand_bomb DAT_IF(Article::kind == 129);
    itDoseiAttributes dosei DAT_IF(Article::kind == 7);
    itDrMarioPillAttributes dr_mario_pill DAT_IF(Article::kind == 49 ||
                                                 Article::kind == 131);
    itFFlowerFlameAttributes f_flower_flame DAT_IF(Article::kind == 41);
    itFireAttributes fire DAT_IF(Article::kind == 167);
    itFlashAttributes flash DAT_IF(Article::kind == 68 ||
                                   Article::kind == 145);
    itFlashExplAttributes flash_expl DAT_IF(Article::kind == 78 ||
                                            Article::kind == 146);
    itFoodsAttributes foods DAT_IF(Article::kind == 18);
    FoxIllusionAttr fox_illusion DAT_IF(Article::kind == 56 ||
                                        Article::kind == 57);
    FoxLaserAttr fox_laser DAT_IF(Article::kind == 54 || Article::kind == 55 ||
                                  Article::kind == 136 ||
                                  Article::kind == 137);
    itFreezerAttributes freezer DAT_IF(Article::kind == 169);
    itFushigibanaAttributes fushigibana DAT_IF(Article::kind == 190);
    itGShell_Attrs g_shell DAT_IF(Article::kind == 14);
    itGamewatchAttributes
        gamewatch DAT_IF(Article::kind == 114 || Article::kind == 115 ||
                         Article::kind == 116 || Article::kind == 117 ||
                         Article::kind == 118 || Article::kind == 119 ||
                         Article::kind == 120 || Article::kind == 121 ||
                         Article::kind == 124 || Article::kind == 156);
    itGamewatchchefAttributes gamewatchchef DAT_IF(Article::kind == 122 ||
                                                   Article::kind == 155);
    itGreatFoxLaser_Attrs great_fox_laser DAT_IF(Article::kind == 235);
    itHammerData hammer_data DAT_IF(Article::kind == 28);
    itHassamAttributes hassam DAT_IF(Article::kind == 171);
    itHeihoAttributes heiho DAT_IF(Article::kind == 210);
    itHinoarashiAttributes hinoarashi DAT_IF(Article::kind == 188 ||
                                             Article::kind == 206);
    itHitodemanAttributes hitodeman DAT_IF(Article::kind == 185 ||
                                           Article::kind == 204);
    itHououAttr houou DAT_IF(Article::kind == 179 || Article::kind == 203);
    itKabigonAttributes kabigon DAT_IF(Article::kind == 163);
    itKamexAttributes kamex DAT_IF(Article::kind == 164);
    itKamexHydroPumpAttributes kamex_hydro_pump DAT_IF(Article::kind == 192);
    KinokoAttrs kinoko DAT_IF(Article::kind == 26 || Article::kind == 27);
    itKirbyCutterBeamAttributes kirby_cutter_beam DAT_IF(Article::kind == 50);
    itkireihanaAttributes kireihana DAT_IF(Article::kind == 176);
    itKoopaFlame_Attributes koopa_flame DAT_IF(Article::kind == 100 ||
                                               Article::kind == 154);
    itKyasarinAttributes kyasarin DAT_IF(Article::kind == 233);
    itKyasarinEggAttributes kyasarin_egg DAT_IF(Article::kind == 236);
    itLeadeadAttributes leadead DAT_IF(Article::kind == 44);
    itLikelikeAttributes likelike DAT_IF(Article::kind == 213);
    itLinkArrowAttributes link_arrow DAT_IF(Article::kind == 64 ||
                                            Article::kind == 65 ||
                                            Article::kind == 140 ||
                                            Article::kind == 141);
    itLinkBombAttributes link_bomb DAT_IF(Article::kind == 58 ||
                                          Article::kind == 59);
    itLinkBoomerangAttributes link_boomerang DAT_IF(Article::kind == 60 ||
                                                    Article::kind == 61);
    itLinkHookshotAttributes link_hookshot DAT_IF(Article::kind == 62 ||
                                                  Article::kind == 63);
    itLipstickSporeAttributes lipstick_spore DAT_IF(Article::kind == 37);
    itLizardonAttributes lizardon DAT_IF(Article::kind == 166 ||
                                         Article::kind == 195 ||
                                         Article::kind == 196 ||
                                         Article::kind == 197 ||
                                         Article::kind == 198);
    itLuckyAttributes lucky DAT_IF(Article::kind == 186);
    itLuckyEggAttributes lucky_egg DAT_IF(Article::kind == 205);
    itLugiaAttributes lugia DAT_IF(Article::kind == 178);
    itLugiaAeroblastAttributes lugia_aeroblast DAT_IF(Article::kind == 200 ||
                                                      Article::kind == 201 ||
                                                      Article::kind == 202);
    itLuigiFireballAttributes luigi_fireball DAT_IF(Article::kind == 105 ||
                                                    Article::kind == 132);
    itMDisableAttributes m_disable DAT_IF(Article::kind == 110);
    itMarilAttributes maril DAT_IF(Article::kind == 189);
    itMarumineAttributes marumine DAT_IF(Article::kind == 177);
    itMarioFireballAttributes mario_fireball DAT_IF(Article::kind == 48 ||
                                                    Article::kind == 130);
    itMasterHandBulletAttributes master_hand_bullet
        DAT_IF(Article::kind == 126 || Article::kind == 128);
    itMasterHandLaserAttributes
        master_hand_laser DAT_IF(Article::kind == 125 || Article::kind == 127);
    itMetalBAttributes metal_b DAT_IF(Article::kind == 32);
    itMatadogasAttributes matadogas DAT_IF(Article::kind == 165 ||
                                           Article::kind == 193 ||
                                           Article::kind == 194);
    ItMetamonVars metamon DAT_IF(Article::kind == 180);
    MewVars mew DAT_IF(Article::kind == 183);
    itMewtwoShadowball_DatAttrs
        mewtwo_shadowball DAT_IF(Article::kind == 112 || Article::kind == 144);
    itMsBomb_Attrs ms_bomb DAT_IF(Article::kind == 19);
    itNessPKFireAttributes ness_pk_fire DAT_IF(Article::kind == 66);
    itNessPKFirepillarAttributes ness_pk_firepillar DAT_IF(Article::kind ==
                                                           67);
    itNokoNoko_DatAttrs noko_noko DAT_IF(Article::kind == 211);
    itOctarockAttributes octarock DAT_IF(Article::kind == 45);
    itOldkuriAttributes oldkuri DAT_IF(Article::kind == 43 ||
                                       Article::kind == 208);
    itOldottoseaAttributes oldottosea DAT_IF(Article::kind == 46 ||
                                             Article::kind == 216);
    itParasolAttributes parasol DAT_IF(Article::kind == 13);
    itPatapataAttributes patapata DAT_IF(Article::kind == 212);
    itPeachToadSporeAttributes peach_toad_spore DAT_IF(Article::kind == 111 ||
                                                       Article::kind == 135);
    itPeachTurnipAttributes peach_turnip DAT_IF(Article::kind == 99);
    itPikachutJoltGroundAttributes pikachut_jolt_ground
        DAT_IF(Article::kind == 89 || Article::kind == 91 ||
               Article::kind == 147 || Article::kind == 149);
    itPikachuthunderAttributes pikachuthunder DAT_IF(Article::kind == 81 ||
                                                     Article::kind == 82);
    itPKThunderAttributes pk_thunder DAT_IF(Article::kind == 69);
    itPippiAttributes pippi DAT_IF(Article::kind == 181);
    itPokemonSpawn_DatAttrs pokemon_spawn DAT_IF(Article::kind == 160);
    itRabbitCAttributes rabbit_c DAT_IF(Article::kind == 31);
    itRShell_Attrs r_shell DAT_IF(Article::kind == 15);
    itSamusBombAttributes samus_bomb DAT_IF(Article::kind == 93);
    itSamusChargeShot_Attributes
        samus_charge_shot DAT_IF(Article::kind == 94 || Article::kind == 151);
    itSamusGrappleAttributes samus_grapple DAT_IF(Article::kind == 96);
    itSamusMissileAttributes samus_missile DAT_IF(Article::kind == 95);
    itSanseijuuAttributes sanseijuu DAT_IF(Article::kind == 173 ||
                                           Article::kind == 174 ||
                                           Article::kind == 175);
    itSeakChain_Attrs seak_chain DAT_IF(Article::kind == 97);
    itSeakNeedleThrownAttributes
        seak_needle_thrown DAT_IF(Article::kind == 79 || Article::kind == 152);
    itsonansAttributes sonans DAT_IF(Article::kind == 170);
    StarRodAttributes star_rod DAT_IF(Article::kind == 22);
    StarRodStarAttrs star_rod_star DAT_IF(Article::kind == 36);
    itSwordAttributes sword DAT_IF(Article::kind == 12);
    /// A view of the tether items' attributes (Link's and Samus's).
    struct TetherAttributes tether DAT_IF(0);
    itThunderPokemonAttributes thunder_pokemon DAT_IF(Article::kind == 168);
    itTincleAttributes tincle DAT_IF(Article::kind == 221);
    itTogepyAttributes togepy DAT_IF(Article::kind == 182);
    itToolsAttributes tools DAT_IF(Article::kind == 230);
    itTosakinto_Attrs tosakinto DAT_IF(Article::kind == 161);
    itUnkAttributes unk1 DAT_IF(Article::kind == 52);
    /// Not data: a field of an item's variables (#it_80272818).
    it_2728_DatAttrs unk_2728 DAT_IF(0);
    it_2E5A_Attrs unk_2e5a DAT_IF(Article::kind == 158);
    itUnknownAttributes unknown DAT_IF(Article::kind == 172 ||
                                       Article::kind == 199);
    itWhispyAppleAttributes whispy_apple DAT_IF(Article::kind == 225 ||
                                                Article::kind == 226);
    itWhiteBeaAttributes white_bea DAT_IF(Article::kind == 217);
    itYoshiEggThrowAttributes yoshi_egg_throw DAT_IF(Article::kind == 86);
    StarAttrs yoshi_star DAT_IF(Article::kind == 88);
    itYoyoAttributes yoyo DAT_IF(Article::kind == 102);
    ItZeldaDinFire_ItemVars zelda_din_fire DAT_IF(Article::kind == 108);
    itZeldaDinFireExplodeAttributes
        zelda_din_fire_explode DAT_IF(Article::kind == 109);
    itZGShell_Attrs zg_shell DAT_IF(Article::kind == 219);
};

#endif
