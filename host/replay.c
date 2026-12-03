/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Replay check: TGG_REPLAY=<file.slp> plays the match a Slippi replay
 * recorded on a console (or Dolphin) and compares every frame of it with the
 * port.
 *
 * The match starts as the replay's Game Start block describes it (characters,
 * costumes, stage, rules), as the boot match (host/boot.c). Each logic frame,
 * after the game reads its controllers (host_pads_read), every human port's
 * state is replaced with the replay's pre-frame update for that frame:
 * the processed buttons, sticks and triggers the game uses, and the raw stick
 * values in the pad queue that UCF reads (from the replay where it has them,
 * Slippi 3.15 and later for the main stick and 3.17 for the C-stick, and
 * rebuilt from the processed values otherwise: see rebuild_raw_cstick). After
 * the frame runs, each fighter's state is compared with the replay's
 * post-frame update.
 *
 * The RNG seed is compared with the replay's at the start of every frame and
 * then set to it, as Slippi's own playback does: things outside the
 * simulation (a rollback's re-run, effects drawn on screen) draw from the same
 * generator, so the seed isn't the simulation's alone. TGG_REPLAY_FREE_RNG=1
 * sets it only on the first frame.
 *
 * TGG_REPLAY_CHECK_ONLY=1 leaves the playback to a mod (one that boots the
 * match with tgg_boot_match and sets the inputs and the seed in the pad_read
 * event, which runs after this check reads the seed): the check doesn't boot
 * the match, set the seed or the inputs, and only compares.
 *
 * It prints the first frame that differs in full, then per field the number of
 * frames that differ, and exits when the replay ends: 0 if every frame matched,
 * 1 if not, and 2 straight away for a replay on a stage from a mod this game
 * doesn't have. TGG_REPLAY_STOP=1 exits at the first difference.
 *
 * TGG_REPLAY_SUMS=<file> writes each frame's state checksum (state.c's: the
 * frame counter, RNG, fighters, items and mod state, one hash each) to the
 * file as the frame counts, one line per frame: the frame and the five
 * hashes. Two runs' files tell where they first part and in what, for
 * everything in the checksum, not only what Slippi recorded.
 *
 * TGG_REPLAY_READS=<file> writes the curated layer's golden dump: each frame,
 * every fighter read of tgg/fighter.h (tgg/gen/reads.h) for each fighter, as
 * one line per frame: the frame and a hash per fighter handle (0 to 7, 0 for
 * none). A game change that keeps every read's meaning keeps the file
 * byte-identical. TGG_REPLAY_READS_FULL=1 writes the values themselves
 * instead, a line per fighter, to see what differs.
 */
#include "tgg/content.h"
#include <melee/ft/fighter.h>
#include <melee/ft/forward.h>
#include <melee/ft/types.h>
#include <melee/it/forward.h>
#include <melee/it/types.h>
#include <melee/gm/gm_1601.h>
#include <melee/gm/gm_16F1.h>
#include <melee/gm/gmscene.h>
#include <melee/gm/gmvs.h>
#include <melee/mn/types.h>
#include <melee/pl/player.h>
#include <melee/pl/types.h>
#include <melee/gr/grizumi.h>
#include <melee/gr/ground.h>
#include <melee/gr/types.h>
#include <sysdolphin/baselib/jobj.h>
#include <sysdolphin/baselib/controller.h>
#include <sysdolphin/baselib/gobj.h>
#include <sysdolphin/baselib/random.h>

#include <math.h>
#include <melee_replay.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "host.h"
#include "platform.h"
#include "tgg_mods.h"
/* The port's own code: the API's declarations, without a mod's records */
#define TGG_RUNTIME 1
#include "tgg/control.h"
#include "tgg/internal/emit.h"
#include "tgg/fighter.h"
#include "tgg/game/bridge.h"
#include "tgg/gen/reads.h"
#include "tgg/rollback.h"

#define FIRST_FRAME MELEE_REPLAY_FIRST_FRAME
/* VsSceneController::pause_timer: frames after a pause before unpausing */
#define PAUSE_TICKS 10

/* The fields compared, in report order */
enum {
    F_ACTION,
    F_X,
    F_Y,
    F_FACING,
    F_PERCENT,
    F_SHIELD,
    F_STOCKS,
    F_ANIM,
    F_AIRBORNE,
    F_AIR_VX,
    F_VY,
    F_KB_VX,
    F_KB_VY,
    F_GROUND_VX,
    F_HITLAG,
    F_COUNT
};
static const char* const field_names[F_COUNT] = {
    "action", "x",     "y",     "facing", "percent",   "shield", "stocks", "anim frame",
    "airborne", "air x speed", "y speed", "knockback x", "knockback y", "ground x speed", "hitlag",
};

static struct {
    int enabled;
    const char* path;
    MeleeReplay* replay;
    MeleeReplayHeader header;
    u8 info[MELEE_REPLAY_GAME_INFO_SIZE];

