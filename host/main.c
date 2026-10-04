/* SPDX-License-Identifier: GPL-3.0-or-later */
/* tgg-melee host: starts aurora, opens the disc and runs the game. */
#include <aurora/aurora.h>
#include <aurora/dvd.h>
#include <aurora/main.h>

#include <stdio.h>
#include <stdlib.h>

#include "host.h"

/* gmmain.c: the game's main(), renamed on the PC */
int melee_main(void);

static void log_message(AuroraLogLevel level, const char* module,
                        const char* message, unsigned int len)
{
    (void) len;
    static const char* const names[] = { "debug", "info", "warning", "error",
                                         "fatal" };
    fprintf(level >= LOG_ERROR ? stderr : stdout, "[%s %s] %s\n",
            names[level], module, message);
    if (level == LOG_FATAL) {
        abort();
    }
}

/* The pack of converted archives: $TGG_NATIVE_PACK, else the user's data
 * directory */
static const char* pack_path(void)
{
    static char path[4096];
    const char* env = getenv("TGG_NATIVE_PACK");
    if (env != NULL) {
        return env;
    }
    const char* data = getenv("XDG_DATA_HOME");
    if (data != NULL) {
        snprintf(path, sizeof(path), "%s/tgg-melee/native.pack", data);
    } else {
        snprintf(path, sizeof(path), "%s/.local/share/tgg-melee/native.pack",
                 getenv("HOME"));
    }
    return path;
}

int main(int argc, char* argv[])
{
    const char* iso = argc > 1 ? argv[1] : getenv("TGG_MELEE_ISO");
    if (iso == NULL) {
        fprintf(stderr, "usage: tgg-melee <Melee NTSC 1.02 disc image>\n");
        return 1;
    }

    const AuroraConfig config = {
        .appName = "tgg-melee",
        .logCallback = log_message,
        .allowCpuAdapter = getenv("TGG_CPU_GPU") != NULL,
        .mem1Size = MEM1_DEFAULT_SIZE,
        .mem2Size = ARAM_DEFAULT_SIZE,
    };
    aurora_initialize(argc, argv, &config);

    if (!aurora_dvd_open(iso)) {
        fprintf(stderr, "tgg-melee: can't open the disc image %s\n", iso);
        return 1;
    }
    const char* pack = pack_path();
    if (!host_archives_open(pack)) {
        fprintf(stderr,
                "tgg-melee: can't read the converted archives at %s\n"
                "(melee-dat convert --pack writes them)\n",
                pack);
        return 1;
    }

    if (!host_dol_load()) {
        fprintf(stderr, "tgg-melee: can't read the game's fonts from the disc\n");
        return 1;
    }

    host_input_script_open();
    host_os_init();
    host_vi_begin();
    return melee_main();
}
