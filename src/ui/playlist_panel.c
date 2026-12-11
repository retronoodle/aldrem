/* playlist_panel.c - the Playlist band: heading, toolbar and scrolling rows.
 * See playlist_panel.h. */
#include "playlist_panel.h"

#include <stdio.h>
#include "../playlist.h"

/* Extensions shown as chips in the empty playlist. */
static const char *const ui_ext_chips[] = {
    ".wav", ".mp3", ".flac", ".ogg", ".aiff", ".aif", ".aifc"
};

/* The whole playlist band: heading, toolbar, scrolling rows. Returns toolbar
 * actions whose consequences live in main() (browser/modal state). Remove,
 * Clear and double-click are applied after the row loop so the array that
 * nk_list_view indexed cannot change mid-draw. Shown under the Playlist tab. */
int
ui_playlist_panel(Playlist *pl, struct nk_context *ctx, float scale,
    int disabled, int find_ok, int radio_ok, const struct MpTheme *th,
    int has_track)
{
    char header[64];
    float row_h = mp_s(PL_ROW_H, scale);
    float bar_h = mp_s(28.0f, scale);
    int count = playlist_count(pl);
    int current = playlist_current(pl);
    int selected = playlist_selected(pl);
    int activate = -1;
    int want_remove = 0, want_clear = 0;
    int actions = PL_ACTION_NONE;

    if (count > 0)
        snprintf(header, sizeof header, "Playlist - %d track%s",
                 count, count == 1 ? "" : "s");
    else
        snprintf(header, sizeof header, "Playlist - empty");

    nk_layout_row_dynamic(ctx, bar_h, 1);
    nk_label(ctx, header, NK_TEXT_LEFT);

    nk_layout_row_dynamic(ctx, bar_h, radio_ok ? 6 : 5);
    if (disabled)
        nk_widget_disable_begin(ctx);
    if (nk_button_label(ctx, "Open list"))
        actions |= PL_ACTION_OPEN_LIST;
    if (!disabled && !find_ok)
        nk_widget_disable_begin(ctx);
    if (nk_button_label(ctx, "Find audio"))
        actions |= PL_ACTION_FIND;
    if (!disabled && !find_ok)
        nk_widget_disable_end(ctx);
    if (radio_ok && nk_button_label(ctx, "Radio"))
        actions |= PL_ACTION_RADIO;
    if (nk_button_label(ctx, "Save as"))
        actions |= PL_ACTION_SAVE_AS;
    if (disabled)
        nk_widget_disable_end(ctx);

    if (disabled || selected < 0)
        nk_widget_disable_begin(ctx);
    if (nk_button_label(ctx, "Remove"))
        want_remove = 1;
    if (disabled || selected < 0)
        nk_widget_disable_end(ctx);

    if (disabled || count == 0)
        nk_widget_disable_begin(ctx);
    if (nk_button_label(ctx, "Clear"))
        want_clear = 1;
    if (disabled || count == 0)
        nk_widget_disable_end(ctx);

    if (count == 0) {
        /* With nothing loaded the band is the drop target: draw the empty
         * state. With a track playing, a single-line hint is enough. */
        if (has_track) {
            nk_layout_row_dynamic(ctx, row_h, 1);
            mp_label_muted(ctx, th, "empty - drop audio files here to add them",
                           NK_TEXT_LEFT);
        } else {
            nk_layout_row_dynamic(ctx, ui_list_height(ctx, scale, row_h), 1);
            mp_empty_state(ctx, scale, th, "Drop a track to begin",
                           ui_ext_chips,
                           (int)(sizeof ui_ext_chips / sizeof ui_ext_chips[0]));
        }
    } else {
        struct nk_list_view view;
        float list_h = ui_list_height(ctx, scale, row_h);

        nk_layout_row_dynamic(ctx, list_h, 1);

        if (disabled)
            nk_widget_disable_begin(ctx);
        if (nk_list_view_begin(ctx, &view, "tracks",
                               NK_WINDOW_BORDER, (int)row_h, count)) {
            int i;

            nk_layout_row_dynamic(ctx, row_h, 1);
            for (i = view.begin; i < view.end; i++) {
                char text[512];
                struct nk_rect bounds;
                nk_bool sel = (i == selected) ? nk_true : nk_false;

                if (playlist_label_at(pl, i))
                    snprintf(text, sizeof text, "%s", playlist_label_at(pl, i));
                else
                    ui_track_label(playlist_path_at(pl, i), text, sizeof text);

                /* Read the row rect before drawing it: nk_widget_bounds peeks
                 * at the next slot, so asking after the label names the row
                 * below. Double click plays the row; NK_BUTTON_DOUBLE comes
                 * from the input pump, which forwards only two-click downs,
                 * so this fires once per double click. ROM mode already
                 * blocks input, but keep the guard so rows stay inert behind
                 * a modal. */
                bounds = nk_widget_bounds(ctx);
                if (!disabled &&
                    nk_input_mouse_clicked(&ctx->input, NK_BUTTON_DOUBLE,
                                           bounds))
                    activate = i;

                /* Single click selects a row. The return value is "was
                 * clicked", so it needs a local selection flag: the truth
                 * stays in the Playlist struct (see playlist_select). */
                if (nk_selectable_label(ctx, text, NK_TEXT_LEFT, &sel))
                    playlist_select(pl, i);

                /* The playing row gets a cyan tint and a left bar, drawn after
                 * the label on top of it. The tint is translucent so the text
                 * stays readable. */
                if (i == current) {
                    struct nk_command_buffer *canvas = nk_window_get_canvas(ctx);

                    nk_fill_rect(canvas, bounds, 0.0f,
                                 mp_col_alpha(th->accent_a, 26));
                    nk_fill_rect(canvas,
                                 nk_rect(bounds.x, bounds.y,
                                         mp_s(3.0f, scale), bounds.h),
                                 0.0f, th->accent_a);
                }
            }
            nk_list_view_end(&view);
        }
        if (disabled)
            nk_widget_disable_end(ctx);
    }

    /* Deferred mutations: the row loop above indexed this list this frame. */
    if (activate >= 0)
        playlist_play_index(pl, activate);
    if (want_remove)
        playlist_remove_selected(pl);
    if (want_clear)
        playlist_clear(pl);
    return actions;
}