    /* the run */
    int stop_at_first;
    int check_only; /* TGG_REPLAY_CHECK_ONLY: a mod plays it */
    FILE* sums;     /* TGG_REPLAY_SUMS */
    FILE* reads;    /* TGG_REPLAY_READS */
    int reads_full; /* TGG_REPLAY_READS_FULL */
    int free_rng;
    int pauses;
    int first_diff;
    int first_seed_diff;
    int frames_differing;
    int field_frames[F_COUNT];
    int missing_fighters;
    int first_fod_diff;
    int fod_frames;
    int first_ps_diff;
    int ps_frames;
} rp = { .first_diff = INT32_MIN, .first_seed_diff = INT32_MIN, .first_fod_diff = INT32_MIN,
         .first_ps_diff = INT32_MIN };

/* Where the run is, which a rollback puts back with the game's state */
static struct {
    int started;
    int frame; /* the frame being run, from FIRST_FRAME */
    u32 prev_button[4];
    int pause_ticks; /* logic frames the match has been paused for */
} rs;

static void fail(const char* what)
{
    fprintf(stderr, "replay: %s: %s\n", rp.path, what);
    fflush(stderr);
    _Exit(2);
}

/* Slippi Online pauses on the client only (Online/Core/InitPause.asm): its
 * pauser check shows the pause screen to the local player and always returns
 * -1, so the match itself never pauses. */
static int online_pauser(void)
{
    return -1;
}

/* The match as the replay's Game Info block (the console's StartMeleeData)
 * sets it up: its rules and every player. */
static void replay_start(StartMeleeData* start)
{
    host_match_from_console(start, rp.info);
    /* An online game (major scene 8) never pauses: unranked games record
     * pausing as on, but Slippi's online code (Online/Core/InitPause.asm)
     * replaces the game's pause with one only that player's screen shows */
    if (rp.header.major_scene == 8) {
        start->rules.disable_pausing = 1;
    }
    if (rp.header.is_online) {
        start->rules.check_for_pauser_override = online_pauser;
    }
}

bool host_replay_open(void)
{
    rp.path = getenv("TGG_REPLAY");
    if (rp.path == NULL || rp.path[0] == '\0') {
        return false;
    }
    rp.enabled = 1;
    rp.replay = melee_replay_parse_file(rp.path);
    if (rp.replay == NULL) {
        fail("can't read or parse Slippi replay");
    }
    if (melee_replay_get_header(rp.replay, &rp.header) != MELEE_REPLAY_OK ||
        melee_replay_get_raw_game_info(rp.replay, rp.info) != MELEE_REPLAY_OK)
    {
        fail("can't read replay header");
    }
    host_state_add_extra(&rs, sizeof rs);
    rp.stop_at_first = getenv("TGG_REPLAY_STOP") != NULL;
    rp.free_rng = getenv("TGG_REPLAY_FREE_RNG") != NULL;
    rp.check_only = getenv("TGG_REPLAY_CHECK_ONLY") != NULL;
    const char* sums = getenv("TGG_REPLAY_SUMS");
    if (sums != NULL && sums[0] != '\0') {
        rp.sums = fopen(sums, "w");
        if (rp.sums == NULL) {
            fprintf(stderr, "replay: can't write %s\n", sums);
            _exit(3);
        }
    }
    const char* reads = getenv("TGG_REPLAY_READS");
    if (reads != NULL && reads[0] != '\0') {
        rp.reads = fopen(reads, "w");
        if (rp.reads == NULL) {
            fprintf(stderr, "replay: can't write %s\n", reads);
            _exit(3);
        }
        rp.reads_full = getenv("TGG_REPLAY_READS_FULL") != NULL;
    }

    /* A stage from a mod this game doesn't have: the match can't load it */
    if (rp.header.stage_id >= 0x149 && tgg_content_stage_id(rp.header.stage_id) == NULL) {
        fprintf(stderr, "replay: %s: stage %u is from a mod this game doesn't have\n", rp.path,
                rp.header.stage_id);
        fprintf(stderr, "replay: DIFFERS\n");
        fflush(stderr);
        _exit(2);
    }
    if (!rp.check_only) {
        static StartMeleeData start;
        replay_start(&start);
        host_boot_match_set(&start, "TGG_REPLAY");
    }
    host_setenv_default("TGG_SYNC_DISC", "1");
    fprintf(stderr, "replay: %s: Slippi %u.%u.%u, %u players, stage %u, %u frames%s\n",
            rp.path, rp.header.version_major, rp.header.version_minor, rp.header.version_build,
            rp.header.active_players, rp.header.stage_id, rp.header.frame_count,
            rp.check_only ? " (checking only: a mod plays it)" : "");
    if (rp.header.is_frozen_ps) {
        fprintf(stderr, "replay: the console froze Pokemon Stadium, and the port "
                        "has no frozen Stadium yet\n");
    }
    if (getenv("TGG_REPLAY_GECKO") != NULL) {
        fprintf(stderr,
                "replay: gecko list, %zu bytes (unlock-chars=%u unlock-stages=%u "
                "unlock-bonuses=%u)\n",
                melee_replay_gecko_len(rp.replay),
                (unsigned) melee_replay_gecko_has_write(rp.replay, 0x80164B14u),
                (unsigned) melee_replay_gecko_has_write(rp.replay, 0x80164658u),
                (unsigned) melee_replay_gecko_has_write(rp.replay, 0x8015D968u));
    }
    return true;
}

