/* dialogs.c - the Save-as and Find-audio dialogs. See dialogs.h. */
#include "dialogs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../finder.h"
#include "../playlist.h"
#include "../track.h"

/* Small centred Save-as dialog. Returns 1 while it should stay open. Enter (in
 * the field) and Save both write; a failure keeps the dialog and its error up.
 * Esc is handled in the event loop, before the browser/quit fallbacks. */
int
ui_save_modal(struct nk_context *ctx, float scale, float screen_w,
    float screen_h, Playlist *pl, char *path, size_t pathlen,
    char *err, size_t errlen, int *focus)
{
    struct nk_rect bounds;
    float margin = mp_s(40.0f, scale);
    float w = mp_s(560.0f, scale);
    float h = mp_s(200.0f, scale);
    float row_h = mp_s(28.0f, scale);
    int keep = 1;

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

    if (nk_begin(ctx, "Save playlist", bounds,
                 NK_WINDOW_BORDER | NK_WINDOW_TITLE | NK_WINDOW_NO_SCROLLBAR)) {
        nk_flags evt;
        int do_save = 0;

        nk_layout_row_dynamic(ctx, row_h, 1);
        nk_label(ctx, "Save the playlist as an .m3u file:", NK_TEXT_LEFT);

        if (*focus) {
            nk_edit_focus(ctx, 0);
            *focus = 0;
        }
        nk_layout_row_dynamic(ctx, row_h, 1);
        evt = nk_edit_string_zero_terminated(ctx,
            NK_EDIT_FIELD | NK_EDIT_SIG_ENTER, path, (int)pathlen,
            nk_filter_default);
        if (evt & NK_EDIT_COMMITED)
            do_save = 1;

        if (err[0]) {
            nk_layout_row_dynamic(ctx, row_h, 1);
            nk_label(ctx, err, NK_TEXT_LEFT);
        }

        nk_layout_row_dynamic(ctx, row_h, 2);
        if (nk_button_label(ctx, "Save"))
            do_save = 1;
        if (nk_button_label(ctx, "Cancel"))
            keep = 0;

        if (do_save && playlist_save_as(pl, path, err, errlen) == 0)
            keep = 0;
    }
    nk_end(ctx);
    return keep;
}

/* Adds every checked row, or every row when all is set, in one batch. */
void
ui_finder_add(Playlist *pl, const Finder *fd, const unsigned char *checked,
    int all, char *msg, size_t msglen)
{
    const char **paths;
    int i, n = 0, added, full = 0, count = finder_count(fd);

    for (i = 0; i < count; i++) {
        if (all || checked[i])
            n++;
    }
    if (n == 0) {
        snprintf(msg, msglen, "Nothing selected.");
        return;
    }
    paths = (const char **)malloc(sizeof *paths * (size_t)n);
    if (!paths) {
        snprintf(msg, msglen, "Out of memory.");
        return;
    }
    for (i = 0, n = 0; i < count; i++) {
        if (all || checked[i])
            paths[n++] = finder_path_at(fd, i);
    }
    added = playlist_add_many(pl, paths, n, &full);
    free((void *)paths);
    if (full > 0)
        snprintf(msg, msglen, "Added %d new track%s; %d skipped, list is full.",
                 added, added == 1 ? "" : "s", full);
    else
        snprintf(msg, msglen, "Added %d new track%s.", added,
                 added == 1 ? "" : "s");
}

/* Expands a leading "~" or "~/" to $HOME in place, so the shorthand works in
 * the folder field. Other paths are left alone. */
void
ui_expand_home(char *path, size_t len)
{
    const char *home = getenv("HOME");
    char tmp[4096];
    int n;

    if (path[0] != '~' || (path[1] != '/' && path[1] != '\0') ||
        !home || !home[0])
        return;
    n = snprintf(tmp, sizeof tmp, "%s%s", home, path + 1);
    if (n < 0 || (size_t)n >= sizeof tmp || (size_t)n >= len)
        return;
    memcpy(path, tmp, (size_t)n + 1);
}

/* Row text for a found file: the file name first, so it survives clipping at
 * the right edge, then its folder. */
void
ui_finder_row_label(const char *path, char *out, size_t outlen)
{
    const char *slash = strrchr(path, '/');
    int dir_len;

    if (!slash) {
        snprintf(out, outlen, "%s", path);
        return;
    }
    dir_len = slash == path ? 1 : (int)(slash - path);
    snprintf(out, outlen, "%s   %.*s", slash + 1, dir_len, path);
}

/* Find-audio dialog. Returns 1 while it should stay open. The walk runs in
 * slices from the frame loop. Rows can be ticked only once it has finished, so
 * the sorted order cannot shift under the checkboxes. */
