/* radio_dialog.c - the Radio dialog: station search and favorites, one list.
 * See radio_dialog.h. */
#include "radio_dialog.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../favorites.h"
#include "../playback.h"
#include "../playlist.h"
#include "../radio.h"
#include "../radio_search.h"

/* Adds one station and starts it, connecting at most once. The add itself
 * autoplays a new row when playback was idle (and not a paused live stream),
 * so in that case it has already tried: a failure there is reported, not
 * retried. */
void
ui_radio_play(Playlist *pl, const RadioStation *st, char *msg, size_t msglen)
{
    const char *urls[1], *names[1];
    int full = 0, i, index = -1, added;
    PlaybackStatus before;

    urls[0] = st->url;
    names[0] = st->name;
    playback_get_status(&before);
    added = playlist_add_stations(pl, urls, names, 1, &full);
    for (i = 0; i < playlist_count(pl); i++) {
        const char *have = playlist_path_at(pl, i);

        if (have && strcmp(have, st->url) == 0) {
            index = i;
            break;
        }
    }
    if (index < 0) {
        snprintf(msg, msglen, "The list is full.");
        return;
    }
    if (added > 0 && before.state == MP_STOPPED && !before.live_paused) {
        if (playlist_current(pl) != index)
            snprintf(msg, msglen, "Could not connect to that station.");
        else
            msg[0] = '\0';
        return;
    }
    /* Already playing this one: nothing to do. Anything else (idle, paused,
     * or another row) starts it. */
    if (playlist_current(pl) == index && before.state == MP_PLAYING) {
        msg[0] = '\0';
        return;
    }
    if (playlist_play_index(pl, index) != 0) {
        snprintf(msg, msglen, "Could not connect to that station.");
        return;
    }
    msg[0] = '\0';
}

/* The Radio list shows either the search results (mode 0) or the saved
 * favorites (mode 1). */
#define RADIO_MODE_SEARCH 0
#define RADIO_MODE_FAVS   1

int
ui_radio_count(const RadioSearch *rs, int mode)
{
    return mode == RADIO_MODE_SEARCH ? radio_search_count(rs)
        : favorites_count();
}

/* Copies row i of the list in mode into out. Returns 0 when there is no such
 * row. Copy at once: radio_search_at reuses one buffer. */
int
ui_radio_row_station(const RadioSearch *rs, int mode, int i, RadioStation *out)
{
    const RadioStation *st = mode == RADIO_MODE_SEARCH
        ? radio_search_at(rs, i) : favorites_at(i);

    if (!st)
        return 0;
    *out = *st;
    return 1;
}

/* Clears the checkboxes and the selection, for when the list underneath
 * changes (a new search, another list, a favourite removed). */
void
ui_radio_reset_rows(unsigned char *checked, int *selected, int *last_click)
{
    memset(checked, 0, FAV_MAX);
    *selected = -1;
    *last_click = -1;
}

/* Plays row index of the list in mode. */
void
ui_radio_play_row(Playlist *pl, RadioSearch *rs, int mode, int index,
    char *msg, size_t msglen)
{
    RadioStation copy;

    if (ui_radio_row_station(rs, mode, index, &copy))
        ui_radio_play(pl, &copy, msg, msglen);
}

/* Adds the checked stations (all = every result). Copies them out first:
 * radio_search_at hands back one station at a time. */
void
ui_radio_add(Playlist *pl, RadioSearch *rs, int mode,
    const unsigned char *checked, int all, char *msg, size_t msglen)
{
    const int count = ui_radio_count(rs, mode);
    RadioStation *picked;
    const char **urls, **names;
    int i, n = 0, added, full = 0;

    for (i = 0; i < count; i++) {
        if (all || checked[i])
            n++;
    }
    if (n == 0) {
        snprintf(msg, msglen, "Nothing selected.");
        return;
    }
    picked = (RadioStation *)malloc(sizeof *picked * (size_t)n);
    urls = (const char **)malloc(sizeof *urls * (size_t)n);
    names = (const char **)malloc(sizeof *names * (size_t)n);
    if (!picked || !urls || !names) {
        free(picked);
        free(urls);
        free(names);
        snprintf(msg, msglen, "Out of memory.");
        return;
    }
    for (i = 0, n = 0; i < count; i++) {
        if (!all && !checked[i])
            continue;
        if (!ui_radio_row_station(rs, mode, i, &picked[n]))
            continue;
        urls[n] = picked[n].url;
        names[n] = picked[n].name;
        n++;
    }
    added = playlist_add_stations(pl, urls, names, n, &full);
    free(picked);
    free((void *)urls);
    free((void *)names);

    if (full > 0)
        snprintf(msg, msglen, "Added %d station%s; %d skipped, list is full.",
                 added, added == 1 ? "" : "s", full);
    else
        snprintf(msg, msglen, "Added %d station%s.", added,
                 added == 1 ? "" : "s");
}