bool host_replay_enabled(void)
{
    return rp.enabled;
}

void host_replay_match_setup(void)
{
    if (rp.enabled && !rp.check_only) {
        /* Slippi's built-in "Unlock Everything" gecko codes patch gm_80164ABC
         * (all characters -> Mew), gm_80164600 (all stages), and
         * gmMainLib_8015D94C (all bonuses/options -> Celebi) to return 1.
         * Mirror those unlocks in save data so rare Pokemon spawns match. */
        if (melee_replay_gecko_has_write(rp.replay, 0x80164B14u)) {
            gm_80164F18();
        }
        if (melee_replay_gecko_has_write(rp.replay, 0x80164658u)) {
            gm_8016468C();
        }
        if (melee_replay_gecko_has_write(rp.replay, 0x8015D968u)) {
            gm_8017297C();
        }
        *HSD_RandSeedPtr = rp.header.start_seed;
    }
}

static int frame_index(void)
{
    return rs.frame - FIRST_FRAME;
}

static int frame_in_range(size_t* out_index)
{
    const int i = frame_index();
    if (i < 0 || (uint32_t) i >= rp.header.frame_count) {
        return 0;
    }
    *out_index = (size_t) i;
    return 1;
}

/*
 * Whether the console's UCF snapped a C-stick reading the replay can't tell
 * apart. The game's clamp scales a stick past the rim (80) back onto it,
 * rounding toward zero, and its dead zone zeroes an axis near center, so a
 * C-stick cardinal reads 79 (0.9875) both from a raw 79 and from past the rim
 * with the other axis a little off center. UCF's 1.0 cardinals test the raw
 * value (at least 80, the other axis within 6), which replays before Slippi
 * 3.17 don't record. The difference shows only where the magnitude is used:
 * the C-stick's ASDI on leaving hitlag, which moves the fighter by the stick
 * times x4BC between this frame's post-frame update and the next frame's
 * pre-frame update. So the reading counts as snapped when that recorded move
 * is the full one (1.0, not 0.9875, along the stick's axis `dir`).
 */
static int asdi_moved_full(int port, int vertical, float dir)
{
    const int i = frame_index();
    if (i < 0 || (uint32_t) (i + 1) >= rp.header.frame_count) {
        return 0;
    }
    MeleeReplayPostFrame now;
    MeleeReplayPreFrame next;
    if (melee_replay_get_post_frame(rp.replay, (size_t) i, (uint8_t) port, 0, &now) !=
            MELEE_REPLAY_OK ||
        melee_replay_get_pre_frame(rp.replay, (size_t) (i + 1), (uint8_t) port, 0, &next) !=
            MELEE_REPLAY_OK ||
        !now.present || !next.present)
    {
        return 0;
    }
    const float moved = vertical ? next.y - now.y : next.x - now.x;
    const float full = dir * p_ftCommonData->x4BC;
    return fabsf(moved - full) < fabsf(moved - full * (79.0f / 80.0f));
}

/* The C-stick's raw values, rebuilt from the processed ones where the replay
 * doesn't have them. */
static void rebuild_raw_cstick(int port, const MeleeReplayPreFrame* p, float scale, s8* raw_x,
                               s8* raw_y)
{
    const int rim = 79;
    const int snap = 6;
    int rx = (int) lrintf(p->cstick_x * scale);
    int ry = (int) lrintf(p->cstick_y * scale);
    if (abs(rx) == rim && abs(ry) <= snap && asdi_moved_full(port, 0, rx < 0 ? -1.0f : 1.0f)) {
        rx = rx < 0 ? -rim - 1 : rim + 1;
    } else if (abs(ry) == rim && abs(rx) <= snap &&
               asdi_moved_full(port, 1, ry < 0 ? -1.0f : 1.0f))
    {
        ry = ry < 0 ? -rim - 1 : rim + 1;
    }
    *raw_x = (s8) rx;
    *raw_y = (s8) ry;
}

