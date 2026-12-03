/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Host online lobby and session coordination (online.c, session.c). */
#ifndef TGG_HOST_ONLINE_H
#define TGG_HOST_ONLINE_H

#include <stdint.h>

struct StartMeleeData;
struct tgg_screen;

/* session.c */
void host_session_screen_frame(const struct tgg_screen* screen);
void host_session_screen_entered(void);
int host_session_post(const void* data, int len);
int host_session_offer_match(const struct StartMeleeData* data);
void host_session_stop_mode(const char* name, const char* why);
int host_session_stopping(void);
const char* host_session_note(void);
void host_session_hashes_posted(int from, const uint8_t* data, int len);

/* online.c */
int host_online_menu(void);
void host_online_go_vs(void);
void host_online_open(const char* id);
int host_online_following(void);
int host_online_to_vs(void);
void host_online_pads(void);
void host_online_post_choice(const struct StartMeleeData* start);
int host_online_choice(struct StartMeleeData* out);
void host_online_frame(void);

#endif
