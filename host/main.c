/* SPDX-License-Identifier: GPL-3.0-or-later */
/* tgg-melee host: starts aurora, opens the disc and runs the game. */
#include <aurora/aurora.h>
#include <aurora/dvd.h>
#include <aurora/main.h>
#include <dolphin/gx/GXAurora.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host.h"
#include "platform.h"
#include "convert/tgg_convert.h"
#define TGG_RUNTIME 1
#include "tgg/account.h"
#include "tgg/internal/emit.h"
#include "tgg/restart.h"
#include "tgg_mods.h"

/* gmmain.c: the game's main(), renamed on the PC */
int melee_main(void);

/* Written by the build (mods/cmake/TggSdk.cmake) */
extern const char tgg_game_version[];
extern const char tgg_game_abi[];
extern const char tgg_game_api_version[];
extern const char tgg_game_target[];

/* tgg/mod.h: what netplay peers compare besides the mod set */
const char* tgg_game_build(void)
{
    static char build[160];
    if (build[0] == '\0') {
        snprintf(build, sizeof build, "tgg-melee %s %s", tgg_game_version, tgg_game_abi);
    }
    return build;
}

void host_quit(void)
{
    host_in_logic_frame = 0;
    tgg_scripts_stats();
    tgg_emit_quit();
    tgg_account_cancel();
    tgg_restart_cancel();
    host_companion_close();
    host_net_close_all();
}

/* $TGG_BACKEND: vulkan, d3d12, d3d11, metal, opengles or null picks the graphics
 * backend instead of aurora's preferred order (for testing; "null" draws nothing) */
static AuroraBackend backend_from_env(void)
{
    static const struct {
        const char* name;
        AuroraBackend backend;
    } names[] = {
        { "vulkan", BACKEND_VULKAN }, { "d3d12", BACKEND_D3D12 },
        { "d3d11", BACKEND_D3D11 },   { "metal", BACKEND_METAL },
        { "opengles", BACKEND_OPENGLES }, { "null", BACKEND_NULL },
    };
    const char* env = getenv("TGG_BACKEND");
    for (size_t i = 0; env != NULL && i < sizeof(names) / sizeof(*names); i++) {
        if (strcmp(env, names[i].name) == 0) {
            return names[i].backend;
        }
    }
    return BACKEND_AUTO;
}

/* $TGG_HEADLESS=1: no window, no display server and no GPU. The game still
 * draws every frame (its drawing writes state the simulation reads); Dawn's
 * null backend takes the draws and does nothing with them. */
bool host_headless(void)
{
    static int headless = -1;
    if (headless < 0) {
        const char* env = getenv("TGG_HEADLESS");
        headless = env != NULL && env[0] == '1';
    }
    return headless;
}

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

/* --check-costume: whether `file` in place of the disc's costume `name`
 * changes only looks, as the game decides when it loads one. Prints one line:
 * "looks only", "counts: <what differs>" or "not a costume"; exits 0, 2 and
 * 3 for them, and 1 when a file can't be read. */
static int check_costume(const char* name, const char* file)
{
    char disc_path[256];
    snprintf(disc_path, sizeof disc_path, "%s%s", name[0] == '/' ? "" : "/", name);
    size_t vanilla_size = 0;
    uint8_t* vanilla = host_disc_read(disc_path, &vanilla_size);
    if (vanilla == NULL) {
        fprintf(stderr, "tgg-melee: the disc has no %s\n", disc_path);
        return 1;
    }
    FILE* f = fopen(file, "rb");
    uint8_t* modded = NULL;
    long size = -1;
    if (f != NULL && fseek(f, 0, SEEK_END) == 0 && (size = ftell(f)) >= 0 &&
        fseek(f, 0, SEEK_SET) == 0)
    {
        modded = malloc(size != 0 ? (size_t) size : 1);
        if (modded != NULL && fread(modded, 1, (size_t) size, f) != (size_t) size) {
            free(modded);
            modded = NULL;
        }
    }
    if (f != NULL) {
        fclose(f);
    }
    if (modded == NULL) {
        fprintf(stderr, "tgg-melee: can't read %s\n", file);
        free(vanilla);
        return 1;
    }
    char why[160] = "layout";
    const int verdict =
        tgg_costume_check(vanilla, vanilla_size, modded, (size_t) size, why, sizeof why);
    free(vanilla);
    free(modded);
    if (verdict > 0) {
        printf("looks only\n");
        return 0;
    }
    if (verdict == 0) {
        printf("counts: costume changes %s's %s\n", disc_path + 1, why);
        return 2;
    }
    printf("not a costume\n");
    return 3;
}

