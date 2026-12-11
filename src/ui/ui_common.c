/* ui_common.c - the centring column, font/DPI helpers, track labels and the
 * drop and save-as plumbing shared by the UI modules. See ui_common.h. */
#include "ui_common.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

float
ui_get_pixel_size(SDL_Window *win, SDL_Renderer *ren, int *px_w, int *px_h)
{
    int point_w = 0, point_h = 0;
    int out_w = 0, out_h = 0;

    SDL_GetWindowSize(win, &point_w, &point_h);
    if (SDL_GetRendererOutputSize(ren, &out_w, &out_h) != 0 ||
        out_w <= 0 || out_h <= 0) {
        out_w = point_w;
        out_h = point_h;
    }
    if (px_w)
        *px_w = out_w;
    if (px_h)
        *px_h = out_h;
    if (point_w <= 0)
        return 1.0f;
    return (float)out_w / (float)point_w;
}

void
ui_select_font(struct nk_context *ctx, float ratio,
    struct nk_font *font_1x, struct nk_font *font_2x)
{
    struct nk_font *font = (ratio >= 1.5f) ? font_2x : font_1x;
    if (font)
        nk_style_set_font(ctx, &font->handle);
}

/* Nuklear receives physical-pixel coordinates; SDL reports points. */
void
ui_scale_mouse_event(SDL_Event *evt, float ratio)
{
    switch (evt->type) {
    case SDL_MOUSEMOTION:
        evt->motion.x = (int)lroundf((float)evt->motion.x * ratio);
        evt->motion.y = (int)lroundf((float)evt->motion.y * ratio);
        break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        evt->button.x = (int)lroundf((float)evt->button.x * ratio);
        evt->button.y = (int)lroundf((float)evt->button.y * ratio);
        break;
    default:
        break;
    }
}

/* Last path component; the playlist shows basenames, not full paths. */
static const char *
ui_base_name(const char *path)
{
    const char *slash;

    if (!path)
        return "";
    slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

/* Row label: the basename without its extension. Paths stay untouched; this is
 * display only. A leading dot is part of the name, not an extension. */
void
ui_track_label(const char *path, char *out, size_t outlen)
{
    const char *base = ui_base_name(path);
    const char *dot = strrchr(base, '.');
    size_t n = dot && dot != base ? (size_t)(dot - base) : strlen(base);

    if (n >= outlen)
        n = outlen - 1;
    memcpy(out, base, n);
    out[n] = '\0';
}

/* SDL frees evt.drop.file when the event is done, so each path is copied.
 * Drops arrive one event per file; this keeps them together for one batch. */
int
ui_drop_push(char ***queue, int *count, int *cap, const char *path)
{
    char *copy;
    size_t n = strlen(path) + 1;

    if (*count >= *cap) {
        int next = *cap ? *cap * 2 : 8;
        char **grown = (char **)realloc(*queue, sizeof *grown * (size_t)next);

        if (!grown)
            return -1;
        *queue = grown;
        *cap = next;
    }
    copy = (char *)malloc(n);
    if (!copy)
        return -1;
    memcpy(copy, path, n);
    (*queue)[(*count)++] = copy;
    return 0;
}

void
ui_drop_free_all(char **queue, int count)
{
    int i;

    for (i = 0; i < count; i++)
        free(queue[i]);
    free(queue);
}

/* Save-as prefill: the session's last list path, else $HOME/Music/playlist.m3u
 * when that directory exists, else $HOME/playlist.m3u. */
void
ui_save_path_default(char *out, size_t outlen)
{
    const char *last = playlist_last_file();
    const char *home = getenv("HOME");
    char probe[4096];
    struct stat sb;

    if (last && last[0]) {
        snprintf(out, outlen, "%s", last);
        return;
    }
    if (!home || !home[0]) {
        snprintf(out, outlen, "playlist.m3u");
        return;
    }
    snprintf(probe, sizeof probe, "%s/Music", home);
    if (stat(probe, &sb) == 0 && S_ISDIR(sb.st_mode))
        snprintf(out, outlen, "%s/Music/playlist.m3u", home);
    else
        snprintf(out, outlen, "%s/playlist.m3u", home);
}

/* The content column inside the root window: 720 pt wide at most, centred,
 * with a 24 pt margin either side that shrinks so a narrow window still fills
 * the column without clipping the dock. `frame` is the window's content
 * region, which already has padding applied. */
struct nk_rect
ui_column(struct nk_rect frame, float scale)
{
    float margin = mp_s(24.0f, scale);
    float max_w = mp_s(720.0f, scale);
    float w;

    if (margin > frame.w * 0.5f)
        margin = frame.w * 0.5f;
    w = frame.w - 2.0f * margin;
    if (w < 0.0f)
        w = 0.0f;
    if (w > max_w)
        w = max_w;
    return nk_rect(frame.x + (frame.w - w) * 0.5f, frame.y, w, frame.h);
}

/* Height left under the playlist buttons, for the list or the empty state. */
float
ui_list_height(struct nk_context *ctx, float scale, float row_h)
{
    struct nk_rect content = nk_window_get_content_region(ctx);
    struct nk_rect last = nk_layout_widget_bounds(ctx);
    float list_h = (content.y + content.h) - (last.y + last.h)
        - mp_s(4.0f, scale);

    if (list_h < 3.0f * row_h)
        list_h = 3.0f * row_h;
    return list_h;
}
