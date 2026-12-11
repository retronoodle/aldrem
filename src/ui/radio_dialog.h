/* radio_dialog.h - the Radio dialog: station search and favorites, one list. */
#ifndef UI_RADIO_DIALOG_H
#define UI_RADIO_DIALOG_H

#include <SDL.h>

#include "ui_common.h"

#include "../radio.h"
#include "../radio_search.h"

/* The Radio list shows either the search results (mode 0) or the saved
 * favorites (mode 1). */
#define RADIO_MODE_SEARCH 0
#define RADIO_MODE_FAVS   1

void ui_radio_reset_rows(unsigned char *checked, int *selected,
    int *last_click);

int ui_radio_modal(struct nk_context *ctx, float scale, float screen_w,
    float screen_h, RadioSearch *rs, Playlist *pl, char *query, size_t querylen,
    unsigned char *checked, int *selected, int *searched, int *focus,
    char *msg, size_t msglen, int *last_click, Uint32 *last_click_ms,
    int *mode, const struct MpTheme *th);
#endif
