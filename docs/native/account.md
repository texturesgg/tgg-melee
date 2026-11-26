---
title: The player's account
label: Account
description: Request short-lived scoped service tickets without handling player credentials.
---

# The player's account

Some textures.gg services want to know who's playing: the netplay meeting point, for one. A
mod gets a **ticket** for the service with [`tgg/account.h`](../../mods/include/tgg/account.h): a
pass that works there for two minutes, so the mod can act as the player on that one service
without ever holding the player's sign-in.

```c
#include "tgg/account.h"

tgg_account_ticket("meet");

/* Each frame until it's done */
tgg_account_status st;
tgg_account_poll(&st);
switch (st.state) {
case TGG_ACCOUNT_SIGN_IN: /* show st.code, to confirm at st.url */ break;
case TGG_ACCOUNT_DONE:    /* connect with st.ticket, as st.name */ break;
case TGG_ACCOUNT_FAILED:  /* show st.message */ break;
default: break;
}
```

`tgg`, which ships beside the game, does the work (`tgg account ticket <service> --machine`).
When the player isn't signed in, it starts the same sign-in as `tgg login` and opens
textures.gg in their browser; the state is `TGG_ACCOUNT_SIGN_IN` until they confirm the code,
which your screen should show. The sign-in is the one the textures.gg app and `tgg` share.

Use a ticket to connect, then get a new one to connect again. `tgg_account_cancel` stops
getting one. Without `tgg` beside the game (a dev build), `tgg_account_ticket` returns -1;
`TGG_CLI` names another `tgg`.

Services: `meet`, the netplay meeting point.

Presentation code only.