static void inject(int port, const MeleeReplayPreFrame* p)
{
    PadLibData* lib = &HSD_PadLibData;
    HSD_PadStatus* mp = &HSD_PadMasterStatus[port];
    const float stick_scale = lib->scale_stick;
    const float lr_scale = lib->scale_analogLR;

    /* The queue entry the game just read, which UCF reads raw sticks from */
    const int newest = lib->qread == 0 ? lib->qnum - 1 : lib->qread - 1;
    PADStatus* raw = &lib->queue[newest].stat[port];
    raw->err = 0;
    raw->button = p->physical_buttons;
    raw->stickX = p->has_raw_x ? p->raw_x : (s8) lrintf(p->joystick_x * stick_scale);
    raw->stickY = p->has_raw_y ? p->raw_y : (s8) lrintf(p->joystick_y * stick_scale);
    if (p->has_raw_c) {
        raw->substickX = p->raw_cx;
        raw->substickY = p->raw_cy;
    } else {
        rebuild_raw_cstick(port, p, stick_scale, &raw->substickX, &raw->substickY);
    }
    raw->triggerLeft = (u8) lrintf(p->physical_l * lr_scale);
    raw->triggerRight = (u8) lrintf(p->physical_r * lr_scale);
    raw->analogA = 0;
    raw->analogB = 0;

    mp->err = 0;
    mp->last_button = rs.prev_button[port];
    mp->button = p->processed_buttons;
    mp->stickX = (s8) lrintf(p->joystick_x * stick_scale);
    mp->stickY = (s8) lrintf(p->joystick_y * stick_scale);
    mp->subStickX = (s8) lrintf(p->cstick_x * stick_scale);
    mp->subStickY = (s8) lrintf(p->cstick_y * stick_scale);
    mp->analogL = raw->triggerLeft;
    mp->analogR = raw->triggerRight;
    mp->analogA = 0;
    mp->analogB = 0;
    mp->nml_stickX = p->joystick_x;
    mp->nml_stickY = p->joystick_y;
    mp->nml_subStickX = p->cstick_x;
    mp->nml_subStickY = p->cstick_y;
    mp->nml_analogL = p->physical_l;
    mp->nml_analogR = p->physical_r;
    mp->nml_analogA = 0;
    mp->nml_analogB = 0;
    /* Button trigger/release/repeat edges are recomputed by host_pads_read(). */
    rs.prev_button[port] = mp->button;
}

void host_replay_pad(void)
{
    if (!rp.enabled || !tgg_in_match()) {
        return;
    }
    if (!rs.started) {
        rs.started = 1;
        rs.frame = FIRST_FRAME;
        fprintf(stderr, "replay: the match starts; the game's frame count is %u\n",
                gm_GetFrameCount());
    }
    size_t idx;
    if (!frame_in_range(&idx)) {
        return;
    }
    MeleeReplayStageFrame sf;
    if (melee_replay_get_stage_frame(rp.replay, idx, &sf) != MELEE_REPLAY_OK) {
        return;
    }
    if (sf.has_seed) {
        if (*HSD_RandSeedPtr != sf.random_seed && rp.first_seed_diff == INT32_MIN &&
            rs.frame != FIRST_FRAME)
        {
            rp.first_seed_diff = rs.frame;
            fprintf(stderr, "replay: frame %d: the RNG seed is %08X, the console's %08X\n",
                    rs.frame, *HSD_RandSeedPtr, sf.random_seed);
        }
        if (!rp.check_only && (!rp.free_rng || rs.frame == FIRST_FRAME)) {
            *HSD_RandSeedPtr = sf.random_seed;
        }
    }
    if (rp.check_only) {
        return;
    }
    /* A replay leaves out the frames the match is paused for: the console
     * counts a frame when the scene's think starts unpaused, so the frame
     * that pauses counts but runs no fighters, and the frame that unpauses
     * runs them and is recorded under that same count, with its own inputs.
     * While paused, every port is released until the pause can end (the
     * game takes no unpause for PAUSE_TICKS frames), then the frame's
     * recorded inputs press Start again to unpause (or LRA-Start to end the
     * match). */
    static const MeleeReplayPreFrame released = { .present = 1 };
    const int hold = rs.pause_ticks > 0 && rs.pause_ticks <= PAUSE_TICKS;
    for (int port = 0; port < 4; port++) {
        MeleeReplayPreFrame pre;
        if (melee_replay_get_pre_frame(rp.replay, idx, (uint8_t) port, 0, &pre) ==
                MELEE_REPLAY_OK &&
            pre.present)
        {
            inject(port, hold ? &released : &pre);
        }
    }
}

static int same(float a, float b)
{
    return a == b || (isnan(a) && isnan(b));
}

/* A growing string the difference report is printed into */
typedef struct Text {
    char* s;
    size_t len, cap;
} Text;

static void text_printf(Text* t, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
static void text_printf(Text* t, const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) {
        return;
    }
    if (t->len + (size_t) n + 1 > t->cap) {
        size_t cap = t->cap != 0 ? t->cap : 1024;
        while (cap < t->len + (size_t) n + 1) {
            cap *= 2;
        }
        char* s = realloc(t->s, cap);
        if (s == NULL) {
            return;
        }
        t->s = s;
        t->cap = cap;
    }
    va_start(ap, fmt);
    vsnprintf(t->s + t->len, t->cap - t->len, fmt, ap);
    va_end(ap);
    t->len += (size_t) n;
}

/* ---- The golden dump (TGG_REPLAY_READS) ---------------------------------- */

static void mix(uint64_t* h, const void* data, size_t len)
{
    const unsigned char* b = data;
    for (size_t i = 0; i < len; i++) {
        *h = (*h ^ b[i]) * 0x100000001b3ULL; /* FNV-1a */
    }
}

static void mix_int(uint64_t* h, int v)
{
    mix(h, &v, sizeof v);
}

static void mix_float(uint64_t* h, float v)
{
    mix(h, &v, sizeof v); /* the bits: -0 and each NaN as they are */
}

static void mix_string(uint64_t* h, const char* v)
{
    mix(h, v != NULL ? v : "", v != NULL ? strlen(v) + 1 : 0);
}

