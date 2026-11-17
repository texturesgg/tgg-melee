/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Restarting into a mod profile: the exact mods (and game version) a replay was
 * played with, fetched and started for one session, then back to the player's
 * own mods. A mod that plays replays asks; tgg, which ships beside the game,
 * does the fetching and the trust checks.
 *
 *     // The player picked a replay
 *     tgg_restart_with("me.browser", path, "browser");
 *
 *     // Each frame while it works
 *     tgg_restart_status st;
 *     tgg_restart_poll(&st);
 *     switch (st.state) {
 *     case TGG_RESTART_WORKING:     draw st.label and st.bytes of st.total; break;
 *     case TGG_RESTART_NEEDS_TRUST: ask about st.trust, then tgg_restart_trust(yes, 1); break;
 *     case TGG_RESTART_NOT_NEEDED:  this game plays it as it is: play it here; break;
 *     case TGG_RESTART_FAILED:      show st.message; break;
 *     default: break;
 *     }
 *
 *     // At start: back from a profile game
 *     const char* then = tgg_restarted("me.browser");  // "browser"
 *
 * When a restart is needed the game relaunches itself with the profile's mods
 * (a replay starts playing at once) and doesn't return to the asking mod. When
 * that game is done, tgg_restart_back relaunches the player's own game, where
 * tgg_restarted gives the asking mod its `then`.
 *
 * All of it is presentation code: call it from screens and events, never from
 * simulation.
 */
#ifndef TGG_RESTART_H
#define TGG_RESTART_H

#ifdef __cplusplus
extern "C" {
#endif

#if defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME)
typedef enum tgg_restart_state {
    TGG_RESTART_IDLE,        /* nothing asked */
    TGG_RESTART_WORKING,     /* tgg is checking and fetching: step, steps, label, bytes, total */
    TGG_RESTART_NEEDS_TRUST, /* native mods whose publishers need the player's yes: trust */
    TGG_RESTART_NOT_NEEDED,  /* the running game already plays it as it was played */
    TGG_RESTART_FAILED,      /* message says why */
} tgg_restart_state;

typedef struct tgg_restart_status {
    tgg_restart_state state;
    int step, steps;     /* of WORKING, from 0 */
    double bytes, total; /* of the current step; total 0 when unknown */
    char label[128];     /* "Downloading Legal stages" */
    char trust[256];     /* NEEDS_TRUST: who published the native code, ", " between */
    char message[256];   /* FAILED */
} tgg_restart_status;

/**
 * Start getting the game `source` needs: a replay (.slp) or a profile file
 * (.json). `mod` is the asking mod's id, and `then` what tgg_restarted gives
 * it back in the player's own game afterwards (at most 255 bytes). 0 when tgg
 * started, -1 when it can't run (it isn't beside the game) or another restart
 * is in progress.
 */
int tgg_restart_with(const char* mod, const char* source, const char* then);

/** Where the restart is; call it each frame while one is in progress. */
void tgg_restart_poll(tgg_restart_status* status);

/**
 * Answer NEEDS_TRUST: yes fetches those publishers' mods (and with `remember`,
 * doesn't ask about them again), no ends the restart. 0 when tgg went on.
 */
int tgg_restart_trust(int yes, int remember);

/** Stop a restart in progress; the state goes back to IDLE. */
void tgg_restart_cancel(void);

/**
 * The `then` the mod `mod` asked for, when this game is the player's own one
 * started again after a profile game; else NULL.
 */
const char* tgg_restarted(const char* mod);

/**
 * In a game restart_with started, relaunch the player's own game (and doesn't
 * return). -1 in any other game.
 */
int tgg_restart_back(void);
#endif

#ifdef __cplusplus
}
#endif

#endif