/* Row text: name first so it survives clipping, then country and codec. */
void
ui_radio_row_label(const RadioStation *st, char *out, size_t outlen)
{
    const char *country = st->country[0] ? st->country : "?";

    if (st->bitrate > 0)
        snprintf(out, outlen, "%s  -  %s  -  %s %d kbit/s", st->name, country,
                 st->codec, st->bitrate);
    else
        snprintf(out, outlen, "%s  -  %s  -  %s", st->name, country, st->codec);
}

#define RADIO_DOUBLE_CLICK_MS 400

/* Radio dialog. Returns 1 while it should stay open. The search runs on its
 * own thread; each frame only reads its state. Stations are played from a row
 * click plus Play, or added by checkbox. */
int
ui_radio_modal(struct nk_context *ctx, float scale, float screen_w,
    float screen_h, RadioSearch *rs, Playlist *pl, char *query, size_t querylen,
    unsigned char *checked, int *selected, int *searched, int *focus,
    char *msg, size_t msglen, int *last_click, Uint32 *last_click_ms,
    int *mode, const struct MpTheme *th)
{
    struct nk_rect bounds;
    float margin = mp_s(40.0f, scale);
    float w = mp_s(640.0f, scale);
    float h = mp_s(480.0f, scale);
    float row_h = mp_s(28.0f, scale);
    float bar_h = mp_s(28.0f, scale);
    int running, count;
    int keep = 1;
    int play_row = -1;
    int star_row = -1;

    if (w > screen_w - 2.0f * margin)
        w = screen_w - 2.0f * margin;
    if (h > screen_h - 2.0f * margin)
        h = screen_h - 2.0f * margin;
    if (w < 1.0f)
        w = screen_w;
    if (h < 1.0f)
        h = screen_h;
    bounds = nk_rect(lroundf((screen_w - w) * 0.5f),
                     lroundf((screen_h - h) * 0.5f),
                     lroundf(w), lroundf(h));

    if (nk_begin(ctx, "Radio", bounds,
                 NK_WINDOW_BORDER | NK_WINDOW_TITLE | NK_WINDOW_NO_SCROLLBAR)) {
        nk_flags evt;
        int do_search = 0;
        int in_search;
        char status[200];
        const char *err;

        /* Search results and favorites share one list; switching resets the
         * checkboxes and selection, which belong to the old rows. */
        nk_layout_row_dynamic(ctx, row_h, 2);
        if (nk_option_label(ctx, "Search", *mode == RADIO_MODE_SEARCH) &&
            *mode != RADIO_MODE_SEARCH) {
            *mode = RADIO_MODE_SEARCH;
            ui_radio_reset_rows(checked, selected, last_click);
        }
        if (nk_option_label(ctx, "Favorites", *mode == RADIO_MODE_FAVS) &&
            *mode != RADIO_MODE_FAVS) {
            *mode = RADIO_MODE_FAVS;
            ui_radio_reset_rows(checked, selected, last_click);
        }
        in_search = *mode == RADIO_MODE_SEARCH;

        if (in_search) {
            nk_layout_row_dynamic(ctx, row_h, 1);
            nk_label(ctx, "Station name (internet radio via Radio Browser):",
                     NK_TEXT_LEFT);

            if (*focus) {
                nk_edit_focus(ctx, 0);
                *focus = 0;
            }
            nk_layout_row_dynamic(ctx, row_h, 1);
            evt = nk_edit_string_zero_terminated(ctx,
                NK_EDIT_FIELD | NK_EDIT_SIG_ENTER, query, (int)querylen,
                nk_filter_default);
            if (evt & NK_EDIT_COMMITED)
                do_search = 1;
        }

        running = in_search && radio_search_running(rs);
        if (in_search) {
            nk_layout_row_dynamic(ctx, bar_h, 2);
            if (running) {
                if (nk_button_label(ctx, "Stop"))
                    radio_search_cancel(rs);
            } else if (nk_button_label(ctx, "Search")) {
                do_search = 1;
            }
        } else {
            nk_layout_row_dynamic(ctx, bar_h, 1);
            /* A search started in Search mode keeps running here, so keep
             * its Stop button available. */
            if (radio_search_running(rs) && nk_button_label(ctx, "Stop"))
                radio_search_cancel(rs);
        }
        if (nk_button_label(ctx, "Close"))
            keep = 0;

        if (do_search && !running && query[0]) {
            memset(checked, 0, FAV_MAX);
            *selected = -1;
            *searched = 1;
            if (radio_search_start(rs, query) == 0)
                msg[0] = '\0';
        }
        running = in_search && radio_search_running(rs);
        count = ui_radio_count(rs, *mode);
        err = radio_search_error(rs);

        if (!in_search) {
            if (count == 0)
                snprintf(status, sizeof status,
                         "No favorites yet. Star a station in Search.");
            else
                snprintf(status, sizeof status, "%d favorite%s, saved.",
                         count, count == 1 ? "" : "s");
        } else if (running)
            snprintf(status, sizeof status, "%s",
                     radio_search_cancelled(rs)
                         ? "Stopping..." : "Searching...");
        else if (err[0])
            snprintf(status, sizeof status, "%s", err);
        else if (radio_search_cancelled(rs))
            snprintf(status, sizeof status, "Search stopped.");
        else if (!*searched)
            snprintf(status, sizeof status,
                     "Type a station name and press Search.");
        else if (count == 0)
            snprintf(status, sizeof status, "No stations found.");
        else
            snprintf(status, sizeof status,
                     "%d station%s found, most popular first.",
                     count, count == 1 ? "" : "s");
        nk_layout_row_dynamic(ctx, row_h, 1);
        nk_label(ctx, status, NK_TEXT_LEFT);
        if (msg[0]) {
            nk_layout_row_dynamic(ctx, row_h, 1);
            nk_label(ctx, msg, NK_TEXT_LEFT);
        }

        if (count > 0) {
            struct nk_list_view view;
            float list_h = ui_list_height(ctx, scale, row_h);

            nk_layout_row_dynamic(ctx, list_h, 1);
            if (running)
                nk_widget_disable_begin(ctx);
            if (nk_list_view_begin(ctx, &view, "stations", NK_WINDOW_BORDER,
                                   (int)row_h, count)) {
                int i;

                for (i = view.begin; i < view.end; i++) {
                    RadioStation copy;
                    char label[600];
                    nk_bool on = checked[i] ? nk_true : nk_false;

                    if (!ui_radio_row_station(rs, *mode, i, &copy))
                        continue;
                    ui_radio_row_label(&copy, label, sizeof label);

                    nk_layout_row_template_begin(ctx, row_h);
                    nk_layout_row_template_push_static(ctx, row_h);
                    nk_layout_row_template_push_static(ctx, row_h);
                    nk_layout_row_template_push_dynamic(ctx);
                    nk_layout_row_template_end(ctx);

                    nk_checkbox_label(ctx, "", &on);
                    checked[i] = on ? 1 : 0;
                    if (mp_star(ctx, scale, th, favorites_has(copy.url)))
                        star_row = i;
                    if (nk_select_label(ctx, label, NK_TEXT_LEFT,
                                        *selected == i)) {
                        Uint32 now = SDL_GetTicks();

                        *selected = i;
                        if (*last_click == i &&
                            now - *last_click_ms < RADIO_DOUBLE_CLICK_MS) {
                            play_row = i;
                            *last_click = -1;
                        } else {
                            *last_click = i;
                            *last_click_ms = now;
                        }
                    }
                }
                nk_list_view_end(&view);
            }
            if (running)
                nk_widget_disable_end(ctx);
        }
        /* Deferred until after the list: playing connects, and the list is
         * already laid out for this frame. */
        if (play_row >= 0)
            ui_radio_play_row(pl, rs, *mode, play_row, msg, msglen);
        /* Starring also waits for the list: removing a favourite mid-list
         * would shift the rows still to be drawn. */
        if (star_row >= 0) {
            RadioStation copy;

            if (ui_radio_row_station(rs, *mode, star_row, &copy)) {
                int rc = favorites_toggle(&copy);

                if (rc == FAV_FULL)
                    snprintf(msg, msglen, "Favorites is full (%d stations).",
                             FAV_MAX);
                else if (rc == FAV_IO)
                    snprintf(msg, msglen, "Could not save favorites.");
                else
                    msg[0] = '\0';
                if (*mode == RADIO_MODE_FAVS)
                    ui_radio_reset_rows(checked, selected, last_click);
            }
        }

        nk_layout_row_dynamic(ctx, bar_h, 3);
        if (running || *selected < 0)
            nk_widget_disable_begin(ctx);
        if (nk_button_label(ctx, "Play"))
            ui_radio_play_row(pl, rs, *mode, *selected, msg, msglen);
        if (running || *selected < 0)
            nk_widget_disable_end(ctx);

        if (running || count == 0)
            nk_widget_disable_begin(ctx);
        if (nk_button_label(ctx, "Add selected"))
            ui_radio_add(pl, rs, *mode, checked, 0, msg, msglen);
        if (nk_button_label(ctx, "Add all"))
            ui_radio_add(pl, rs, *mode, checked, 1, msg, msglen);
        if (running || count == 0)
            nk_widget_disable_end(ctx);
    }
    nk_end(ctx);
    return keep;
}