#define READ_MIX(v)                                                                              \
    _Generic((v), float: mix_float, const char*: mix_string, default: mix_int)(&h, (v))
#define READ_PRINT(name, v)                                                                      \
    _Generic((v), float: print_float, const char*: print_string, default: print_int)(#name, (v))

static void print_int(const char* name, int v)
{
    fprintf(rp.reads, " %s=%d", name, v);
}

static void print_float(const char* name, float v)
{
    fprintf(rp.reads, " %s=%a", name, v);
}

static void print_string(const char* name, const char* v)
{
    fprintf(rp.reads, " %s=%s", name, v != NULL ? v : "-");
}

/* Every fighter read for each fighter handle, hashed into `reads` (or written
 * out in full) */
static void dump_reads(int frame, uint64_t reads[8])
{
    for (tgg_fighter f = 0; f < 8; f++) {
        if (tgg_fighter_gobj(f) == NULL) {
            reads[f] = 0;
            continue;
        }
        if (rp.reads_full) {
            fprintf(rp.reads, "%d %d", frame, f);
#define X(name, type) READ_PRINT(name, name(f));
            TGG_FIGHTER_READS(X)
#undef X
            fputc('\n', rp.reads);
            continue;
        }
        uint64_t h = 0xcbf29ce484222325ULL;
#define X(name, type) READ_MIX(name(f));
        TGG_FIGHTER_READS(X)
#undef X
        reads[f] = h != 0 ? h : 1;
    }
}

/* A fighter's state as the replay records it, from the curated reads
 * (tgg/fighter.h): what the checker compares is what mods read */
static void read_fighter(tgg_fighter fighter, float got[F_COUNT])
{
    got[F_ACTION] = (float) tgg_fighter_action(fighter);
    got[F_X] = tgg_fighter_x(fighter);
    got[F_Y] = tgg_fighter_y(fighter);
    got[F_FACING] = tgg_fighter_facing(fighter);
    got[F_PERCENT] = tgg_fighter_percent(fighter);
    got[F_SHIELD] = tgg_fighter_shield(fighter);
    got[F_STOCKS] = (float) tgg_fighter_stocks(fighter);
    got[F_ANIM] = tgg_fighter_action_frame(fighter);
    got[F_AIRBORNE] = !tgg_fighter_grounded(fighter);
    got[F_AIR_VX] = tgg_fighter_speed_x(fighter);
    got[F_VY] = tgg_fighter_speed_y(fighter);
    got[F_KB_VX] = tgg_fighter_knockback_x(fighter);
    got[F_KB_VY] = tgg_fighter_knockback_y(fighter);
    got[F_GROUND_VX] = tgg_fighter_ground_speed(fighter);
    got[F_HITLAG] = tgg_fighter_hitlag(fighter);
}

static void report_fighter(Text* out, int port, int follower, const float got[F_COUNT],
                           const MeleeReplayPostFrame* p, const int diff[F_COUNT])
{
    const float want[F_COUNT] = {
        p->action_state, p->x,      p->y,     p->facing, p->percent, p->shield_size,
        p->stocks,       p->action_state_frame, p->airborne, p->air_vx, p->vy, p->kb_vx,
        p->kb_vy,        p->ground_vx, p->hitlag,
    };
    text_printf(out, "  port %d%s:\n", port + 1, follower ? " (Nana)" : "");
    for (int i = 0; i < F_COUNT; i++) {
        text_printf(out, "    %-15s %14.6f  console %14.6f", field_names[i], got[i], want[i]);
        if (diff[i]) {
            /* The exact values, since a difference is often in the last bit */
            text_printf(out, "  <-- %a, console %a", got[i], want[i]);
        }
        text_printf(out, "\n");
    }
}

/* Everything on stage at a difference: each fighter's action and each item */
static void report_scene(Text* out)
{
    for (HSD_GObj* g = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_FIGHTER]; g != NULL; g = g->next) {
        const Fighter* f = g->user_data;
        if (f != NULL) {
            text_printf(out, "    fighter P%d%s kind %d action %d frame %.2f at %.4f,%.4f percent %.4f\n",
                        f->player_idx + 1, f->is_sub_fighter ? " (Nana)" : "", f->kind,
                        f->motion_id, f->cur_anim_frame, f->cur_pos.x, f->cur_pos.y,
                        f->dmg.x1830_percent);
            const StaleMoveTable* st = Player_GetStaleMoveTableIndexPtr(f->player_idx);
            text_printf(out, "      stale queue (next %d):", st->current_index);
            for (int i = 0; i < 10; i++) {
                text_printf(out, " %u/%u", st->StaleMoves[i].move_id, st->StaleMoves[i].attack_instance);
            }
            text_printf(out, "\n");
        }
    }
    for (HSD_GObj* g = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_ITEM]; g != NULL; g = g->next) {
        const Item* ip = g->user_data;
        if (ip != NULL) {
            text_printf(out, "    item kind %d state %d at %.4f,%.4f attack %d instance %u damage %.4f\n",
                        ip->kind, ip->msid, ip->pos.x, ip->pos.y, ip->xD88_attackID,
                        ip->xD8C_attack_instance, ip->x5D4_hitboxes[0].hit.damage);
            text_printf(out, "      xC3C %g xC40 %g xC6C %g vel %.4f,%.4f hit states %d %d %d %d dmg %g %g %g %g\n",
                        ip->xC3C, ip->xC40, ip->xC6C, ip->x40_vel.x, ip->x40_vel.y,
                        ip->x5D4_hitboxes[0].hit.state, ip->x5D4_hitboxes[1].hit.state,
                        ip->x5D4_hitboxes[2].hit.state, ip->x5D4_hitboxes[3].hit.state,
                        ip->x5D4_hitboxes[0].hit.damage, ip->x5D4_hitboxes[1].hit.damage,
                        ip->x5D4_hitboxes[2].hit.damage, ip->x5D4_hitboxes[3].hit.damage);
        }
    }
}

