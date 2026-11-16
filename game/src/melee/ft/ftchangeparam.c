#include "ftchangeparam.h"

#include <melee/kind_table.h>
#ifdef TARGET_PC
#include <host.h>
#include <stddef.h>
#endif

#include <placeholder.h>

#include "fighter.h"
#include "inlines.h"
#include <sysdolphin/baselib/debug.h>

#ifdef TARGET_PC
static void pc_attributes_apply(Fighter* fp);
#endif

float ftCo_CalcYScaledKnockback(float arg0, float scale, float arg2)
{
    HSD_ASSERT(0x1E, scale != 0.0F);
    if (arg2 == 0.0F) {
        return arg0;
    }
    if (arg2 < 0.0F) {
        return arg0 / ftCo_CalcYScaledKnockback(1.0F, scale, -arg2);
    }
    if (scale >= 1.0F || arg2 <= 1.0F) {
        return FMADD((scale - 1.0F) * arg0, arg2, arg0);
    }
    return arg0 * scale / arg2;
}

void ftCo_800CF6E8(ftCo_DatAttrs* attr, f32 scale)
{
    f32* cur;

    if (scale != 1.0f) {
        attr->slow_walk_max = ftCo_CalcYScaledKnockback(
            attr->slow_walk_max, scale, Fighter_804D6524->x10);
        attr->mid_walk_point = ftCo_CalcYScaledKnockback(
            attr->mid_walk_point, scale, Fighter_804D6524->x14);
        attr->fast_walk_min = ftCo_CalcYScaledKnockback(
            attr->fast_walk_min, scale, Fighter_804D6524->x18);
        attr->dash_max_velocity = ftCo_CalcYScaledKnockback(
            attr->dash_max_velocity, scale, Fighter_804D6524->x1C);
        attr->run_animation_scaling = ftCo_CalcYScaledKnockback(
            attr->run_animation_scaling, scale, Fighter_804D6524->x20);
        attr->jump_startup_time = ftCo_CalcYScaledKnockback(
            attr->jump_startup_time, scale, Fighter_804D6524->x24);
        attr->jump_v_initial_velocity = ftCo_CalcYScaledKnockback(
            attr->jump_v_initial_velocity, scale, Fighter_804D6524->x28);
        attr->hop_v_initial_velocity = ftCo_CalcYScaledKnockback(
            attr->hop_v_initial_velocity, scale, Fighter_804D6524->x2C);
        attr->gravity = ftCo_CalcYScaledKnockback(attr->gravity, scale,
                                                  Fighter_804D6524->x30);
        attr->terminal_velocity = ftCo_CalcYScaledKnockback(
            attr->terminal_velocity, scale, Fighter_804D6524->x34);
        attr->air_drift_stick_mul = ftCo_CalcYScaledKnockback(
            attr->air_drift_stick_mul, scale, Fighter_804D6524->x38);
        attr->aerial_drift_base = ftCo_CalcYScaledKnockback(
            attr->aerial_drift_base, scale, Fighter_804D6524->x3C);
        attr->air_drift_max = ftCo_CalcYScaledKnockback(
            attr->air_drift_max, scale, Fighter_804D6524->x40);
        attr->fast_fall_velocity = ftCo_CalcYScaledKnockback(
            attr->fast_fall_velocity, scale, Fighter_804D6524->x44);
        attr->weight = ftCo_CalcYScaledKnockback(attr->weight, scale,
                                                 Fighter_804D6524->x48);
        attr->shield_break_initial_velocity = ftCo_CalcYScaledKnockback(
            attr->shield_break_initial_velocity, scale, Fighter_804D6524->x4C);
        attr->ledge_jump_horizontal_velocity =
            ftCo_CalcYScaledKnockback(attr->ledge_jump_horizontal_velocity,
                                      scale, Fighter_804D6524->x50);
        attr->ledge_jump_vertical_velocity = ftCo_CalcYScaledKnockback(
            attr->ledge_jump_vertical_velocity, scale, Fighter_804D6524->x54);
        attr->item_throw_velocity_multiplier =
            ftCo_CalcYScaledKnockback(attr->item_throw_velocity_multiplier,
                                      scale, Fighter_804D6524->x58);
        attr->heavy_throw_velocity_multiplier =
            ftCo_CalcYScaledKnockback(attr->heavy_throw_velocity_multiplier,
                                      scale, Fighter_804D6524->x5C);
        cur = &attr->xBC.size;
        *cur = ftCo_CalcYScaledKnockback(*cur, scale, Fighter_804D6524->x60);
        cur = &attr->xDC;
        *cur = ftCo_CalcYScaledKnockback(*cur, scale, Fighter_804D6524->x64);
        cur[1] =
            ftCo_CalcYScaledKnockback(cur[1], scale, Fighter_804D6524->x68);
        attr->normal_landing_lag = ftCo_CalcYScaledKnockback(
            attr->normal_landing_lag, scale, Fighter_804D6524->x6C);
        attr->landingairn_lag = ftCo_CalcYScaledKnockback(
            attr->landingairn_lag, scale, Fighter_804D6524->x70);
        attr->landingairf_lag = ftCo_CalcYScaledKnockback(
            attr->landingairf_lag, scale, Fighter_804D6524->x74);
        attr->landingairb_lag = ftCo_CalcYScaledKnockback(
            attr->landingairb_lag, scale, Fighter_804D6524->x78);
        attr->landingairhi_lag = ftCo_CalcYScaledKnockback(
            attr->landingairhi_lag, scale, Fighter_804D6524->x7C);
        attr->landingairlw_lag = ftCo_CalcYScaledKnockback(
            attr->landingairlw_lag, scale, Fighter_804D6524->x80);
        attr->name_tag_height = ftCo_CalcYScaledKnockback(
            attr->name_tag_height, scale, Fighter_804D6524->x84);
        attr->screw_attack_launch_velocity = ftCo_CalcYScaledKnockback(
            attr->screw_attack_launch_velocity, scale, Fighter_804D6524->x88);
        attr->damageicejump_vel_y = ftCo_CalcYScaledKnockback(
            attr->damageicejump_vel_y, scale, Fighter_804D6524->x8C);
        attr->damageicejump_vel_x_mult = ftCo_CalcYScaledKnockback(
            attr->damageicejump_vel_x_mult, scale, Fighter_804D6524->x90);
        attr->x170.x = ftCo_CalcYScaledKnockback(attr->x170.x, scale,
                                                 Fighter_804D6524->x94);
        attr->x170.y = ftCo_CalcYScaledKnockback(attr->x170.y, scale,
                                                 Fighter_804D6524->x94);
        attr->x170.z = ftCo_CalcYScaledKnockback(attr->x170.z, scale,
                                                 Fighter_804D6524->x94);
        attr->x17C = ftCo_CalcYScaledKnockback(attr->x17C, scale,
                                               Fighter_804D6524->x98);
    }
}

