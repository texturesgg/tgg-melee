/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Scripted input, for running the game without a controller (tests, and
 * off-screen checks). $TGG_INPUT_SCRIPT names a file of lines
 *
 *     <frame> [P2|P3|P4] [buttons and sticks...]
 *
 * Each line sets a port's state (port 1 unless P2-P4 is given) from that
 * frame (the retrace count) until the next line for that port. Lines may be in
 * any order: they are sorted by frame (lines for one frame keep their order). Buttons
 * are A B X Y Z L R START UP DOWN LEFT RIGHT, sticks
 * are SX=<n> SY=<n> CX=<n> CY=<n> (-128..127). A line with no buttons
 * releases everything. A line that is only MARK=<label> changes no input and
 * prints "[script] frame <n> mark <label> at <mode>.<scene>.<menu>" to stderr
 * (the game mode, its scene index, and on the main menu the panel shown), which
 * a wrapper can watch for to take a screenshot on a known frame or to check the
 * script reached the screen it meant to. Lines starting with # are
 * comments.
 *
 * With TGG_SYNC_DISC=1, disc reads finish at the next frame boundary, so
 * the frames a script names line up with the game however busy the machine
 * is, and the OS clock follows the retrace count (sdk/clock.cpp), so the game
 * runs the same ticks per retrace as on an idle one.
 */
#include <dolphin/pad.h>
#include <melee/gm/gm_1A3F.h>
#include <melee/gm/types.h>
#include <melee/mn/mnmain.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "platform.h"

#define MAX_STEPS 4096

static struct {
    unsigned frame;
    int port;
    PADStatus status;
    char* mark; /* MARK=<label>: print the label at this frame */
    int input;  /* the line sets a port's state */
} steps[MAX_STEPS];
static int step_count;
static int next_step;

static void parse_token(const char* token, PADStatus* status)
{
    static const struct {
        const char* name;
        u16 bit;
    } buttons[] = {
        { "A", PAD_BUTTON_A },        { "B", PAD_BUTTON_B },
        { "X", PAD_BUTTON_X },        { "Y", PAD_BUTTON_Y },
        { "Z", PAD_TRIGGER_Z },       { "L", PAD_TRIGGER_L },
        { "R", PAD_TRIGGER_R },       { "START", PAD_BUTTON_START },
        { "UP", PAD_BUTTON_UP },      { "DOWN", PAD_BUTTON_DOWN },
        { "LEFT", PAD_BUTTON_LEFT },  { "RIGHT", PAD_BUTTON_RIGHT },
    };
    for (size_t i = 0; i < sizeof(buttons) / sizeof(buttons[0]); i++) {
        if (strcmp(token, buttons[i].name) == 0) {
            status->button |= buttons[i].bit;
            return;
        }
    }
    int value;
    if (sscanf(token, "SX=%d", &value) == 1) {
        status->stickX = (s8) value;
    } else if (sscanf(token, "SY=%d", &value) == 1) {
        status->stickY = (s8) value;
    } else if (sscanf(token, "CX=%d", &value) == 1) {
        status->substickX = (s8) value;
    } else if (sscanf(token, "CY=%d", &value) == 1) {
        status->substickY = (s8) value;
    } else {
        fprintf(stderr, "input script: unknown input \"%s\"\n", token);
    }
}

/* Lines run in frame order whichever port they are for; lines for one frame keep
 * the order they have in the file. An insertion sort is stable. */
static void sort_steps(void)
{
    for (int i = 1; i < step_count; i++) {
        const typeof(steps[0]) step = steps[i];
        int k = i;
        while (k > 0 && steps[k - 1].frame > step.frame) {
            steps[k] = steps[k - 1];
            k--;
        }
        steps[k] = step;
    }
}

void host_input_script_open(void)
{
    const char* path = getenv("TGG_INPUT_SCRIPT");
    FILE* file = path != NULL ? fopen(path, "r") : NULL;
    if (file == NULL) {
        return;
    }
    char line[512];
    while (step_count < MAX_STEPS && fgets(line, sizeof(line), file) != NULL) {
        char* token = strtok(line, " \t\r\n");
        if (token == NULL || token[0] == '#') {
            continue;
        }
        steps[step_count].frame = (unsigned) strtoul(token, NULL, 10);
        steps[step_count].port = 0;
        memset(&steps[step_count].status, 0, sizeof(PADStatus));
        steps[step_count].mark = NULL;
        steps[step_count].input = 1;
        int has_other = 0;
        while ((token = strtok(NULL, " \t\r\n")) != NULL) {
            if (token[0] == 'P' && token[1] >= '1' && token[1] <= '4' &&
                token[2] == '\0')
            {
                steps[step_count].port = token[1] - '1';
            } else if (strncmp(token, "MARK=", 5) == 0) {
                steps[step_count].mark = strdup(token + 5);
            } else {
                has_other = 1;
                parse_token(token, &steps[step_count].status);
            }
        }
        if (steps[step_count].mark != NULL && !has_other &&
            steps[step_count].port == 0)
        {
            steps[step_count].input = 0;
        }
        step_count++;
    }
    fclose(file);
    sort_steps();
}