static int ended_early = INT32_MIN; /* the frame the match ended on before the replay did */

static void finish(void)
{
    const int frames = rs.frame - FIRST_FRAME;
    if (ended_early != INT32_MIN) {
        fprintf(stderr, "replay: the match ended at frame %d, before the replay's last frame\n",
                ended_early);
        rp.frames_differing++;
        if (rp.first_diff == INT32_MIN) {
            rp.first_diff = ended_early;
        }
    }
    fprintf(stderr, "replay: %d frames run, %d differ", frames, rp.frames_differing);
    if (rp.first_diff != INT32_MIN) {
        fprintf(stderr, ", the first at frame %d", rp.first_diff);
    }
    fprintf(stderr, "\n");
    for (int i = 0; i < F_COUNT; i++) {
        if (rp.field_frames[i] != 0) {
            fprintf(stderr, "replay:   %-15s differs on %d frames\n", field_names[i],
                    rp.field_frames[i]);
        }
    }
    if (rp.first_seed_diff != INT32_MIN) {
        fprintf(stderr, "replay: the RNG seed first differed at frame %d\n",
                rp.first_seed_diff);
    }
    if (rp.first_fod_diff != INT32_MIN) {
        fprintf(stderr, "replay: a Fountain platform differed on %d frames, the first %d\n",
                rp.fod_frames, rp.first_fod_diff);
    }
    if (rp.pauses != 0) {
        fprintf(stderr, "replay: the match paused %d times\n", rp.pauses);
    }
    if (rp.first_ps_diff != INT32_MIN) {
        fprintf(stderr, "replay: Stadium's transformation differed on %d frames, the first %d\n",
                rp.ps_frames, rp.first_ps_diff);
    }
    if (rp.missing_fighters != 0) {
        fprintf(stderr, "replay: %d times a fighter the console had was missing\n",
                rp.missing_fighters);
    }
    fprintf(stderr, "replay: %s\n", rp.frames_differing == 0 ? "MATCH" : "DIFFERS");
    if (rp.reads != NULL) {
        fclose(rp.reads);
        rp.reads = NULL;
    }
    if (rp.sums != NULL) {
        fclose(rp.sums);
        rp.sums = NULL;
    }
    melee_replay_free(rp.replay);
    rp.replay = NULL;
    host_rollback_report();
    fflush(stderr);
    host_quit();
    fflush(stderr);
    _exit(rp.frames_differing == 0 ? 0 : 1);
}

/* A frame's comparison. Under rollback it waits until the frame is final
 * (host_replay_commit): a frame run on a guessed input may be run again. */
#define PENDING 128
typedef struct Result {
    int frame;
    int match_frame; /* tgg_frame(): what rollback counts as final */
    int differs;
    int field[F_COUNT];
    int missing;
    int fod, ps;
    char fod_text[160], ps_text[200];
    char* text; /* the report, if it's the first difference */
    size_t text_len;
    uint64_t sum[HOST_SUM_PARTS]; /* the state's checksum after the frame (TGG_REPLAY_SUMS) */
    uint64_t reads[8];            /* each fighter handle's reads (TGG_REPLAY_READS) */
} Result;
static Result pending[PENDING];
static int committed = INT32_MIN; /* the newest frame counted */
static void finish(void);
static int end_frame = INT32_MIN; /* past the replay's last frame, once reached */

static Result* result_at(int frame)
{
    return &pending[(unsigned) (frame - FIRST_FRAME) % PENDING];
}

