/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Smoke test for the bundled melee-replay C99 ABI (melee_replay_* and
 * melee_slp_writer_* exported by libtgg_gfx.a).
 */
#include <melee_replay.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <process.h>
#define getpid _getpid
#else
#include <unistd.h>
#endif

static int fail(const char* msg, int line)
{
    fprintf(stderr, "replay_abi:%d: FAIL: %s\n", line, msg);
    return 1;
}

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            return fail(#cond, __LINE__);                                                          \
        }                                                                                          \
    } while (0)

int main(void)
{
    const char* tmpdir = getenv("TMPDIR");
    if (tmpdir == NULL || tmpdir[0] == '\0') {
        tmpdir = getenv("TEMP");
    }
    if (tmpdir == NULL || tmpdir[0] == '\0') {
        tmpdir = "/tmp";
    }
    char path[512];
    snprintf(path, sizeof path, "%s/tgg_replay_abi_%d.slp", tmpdir, (int) getpid());

    /* Build a minimal 0x138 console GameInfo block: stage 2 (FoD), 2 active human players. */
    uint8_t game_info[MELEE_REPLAY_GAME_INFO_SIZE];
    memset(game_info, 0, sizeof game_info);
    game_info[0x0E] = 0x00;
    game_info[0x0F] = 0x02; /* Fountain of Dreams */
    for (int i = 0; i < 6; i++) {
        uint8_t* p = game_info + 0x60 + 0x24 * i;
        p[0x01] = 3; /* empty */
    }
    /* Port 0: Fox (2), human (0), 4 stocks, costume 1 */
    game_info[0x60 + 0x00] = 2;
    game_info[0x60 + 0x01] = 0;
    game_info[0x60 + 0x02] = 4;
    game_info[0x60 + 0x03] = 1;
    /* Port 1: Falco (20), human (0), 4 stocks, costume 2 */
    game_info[0x60 + 0x24 + 0x00] = 20;
    game_info[0x60 + 0x24 + 0x01] = 0;
    game_info[0x60 + 0x24 + 0x02] = 4;
    game_info[0x60 + 0x24 + 0x03] = 2;

    MeleeSlpWriter* w = melee_slp_writer_create(path);
    CHECK(w != NULL);
    CHECK(melee_slp_writer_write_game_start(w, game_info, 0x12345678u, 0, 1, 2, 8) ==
          MELEE_REPLAY_OK);

    /* Frame -123: FrameStart, PreFrame, PostFrame, FoD platform heights, Stadium state */
    CHECK(melee_slp_writer_write_frame_start(w, MELEE_REPLAY_FIRST_FRAME, 0xCAFEBABEu, 1) ==
          MELEE_REPLAY_OK);

    MeleeReplayPreFrame pre;
    memset(&pre, 0, sizeof pre);
    pre.present = 1;
    pre.has_raw_x = 1;
    pre.has_raw_y = 1;
    pre.has_raw_c = 1;
    pre.has_percent = 1;
    pre.raw_x = 80;
    pre.raw_y = -40;
    pre.raw_cx = 0;
    pre.raw_cy = 80;
    pre.action_state = 14;
    pre.physical_buttons = 0x0100;
    pre.processed_buttons = 0x00000100u;
    pre.random_seed = 0xCAFEBABEu;
    pre.x = -40.5f;
    pre.y = 10.25f;
    pre.facing = 1.0f;
    pre.joystick_x = 1.0f;
    pre.joystick_y = -0.5f;
    pre.cstick_x = 0.0f;
    pre.cstick_y = 1.0f;
    pre.physical_l = 0.25f;
    pre.physical_r = 0.75f;
    pre.percent = 12.5f;
    CHECK(melee_slp_writer_write_pre_frame(w, MELEE_REPLAY_FIRST_FRAME, 0, 0, &pre) ==
          MELEE_REPLAY_OK);

    MeleeReplayPostFrame post;
    memset(&post, 0, sizeof post);
    post.present = 1;
    post.has_anim = 1;
    post.has_flags = 1;
    post.has_speeds = 1;
    post.has_hitlag = 1;
    post.internal_character_id = 1;
    post.stocks = 4;
    post.airborne = 1;
    post.jumps = 1;
    post.action_state = 15;
    post.x = -39.25f;
    post.y = 11.5f;
    post.facing = 1.0f;
    post.percent = 12.5f;
    post.shield_size = 60.0f;
    post.action_state_frame = 3.0f;
    post.air_vx = 1.25f;
    post.vy = 2.5f;
    post.kb_vx = 0.0f;
    post.kb_vy = 0.0f;
    post.ground_vx = 0.0f;
    post.hitlag = 4.0f;
    CHECK(melee_slp_writer_write_post_frame(w, MELEE_REPLAY_FIRST_FRAME, 0, 0, &post) ==
          MELEE_REPLAY_OK);
    CHECK(melee_slp_writer_write_fod(w, MELEE_REPLAY_FIRST_FRAME, 0, 20.5f) == MELEE_REPLAY_OK);
    CHECK(melee_slp_writer_write_fod(w, MELEE_REPLAY_FIRST_FRAME, 1, 27.25f) == MELEE_REPLAY_OK);
    CHECK(melee_slp_writer_write_stadium(w, MELEE_REPLAY_FIRST_FRAME, 2, 6) == MELEE_REPLAY_OK);

    const int8_t placements[4] = { 0, 1, -1, -1 };
    CHECK(melee_slp_writer_write_game_end(w, 2, -1, placements) == MELEE_REPLAY_OK);
    CHECK(melee_slp_writer_finish(w, "tgg-melee", "2026-12-03T00:00:00Z") == MELEE_REPLAY_OK);

    /* Parse the written .slp back through the C99 reader API. */
    MeleeReplay* r = melee_replay_parse_file(path);
    remove(path);
    CHECK(r != NULL);

    MeleeReplayHeader hdr;
    CHECK(melee_replay_get_header(r, &hdr) == MELEE_REPLAY_OK);
    CHECK(hdr.format == MELEE_REPLAY_FORMAT_SLP);
    CHECK(hdr.start_seed == 0x12345678u);
    CHECK(hdr.stage_id == 2);
    CHECK(hdr.is_frozen_ps == 1);
    CHECK(hdr.major_scene == 8);
    CHECK(hdr.is_online == 1);
    CHECK(hdr.active_players == 2);
    CHECK(hdr.has_game_end == 1);
    CHECK(hdr.end_method == 2);
    CHECK(hdr.frame_count == 1);
    CHECK(hdr.first_frame == MELEE_REPLAY_FIRST_FRAME);
    CHECK(hdr.last_frame == MELEE_REPLAY_FIRST_FRAME);
    CHECK(melee_replay_frame_count(r) == 1);

    uint8_t roundtrip_info[MELEE_REPLAY_GAME_INFO_SIZE];
    CHECK(melee_replay_get_raw_game_info(r, roundtrip_info) == MELEE_REPLAY_OK);
    CHECK(memcmp(roundtrip_info, game_info, sizeof game_info) == 0);

    MeleeReplayPlayerInfo p0;
    CHECK(melee_replay_get_player_info(r, 0, &p0) == MELEE_REPLAY_OK);
    CHECK(p0.is_active == 1);
    CHECK(p0.character_id == 2);
    CHECK(p0.stocks == 4);
    CHECK(p0.costume == 1);

    MeleeReplayStageFrame sf;
    CHECK(melee_replay_get_stage_frame(r, 0, &sf) == MELEE_REPLAY_OK);
    CHECK(sf.frame == MELEE_REPLAY_FIRST_FRAME);
    CHECK(sf.has_seed == 1);
    CHECK(sf.random_seed == 0xCAFEBABEu);
    CHECK(sf.has_fod_right == 1 && sf.fod_right == 20.5f);
    CHECK(sf.has_fod_left == 1 && sf.fod_left == 27.25f);
    CHECK(sf.has_stadium == 1 && sf.stadium_event == 2 && sf.stadium_type == 6);

    MeleeReplayPreFrame got_pre;
    CHECK(melee_replay_get_pre_frame(r, 0, 0, 0, &got_pre) == MELEE_REPLAY_OK);
    CHECK(got_pre.present == 1);
    CHECK(got_pre.has_raw_x == 1 && got_pre.raw_x == 80);
    CHECK(got_pre.has_raw_y == 1 && got_pre.raw_y == -40);
    CHECK(got_pre.has_raw_c == 1 && got_pre.raw_cx == 0 && got_pre.raw_cy == 80);
    CHECK(got_pre.processed_buttons == 0x00000100u);
    CHECK(got_pre.joystick_x == 1.0f && got_pre.joystick_y == -0.5f);

    MeleeReplayPostFrame got_post;
    CHECK(melee_replay_get_post_frame(r, 0, 0, 0, &got_post) == MELEE_REPLAY_OK);
    CHECK(got_post.present == 1);
    CHECK(got_post.action_state == 15);
    CHECK(got_post.x == -39.25f && got_post.y == 11.5f);
    CHECK(got_post.has_flags == 1 && got_post.airborne == 1 && got_post.jumps == 1);
    CHECK(got_post.has_speeds == 1 && got_post.air_vx == 1.25f && got_post.vy == 2.5f);
    CHECK(got_post.has_hitlag == 1 && got_post.hitlag == 4.0f);

    CHECK(melee_replay_gecko_len(r) == 0);
    CHECK(melee_replay_gecko_has_write(r, 0x80164B14u) == 0);

    melee_replay_free(r);

    static const uint8_t slp_magic[] = "{U\x03raw";
    CHECK(melee_replay_detect_format(slp_magic, sizeof slp_magic - 1) == MELEE_REPLAY_FORMAT_SLP);
    static const uint8_t garbage[] = "not-a-replay";
    CHECK(melee_replay_detect_format(garbage, sizeof garbage - 1) == MELEE_REPLAY_FORMAT_UNKNOWN);

    printf("replay_abi: OK\n");
    return 0;
}
