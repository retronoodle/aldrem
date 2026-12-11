/* playlist_panel.h - the Playlist band: heading, toolbar and scrolling rows. */
#ifndef UI_PLAYLIST_PANEL_H
#define UI_PLAYLIST_PANEL_H

#include "ui_common.h"

int ui_playlist_panel(Playlist *pl, struct nk_context *ctx, float scale,
    int disabled, int find_ok, int radio_ok, const struct MpTheme *th,
    int has_track);
#endif