static void count(const Result* r)
{
    if (r->fod) {
        rp.fod_frames++;
        if (rp.first_fod_diff == INT32_MIN) {
            rp.first_fod_diff = r->frame;
            fputs(r->fod_text, stderr);
        }
    }
    if (r->ps) {
        rp.ps_frames++;
        if (rp.first_ps_diff == INT32_MIN) {
            rp.first_ps_diff = r->frame;
            fputs(r->ps_text, stderr);
        }
    }
    rp.missing_fighters += r->missing;
    if (rp.reads != NULL && !rp.reads_full) {
        fprintf(rp.reads, "%d", r->frame);
        for (int i = 0; i < 8; i++) {
            fprintf(rp.reads, " %016llx", (unsigned long long) r->reads[i]);
        }
        fputc('\n', rp.reads);
    }
    if (rp.sums != NULL) {
        fprintf(rp.sums, "%d", r->frame);
        for (int i = 0; i < HOST_SUM_PARTS; i++) {
            fprintf(rp.sums, " %016llx", (unsigned long long) r->sum[i]);
        }
        fputc('\n', rp.sums);
    }
    if (r->differs) {
        if (rp.first_diff == INT32_MIN) {
            rp.first_diff = r->frame;
            if (r->text != NULL) {
                fwrite(r->text, 1, r->text_len, stderr);
            }
        }
        rp.frames_differing++;
        for (int i = 0; i < F_COUNT; i++) {
            rp.field_frames[i] += r->field[i];
        }
        if (rp.stop_at_first) {
            rs.frame = r->frame + 1;
            finish();
        }
    }
}

void host_replay_commit(int final)
{
    if (!rp.enabled || !rs.started) {
        return;
    }
    if (committed == INT32_MIN) {
        committed = FIRST_FRAME - 1;
    }
    for (;;) {
        const Result* r = result_at(committed + 1);
        if (r->frame != committed + 1 || r->match_frame > final) {
            break;
        }
        count(r);
        committed++;
    }
    if (end_frame != INT32_MIN && committed >= end_frame - 1) {
        rs.frame = end_frame;
        finish();
    }
}

/* Fountain of Dreams' platforms: the height each one has after the frame, as
 * Slippi records it from grIzumi_801CC358 (which platform by the side its
 * joint is on), against the replay's. */
static void check_fod(const MeleeReplayStageFrame* sf, Result* r)
{
    if (rp.header.stage_id != 2 || !(sf->has_fod_right || sf->has_fod_left)) {
        return;
    }
    for (HSD_GObj* g = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_GROUND]; g != NULL; g = g->next) {
        const Ground* gp = g->user_data;
        /* The two platforms are the stage's ground objects 4 */
        if (gp == NULL || gp->map_id != 4) {
            continue;
        }
        const int side = HSD_JObjGetTranslationX(g->hsd_obj) < 0 ? 1 : 0;
        const u8 has_fod = side ? sf->has_fod_left : sf->has_fod_right;
        const float fod_h = side ? sf->fod_left : sf->fod_right;
        if (!has_fod || same(gp->u.izumi3.xD0, fod_h)) {
            continue;
        }
        if (!r->fod) {
            r->fod = 1;
            snprintf(r->fod_text, sizeof r->fod_text,
                     "replay: frame %d: the %s platform is at %.6f, the console's %.6f\n",
                     rs.frame, side ? "left" : "right", gp->u.izumi3.xD0, fod_h);
        }
    }
}

/* Pokémon Stadium's transformation: its step and kind after the frame, as
 * Slippi records them from grStadium_801D4548, against the replay's. */
static void check_stadium(const MeleeReplayStageFrame* sf, Result* r)
{
    if (rp.header.stage_id != 3 || rs.frame < -39 || !sf->has_stadium) {
        return;
    }
    const Ground_GObj* g = Ground_GetMapGObj(2);
    if (g == NULL || g->user_data == NULL) {
        return;
    }
    const Ground* gp = g->user_data;
    const u16 event = (u16) gp->u.stadium.xDC;
    const u16 type = (u16) gp->u.stadium.xDE;
    if (event == sf->stadium_event && type == sf->stadium_type) {
        return;
    }
    r->ps = 1;
    snprintf(r->ps_text, sizeof r->ps_text,
             "replay: frame %d: Stadium's transformation is at step %u of kind %u, the "
             "console's step %u of kind %u\n",
             rs.frame, event, type, sf->stadium_event, sf->stadium_type);
}