/* Makes sure the pack of the disc's converted archives is there and made by
 * this converter, building it from the disc if not */
static bool vanilla_pack(const TggConvert* ctx, bool rebuild)
{
    const char* pack = host_pack_path(ctx);
    HostPackStatus status =
        rebuild ? HOST_PACK_STALE : host_archives_check(ctx, pack);
    if (status != HOST_PACK_OK) {
        switch (status) {
        case HOST_PACK_MISSING:
            printf("archives: no converted archives yet, making them from "
                   "the disc\n");
            break;
        case HOST_PACK_STALE:
            printf("archives: %s, making it again from the disc\n",
                   rebuild ? "rebuilding as asked"
                           : "the converted archives are from another "
                             "converter or other types");
            break;
        default:
            printf("archives: can't read %s, making it again from the disc\n",
                   pack);
            break;
        }
        if (!host_archives_build(ctx, pack)) {
            return false;
        }
    }
    host_packs_prune(ctx);
    return true;
}

int main(int argc, char* argv[])
{
    /* Progress and mod messages show as they happen, to a file too. Windows'
     * C runtime takes line buffering for full buffering (4 KB held until
     * exit), so there it's unbuffered */
#ifdef _WIN32
    setvbuf(stdout, NULL, _IONBF, 0);
#else
    setvbuf(stdout, NULL, _IOLBF, 0);
#endif
#if defined(__x86_64__)
    /* The game is built with FMA instructions (CMakeLists.txt) */
    __builtin_cpu_init();
    if (!__builtin_cpu_supports("fma")) {
        fprintf(stderr, "tgg-melee needs a CPU with FMA (Intel Haswell or AMD Piledriver and "
                        "newer, so about 2013 on). This one doesn't have it.\n");
        return 1;
    }
#endif
    host_install_crash_handler();
    host_restart_args(argc, argv);

    /* --build-pack: make the pack of converted archives and exit. A pack
     * that is current is made again. --ensure-pack: the same, but a pack that
     * is current is kept. --version: say which build this is.
     * --check-costume <disc file> <file>: say whether <file>, in place of the
     * disc's costume, changes only looks, and exit. */
    bool build_only = false;
    bool rebuild = false;
    bool start_fullscreen = false;
    const char* fs_env = getenv("TGG_FULLSCREEN");
    if (fs_env != NULL && fs_env[0] == '1') {
        start_fullscreen = true;
    }
    const char* check_name = NULL;
    const char* check_file = NULL;
    const char* iso = getenv("TGG_MELEE_ISO");
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--registry-check") == 0) {
            return host_registry_check();
        }
        if (strcmp(argv[i], "--version") == 0) {
            printf("tgg-melee %s (game layout %s, mod API %s, %s)\n", tgg_game_version,
                   tgg_game_abi, tgg_game_api_version, tgg_game_target);
            return 0;
        }
        if (strcmp(argv[i], "--build-pack") == 0) {
            build_only = rebuild = true;
        } else if (strcmp(argv[i], "--ensure-pack") == 0) {
            build_only = true;
        } else if (strcmp(argv[i], "--fullscreen") == 0) {
            start_fullscreen = true;
        } else if (strcmp(argv[i], "--check-costume") == 0 && i + 2 < argc) {
            check_name = argv[++i];
            check_file = argv[++i];
            build_only = true;
        } else if (argv[i][0] != '-') {
            iso = argv[i];
        }
    }
    if (iso == NULL) {
        fprintf(stderr,
                "usage: tgg-melee [--fullscreen] [--build-pack | --ensure-pack] <Melee NTSC 1.02 disc image>\n"
                "       tgg-melee --check-costume <disc file> <file> <disc image>\n"
                "       tgg-melee --version\n");
        return 1;
    }

    char err[512];
    TggConvert* convert = tgg_convert_open(host_types_path(),
                                           host_symbols_path(), err,
                                           sizeof(err));
    if (convert == NULL) {
        fprintf(stderr,
                "tgg-melee: can't read types.bin or dat_symbols.txt (%s). They go "
                "in the same folder as tgg-melee.\n",
                err);
        return 1;
    }

    host_prefs_load();

    const AuroraConfig config = {
        .appName = "tgg-melee",
        .logCallback = log_message,
        .allowCpuAdapter = getenv("TGG_CPU_GPU") != NULL,
        .desiredBackend = host_headless() ? BACKEND_NULL : backend_from_env(),
        .surface = { .type = host_headless() ? AURORA_SURFACE_HEADLESS
                                             : AURORA_SURFACE_SDL_MANAGED },
        .startFullscreen = !host_headless() && (start_fullscreen || host_prefs_fullscreen()),
        /* Headless, the GX commands are processed on this thread when the
         * FIFO is drained, not on a worker of their own: the Null backend
         * draws nothing, so a second thread per game only costs CPU (9%
         * faster at 16 replay checks at once) */
        .gxProcessingMode = host_headless() ? GX_PROCESSING_DRAIN : GX_PROCESSING_THREAD,
        .mem1Size = MEM1_DEFAULT_SIZE,
        .mem2Size = ARAM_DEFAULT_SIZE,
#if defined(__APPLE__) || defined(_WIN32)
        /* SDL asks macOS for the user's Application Support folder and
         * Windows for the roaming AppData folder, which ignore $XDG_DATA_HOME
         * and %LOCALAPPDATA%; the saves and the GPU cache go in the port's own
         * data directory, as they do on Linux */
        .userPath = host_data_dir(),
        .cachePath = host_data_dir(),
#endif
    };
    if (!build_only) {
#if defined(__APPLE__) || defined(_WIN32)
        host_mkdirs(host_data_dir());
#endif
        aurora_initialize(argc, argv, &config);
#ifdef TGG_GFX_OWN
        tgg_gfx_init(aurora_get_window(), host_headless(), getenv("TGG_CPU_GPU") != NULL);
#else
        /* Keep Melee at its native 4:3 aspect ratio (pillarboxed in wide or
         * fullscreen windows) rather than stretching the 640x480 EFB. */
        AuroraSetViewportPolicy(AURORA_VIEWPORT_FIT);
#endif
    }
    host_install_exit_handler();

    if (!aurora_dvd_open(iso)) {
        fprintf(stderr, "tgg-melee: can't open the disc image %s\n", iso);
        return 1;
    }
    host_disc_clean(iso);
    if (check_name != NULL) {
        return check_costume(check_name, check_file);
    }
    if (!vanilla_pack(convert, rebuild)) {
        return 1;
    }
    if (build_only) {
        return 0;
    }
    if (host_archives_map(convert, host_pack_path(convert)) != HOST_PACK_OK) {
        fprintf(stderr, "tgg-melee: can't read the converted archives at %s\n",
                host_pack_path(convert));
        return 1;
    }
    host_script_api_init();
    host_mods_load(convert);
    host_companion_init();

    if (!host_dol_load()) {
        fprintf(stderr, "tgg-melee: can't read the game's fonts from the disc\n");
        return 1;
    }

    host_boot_match_env();
    host_replay_open();
    host_input_script_open();
    host_clock_init();
    host_os_init();
    host_vi_begin();
    return melee_main();
}