void host_input_script_frame(unsigned frame)
{
    while (next_step < step_count && steps[next_step].frame <= frame) {
        if (steps[next_step].input) {
            PADSetVirtualStatus(steps[next_step].port,
                                &steps[next_step].status);
        }
        if (steps[next_step].mark != NULL) {
            /* where the game is: the scene, and on the main menu the panel */
            const unsigned mode = gm_GetCurrentGameMode();
            fprintf(stderr, "[script] frame %u mark %s at %u.%u.%u\n", frame,
                    steps[next_step].mark, mode, gm_GetCurrentSceneIndex(),
                    mode == GM_MENU ? (unsigned) mn_804A04F0.cur_menu : 0);
        }
        next_step++;
    }
}

/*
 * Off-screen run controls, all read once from the environment:
 *
 *   TGG_EXIT_FRAME=<n>        exit cleanly when the retrace count reaches n
 *   TGG_SHOT_FRAMES=<a,b,..>  run $TGG_SHOT_CMD (substituting %u or {frame}
 *                             with the frame number) at each listed frame,
 *                             after giving the frame time to reach the screen
 *   TGG_FRAME_TRACE=1         log the retrace count every 300 frames
 *   TGG_FRAME_STATS=<a>-<b>   report the game thread's time per frame over
 *                             frames a to b (sdk/vi.c)
 */
static void format_shot_cmd(char* out, size_t cap, const char* tmpl, unsigned frame)
{
    char num[32];
    const int num_len = snprintf(num, sizeof num, "%u", frame);
    size_t pos = 0;
    for (const char* p = tmpl; *p != '\0' && pos + 1 < cap;) {
        if (p[0] == '%' && p[1] == 'u') {
            for (int i = 0; i < num_len && pos + 1 < cap; i++) {
                out[pos++] = num[i];
            }
            p += 2;
        } else if (strncmp(p, "{frame}", 7) == 0) {
            for (int i = 0; i < num_len && pos + 1 < cap; i++) {
                out[pos++] = num[i];
            }
            p += 7;
        } else if (p[0] == '%' && p[1] == '%') {
            out[pos++] = '%';
            p += 2;
        } else {
            out[pos++] = *p++;
        }
    }
    if (cap > 0) {
        out[pos] = '\0';
    }
}

void host_run_controls_frame(unsigned frame)
{
    static int initialized;
    static unsigned exit_frame;
    static unsigned shots[64];
    static int shot_count;
    static int next_shot;
    static const char* shot_cmd;
    static int trace;

    if (!initialized) {
        initialized = 1;
        const char* value = getenv("TGG_EXIT_FRAME");
        exit_frame = value != NULL ? (unsigned) strtoul(value, NULL, 10) : 0;
        shot_cmd = getenv("TGG_SHOT_CMD");
        value = getenv("TGG_SHOT_FRAMES");
        while (value != NULL && *value != '\0' && shot_count < 64) {
            char* end;
            const unsigned long parsed = strtoul(value, &end, 10);
            if (end == value) {
                if (*value == ',') {
                    value++;
                    continue;
                }
                break;
            }
            shots[shot_count++] = (unsigned) parsed;
            if (*end == ',') {
                value = end + 1;
            } else {
                break;
            }
        }
        trace = getenv("TGG_FRAME_TRACE") != NULL;
    }
    if (trace && frame % 300 == 0) {
        fprintf(stderr, "frame %u\n", frame);
    }
    if (next_shot < shot_count && frame >= shots[next_shot] &&
        shot_cmd != NULL)
    {
        char command[1024];
        format_shot_cmd(command, sizeof(command), shot_cmd, shots[next_shot]);
        host_sleep_ms(400);
        if (system(command) != 0) {
            fprintf(stderr, "screenshot command failed\n");
        }
        next_shot++;
    }
    if (exit_frame != 0 && frame >= exit_frame) {
        host_frame_stats_report();
        host_synctest_report();
        host_rollback_report();
        fprintf(stderr, "exit at frame %u\n", frame);
        fflush(stderr);
        host_quit();
        fflush(stderr);
        _Exit(0);
    }
}
