/* transport.c - the dock's time, seek, transport and volume rows. See
 * transport.h. */
#include "transport.h"

#include <math.h>
#include "../playback.h"
#include "../playlist.h"

/* Time, seek, transport and volume, gathered inside the dock panel. Returns 1
 * when the seek bar was released, with the target (seconds) in `*seek_out`;
 * every other action is applied here through the same calls as before. */
int
ui_transport_panel(struct nk_context *ctx, float scale, const struct MpTheme *th,
    const PlaybackStatus *st, Playlist *pl, int modal_active,
    const char *name, const char *curbuf, const char *totbuf, float progress,
    const char *volbuf,
    int *seek_dragging, float *seek_preview, struct UiButtons *ub,
    double *seek_out)
{
    int released = 0;
    float volume = (float)st->volume_percent / 100.0f;
    int slider_live;

    /* The time row shows --:-- when nothing is loaded. The seek bar stays on
     * screen, disabled, so the dock keeps its shape. */
    nk_layout_row_dynamic(ctx, mp_s(52.0f, scale), 1);
    mp_time_label(ctx, th, name, curbuf, totbuf);

    nk_layout_row_dynamic(ctx, mp_s(35.0f, scale), 1);
    if (!st->has_track) {
        mp_label_muted(ctx, th, "no track loaded", NK_TEXT_CENTERED);
    } else if (mp_seek_bar(ctx, scale, th, progress,
                           !modal_active && !st->is_live,
                           seek_dragging, seek_preview, st->duration,
                           ub->opt.dt, &ub->seek)) {
        *seek_out = (double)*seek_preview * st->duration;
        released = 1;
    }

    /* Prev | [hero Play/Pause] | Stop | Next. Prev/Next work from list entries
     * alone, so they stay live with no loaded track; the hero and Stop need
     * one. The hero is one toggle: its glyph follows the state read at the
     * top of the frame, never a second query. */
    nk_layout_row_dynamic(ctx, mp_s(40.0f, scale), 4);
    if (mp_button(ctx, scale, th, NULL, MP_BTN_NEUTRAL, MP_ICON_PREV,
                  UI_TAB_PREV, playlist_count(pl) > 0 && !modal_active,
                  &ub->prev, &ub->opt))
        playlist_prev(pl);
    if (mp_button(ctx, scale, th, NULL, MP_BTN_HERO,
                  st->state == MP_PLAYING ? MP_ICON_PAUSE : MP_ICON_PLAY,
                  UI_TAB_PLAY, st->has_track && !modal_active, &ub->play,
                  &ub->opt))
        playback_toggle();
    if (mp_button(ctx, scale, th, NULL, MP_BTN_NEUTRAL, MP_ICON_STOP,
                  UI_TAB_STOP, st->has_track && !modal_active, &ub->stop,
                  &ub->opt))
        playback_stop();
    if (mp_button(ctx, scale, th, NULL, MP_BTN_NEUTRAL, MP_ICON_NEXT,
                  UI_TAB_NEXT, playlist_count(pl) > 0 && !modal_active,
                  &ub->next, &ub->opt))
        playlist_next(pl);

    /* Volume slider (speaker glyph leads it) with the percentage dimmed on the
     * right; live with or without a track, disabled while a dialog is up or no
     * audio device opened. The slider takes `enabled` rather than the window
     * disable flag: nk_widget_disable_begin would set that flag for the whole
     * dock, which would take the seek bar and the transport with it. */
    nk_layout_row_template_begin(ctx, mp_s(30.0f, scale));
    nk_layout_row_template_push_dynamic(ctx);
    nk_layout_row_template_push_static(ctx, mp_s(48.0f, scale));
    nk_layout_row_template_end(ctx);
    slider_live = !modal_active && playback_available();
    if (mp_volume_slider(ctx, scale, th, &volume, slider_live, ub->opt.dt,
                         &ub->vol))
        playback_set_volume((int)lroundf(volume * 100.0f));
    nk_label_colored(ctx, volbuf, NK_TEXT_RIGHT, th->text_secondary);

    return released;
}