void ftCo_800D0CBC(Fighter_GObj* fgp)
{
    struct Fighter_x2D0_t* temp_r30;
    Fighter* fp;
    f32 scale;
    f32 orig_scale;
    s32 i;
    s32 count;
    PAD_STACK(8);

    fp = fgp->user_data;
    count = (temp_r30 = fp->x2D0)->x28;
    scale = 1.0f;

    if (scale != fp->x34_scale.y) {
        orig_scale = fp->x34_scale.y;
        scale *=
            ftCo_CalcYScaledKnockback(1.0f, orig_scale, Fighter_804D6524->x28);
    }

    if (fp->x197C != NULL) {
        scale *= Fighter_804D6520->x14;
    }

    if (fp->is_metal) {
        scale *= Fighter_804D651C->x4;
    }

    for (i = 0; i < count; i++) {
        temp_r30->x14[i] *= scale;
    }
}

float ftCo_800D0EC8(Fighter* fp)
{
    return -ftCo_CalcYScaledKnockback(p_ftCommonData->x310, fp->x34_scale.y,
                                      Fighter_804D6524->x30);
}

void ftCo_800D0FA0(Fighter_GObj* gobj)
{
    Fighter* fp = GET_FIGHTER(gobj);

    fp->co_attrs = *fp->ft_data->x0;
#ifdef TARGET_PC
    host_registry_attrs(fp->kind, &fp->co_attrs);
    pc_attributes_apply(fp);
#endif
    {
        fp->x294_itPickup = *fp->ft_data->x40;
        fp->x2C4 = *fp->ft_data->x50;
    }
}