int
ui_finder_modal(struct nk_context *ctx, float scale, float screen_w,
    float screen_h, Finder *fd, Playlist *pl, char *root, size_t rootlen,
    unsigned char *checked, int *focus, char *msg, size_t msglen)
{
    struct nk_rect bounds;
    float margin = mp_s(40.0f, scale);
    float w = mp_s(640.0f, scale);
    float h = mp_s(480.0f, scale);
    float row_h = mp_s(28.0f, scale);
    float bar_h = mp_s(28.0f, scale);
    int running, count;
    int keep = 1;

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

    if (nk_begin(ctx, "Find audio", bounds,
                 NK_WINDOW_BORDER | NK_WINDOW_TITLE | NK_WINDOW_NO_SCROLLBAR)) {
        nk_flags evt;
        int do_search = 0;
        char status[160];

        nk_layout_row_dynamic(ctx, row_h, 1);
        nk_label(ctx, "Folder to search (type / for the whole machine):",
                 NK_TEXT_LEFT);

        if (*focus) {
            nk_edit_focus(ctx, 0);
            *focus = 0;
        }
        nk_layout_row_dynamic(ctx, row_h, 1);
        evt = nk_edit_string_zero_terminated(ctx,
            NK_EDIT_FIELD | NK_EDIT_SIG_ENTER, root, (int)rootlen,
            nk_filter_default);
        if (evt & NK_EDIT_COMMITED)
            do_search = 1;

        running = finder_running(fd);
        nk_layout_row_dynamic(ctx, bar_h, 2);
        if (running) {
            if (nk_button_label(ctx, "Stop"))
                finder_cancel(fd);
        } else if (nk_button_label(ctx, "Search")) {
            do_search = 1;
        }
        if (nk_button_label(ctx, "Close"))
            keep = 0;

        if (do_search && !running) {
            memset(checked, 0, FINDER_MAX_RESULT);
            ui_expand_home(root, rootlen);
            if (finder_start(fd, root, track_ext_supported) != 0)
                snprintf(msg, msglen, "Cannot open that folder.");
            else
                msg[0] = '\0';
        }
        running = finder_running(fd);
        count = finder_count(fd);

        if (running)
            snprintf(status, sizeof status, "Searching... %d found", count);
        else if (count == 0)
            snprintf(status, sizeof status, "No audio files found yet.");
        else if (finder_truncated(fd))
            snprintf(status, sizeof status,
                     "%d audio files found (list capped at %d)",
                     count, FINDER_MAX_RESULT);
        else if (finder_out_of_memory(fd))
            snprintf(status, sizeof status,
                     "%d audio files found (out of memory; list incomplete)",
                     count);
        else
            snprintf(status, sizeof status, "%d audio file%s found",
                     count, count == 1 ? "" : "s");
        nk_layout_row_dynamic(ctx, row_h, 1);
        nk_label(ctx, status, NK_TEXT_LEFT);
        if (msg[0]) {
            nk_layout_row_dynamic(ctx, row_h, 1);
            nk_label(ctx, msg, NK_TEXT_LEFT);
        }

        nk_layout_row_dynamic(ctx, bar_h, 4);
        if (running || count == 0)
            nk_widget_disable_begin(ctx);
        if (nk_button_label(ctx, "Select all"))
            memset(checked, 1, (size_t)count);
        if (nk_button_label(ctx, "Select none"))
            memset(checked, 0, (size_t)count);
        if (nk_button_label(ctx, "Add selected"))
            ui_finder_add(pl, fd, checked, 0, msg, msglen);
        if (nk_button_label(ctx, "Add all"))
            ui_finder_add(pl, fd, checked, 1, msg, msglen);
        if (running || count == 0)
            nk_widget_disable_end(ctx);

        if (count > 0) {
            struct nk_list_view view;
            float list_h = ui_list_height(ctx, scale, row_h);

            nk_layout_row_dynamic(ctx, list_h, 1);
            if (running)
                nk_widget_disable_begin(ctx);
            if (nk_list_view_begin(ctx, &view, "found", NK_WINDOW_BORDER,
                                   (int)row_h, count)) {
                int i;

                char label[4200];

                nk_layout_row_dynamic(ctx, row_h, 1);
                for (i = view.begin; i < view.end; i++) {
                    nk_bool on = checked[i] ? nk_true : nk_false;

                    ui_finder_row_label(finder_path_at(fd, i), label,
                                        sizeof label);
                    nk_checkbox_label(ctx, label, &on);
                    checked[i] = on ? 1 : 0;
                }
                nk_list_view_end(&view);
            }
            if (running)
                nk_widget_disable_end(ctx);
        }
    }
    nk_end(ctx);
    return keep;
}