void host_replay_frame_end(void)
{
    if (!rp.enabled || !rs.started) {
        return;
    }
    size_t idx = 0;
    int have_frame = frame_in_range(&idx);
    if (have_frame && !tgg_in_match()) {
        /* The match ended first (the game went its own way): the scene after
         * it has no match to compare */
        if (ended_early == INT32_MIN) {
            ended_early = rs.frame;
        }
        have_frame = 0;
    }
    if (!have_frame) {
        /* Past the replay's last frame: done once every frame counts */
        end_frame = rs.frame;
        if (!tgg_resim()) {
            host_replay_commit(host_rollback_final_frame());
        }
        return;
    }
    if (gm_GetDbPauseFlag(1)) {
        /* Paused (host_replay_pad): no fighter ran, and the console recorded
         * nothing */
        if (rs.pause_ticks++ == 0) {
            rp.pauses++;
        } else if (rs.pause_ticks > PAUSE_TICKS + 1 && !host_rollback_guessing()) {
            /* Under TGG_ROLLBACK_TEST=N,guess a frame's first run replays the
             * previous frame's released input instead of the recorded Start
             * unpause; wait for the non-guessed re-run before calling it stuck. */
            fprintf(stderr, "replay: frame %d: the match stays paused. The "
                            "recorded inputs don't unpause it.\n", rs.frame);
            rp.frames_differing++;
            if (rp.first_diff == INT32_MIN) {
                rp.first_diff = rs.frame;
            }
            finish();
        }
        return;
    }
    rs.pause_ticks = 0;
    MeleeReplayStageFrame sf;
    memset(&sf, 0, sizeof sf);
    (void) melee_replay_get_stage_frame(rp.replay, idx, &sf);
    MeleeReplayPostFrame posts[4][2];
    memset(posts, 0, sizeof posts);
    for (int port = 0; port < 4; port++) {
        for (int follower = 0; follower < 2; follower++) {
            (void) melee_replay_get_post_frame(rp.replay, idx, (uint8_t) port, (uint8_t) follower,
                                               &posts[port][follower]);
        }
    }
    Result* r = result_at(rs.frame);
    free(r->text);
    memset(r, 0, sizeof *r);
    r->frame = rs.frame;
    r->match_frame = tgg_frame();
    check_fod(&sf, r);
    check_stadium(&sf, r);
    if (rp.sums != NULL) {
        host_state_checksum(r->sum, NULL);
    }
    if (rp.reads != NULL) {
        dump_reads(r->frame, r->reads);
    }
    int seen[4][2] = { { 0 } };
    /* The full report, for what may be the first difference */
    Text out = { 0 };
    for (HSD_GObj* g = HSD_GObjPLinkHead[HSD_GOBJ_PLINK_FIGHTER]; g != NULL; g = g->next) {
        const Fighter* fp = g->user_data;
        if (fp == NULL || fp->player_idx > 3) {
            continue;
        }
        const int port = fp->player_idx;
        const int follower = fp->is_sub_fighter;
        const MeleeReplayPostFrame* p = &posts[port][follower];
        if (!p->present) {
            continue;
        }
        seen[port][follower] = 1;
        float got[F_COUNT];
        read_fighter(tgg_fighter_of(g), got);
        int diff[F_COUNT] = { 0 };
        diff[F_ACTION] = (int) got[F_ACTION] != p->action_state;
        diff[F_X] = !same(got[F_X], p->x);
        diff[F_Y] = !same(got[F_Y], p->y);
        diff[F_FACING] = !same(got[F_FACING], p->facing);
        diff[F_PERCENT] = !same(got[F_PERCENT], p->percent);
        diff[F_SHIELD] = !same(got[F_SHIELD], p->shield_size);
        diff[F_STOCKS] = (int) got[F_STOCKS] != p->stocks;
        diff[F_ANIM] = !same(got[F_ANIM], p->action_state_frame);
        if (p->has_flags) {
            diff[F_AIRBORNE] = (got[F_AIRBORNE] != 0) != (p->airborne != 0);
        }
        if (p->has_speeds) {
            diff[F_AIR_VX] = !same(got[F_AIR_VX], p->air_vx);
            diff[F_VY] = !same(got[F_VY], p->vy);
            diff[F_KB_VX] = !same(got[F_KB_VX], p->kb_vx);
            diff[F_KB_VY] = !same(got[F_KB_VY], p->kb_vy);
            diff[F_GROUND_VX] = !same(got[F_GROUND_VX], p->ground_vx);
        }
        if (p->has_hitlag) {
            diff[F_HITLAG] = !same(got[F_HITLAG], p->hitlag);
        }
        int any = 0;
        for (int i = 0; i < F_COUNT; i++) {
            any |= diff[i];
            r->field[i] |= diff[i];
        }
        if (any && rp.first_diff == INT32_MIN) {
            if (out.len == 0) {
                text_printf(&out, "replay: frame %d differs (game frame count %u):\n", rs.frame,
                            gm_GetFrameCount());
            }
            report_fighter(&out, port, follower, got, p, diff);
            report_scene(&out);
            MeleeReplayPreFrame in;
            memset(&in, 0, sizeof in);
            (void) melee_replay_get_pre_frame(rp.replay, idx, (uint8_t) port, (uint8_t) follower,
                                              &in);
            const int raw_x = in.has_raw_x ? in.raw_x : (int) lrintf(in.joystick_x * 80);
            const int raw_y = in.has_raw_y ? in.raw_y : (int) lrintf(in.joystick_y * 80);
            text_printf(&out,
                        "    inputs: buttons %08X stick %.4f,%.4f (raw %d,%d%s) cstick %.4f,%.4f "
                        "L %.4f R %.4f\n",
                        in.processed_buttons, in.joystick_x, in.joystick_y, raw_x, raw_y,
                        in.has_raw_y ? "" : ", y rebuilt", in.cstick_x, in.cstick_y, in.physical_l,
                        in.physical_r);
        }
        r->differs |= any;
    }
    r->text = out.s;
    r->text_len = out.len;
    for (int port = 0; port < 4; port++) {
        for (int follower = 0; follower < 2; follower++) {
            if (posts[port][follower].present && !seen[port][follower]) {
                r->missing++;
            }
        }
    }
    rs.frame++;
    /* Without rollback every frame is final as it ends. A re-run doesn't
     * count frames: the frames after it, final too, haven't run again yet */
    if (!tgg_resim()) {
        host_replay_commit(host_rollback_final_frame());
    }
}