KIND_TABLE_EXTERN(HSD_GObjEvent, ftKindCalcIndiviParamTable, Ft_Kind_Max);

/// @brief Initializes a fighters attributes from the DAT, then applies
/// specific modifiers such as metal, bunny hood, etc.
/// @param fighter_gobj
void ftCo_800D105C(Fighter_GObj* fgp)
{
    Fighter* fp;
    ftDonkeyAttributes* attr;
    f32 var_f1;
    f32 temp_f1;
    PAD_STACK(36); /// @todo fix stack

    fp = GET_FIGHTER(fgp);
    fp->co_attrs = *fp->ft_data->x0;
#ifdef TARGET_PC
    host_registry_attrs(fp->kind, &fp->co_attrs);
    pc_attributes_apply(fp);
#endif
    fp->x294_itPickup = *fp->ft_data->x40;
    fp->x2C4 = *fp->ft_data->x50;

    if (fp->x34_scale.y != 1.0f) {
        ftCo_800CF6E8(&fp->co_attrs, fp->x34_scale.y);
        temp_f1 = fp->x34_scale.y;
        fp->x294_itPickup.gr_light_offset.x *= temp_f1;
        fp->x294_itPickup.gr_light_offset.y *= temp_f1;
        fp->x294_itPickup.gr_light_offset.z *= temp_f1;
        fp->x294_itPickup.gr_light_offset.w *= temp_f1;
        fp->x294_itPickup.gr_heavy_offset.x *= temp_f1;
        fp->x294_itPickup.gr_heavy_offset.y *= temp_f1;
        fp->x294_itPickup.gr_heavy_offset.z *= temp_f1;
        fp->x294_itPickup.gr_heavy_offset.w *= temp_f1;
        fp->x294_itPickup.air_light_offset.x *= temp_f1;
        fp->x294_itPickup.air_light_offset.y *= temp_f1;
        fp->x294_itPickup.air_light_offset.z *= temp_f1;
        fp->x294_itPickup.air_light_offset.w *= temp_f1;
        {
            f32 scale_y = fp->x34_scale.y;
            fp->x2C4.x *= scale_y;
            fp->x2C4.y *= scale_y;
        }
    }

    /// if bunnyhood != NULL
    if (fp->x197C != NULL) {
        fp->co_attrs.dash_accel_mul *= Fighter_804D6520->x4;
        fp->co_attrs.dash_accel_base *= Fighter_804D6520->x8;
        fp->co_attrs.dash_max_velocity *= Fighter_804D6520->xC;
        fp->co_attrs.jump_h_initial_velocity *= Fighter_804D6520->x10;
        fp->co_attrs.jump_v_initial_velocity *= Fighter_804D6520->x14;
        fp->co_attrs.jump_h_max_velocity *= Fighter_804D6520->x1C;
        fp->co_attrs.hop_v_initial_velocity *= Fighter_804D6520->x18;
        fp->co_attrs.gravity *= Fighter_804D6520->x20;
        fp->co_attrs.terminal_velocity *= Fighter_804D6520->x24;
        fp->co_attrs.fast_fall_velocity *= Fighter_804D6520->x28;
        fp->co_attrs.ledge_jump_horizontal_velocity *= Fighter_804D6520->x2C;
        fp->co_attrs.ledge_jump_vertical_velocity *= Fighter_804D6520->x30;
        fp->co_attrs.wall_jump_horizontal_velocity *= Fighter_804D6520->x34;
        fp->co_attrs.wall_jump_vertical_velocity *= Fighter_804D6520->x38;
    }
    if (fp->is_metal) {
        fp->co_attrs.jump_v_initial_velocity *= Fighter_804D651C->x4;
        fp->co_attrs.hop_v_initial_velocity *= Fighter_804D651C->x8;
        fp->co_attrs.gravity *= Fighter_804D651C->xC;
        fp->co_attrs.terminal_velocity *= Fighter_804D651C->x10;
        fp->co_attrs.fast_fall_velocity *= Fighter_804D651C->x14;
        fp->co_attrs.weight *= Fighter_804D651C->x18;
        fp->co_attrs.ledge_jump_vertical_velocity *= Fighter_804D651C->x1C;
        fp->co_attrs.wall_jump_vertical_velocity *= Fighter_804D651C->x20;
    }

    if (fp->x2229_b1) {
        fp->co_attrs.gravity *= Fighter_804D6518->x0;
        fp->co_attrs.weight *= Fighter_804D6518->x4;
    }

    HSD_ASSERTREPORT(0x10d, ftKindCalcIndiviParamTable[fp->kind] != NULL,
                     "don\'t set ftKindCalcIndiviParamTable!!\n");
    ftKindCalcIndiviParamTable[fp->kind](fgp);

    if (fp->x2D0 != NULL) {
        ftCo_800D0CBC(fgp);
    }

    if (fp->x2222_b0) {
        fp = fgp->user_data;
        var_f1 = fp->x34_scale.y;
        attr = fp->x2CC;
        if (var_f1 != 1.0f) {
            attr->x14 *= var_f1;
            attr->x18 *= fp->x34_scale.y;
            attr->x1C *= fp->x34_scale.y;
        }
    }
}

