/* transport.h - the dock's time, seek, transport and volume rows. */
#ifndef UI_TRANSPORT_H
#define UI_TRANSPORT_H

#include "ui_common.h"

#include "../playback.h"

/* Time, seek, transport and volume, gathered inside the dock panel. Returns 1
 * when the seek bar was released, with the target (seconds) in `*seek_out`;
 * every other action is applied here through the same calls as before. */
int ui_transport_panel(struct nk_context *ctx, float scale,
    const struct MpTheme *th, const PlaybackStatus *st, Playlist *pl,
    int modal_active, const char *name, const char *curbuf,
    const char *totbuf, float progress, const char *volbuf,
    int *seek_dragging, float *seek_preview, struct UiButtons *ub,
    double *seek_out);
#endif
