---
title: "Constants"
label: "Constants"
description: "All tgg.* constant namespaces for actions, modes, buttons, keys, rules, fighter attributes, and checks."
---

Named constants live under `tgg.<group>.<NAME>` in Luau and `TGG_<GROUP>_<NAME>` in C.

## Groups

| Namespace | C prefix | Side | Count | Description |
| --- | --- | --- | --- | --- |
| [`tgg.action`](#tggaction) | `TGG_ACTION_*` | `sim.luau` or `view.luau` | 342 | The common action states. |
| [`tgg.mode`](#tggmode) | `TGG_MODE_*` | `sim.luau` or `view.luau` | 45 | The game modes. |
| [`tgg.rule`](#tggrule) | `TGG_RULE_*` | `sim.luau` or `view.luau` | 12 | A rule for `tgg.save.rule` and `tgg.save.set_rule`, with the numbers the game keeps for it. |
| [`tgg.rule_mode`](#tggrule_mode) | `TGG_RULE_MODE_*` | `sim.luau` or `view.luau` | 4 | `tgg.rule.MODE`'s values. |
| [`tgg.attribute`](#tggattribute) | `TGG_ATTRIBUTE_*` | `sim.luau` or `view.luau` | 13 | A fighter attribute for `fighter:attribute` and `fighter:set_attribute`. Speeds are in units a frame. |
| [`tgg.source`](#tggsource) | `TGG_SOURCE_*` | `sim.luau` or `view.luau` | 4 | What dealt damage: `tgg_damage`'s `source_kind`. |
| [`tgg.check`](#tggcheck) | `TGG_CHECK_*` | `sim.luau` or `view.luau` | 11 | Which of the game's checks a fighter_check or stage_check event is about: `tgg_check`'s `kind`. |
| [`tgg.offer`](#tggoffer) | `TGG_OFFER_*` | `sim.luau` or `view.luau` | 3 | What the stage select does with a stage: `tgg_stage_offered`'s `state`. |
| [`tgg.player`](#tggplayer) | `TGG_PLAYER_*` | `sim.luau` or `view.luau` | 4 | Constants defined in `tgg/player.h`. |
| [`tgg.align`](#tggalign) | `TGG_ALIGN_*` | `view.luau` | 3 | Constants defined in `tgg/draw.h`. |
| [`tgg.draw`](#tggdraw) | `TGG_DRAW_*` | `view.luau` | 2 | Constants defined in `tgg/draw.h`. |
| [`tgg.snapshot`](#tggsnapshot) | `TGG_SNAPSHOT_*` | `view.luau` | 4 | Constants defined in `tgg/snapshot.h`. |
| [`tgg.button`](#tggbutton) | `TGG_BUTTON_*` | `sim.luau` or `view.luau` | 12 | Constants defined in `tgg/input.h`. |
| [`tgg.menu`](#tggmenu) | `TGG_MENU_*` | `sim.luau` or `view.luau` | 12 | Constants defined in `tgg/input.h`. |
| [`tgg.key`](#tggkey) | `TGG_KEY_*` | `view.luau` | 29 | Constants defined in `tgg/input.h`. |
| [`tgg.sound`](#tggsound) | `TGG_SOUND_*` | `view.luau` | 4 | Constants defined in `tgg/draw.h`. |

## tgg.action

`sim.luau` or `view.luau` · since `1.0` · C prefix `TGG_ACTION_*`

The common action states.

| Luau | C | Value |
| --- | --- | --- |
| `tgg.action.DEAD_DOWN` | `TGG_ACTION_DEAD_DOWN` | `0` |
| `tgg.action.DEAD_LEFT` | `TGG_ACTION_DEAD_LEFT` | `1` |
| `tgg.action.DEAD_RIGHT` | `TGG_ACTION_DEAD_RIGHT` | `2` |
| `tgg.action.DEAD_UP` | `TGG_ACTION_DEAD_UP` | `3` |
| `tgg.action.DEAD_UP_STAR` | `TGG_ACTION_DEAD_UP_STAR` | `4` |
| `tgg.action.DEAD_UP_STAR_ICE` | `TGG_ACTION_DEAD_UP_STAR_ICE` | `5` |
| `tgg.action.DEAD_UP_FALL` | `TGG_ACTION_DEAD_UP_FALL` | `6` |
| `tgg.action.DEAD_UP_FALL_HIT_CAMERA` | `TGG_ACTION_DEAD_UP_FALL_HIT_CAMERA` | `7` |
| `tgg.action.DEAD_UP_FALL_HIT_CAMERA_FLAT` | `TGG_ACTION_DEAD_UP_FALL_HIT_CAMERA_FLAT` | `8` |
| `tgg.action.DEAD_UP_FALL_ICE` | `TGG_ACTION_DEAD_UP_FALL_ICE` | `9` |
| `tgg.action.DEAD_UP_FALL_HIT_CAMERA_ICE` | `TGG_ACTION_DEAD_UP_FALL_HIT_CAMERA_ICE` | `10` |
| `tgg.action.SLEEP` | `TGG_ACTION_SLEEP` | `11` |
| `tgg.action.REBIRTH` | `TGG_ACTION_REBIRTH` | `12` |
| `tgg.action.REBIRTH_WAIT` | `TGG_ACTION_REBIRTH_WAIT` | `13` |
| `tgg.action.WAIT` | `TGG_ACTION_WAIT` | `14` |
| `tgg.action.WALK_SLOW` | `TGG_ACTION_WALK_SLOW` | `15` |
| `tgg.action.WALK_MIDDLE` | `TGG_ACTION_WALK_MIDDLE` | `16` |
| `tgg.action.WALK_FAST` | `TGG_ACTION_WALK_FAST` | `17` |
| `tgg.action.TURN` | `TGG_ACTION_TURN` | `18` |
| `tgg.action.TURN_RUN` | `TGG_ACTION_TURN_RUN` | `19` |
| `tgg.action.DASH` | `TGG_ACTION_DASH` | `20` |
| `tgg.action.RUN` | `TGG_ACTION_RUN` | `21` |
| `tgg.action.RUN_DIRECT` | `TGG_ACTION_RUN_DIRECT` | `22` |
| `tgg.action.RUN_BRAKE` | `TGG_ACTION_RUN_BRAKE` | `23` |
| `tgg.action.KNEE_BEND` | `TGG_ACTION_KNEE_BEND` | `24` |
| `tgg.action.JUMP_F` | `TGG_ACTION_JUMP_F` | `25` |
| `tgg.action.JUMP_B` | `TGG_ACTION_JUMP_B` | `26` |
| `tgg.action.JUMP_AERIAL_F` | `TGG_ACTION_JUMP_AERIAL_F` | `27` |
| `tgg.action.JUMP_AERIAL_B` | `TGG_ACTION_JUMP_AERIAL_B` | `28` |
| `tgg.action.FALL` | `TGG_ACTION_FALL` | `29` |
| `tgg.action.FALL_F` | `TGG_ACTION_FALL_F` | `30` |
| `tgg.action.FALL_B` | `TGG_ACTION_FALL_B` | `31` |
| `tgg.action.FALL_AERIAL` | `TGG_ACTION_FALL_AERIAL` | `32` |
| `tgg.action.FALL_AERIAL_F` | `TGG_ACTION_FALL_AERIAL_F` | `33` |
| `tgg.action.FALL_AERIAL_B` | `TGG_ACTION_FALL_AERIAL_B` | `34` |
| `tgg.action.FALL_SPECIAL` | `TGG_ACTION_FALL_SPECIAL` | `35` |
| `tgg.action.FALL_SPECIAL_F` | `TGG_ACTION_FALL_SPECIAL_F` | `36` |
| `tgg.action.FALL_SPECIAL_B` | `TGG_ACTION_FALL_SPECIAL_B` | `37` |
| `tgg.action.DAMAGE_FALL` | `TGG_ACTION_DAMAGE_FALL` | `38` |
| `tgg.action.SQUAT` | `TGG_ACTION_SQUAT` | `39` |
| `tgg.action.SQUAT_WAIT` | `TGG_ACTION_SQUAT_WAIT` | `40` |
| `tgg.action.SQUAT_RV` | `TGG_ACTION_SQUAT_RV` | `41` |
| `tgg.action.LANDING` | `TGG_ACTION_LANDING` | `42` |
| `tgg.action.LANDING_FALL_SPECIAL` | `TGG_ACTION_LANDING_FALL_SPECIAL` | `43` |
| `tgg.action.ATTACK11` | `TGG_ACTION_ATTACK11` | `44` |
| `tgg.action.ATTACK12` | `TGG_ACTION_ATTACK12` | `45` |
| `tgg.action.ATTACK13` | `TGG_ACTION_ATTACK13` | `46` |
| `tgg.action.ATTACK100_START` | `TGG_ACTION_ATTACK100_START` | `47` |
| `tgg.action.ATTACK100_LOOP` | `TGG_ACTION_ATTACK100_LOOP` | `48` |
| `tgg.action.ATTACK100_END` | `TGG_ACTION_ATTACK100_END` | `49` |
| `tgg.action.ATTACK_DASH` | `TGG_ACTION_ATTACK_DASH` | `50` |
| `tgg.action.ATTACK_S3_HI` | `TGG_ACTION_ATTACK_S3_HI` | `51` |
| `tgg.action.ATTACK_S3_HI_S` | `TGG_ACTION_ATTACK_S3_HI_S` | `52` |
| `tgg.action.ATTACK_S3_S` | `TGG_ACTION_ATTACK_S3_S` | `53` |
| `tgg.action.ATTACK_S3_LW_S` | `TGG_ACTION_ATTACK_S3_LW_S` | `54` |
| `tgg.action.ATTACK_S3_LW` | `TGG_ACTION_ATTACK_S3_LW` | `55` |
| `tgg.action.ATTACK_HI3` | `TGG_ACTION_ATTACK_HI3` | `56` |
| `tgg.action.ATTACK_LW3` | `TGG_ACTION_ATTACK_LW3` | `57` |
| `tgg.action.ATTACK_S4_HI` | `TGG_ACTION_ATTACK_S4_HI` | `58` |
| `tgg.action.ATTACK_S4_HI_S` | `TGG_ACTION_ATTACK_S4_HI_S` | `59` |
| `tgg.action.ATTACK_S4_S` | `TGG_ACTION_ATTACK_S4_S` | `60` |
| `tgg.action.ATTACK_S4_LW_S` | `TGG_ACTION_ATTACK_S4_LW_S` | `61` |
| `tgg.action.ATTACK_S4_LW` | `TGG_ACTION_ATTACK_S4_LW` | `62` |
| `tgg.action.ATTACK_HI4` | `TGG_ACTION_ATTACK_HI4` | `63` |
| `tgg.action.ATTACK_LW4` | `TGG_ACTION_ATTACK_LW4` | `64` |
| `tgg.action.ATTACK_AIR_N` | `TGG_ACTION_ATTACK_AIR_N` | `65` |
| `tgg.action.ATTACK_AIR_F` | `TGG_ACTION_ATTACK_AIR_F` | `66` |
| `tgg.action.ATTACK_AIR_B` | `TGG_ACTION_ATTACK_AIR_B` | `67` |
| `tgg.action.ATTACK_AIR_HI` | `TGG_ACTION_ATTACK_AIR_HI` | `68` |
| `tgg.action.ATTACK_AIR_LW` | `TGG_ACTION_ATTACK_AIR_LW` | `69` |
| `tgg.action.LANDING_AIR_N` | `TGG_ACTION_LANDING_AIR_N` | `70` |
| `tgg.action.LANDING_AIR_F` | `TGG_ACTION_LANDING_AIR_F` | `71` |
| `tgg.action.LANDING_AIR_B` | `TGG_ACTION_LANDING_AIR_B` | `72` |
| `tgg.action.LANDING_AIR_HI` | `TGG_ACTION_LANDING_AIR_HI` | `73` |
| `tgg.action.LANDING_AIR_LW` | `TGG_ACTION_LANDING_AIR_LW` | `74` |
| `tgg.action.DAMAGE_HI1` | `TGG_ACTION_DAMAGE_HI1` | `75` |
| `tgg.action.DAMAGE_HI2` | `TGG_ACTION_DAMAGE_HI2` | `76` |
| `tgg.action.DAMAGE_HI3` | `TGG_ACTION_DAMAGE_HI3` | `77` |
| `tgg.action.DAMAGE_N1` | `TGG_ACTION_DAMAGE_N1` | `78` |
| `tgg.action.DAMAGE_N2` | `TGG_ACTION_DAMAGE_N2` | `79` |
| `tgg.action.DAMAGE_N3` | `TGG_ACTION_DAMAGE_N3` | `80` |
| `tgg.action.DAMAGE_LW1` | `TGG_ACTION_DAMAGE_LW1` | `81` |
| `tgg.action.DAMAGE_LW2` | `TGG_ACTION_DAMAGE_LW2` | `82` |
| `tgg.action.DAMAGE_LW3` | `TGG_ACTION_DAMAGE_LW3` | `83` |
| `tgg.action.DAMAGE_AIR1` | `TGG_ACTION_DAMAGE_AIR1` | `84` |
| `tgg.action.DAMAGE_AIR2` | `TGG_ACTION_DAMAGE_AIR2` | `85` |
| `tgg.action.DAMAGE_AIR3` | `TGG_ACTION_DAMAGE_AIR3` | `86` |
| `tgg.action.DAMAGE_FLY_HI` | `TGG_ACTION_DAMAGE_FLY_HI` | `87` |
| `tgg.action.DAMAGE_FLY_N` | `TGG_ACTION_DAMAGE_FLY_N` | `88` |
| `tgg.action.DAMAGE_FLY_LW` | `TGG_ACTION_DAMAGE_FLY_LW` | `89` |
| `tgg.action.DAMAGE_FLY_TOP` | `TGG_ACTION_DAMAGE_FLY_TOP` | `90` |
| `tgg.action.DAMAGE_FLY_ROLL` | `TGG_ACTION_DAMAGE_FLY_ROLL` | `91` |
| `tgg.action.LIGHT_GET` | `TGG_ACTION_LIGHT_GET` | `92` |
| `tgg.action.HEAVY_GET` | `TGG_ACTION_HEAVY_GET` | `93` |
| `tgg.action.LIGHT_THROW_F` | `TGG_ACTION_LIGHT_THROW_F` | `94` |
| `tgg.action.LIGHT_THROW_B` | `TGG_ACTION_LIGHT_THROW_B` | `95` |
| `tgg.action.LIGHT_THROW_HI` | `TGG_ACTION_LIGHT_THROW_HI` | `96` |
| `tgg.action.LIGHT_THROW_LW` | `TGG_ACTION_LIGHT_THROW_LW` | `97` |
| `tgg.action.LIGHT_THROW_DASH` | `TGG_ACTION_LIGHT_THROW_DASH` | `98` |
| `tgg.action.LIGHT_THROW_DROP` | `TGG_ACTION_LIGHT_THROW_DROP` | `99` |
| `tgg.action.LIGHT_THROW_AIR_F` | `TGG_ACTION_LIGHT_THROW_AIR_F` | `100` |
| `tgg.action.LIGHT_THROW_AIR_B` | `TGG_ACTION_LIGHT_THROW_AIR_B` | `101` |
| `tgg.action.LIGHT_THROW_AIR_HI` | `TGG_ACTION_LIGHT_THROW_AIR_HI` | `102` |
| `tgg.action.LIGHT_THROW_AIR_LW` | `TGG_ACTION_LIGHT_THROW_AIR_LW` | `103` |
| `tgg.action.HEAVY_THROW_F` | `TGG_ACTION_HEAVY_THROW_F` | `104` |
| `tgg.action.HEAVY_THROW_B` | `TGG_ACTION_HEAVY_THROW_B` | `105` |
| `tgg.action.HEAVY_THROW_HI` | `TGG_ACTION_HEAVY_THROW_HI` | `106` |
| `tgg.action.HEAVY_THROW_LW` | `TGG_ACTION_HEAVY_THROW_LW` | `107` |
| `tgg.action.LIGHT_THROW_F4` | `TGG_ACTION_LIGHT_THROW_F4` | `108` |
| `tgg.action.LIGHT_THROW_B4` | `TGG_ACTION_LIGHT_THROW_B4` | `109` |
| `tgg.action.LIGHT_THROW_HI4` | `TGG_ACTION_LIGHT_THROW_HI4` | `110` |
| `tgg.action.LIGHT_THROW_LW4` | `TGG_ACTION_LIGHT_THROW_LW4` | `111` |
| `tgg.action.LIGHT_THROW_AIR_F4` | `TGG_ACTION_LIGHT_THROW_AIR_F4` | `112` |
| `tgg.action.LIGHT_THROW_AIR_B4` | `TGG_ACTION_LIGHT_THROW_AIR_B4` | `113` |
| `tgg.action.LIGHT_THROW_AIR_HI4` | `TGG_ACTION_LIGHT_THROW_AIR_HI4` | `114` |
| `tgg.action.LIGHT_THROW_AIR_LW4` | `TGG_ACTION_LIGHT_THROW_AIR_LW4` | `115` |
| `tgg.action.HEAVY_THROW_F4` | `TGG_ACTION_HEAVY_THROW_F4` | `116` |
| `tgg.action.HEAVY_THROW_B4` | `TGG_ACTION_HEAVY_THROW_B4` | `117` |
| `tgg.action.HEAVY_THROW_HI4` | `TGG_ACTION_HEAVY_THROW_HI4` | `118` |
| `tgg.action.HEAVY_THROW_LW4` | `TGG_ACTION_HEAVY_THROW_LW4` | `119` |
| `tgg.action.SWORD_SWING1` | `TGG_ACTION_SWORD_SWING1` | `120` |
| `tgg.action.SWORD_SWING3` | `TGG_ACTION_SWORD_SWING3` | `121` |
| `tgg.action.SWORD_SWING4` | `TGG_ACTION_SWORD_SWING4` | `122` |
| `tgg.action.SWORD_SWING_DASH` | `TGG_ACTION_SWORD_SWING_DASH` | `123` |
| `tgg.action.BAT_SWING1` | `TGG_ACTION_BAT_SWING1` | `124` |
| `tgg.action.BAT_SWING3` | `TGG_ACTION_BAT_SWING3` | `125` |
| `tgg.action.BAT_SWING4` | `TGG_ACTION_BAT_SWING4` | `126` |
| `tgg.action.BAT_SWING_DASH` | `TGG_ACTION_BAT_SWING_DASH` | `127` |
| `tgg.action.PARASOL_SWING1` | `TGG_ACTION_PARASOL_SWING1` | `128` |
| `tgg.action.PARASOL_SWING3` | `TGG_ACTION_PARASOL_SWING3` | `129` |
| `tgg.action.PARASOL_SWING4` | `TGG_ACTION_PARASOL_SWING4` | `130` |
| `tgg.action.PARASOL_SWING_DASH` | `TGG_ACTION_PARASOL_SWING_DASH` | `131` |
| `tgg.action.HARISEN_SWING1` | `TGG_ACTION_HARISEN_SWING1` | `132` |
| `tgg.action.HARISEN_SWING3` | `TGG_ACTION_HARISEN_SWING3` | `133` |
| `tgg.action.HARISEN_SWING4` | `TGG_ACTION_HARISEN_SWING4` | `134` |
| `tgg.action.HARISEN_SWING_DASH` | `TGG_ACTION_HARISEN_SWING_DASH` | `135` |
| `tgg.action.STAR_ROD_SWING1` | `TGG_ACTION_STAR_ROD_SWING1` | `136` |
| `tgg.action.STAR_ROD_SWING3` | `TGG_ACTION_STAR_ROD_SWING3` | `137` |
| `tgg.action.STAR_ROD_SWING4` | `TGG_ACTION_STAR_ROD_SWING4` | `138` |
| `tgg.action.STAR_ROD_SWING_DASH` | `TGG_ACTION_STAR_ROD_SWING_DASH` | `139` |
| `tgg.action.LIPSTICK_SWING1` | `TGG_ACTION_LIPSTICK_SWING1` | `140` |
| `tgg.action.LIPSTICK_SWING3` | `TGG_ACTION_LIPSTICK_SWING3` | `141` |
| `tgg.action.LIPSTICK_SWING4` | `TGG_ACTION_LIPSTICK_SWING4` | `142` |
| `tgg.action.LIPSTICK_SWING_DASH` | `TGG_ACTION_LIPSTICK_SWING_DASH` | `143` |
| `tgg.action.ITEM_PARASOL_OPEN` | `TGG_ACTION_ITEM_PARASOL_OPEN` | `144` |
| `tgg.action.ITEM_PARASOL_FALL` | `TGG_ACTION_ITEM_PARASOL_FALL` | `145` |
| `tgg.action.ITEM_PARASOL_FALL_SPECIAL` | `TGG_ACTION_ITEM_PARASOL_FALL_SPECIAL` | `146` |
| `tgg.action.ITEM_PARASOL_DAMAGE_FALL` | `TGG_ACTION_ITEM_PARASOL_DAMAGE_FALL` | `147` |
| `tgg.action.LGUN_SHOOT` | `TGG_ACTION_LGUN_SHOOT` | `148` |
| `tgg.action.LGUN_SHOOT_AIR` | `TGG_ACTION_LGUN_SHOOT_AIR` | `149` |
| `tgg.action.LGUN_SHOOT_EMPTY` | `TGG_ACTION_LGUN_SHOOT_EMPTY` | `150` |
| `tgg.action.LGUN_SHOOT_AIR_EMPTY` | `TGG_ACTION_LGUN_SHOOT_AIR_EMPTY` | `151` |
| `tgg.action.FIRE_FLOWER_SHOOT` | `TGG_ACTION_FIRE_FLOWER_SHOOT` | `152` |
| `tgg.action.FIRE_FLOWER_SHOOT_AIR` | `TGG_ACTION_FIRE_FLOWER_SHOOT_AIR` | `153` |
| `tgg.action.ITEM_SCREW` | `TGG_ACTION_ITEM_SCREW` | `154` |
| `tgg.action.ITEM_SCREW_AIR` | `TGG_ACTION_ITEM_SCREW_AIR` | `155` |
| `tgg.action.DAMAGE_SCREW` | `TGG_ACTION_DAMAGE_SCREW` | `156` |
| `tgg.action.DAMAGE_SCREW_AIR` | `TGG_ACTION_DAMAGE_SCREW_AIR` | `157` |
| `tgg.action.ITEM_SCOPE_START` | `TGG_ACTION_ITEM_SCOPE_START` | `158` |
| `tgg.action.ITEM_SCOPE_RAPID` | `TGG_ACTION_ITEM_SCOPE_RAPID` | `159` |
| `tgg.action.ITEM_SCOPE_FIRE` | `TGG_ACTION_ITEM_SCOPE_FIRE` | `160` |
| `tgg.action.ITEM_SCOPE_END` | `TGG_ACTION_ITEM_SCOPE_END` | `161` |
| `tgg.action.ITEM_SCOPE_AIR_START` | `TGG_ACTION_ITEM_SCOPE_AIR_START` | `162` |
| `tgg.action.ITEM_SCOPE_AIR_RAPID` | `TGG_ACTION_ITEM_SCOPE_AIR_RAPID` | `163` |
| `tgg.action.ITEM_SCOPE_AIR_FIRE` | `TGG_ACTION_ITEM_SCOPE_AIR_FIRE` | `164` |
| `tgg.action.ITEM_SCOPE_AIR_END` | `TGG_ACTION_ITEM_SCOPE_AIR_END` | `165` |
| `tgg.action.ITEM_SCOPE_START_EMPTY` | `TGG_ACTION_ITEM_SCOPE_START_EMPTY` | `166` |
| `tgg.action.ITEM_SCOPE_RAPID_EMPTY` | `TGG_ACTION_ITEM_SCOPE_RAPID_EMPTY` | `167` |
| `tgg.action.ITEM_SCOPE_FIRE_EMPTY` | `TGG_ACTION_ITEM_SCOPE_FIRE_EMPTY` | `168` |
| `tgg.action.ITEM_SCOPE_END_EMPTY` | `TGG_ACTION_ITEM_SCOPE_END_EMPTY` | `169` |
| `tgg.action.ITEM_SCOPE_AIR_START_EMPTY` | `TGG_ACTION_ITEM_SCOPE_AIR_START_EMPTY` | `170` |
| `tgg.action.ITEM_SCOPE_AIR_RAPID_EMPTY` | `TGG_ACTION_ITEM_SCOPE_AIR_RAPID_EMPTY` | `171` |
| `tgg.action.ITEM_SCOPE_AIR_FIRE_EMPTY` | `TGG_ACTION_ITEM_SCOPE_AIR_FIRE_EMPTY` | `172` |
| `tgg.action.ITEM_SCOPE_AIR_END_EMPTY` | `TGG_ACTION_ITEM_SCOPE_AIR_END_EMPTY` | `173` |
| `tgg.action.LIFT_WAIT` | `TGG_ACTION_LIFT_WAIT` | `174` |
| `tgg.action.LIFT_WALK1` | `TGG_ACTION_LIFT_WALK1` | `175` |
| `tgg.action.LIFT_WALK2` | `TGG_ACTION_LIFT_WALK2` | `176` |
| `tgg.action.LIFT_TURN` | `TGG_ACTION_LIFT_TURN` | `177` |
| `tgg.action.GUARD_ON` | `TGG_ACTION_GUARD_ON` | `178` |
| `tgg.action.GUARD` | `TGG_ACTION_GUARD` | `179` |
| `tgg.action.GUARD_OFF` | `TGG_ACTION_GUARD_OFF` | `180` |
| `tgg.action.GUARD_SET_OFF` | `TGG_ACTION_GUARD_SET_OFF` | `181` |
| `tgg.action.GUARD_REFLECT` | `TGG_ACTION_GUARD_REFLECT` | `182` |
| `tgg.action.DOWN_BOUND_U` | `TGG_ACTION_DOWN_BOUND_U` | `183` |
| `tgg.action.DOWN_WAIT_U` | `TGG_ACTION_DOWN_WAIT_U` | `184` |
| `tgg.action.DOWN_DAMAGE_U` | `TGG_ACTION_DOWN_DAMAGE_U` | `185` |
| `tgg.action.DOWN_STAND_U` | `TGG_ACTION_DOWN_STAND_U` | `186` |
| `tgg.action.DOWN_ATTACK_U` | `TGG_ACTION_DOWN_ATTACK_U` | `187` |
| `tgg.action.DOWN_FOWARD_U` | `TGG_ACTION_DOWN_FOWARD_U` | `188` |
| `tgg.action.DOWN_BACK_U` | `TGG_ACTION_DOWN_BACK_U` | `189` |
| `tgg.action.DOWN_SPOT_U` | `TGG_ACTION_DOWN_SPOT_U` | `190` |
| `tgg.action.DOWN_BOUND_D` | `TGG_ACTION_DOWN_BOUND_D` | `191` |
| `tgg.action.DOWN_WAIT_D` | `TGG_ACTION_DOWN_WAIT_D` | `192` |
| `tgg.action.DOWN_DAMAGE_D` | `TGG_ACTION_DOWN_DAMAGE_D` | `193` |
| `tgg.action.DOWN_STAND_D` | `TGG_ACTION_DOWN_STAND_D` | `194` |
| `tgg.action.DOWN_ATTACK_D` | `TGG_ACTION_DOWN_ATTACK_D` | `195` |
| `tgg.action.DOWN_FOWARD_D` | `TGG_ACTION_DOWN_FOWARD_D` | `196` |
| `tgg.action.DOWN_BACK_D` | `TGG_ACTION_DOWN_BACK_D` | `197` |
| `tgg.action.DOWN_SPOT_D` | `TGG_ACTION_DOWN_SPOT_D` | `198` |
| `tgg.action.PASSIVE` | `TGG_ACTION_PASSIVE` | `199` |
| `tgg.action.PASSIVE_STAND_F` | `TGG_ACTION_PASSIVE_STAND_F` | `200` |
| `tgg.action.PASSIVE_STAND_B` | `TGG_ACTION_PASSIVE_STAND_B` | `201` |
| `tgg.action.PASSIVE_WALL` | `TGG_ACTION_PASSIVE_WALL` | `202` |
| `tgg.action.PASSIVE_WALL_JUMP` | `TGG_ACTION_PASSIVE_WALL_JUMP` | `203` |
| `tgg.action.PASSIVE_CEIL` | `TGG_ACTION_PASSIVE_CEIL` | `204` |
| `tgg.action.SHIELD_BREAK_FLY` | `TGG_ACTION_SHIELD_BREAK_FLY` | `205` |
| `tgg.action.SHIELD_BREAK_FALL` | `TGG_ACTION_SHIELD_BREAK_FALL` | `206` |
| `tgg.action.SHIELD_BREAK_DOWN_U` | `TGG_ACTION_SHIELD_BREAK_DOWN_U` | `207` |
| `tgg.action.SHIELD_BREAK_DOWN_D` | `TGG_ACTION_SHIELD_BREAK_DOWN_D` | `208` |
| `tgg.action.SHIELD_BREAK_STAND_U` | `TGG_ACTION_SHIELD_BREAK_STAND_U` | `209` |
| `tgg.action.SHIELD_BREAK_STAND_D` | `TGG_ACTION_SHIELD_BREAK_STAND_D` | `210` |
| `tgg.action.FURAFURA` | `TGG_ACTION_FURAFURA` | `211` |
| `tgg.action.CATCH` | `TGG_ACTION_CATCH` | `212` |
| `tgg.action.CATCH_PULL` | `TGG_ACTION_CATCH_PULL` | `213` |
| `tgg.action.CATCH_DASH` | `TGG_ACTION_CATCH_DASH` | `214` |
| `tgg.action.CATCH_DASH_PULL` | `TGG_ACTION_CATCH_DASH_PULL` | `215` |
| `tgg.action.CATCH_WAIT` | `TGG_ACTION_CATCH_WAIT` | `216` |
| `tgg.action.CATCH_ATTACK` | `TGG_ACTION_CATCH_ATTACK` | `217` |
| `tgg.action.CATCH_CUT` | `TGG_ACTION_CATCH_CUT` | `218` |
| `tgg.action.THROW_F` | `TGG_ACTION_THROW_F` | `219` |
| `tgg.action.THROW_B` | `TGG_ACTION_THROW_B` | `220` |
| `tgg.action.THROW_HI` | `TGG_ACTION_THROW_HI` | `221` |
| `tgg.action.THROW_LW` | `TGG_ACTION_THROW_LW` | `222` |
| `tgg.action.CAPTURE_PULLED_HI` | `TGG_ACTION_CAPTURE_PULLED_HI` | `223` |
| `tgg.action.CAPTURE_WAIT_HI` | `TGG_ACTION_CAPTURE_WAIT_HI` | `224` |
| `tgg.action.CAPTURE_DAMAGE_HI` | `TGG_ACTION_CAPTURE_DAMAGE_HI` | `225` |
| `tgg.action.CAPTURE_PULLED_LW` | `TGG_ACTION_CAPTURE_PULLED_LW` | `226` |
| `tgg.action.CAPTURE_WAIT_LW` | `TGG_ACTION_CAPTURE_WAIT_LW` | `227` |
| `tgg.action.CAPTURE_DAMAGE_LW` | `TGG_ACTION_CAPTURE_DAMAGE_LW` | `228` |
| `tgg.action.CAPTURE_CUT` | `TGG_ACTION_CAPTURE_CUT` | `229` |
| `tgg.action.CAPTURE_JUMP` | `TGG_ACTION_CAPTURE_JUMP` | `230` |
| `tgg.action.CAPTURE_NECK` | `TGG_ACTION_CAPTURE_NECK` | `231` |
| `tgg.action.CAPTURE_FOOT` | `TGG_ACTION_CAPTURE_FOOT` | `232` |
| `tgg.action.ESCAPE_F` | `TGG_ACTION_ESCAPE_F` | `233` |
| `tgg.action.ESCAPE_B` | `TGG_ACTION_ESCAPE_B` | `234` |
| `tgg.action.ESCAPE_N` | `TGG_ACTION_ESCAPE_N` | `235` |
| `tgg.action.ESCAPE_AIR` | `TGG_ACTION_ESCAPE_AIR` | `236` |
| `tgg.action.REBOUND_STOP` | `TGG_ACTION_REBOUND_STOP` | `237` |
| `tgg.action.REBOUND` | `TGG_ACTION_REBOUND` | `238` |
| `tgg.action.THROWN_F` | `TGG_ACTION_THROWN_F` | `239` |
| `tgg.action.THROWN_B` | `TGG_ACTION_THROWN_B` | `240` |
| `tgg.action.THROWN_HI` | `TGG_ACTION_THROWN_HI` | `241` |
| `tgg.action.THROWN_LW` | `TGG_ACTION_THROWN_LW` | `242` |
| `tgg.action.THROWNLW_WOMEN` | `TGG_ACTION_THROWNLW_WOMEN` | `243` |
| `tgg.action.PASS` | `TGG_ACTION_PASS` | `244` |
| `tgg.action.OTTOTTO` | `TGG_ACTION_OTTOTTO` | `245` |
| `tgg.action.OTTOTTO_WAIT` | `TGG_ACTION_OTTOTTO_WAIT` | `246` |
| `tgg.action.FLY_REFLECT_WALL` | `TGG_ACTION_FLY_REFLECT_WALL` | `247` |
| `tgg.action.FLY_REFLECT_CEIL` | `TGG_ACTION_FLY_REFLECT_CEIL` | `248` |
| `tgg.action.STOP_WALL` | `TGG_ACTION_STOP_WALL` | `249` |
| `tgg.action.STOP_CEIL` | `TGG_ACTION_STOP_CEIL` | `250` |
| `tgg.action.MISS_FOOT` | `TGG_ACTION_MISS_FOOT` | `251` |
| `tgg.action.CLIFF_CATCH` | `TGG_ACTION_CLIFF_CATCH` | `252` |
| `tgg.action.CLIFF_WAIT` | `TGG_ACTION_CLIFF_WAIT` | `253` |
| `tgg.action.CLIFF_CLIMB_SLOW` | `TGG_ACTION_CLIFF_CLIMB_SLOW` | `254` |
| `tgg.action.CLIFF_CLIMB_QUICK` | `TGG_ACTION_CLIFF_CLIMB_QUICK` | `255` |
| `tgg.action.CLIFF_ATTACK_SLOW` | `TGG_ACTION_CLIFF_ATTACK_SLOW` | `256` |
| `tgg.action.CLIFF_ATTACK_QUICK` | `TGG_ACTION_CLIFF_ATTACK_QUICK` | `257` |
| `tgg.action.CLIFF_ESCAPE_SLOW` | `TGG_ACTION_CLIFF_ESCAPE_SLOW` | `258` |
| `tgg.action.CLIFF_ESCAPE_QUICK` | `TGG_ACTION_CLIFF_ESCAPE_QUICK` | `259` |
| `tgg.action.CLIFF_JUMP_SLOW1` | `TGG_ACTION_CLIFF_JUMP_SLOW1` | `260` |
| `tgg.action.CLIFF_JUMP_SLOW2` | `TGG_ACTION_CLIFF_JUMP_SLOW2` | `261` |
| `tgg.action.CLIFF_JUMP_QUICK1` | `TGG_ACTION_CLIFF_JUMP_QUICK1` | `262` |
| `tgg.action.CLIFF_JUMP_QUICK2` | `TGG_ACTION_CLIFF_JUMP_QUICK2` | `263` |
| `tgg.action.APPEAL_SR` | `TGG_ACTION_APPEAL_SR` | `264` |
| `tgg.action.APPEAL_SL` | `TGG_ACTION_APPEAL_SL` | `265` |
| `tgg.action.SHOULDERED_WAIT` | `TGG_ACTION_SHOULDERED_WAIT` | `266` |
| `tgg.action.SHOULDERED_WALK_SLOW` | `TGG_ACTION_SHOULDERED_WALK_SLOW` | `267` |
| `tgg.action.SHOULDERED_WALK_MIDDLE` | `TGG_ACTION_SHOULDERED_WALK_MIDDLE` | `268` |
| `tgg.action.SHOULDERED_WALK_FAST` | `TGG_ACTION_SHOULDERED_WALK_FAST` | `269` |
| `tgg.action.SHOULDERED_TURN` | `TGG_ACTION_SHOULDERED_TURN` | `270` |
| `tgg.action.THROWN_FF` | `TGG_ACTION_THROWN_FF` | `271` |
| `tgg.action.THROWN_FB` | `TGG_ACTION_THROWN_FB` | `272` |
| `tgg.action.THROWN_FHI` | `TGG_ACTION_THROWN_FHI` | `273` |
| `tgg.action.THROWN_FLW` | `TGG_ACTION_THROWN_FLW` | `274` |
| `tgg.action.CAPTURE_CAPTAIN` | `TGG_ACTION_CAPTURE_CAPTAIN` | `275` |
| `tgg.action.CAPTURE_YOSHI` | `TGG_ACTION_CAPTURE_YOSHI` | `276` |
| `tgg.action.YOSHI_EGG` | `TGG_ACTION_YOSHI_EGG` | `277` |
| `tgg.action.CAPTURE_KOOPA` | `TGG_ACTION_CAPTURE_KOOPA` | `278` |
| `tgg.action.CAPTURE_DAMAGE_KOOPA` | `TGG_ACTION_CAPTURE_DAMAGE_KOOPA` | `279` |
| `tgg.action.CAPTURE_WAIT_KOOPA` | `TGG_ACTION_CAPTURE_WAIT_KOOPA` | `280` |
| `tgg.action.THROWN_KOOPA_F` | `TGG_ACTION_THROWN_KOOPA_F` | `281` |
| `tgg.action.THROWN_KOOPA_B` | `TGG_ACTION_THROWN_KOOPA_B` | `282` |
| `tgg.action.CAPTURE_KOOPA_AIR` | `TGG_ACTION_CAPTURE_KOOPA_AIR` | `283` |
| `tgg.action.CAPTURE_DAMAGE_KOOPA_AIR` | `TGG_ACTION_CAPTURE_DAMAGE_KOOPA_AIR` | `284` |
| `tgg.action.CAPTURE_WAIT_KOOPA_AIR` | `TGG_ACTION_CAPTURE_WAIT_KOOPA_AIR` | `285` |
| `tgg.action.THROWN_KOOPA_AIR_F` | `TGG_ACTION_THROWN_KOOPA_AIR_F` | `286` |
| `tgg.action.THROWN_KOOPA_AIR_B` | `TGG_ACTION_THROWN_KOOPA_AIR_B` | `287` |
| `tgg.action.CAPTURE_KIRBY` | `TGG_ACTION_CAPTURE_KIRBY` | `288` |
| `tgg.action.CAPTURE_WAIT_KIRBY` | `TGG_ACTION_CAPTURE_WAIT_KIRBY` | `289` |
| `tgg.action.THROWN_KIRBY_STAR` | `TGG_ACTION_THROWN_KIRBY_STAR` | `290` |
| `tgg.action.THROWN_COPY_STAR` | `TGG_ACTION_THROWN_COPY_STAR` | `291` |
| `tgg.action.THROWN_KIRBY` | `TGG_ACTION_THROWN_KIRBY` | `292` |
| `tgg.action.BARREL_WAIT` | `TGG_ACTION_BARREL_WAIT` | `293` |
| `tgg.action.BURY` | `TGG_ACTION_BURY` | `294` |
| `tgg.action.BURY_WAIT` | `TGG_ACTION_BURY_WAIT` | `295` |
| `tgg.action.BURY_JUMP` | `TGG_ACTION_BURY_JUMP` | `296` |
| `tgg.action.DAMAGE_SONG` | `TGG_ACTION_DAMAGE_SONG` | `297` |
| `tgg.action.DAMAGE_SONG_WAIT` | `TGG_ACTION_DAMAGE_SONG_WAIT` | `298` |
| `tgg.action.DAMAGE_SONG_RV` | `TGG_ACTION_DAMAGE_SONG_RV` | `299` |
| `tgg.action.DAMAGE_BIND` | `TGG_ACTION_DAMAGE_BIND` | `300` |
| `tgg.action.CAPTURE_MEWTWO` | `TGG_ACTION_CAPTURE_MEWTWO` | `301` |
| `tgg.action.CAPTURE_MEWTWO_AIR` | `TGG_ACTION_CAPTURE_MEWTWO_AIR` | `302` |
| `tgg.action.THROWN_MEWTWO` | `TGG_ACTION_THROWN_MEWTWO` | `303` |
| `tgg.action.THROWN_MEWTWO_AIR` | `TGG_ACTION_THROWN_MEWTWO_AIR` | `304` |
| `tgg.action.WARP_STAR_JUMP` | `TGG_ACTION_WARP_STAR_JUMP` | `305` |
| `tgg.action.WARP_STAR_FALL` | `TGG_ACTION_WARP_STAR_FALL` | `306` |
| `tgg.action.HAMMER_WAIT` | `TGG_ACTION_HAMMER_WAIT` | `307` |
| `tgg.action.HAMMER_WALK` | `TGG_ACTION_HAMMER_WALK` | `308` |
| `tgg.action.HAMMER_TURN` | `TGG_ACTION_HAMMER_TURN` | `309` |
| `tgg.action.HAMMER_KNEE_BEND` | `TGG_ACTION_HAMMER_KNEE_BEND` | `310` |
| `tgg.action.HAMMER_FALL` | `TGG_ACTION_HAMMER_FALL` | `311` |
| `tgg.action.HAMMER_JUMP` | `TGG_ACTION_HAMMER_JUMP` | `312` |
| `tgg.action.HAMMER_LANDING` | `TGG_ACTION_HAMMER_LANDING` | `313` |
| `tgg.action.KINOKO_GIANT_START` | `TGG_ACTION_KINOKO_GIANT_START` | `314` |
| `tgg.action.KINOKO_GIANT_START_AIR` | `TGG_ACTION_KINOKO_GIANT_START_AIR` | `315` |
| `tgg.action.KINOKO_GIANT_END` | `TGG_ACTION_KINOKO_GIANT_END` | `316` |
| `tgg.action.KINOKO_GIANT_END_AIR` | `TGG_ACTION_KINOKO_GIANT_END_AIR` | `317` |
| `tgg.action.KINOKO_SMALL_START` | `TGG_ACTION_KINOKO_SMALL_START` | `318` |
| `tgg.action.KINOKO_SMALL_START_AIR` | `TGG_ACTION_KINOKO_SMALL_START_AIR` | `319` |
| `tgg.action.KINOKO_SMALL_END` | `TGG_ACTION_KINOKO_SMALL_END` | `320` |
| `tgg.action.KINOKO_SMALL_END_AIR` | `TGG_ACTION_KINOKO_SMALL_END_AIR` | `321` |
| `tgg.action.ENTRY` | `TGG_ACTION_ENTRY` | `322` |
| `tgg.action.ENTRY_START` | `TGG_ACTION_ENTRY_START` | `323` |
| `tgg.action.ENTRY_END` | `TGG_ACTION_ENTRY_END` | `324` |
| `tgg.action.DAMAGE_ICE` | `TGG_ACTION_DAMAGE_ICE` | `325` |
| `tgg.action.DAMAGE_ICE_JUMP` | `TGG_ACTION_DAMAGE_ICE_JUMP` | `326` |
| `tgg.action.CAPTURE_MASTER_HAND` | `TGG_ACTION_CAPTURE_MASTER_HAND` | `327` |
| `tgg.action.CAPTURE_DAMAGE_MASTER_HAND` | `TGG_ACTION_CAPTURE_DAMAGE_MASTER_HAND` | `328` |
| `tgg.action.CAPTURE_WAIT_MASTER_HAND` | `TGG_ACTION_CAPTURE_WAIT_MASTER_HAND` | `329` |
| `tgg.action.THROWN_MASTER_HAND` | `TGG_ACTION_THROWN_MASTER_HAND` | `330` |
| `tgg.action.CAPTURE_KIRBY_YOSHI` | `TGG_ACTION_CAPTURE_KIRBY_YOSHI` | `331` |
| `tgg.action.KIRBY_YOSHI_EGG` | `TGG_ACTION_KIRBY_YOSHI_EGG` | `332` |
| `tgg.action.CAPTURE_LEADEAD` | `TGG_ACTION_CAPTURE_LEADEAD` | `333` |
| `tgg.action.CAPTURE_LIKELIKE` | `TGG_ACTION_CAPTURE_LIKELIKE` | `334` |
| `tgg.action.DOWN_REFLECT` | `TGG_ACTION_DOWN_REFLECT` | `335` |
| `tgg.action.CAPTURE_CRAZY_HAND` | `TGG_ACTION_CAPTURE_CRAZY_HAND` | `336` |
| `tgg.action.CAPTURE_DAMAGE_CRAZY_HAND` | `TGG_ACTION_CAPTURE_DAMAGE_CRAZY_HAND` | `337` |
| `tgg.action.CAPTURE_WAIT_CRAZY_HAND` | `TGG_ACTION_CAPTURE_WAIT_CRAZY_HAND` | `338` |
| `tgg.action.THROWN_CRAZY_HAND` | `TGG_ACTION_THROWN_CRAZY_HAND` | `339` |
| `tgg.action.BARREL` | `TGG_ACTION_BARREL` | `340` |
| `tgg.action.FIGHTER_FIRST` | `TGG_ACTION_FIGHTER_FIRST` | `341` |

## tgg.mode

`sim.luau` or `view.luau` · since `1.0` · C prefix `TGG_MODE_*`

The game modes.

| Luau | C | Value |
| --- | --- | --- |
| `tgg.mode.TITLE` | `TGG_MODE_TITLE` | `0` |
| `tgg.mode.MENU` | `TGG_MODE_MENU` | `1` |
| `tgg.mode.VS` | `TGG_MODE_VS` | `2` |
| `tgg.mode.CLASSIC` | `TGG_MODE_CLASSIC` | `3` |
| `tgg.mode.ADVENTURE` | `TGG_MODE_ADVENTURE` | `4` |
| `tgg.mode.ALL_STAR` | `TGG_MODE_ALL_STAR` | `5` |
| `tgg.mode.DEBUG` | `TGG_MODE_DEBUG` | `6` |
| `tgg.mode.DEBUG_SOUND_TEST` | `TGG_MODE_DEBUG_SOUND_TEST` | `7` |
| `tgg.mode.HANYU_CSS` | `TGG_MODE_HANYU_CSS` | `8` |
| `tgg.mode.HANYU_SSS` | `TGG_MODE_HANYU_SSS` | `9` |
| `tgg.mode.CAMERA_MODE` | `TGG_MODE_CAMERA_MODE` | `10` |
| `tgg.mode.TOY_GALLERY` | `TGG_MODE_TOY_GALLERY` | `11` |
| `tgg.mode.TOY_LOTTERY` | `TGG_MODE_TOY_LOTTERY` | `12` |
| `tgg.mode.TOY_COLLECTION` | `TGG_MODE_TOY_COLLECTION` | `13` |
| `tgg.mode.DEBUG_VS` | `TGG_MODE_DEBUG_VS` | `14` |
| `tgg.mode.TARGET_TEST` | `TGG_MODE_TARGET_TEST` | `15` |
| `tgg.mode.SUPER_SUDDEN_DEATH_VS` | `TGG_MODE_SUPER_SUDDEN_DEATH_VS` | `16` |
| `tgg.mode.INVISIBLE_VS` | `TGG_MODE_INVISIBLE_VS` | `17` |
| `tgg.mode.SLOMO_VS` | `TGG_MODE_SLOMO_VS` | `18` |
| `tgg.mode.LIGHTNING_VS` | `TGG_MODE_LIGHTNING_VS` | `19` |
| `tgg.mode.CHALLENGER_APPROACH` | `TGG_MODE_CHALLENGER_APPROACH` | `20` |
| `tgg.mode.CLASSIC_GAME_OVER` | `TGG_MODE_CLASSIC_GAME_OVER` | `21` |
| `tgg.mode.ADVENTURE_GAME_OVER` | `TGG_MODE_ADVENTURE_GAME_OVER` | `22` |
| `tgg.mode.ALL_STAR_GAME_OVER` | `TGG_MODE_ALL_STAR_GAME_OVER` | `23` |
| `tgg.mode.OPENING_MOVIE` | `TGG_MODE_OPENING_MOVIE` | `24` |
| `tgg.mode.DEBUG_CUTSCENE` | `TGG_MODE_DEBUG_CUTSCENE` | `25` |
| `tgg.mode.DEBUG_GAME_OVER` | `TGG_MODE_DEBUG_GAME_OVER` | `26` |
| `tgg.mode.TOURNAMENT` | `TGG_MODE_TOURNAMENT` | `27` |
| `tgg.mode.TRAINING` | `TGG_MODE_TRAINING` | `28` |
| `tgg.mode.TINY_VS` | `TGG_MODE_TINY_VS` | `29` |
| `tgg.mode.GIANT_VS` | `TGG_MODE_GIANT_VS` | `30` |
| `tgg.mode.STAMINA_VS` | `TGG_MODE_STAMINA_VS` | `31` |
| `tgg.mode.HOME_RUN_CONTEST` | `TGG_MODE_HOME_RUN_CONTEST` | `32` |
| `tgg.mode.TEN_MAN_VS` | `TGG_MODE_TEN_MAN_VS` | `33` |
| `tgg.mode.HUNDRED_MAN_VS` | `TGG_MODE_HUNDRED_MAN_VS` | `34` |
| `tgg.mode.THREE_MINUTE_VS` | `TGG_MODE_THREE_MINUTE_VS` | `35` |
| `tgg.mode.FIFTEEN_MINUTE_VS` | `TGG_MODE_FIFTEEN_MINUTE_VS` | `36` |
| `tgg.mode.ENDLESS_VS` | `TGG_MODE_ENDLESS_VS` | `37` |
| `tgg.mode.CRUEL_VS` | `TGG_MODE_CRUEL_VS` | `38` |
| `tgg.mode.PROGRESSIVE_SCAN` | `TGG_MODE_PROGRESSIVE_SCAN` | `39` |
| `tgg.mode.BOOT` | `TGG_MODE_BOOT` | `40` |
| `tgg.mode.MEMORY_CARD` | `TGG_MODE_MEMORY_CARD` | `41` |
| `tgg.mode.CAMERA_VS` | `TGG_MODE_CAMERA_VS` | `42` |
| `tgg.mode.EVENT` | `TGG_MODE_EVENT` | `43` |
| `tgg.mode.SINGLE_BUTTON_VS` | `TGG_MODE_SINGLE_BUTTON_VS` | `44` |

## tgg.rule

`sim.luau` or `view.luau` · since `1.0` · C prefix `TGG_RULE_*`

A rule for `tgg.save.rule` and `tgg.save.set_rule`, with the numbers the game keeps for it.

| Luau | C | Value |
| --- | --- | --- |
| `tgg.rule.MODE` | `TGG_RULE_MODE` | `0` |
| `tgg.rule.TIME_LIMIT` | `TGG_RULE_TIME_LIMIT` | `1` |
| `tgg.rule.STOCKS` | `TGG_RULE_STOCKS` | `2` |
| `tgg.rule.HANDICAP` | `TGG_RULE_HANDICAP` | `3` |
| `tgg.rule.DAMAGE_RATIO` | `TGG_RULE_DAMAGE_RATIO` | `4` |
| `tgg.rule.RANDOM_STAGE` | `TGG_RULE_RANDOM_STAGE` | `5` |
| `tgg.rule.STOCK_TIME_LIMIT` | `TGG_RULE_STOCK_TIME_LIMIT` | `6` |
| `tgg.rule.FRIENDLY_FIRE` | `TGG_RULE_FRIENDLY_FIRE` | `7` |
| `tgg.rule.PAUSE` | `TGG_RULE_PAUSE` | `8` |
| `tgg.rule.SCORE_DISPLAY` | `TGG_RULE_SCORE_DISPLAY` | `9` |
| `tgg.rule.SELF_DESTRUCTS` | `TGG_RULE_SELF_DESTRUCTS` | `10` |
| `tgg.rule.ITEM_FREQUENCY` | `TGG_RULE_ITEM_FREQUENCY` | `11` |

## tgg.rule_mode

`sim.luau` or `view.luau` · since `1.0` · C prefix `TGG_RULE_MODE_*`

`tgg.rule.MODE`'s values.

| Luau | C | Value |
| --- | --- | --- |
| `tgg.rule_mode.TIME` | `TGG_RULE_MODE_TIME` | `0` |
| `tgg.rule_mode.STOCK` | `TGG_RULE_MODE_STOCK` | `1` |
| `tgg.rule_mode.COIN` | `TGG_RULE_MODE_COIN` | `2` |
| `tgg.rule_mode.BONUS` | `TGG_RULE_MODE_BONUS` | `3` |

## tgg.attribute

`sim.luau` or `view.luau` · since `1.0` · C prefix `TGG_ATTRIBUTE_*`

A fighter attribute for `fighter:attribute` and `fighter:set_attribute`. Speeds are in units a frame.

| Luau | C | Value | Description |
| --- | --- | --- | --- |
| `tgg.attribute.WEIGHT` | `TGG_ATTRIBUTE_WEIGHT` | `0` | How hard the fighter is to launch. Most are 70 to 130. |
| `tgg.attribute.GRAVITY` | `TGG_ATTRIBUTE_GRAVITY` | `1` | How fast the fighter speeds up falling, each frame. |
| `tgg.attribute.FALL_SPEED` | `TGG_ATTRIBUTE_FALL_SPEED` | `2` | The fighter's top falling speed. |
| `tgg.attribute.FAST_FALL_SPEED` | `TGG_ATTRIBUTE_FAST_FALL_SPEED` | `3` | The fighter's falling speed in a fast fall. |
| `tgg.attribute.WALK_SPEED` | `TGG_ATTRIBUTE_WALK_SPEED` | `4` | The fighter's top walking speed. |
| `tgg.attribute.DASH_SPEED` | `TGG_ATTRIBUTE_DASH_SPEED` | `5` | The speed a dash starts at. |
| `tgg.attribute.RUN_SPEED` | `TGG_ATTRIBUTE_RUN_SPEED` | `6` | The fighter's top running speed. |
| `tgg.attribute.TRACTION` | `TGG_ATTRIBUTE_TRACTION` | `7` | How fast the fighter slows down on the ground. |
| `tgg.attribute.AIR_SPEED` | `TGG_ATTRIBUTE_AIR_SPEED` | `8` | The fighter's top sideways speed in the air. |
| `tgg.attribute.AIR_FRICTION` | `TGG_ATTRIBUTE_AIR_FRICTION` | `9` | How fast the fighter slows down sideways in the air. |
| `tgg.attribute.JUMP_SPEED` | `TGG_ATTRIBUTE_JUMP_SPEED` | `10` | The upward speed of a full jump. |
| `tgg.attribute.SHORT_HOP_SPEED` | `TGG_ATTRIBUTE_SHORT_HOP_SPEED` | `11` | The upward speed of a short hop. |
| `tgg.attribute.AIR_JUMP_MULTIPLIER` | `TGG_ATTRIBUTE_AIR_JUMP_MULTIPLIER` | `12` | How high an air jump goes, against a full jump. |

## tgg.source

`sim.luau` or `view.luau` · since `1.0` · C prefix `TGG_SOURCE_*`

What dealt damage: `tgg_damage`'s `source_kind`.

| Luau | C | Value | Description |
| --- | --- | --- | --- |
| `tgg.source.NONE` | `TGG_SOURCE_NONE` | `0` | Damage that isn't a hit. |
| `tgg.source.FIGHTER` | `TGG_SOURCE_FIGHTER` | `1` | A fighter's hit: `source` says who. |
| `tgg.source.ITEM` | `TGG_SOURCE_ITEM` | `2` | An item. |
| `tgg.source.STAGE` | `TGG_SOURCE_STAGE` | `3` | The stage: a hazard. |

## tgg.check

`sim.luau` or `view.luau` · since `1.0` · C prefix `TGG_CHECK_*`

Which of the game's checks a fighter_check or stage_check event is about: `tgg_check`'s `kind`. Each is a yes or no the game decides; a mod may overrule it by changing `pass`, whose meaning depends on the kind.

| Luau | C | Value | Description |
| --- | --- | --- | --- |
| `tgg.check.SDI` | `TGG_CHECK_SDI` | `0` | In hitlag, a stick past the SDI magnitude moves the fighter if it moved within the SDI window. pass is the window test. |
| `tgg.check.SHIELD_SDI` | `TGG_CHECK_SHIELD_SDI` | `1` | The same on a shield in hitlag, along the floor, from the x axis alone. |
| `tgg.check.TUMBLE_FALL` | `TGG_CHECK_TUMBLE_FALL` | `2` | In tumble, a sideways stick past the threshold ends it if it crossed within the window. pass is the window test. |
| `tgg.check.SQUAT_RELEASE` | `TGG_CHECK_SQUAT_RELEASE` | `3` | In the crouch's release, the stick no longer held down enough: pass is the stick above the threshold. |
| `tgg.check.PLATFORM_DROP` | `TGG_CHECK_PLATFORM_DROP` | `4` | Shield held, a stick down drops through a platform: pass is the stick at or below the threshold. |
| `tgg.check.OFFSCREEN_DAMAGE` | `TGG_CHECK_OFFSCREEN_DAMAGE` | `5` | Offscreen damage: the fighter counts as off screen this frame, so it takes offscreen damage when that's due. pass is the game's answer: the fighter shows in a magnifying bubble. |
| `tgg.check.STADIUM_CLOSE_UP` | `TGG_CHECK_STADIUM_CLOSE_UP` | `6` | Pokémon Stadium's big screen keeps its close-up of the fighter. pass is the game's answer: the close-up is still in the camera's view. Leaving it draws from the random numbers. |
| `tgg.check.SPOT_DODGE` | `TGG_CHECK_SPOT_DODGE` | `7` | A spot dodge from a standing state, with the shield button held and the stick down. |
| `tgg.check.SPOT_DODGE_SHIELD` | `TGG_CHECK_SPOT_DODGE_SHIELD` | `8` | A spot dodge from the shield, with the stick or C-stick down. |
| `tgg.check.STADIUM_TRANSFORM` | `TGG_CHECK_STADIUM_TRANSFORM` | `9` | Pokémon Stadium goes on with its transformations this frame (a stage_check). pass is the game's answer: yes, except in Training Mode. |
| `tgg.check.COUNTS_FOR_SIDE` | `TGG_CHECK_COUNTS_FOR_SIDE` | `10` | The fighter counts toward the side the other fighters are on, which decides which way Whispy Woods blows and where some attacks aim. Asked for each awake opponent. pass is the game's answer: yes. |

## tgg.offer

`sim.luau` or `view.luau` · since `1.0` · C prefix `TGG_OFFER_*`

What the stage select does with a stage: `tgg_stage_offered`'s `state`.

| Luau | C | Value | Description |
| --- | --- | --- | --- |
| `tgg.offer.ON` | `TGG_OFFER_ON` | `0` | Shown, and the player can pick it: what the game does. |
| `tgg.offer.OFF` | `TGG_OFFER_OFF` | `1` | Shown dimmed, where the game puts it, and it can't be picked. |
| `tgg.offer.HIDDEN` | `TGG_OFFER_HIDDEN` | `2` | Not shown. |

## tgg.player

`sim.luau` or `view.luau` · since `1.0` · C prefix `TGG_PLAYER_*`

Constants defined in `tgg/player.h`.

| Luau | C | Value |
| --- | --- | --- |
| `tgg.player.HUMAN` | `TGG_PLAYER_HUMAN` | `0` |
| `tgg.player.CPU` | `TGG_PLAYER_CPU` | `1` |
| `tgg.player.DEMO` | `TGG_PLAYER_DEMO` | `2` |
| `tgg.player.NONE` | `TGG_PLAYER_NONE` | `3` |

## tgg.align

`view.luau` · since `1.0` · C prefix `TGG_ALIGN_*`

Constants defined in `tgg/draw.h`.

| Luau | C | Value |
| --- | --- | --- |
| `tgg.align.LEFT` | `TGG_ALIGN_LEFT` | `0` |
| `tgg.align.CENTER` | `TGG_ALIGN_CENTER` | `1` |
| `tgg.align.RIGHT` | `TGG_ALIGN_RIGHT` | `2` |

## tgg.draw

`view.luau` · since `1.0` · C prefix `TGG_DRAW_*`

Constants defined in `tgg/draw.h`.

| Luau | C | Value |
| --- | --- | --- |
| `tgg.draw.MAX_SHAPES` | `TGG_DRAW_MAX_SHAPES` | `2000` |
| `tgg.draw.MAX_POINTS` | `TGG_DRAW_MAX_POINTS` | `64` |

## tgg.snapshot

`view.luau` · since `1.0` · C prefix `TGG_SNAPSHOT_*`

Constants defined in `tgg/snapshot.h`.

| Luau | C | Value |
| --- | --- | --- |
| `tgg.snapshot.OK` | `TGG_SNAPSHOT_OK` | `0` |
| `tgg.snapshot.ONLINE` | `TGG_SNAPSHOT_ONLINE` | `1` |
| `tgg.snapshot.OTHER_MATCH` | `TGG_SNAPSHOT_OTHER_MATCH` | `2` |
| `tgg.snapshot.INVALID` | `TGG_SNAPSHOT_INVALID` | `3` |

## tgg.button

`sim.luau` or `view.luau` · since `1.0` · C prefix `TGG_BUTTON_*`

Constants defined in `tgg/input.h`.

| Luau | C | Value |
| --- | --- | --- |
| `tgg.button.LEFT` | `TGG_BUTTON_LEFT` | `1` |
| `tgg.button.RIGHT` | `TGG_BUTTON_RIGHT` | `2` |
| `tgg.button.DOWN` | `TGG_BUTTON_DOWN` | `4` |
| `tgg.button.UP` | `TGG_BUTTON_UP` | `8` |
| `tgg.button.Z` | `TGG_BUTTON_Z` | `16` |
| `tgg.button.R` | `TGG_BUTTON_R` | `32` |
| `tgg.button.L` | `TGG_BUTTON_L` | `64` |
| `tgg.button.A` | `TGG_BUTTON_A` | `256` |
| `tgg.button.B` | `TGG_BUTTON_B` | `512` |
| `tgg.button.X` | `TGG_BUTTON_X` | `1024` |
| `tgg.button.Y` | `TGG_BUTTON_Y` | `2048` |
| `tgg.button.START` | `TGG_BUTTON_START` | `4096` |

## tgg.menu

`sim.luau` or `view.luau` · since `1.0` · C prefix `TGG_MENU_*`

Constants defined in `tgg/input.h`.

| Luau | C | Value |
| --- | --- | --- |
| `tgg.menu.UP` | `TGG_MENU_UP` | `1` |
| `tgg.menu.DOWN` | `TGG_MENU_DOWN` | `2` |
| `tgg.menu.LEFT` | `TGG_MENU_LEFT` | `4` |
| `tgg.menu.RIGHT` | `TGG_MENU_RIGHT` | `8` |
| `tgg.menu.ACCEPT` | `TGG_MENU_ACCEPT` | `16` |
| `tgg.menu.BACK` | `TGG_MENU_BACK` | `32` |
| `tgg.menu.X` | `TGG_MENU_X` | `64` |
| `tgg.menu.Y` | `TGG_MENU_Y` | `128` |
| `tgg.menu.Z` | `TGG_MENU_Z` | `256` |
| `tgg.menu.L` | `TGG_MENU_L` | `512` |
| `tgg.menu.R` | `TGG_MENU_R` | `1024` |
| `tgg.menu.START` | `TGG_MENU_START` | `2048` |

## tgg.key

`view.luau` · since `1.0` · C prefix `TGG_KEY_*`

Constants defined in `tgg/input.h`.

| Luau | C | Value |
| --- | --- | --- |
| `tgg.key.A` | `TGG_KEY_A` | `4` |
| `tgg.key.DIGIT_1` | `TGG_KEY_1` | `30` |
| `tgg.key.DIGIT_0` | `TGG_KEY_0` | `39` |
| `tgg.key.RETURN` | `TGG_KEY_RETURN` | `40` |
| `tgg.key.ESCAPE` | `TGG_KEY_ESCAPE` | `41` |
| `tgg.key.BACKSPACE` | `TGG_KEY_BACKSPACE` | `42` |
| `tgg.key.TAB` | `TGG_KEY_TAB` | `43` |
| `tgg.key.SPACE` | `TGG_KEY_SPACE` | `44` |
| `tgg.key.MINUS` | `TGG_KEY_MINUS` | `45` |
| `tgg.key.EQUALS` | `TGG_KEY_EQUALS` | `46` |
| `tgg.key.COMMA` | `TGG_KEY_COMMA` | `54` |
| `tgg.key.PERIOD` | `TGG_KEY_PERIOD` | `55` |
| `tgg.key.SLASH` | `TGG_KEY_SLASH` | `56` |
| `tgg.key.F1` | `TGG_KEY_F1` | `58` |
| `tgg.key.HOME` | `TGG_KEY_HOME` | `74` |
| `tgg.key.PAGEUP` | `TGG_KEY_PAGEUP` | `75` |
| `tgg.key.DELETE` | `TGG_KEY_DELETE` | `76` |
| `tgg.key.END` | `TGG_KEY_END` | `77` |
| `tgg.key.PAGEDOWN` | `TGG_KEY_PAGEDOWN` | `78` |
| `tgg.key.RIGHT` | `TGG_KEY_RIGHT` | `79` |
| `tgg.key.LEFT` | `TGG_KEY_LEFT` | `80` |
| `tgg.key.DOWN` | `TGG_KEY_DOWN` | `81` |
| `tgg.key.UP` | `TGG_KEY_UP` | `82` |
| `tgg.key.LCTRL` | `TGG_KEY_LCTRL` | `224` |
| `tgg.key.LSHIFT` | `TGG_KEY_LSHIFT` | `225` |
| `tgg.key.LALT` | `TGG_KEY_LALT` | `226` |
| `tgg.key.RCTRL` | `TGG_KEY_RCTRL` | `228` |
| `tgg.key.RSHIFT` | `TGG_KEY_RSHIFT` | `229` |
| `tgg.key.RALT` | `TGG_KEY_RALT` | `230` |

## tgg.sound

`view.luau` · since `1.0` · C prefix `TGG_SOUND_*`

Constants defined in `tgg/draw.h`.

| Luau | C | Value |
| --- | --- | --- |
| `tgg.sound.BACK` | `TGG_SOUND_BACK` | `0` |
| `tgg.sound.ACCEPT` | `TGG_SOUND_ACCEPT` | `1` |
| `tgg.sound.MOVE` | `TGG_SOUND_MOVE` | `2` |
| `tgg.sound.ERROR` | `TGG_SOUND_ERROR` | `3` |