#ifdef TARGET_PC
/* ftCo_DatAttrs by the names the game spells them, for a manifest fighter's
 * "attributes" (host/registry.c) */
#define F(n) { #n, (unsigned short) offsetof(ftCo_DatAttrs, n), 'f' }
#define I(n) { #n, (unsigned short) offsetof(ftCo_DatAttrs, n), 'i' }
#define B(n) { #n, (unsigned short) offsetof(ftCo_DatAttrs, n), 'b' }
const KindField ftCo_AttrFields[] = {
    F(walk_accel_mul),
    F(walk_accel_base),
    F(walk_max_vel),
    F(slow_walk_max),
    F(mid_walk_point),
    F(fast_walk_min),
    F(ground_friction),
    F(dash_initial_velocity),
    F(dash_accel_mul),
    F(dash_accel_base),
    F(dash_max_velocity),
    F(run_animation_scaling),
    F(max_run_brake_frames),
    F(ground_max_horizontal_velocity),
    F(jump_startup_time),
    F(jump_h_initial_velocity),
    F(jump_v_initial_velocity),
    F(ground_to_air_jump_momentum_multiplier),
    F(jump_h_max_velocity),
    F(hop_v_initial_velocity),
    F(air_jump_v_multiplier),
    F(air_jump_h_multiplier),
    I(max_jumps),
    F(gravity),
    F(terminal_velocity),
    F(air_drift_stick_mul),
    F(aerial_drift_base),
    F(air_drift_max),
    F(aerial_friction),
    F(fast_fall_velocity),
    F(air_max_horizontal_velocity),
    F(jab_2_input_window),
    F(jab_3_input_window),
    F(standing_turn_frames),
    F(weight),
    F(model_scaling),
    F(initial_shield_size),
    F(shield_break_initial_velocity),
    I(rapid_jab_window),
    F(clank_animation_length),
    I(hit_spark_variant),
    F(ledge_jump_horizontal_velocity),
    F(ledge_jump_vertical_velocity),
    F(item_throw_velocity_multiplier),
    F(heavy_throw_velocity_multiplier),
    F(specials_ground_speed_retention),
    F(kirby_b_star_damage),
    F(normal_landing_lag),
    F(landingairn_lag),
    F(landingairf_lag),
    F(landingairb_lag),
    F(landingairhi_lag),
    F(landingairlw_lag),
    F(name_tag_height),
    F(passivewall_vel_x),
    F(wall_jump_horizontal_velocity),
    F(wall_jump_vertical_velocity),
    F(passiveceil_vel_x),
    F(trophy_scale),
    F(screw_attack_launch_velocity),
    F(wall_jump_min_approach_speed),
    F(damageice_ice_size),
    F(damageicejump_vel_y),
    F(damageicejump_vel_x_mult),
    F(respawn_platform_scale),
    F(warp_star_hitbox_scale),
    I(camera_zoom_target_bone),
    B(weight_independent_throws_mask),
};
const int ftCo_AttrFieldCount = (int) (sizeof ftCo_AttrFields / sizeof ftCo_AttrFields[0]);
#undef F
#undef I
#undef B
#endif

