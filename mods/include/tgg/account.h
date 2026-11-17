/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The player's textures.gg account, for mods that use its services: a ticket,
 * a short-lived pass for one service (today `meet`, the netplay meeting
 * point), so a mod can act as the player there without ever holding their
 * sign-in. tgg, which ships beside the game, gets it, and signs the player in
 * first when they aren't (a code to confirm on textures.gg, which the mod
 * shows).
 *
 *     tgg_account_ticket("meet");
 *
 *     // Each frame until it's done
 *     tgg_account_status st;
 *     tgg_account_poll(&st);
 *     switch (st.state) {
 *     case TGG_ACCOUNT_SIGN_IN: show "Confirm st.code at st.url"; break;
 *     case TGG_ACCOUNT_DONE:    connect with st.ticket, as st.name; break;
 *     case TGG_ACCOUNT_FAILED:  show st.message; break;
 *     default: break;
 *     }
 *
 * A ticket works for two minutes: use it to connect, and get a new one to
 * connect again. Presentation code only.
 */
#ifndef TGG_ACCOUNT_H
#define TGG_ACCOUNT_H

#ifdef __cplusplus
extern "C" {
#endif

#if defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME)
typedef enum tgg_account_state {
    TGG_ACCOUNT_IDLE,    /* nothing asked */
    TGG_ACCOUNT_WORKING, /* tgg is getting it */
    TGG_ACCOUNT_SIGN_IN, /* the player isn't signed in: code and url to show */
    TGG_ACCOUNT_DONE,    /* ticket and name */
    TGG_ACCOUNT_FAILED,  /* message says why */
} tgg_account_state;

typedef struct tgg_account_status {
    tgg_account_state state;
    char code[32];     /* SIGN_IN: "ABCD-EFGH" */
    char url[256];     /* SIGN_IN: where to confirm it */
    char ticket[512];  /* DONE */
    char name[64];     /* DONE: the player's textures.gg name */
    char message[256]; /* FAILED */
} tgg_account_status;

/**
 * Start getting a ticket for `service` ("meet"). 0 when tgg started, -1 when
 * it can't run (it isn't beside the game) or a ticket is already on its way.
 * Signing in, if it's needed, opens textures.gg in the player's browser.
 */
int tgg_account_ticket(const char* service);

/** Where it is; call it each frame until DONE or FAILED. */
void tgg_account_poll(tgg_account_status* status);

/** Stop getting one; the state goes back to IDLE. */
void tgg_account_cancel(void);
#endif

#ifdef __cplusplus
}
#endif

#endif