#ifdef TARGET_PC
/* TGG_ATTRIBUTE_, in order */
static const unsigned short pc_attribute_offset[PC_ATTRIBUTES] = {
    offsetof(ftCo_DatAttrs, weight),
    offsetof(ftCo_DatAttrs, gravity),
    offsetof(ftCo_DatAttrs, terminal_velocity),
    offsetof(ftCo_DatAttrs, fast_fall_velocity),
    offsetof(ftCo_DatAttrs, walk_max_vel),
    offsetof(ftCo_DatAttrs, dash_initial_velocity),
    offsetof(ftCo_DatAttrs, dash_max_velocity),
    offsetof(ftCo_DatAttrs, ground_friction),
    offsetof(ftCo_DatAttrs, air_drift_max),
    offsetof(ftCo_DatAttrs, aerial_friction),
    offsetof(ftCo_DatAttrs, jump_v_initial_velocity),
    offsetof(ftCo_DatAttrs, hop_v_initial_velocity),
    offsetof(ftCo_DatAttrs, air_jump_v_multiplier),
};

/* What scripts set, by fighter handle (player slot * 2 + sub-fighter), put
 * over the data's each time the game works a fighter's attributes out (it
 * does again for a metal box, a bunny hood, a mushroom). A sim static, so
 * rollback keeps it. */
static struct {
    unsigned short set;
    float value[PC_ATTRIBUTES];
} pc_attributes[6 * 2];

static int pc_attributes_index(const Fighter* fp)
{
    int i = fp->player_idx * 2 + (fp->is_sub_fighter ? 1 : 0);
    return fp->player_idx >= 0 && i < (int) ARRAY_SIZE(pc_attributes) ? i : -1;
}

static void pc_attributes_apply(Fighter* fp)
{
    int i = pc_attributes_index(fp);
    for (int a = 0; i >= 0 && a < PC_ATTRIBUTES; a++) {
        if (pc_attributes[i].set & (1u << a)) {
            *(float*) ((char*) &fp->co_attrs + pc_attribute_offset[a]) = pc_attributes[i].value[a];
        }
    }
}

void pc_attributes_clear(Fighter* fp)
{
    int i = pc_attributes_index(fp);
    if (i >= 0) {
        pc_attributes[i].set = 0;
    }
}

bool pc_attribute_get(Fighter* fp, int attr, float* value)
{
    if (attr < 0 || attr >= PC_ATTRIBUTES) {
        return false;
    }
    int i = pc_attributes_index(fp);
    if (i >= 0 && (pc_attributes[i].set & (1u << attr))) {
        *value = pc_attributes[i].value[attr];
        return true;
    }
    /* The data's, before a metal box, a bunny hood or a size change */
    ftCo_DatAttrs own = *fp->ft_data->x0;
    host_registry_attrs(fp->kind, &own);
    *value = *(float*) ((char*) &own + pc_attribute_offset[attr]);
    return true;
}

bool pc_attribute_set(Fighter_GObj* gobj, int attr, float value)
{
    Fighter* fp = GET_FIGHTER(gobj);
    int i = pc_attributes_index(fp);
    if (i < 0 || attr < 0 || attr >= PC_ATTRIBUTES || value != value) {
        return false;
    }
    pc_attributes[i].set |= 1u << attr;
    pc_attributes[i].value[attr] = value < 0 ? 0 : value > 1000 ? 1000 : value;
    /* Worked out again, as the game does when a fighter turns metal */
    ftCo_800D105C(gobj);
    return true;
}
#endif
