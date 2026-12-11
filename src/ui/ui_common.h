/* ui_common.h - pieces the UI modules share: the centred column, the persist
 * and drop helpers, and the per-frame button state. Includes the public enums
 * and struct that more than one panel (or main()) touches. */
#ifndef UI_COMMON_H
#define UI_COMMON_H

#include <SDL.h>

#include "../nuklear_config.h"
#include "../playlist.h"
#include "../theme.h"

#define PL_ROW_H           24.0f

enum {
    PL_ACTION_NONE      = 0,
    PL_ACTION_OPEN_LIST = 1 << 0,
    PL_ACTION_SAVE_AS   = 1 << 1,
    PL_ACTION_FIND      = 1 << 2,
    PL_ACTION_RADIO     = 1 << 3
};

/* Tab order slots, shared by the frame and the key handler so both agree on
 * which button Enter fires. Slots are fixed numbers rather than an array so a
 * button added later cannot silently renumber the others. */
enum {
    UI_TAB_NONE = 0,
    UI_TAB_OPEN = 1,
    UI_TAB_VU,
    UI_TAB_PREV,
    UI_TAB_PLAY,
    UI_TAB_STOP,
    UI_TAB_NEXT,
    UI_TAB_SHOW_PL,   /* Playlist / Visualizer tabs above the lower band */
    UI_TAB_SHOW_VIZ,
    UI_TAB_FULLSCREEN,
    UI_TAB_LAST
};

/* Per-button press/hover state plus the focus slot for the frame. One
 * instance lives in main() for the whole run: Nuklear widgets are
 * immediate-mode, so anything that must survive a frame is held here. */
struct UiButtons {
    struct MpAnim prev, play, stop, next, open;
    /* Seek and volume easing, alongside the buttons: same lifetime, same
     * "survives a frame" rule. */
    struct MpSeekAnim seek;
    struct MpVolAnim vol;
    /* Meter style toggle and the meter's needle/peak ballistics. */
    struct MpAnim vu;
    struct MpVuAnim meter;
    /* Playlist / Visualizer tab buttons. */
    struct MpAnim tab_pl, tab_viz;
    struct MpButtonOpts opt; /* focus slot and dt, refilled each frame */
    /* The focused slot; UI_TAB_NONE = nobody. Tab is the only focus key the
     * app consumes: Enter is left to Nuklear so edit fields and popups keep
     * theirs, which also keeps its keyboard counters at one tick per press. */
    int focus;
};

/* Renderer output in physical pixels and the backing scale ratio (points to
 * pixels). Nuklear lays out in renderer pixels, SDL delivers input in
 * points. */
float ui_get_pixel_size(SDL_Window *win, SDL_Renderer *ren, int *px_w,
    int *px_h);

void ui_select_font(struct nk_context *ctx, float ratio,
    struct nk_font *font_1x, struct nk_font *font_2x);

/* Nuklear receives physical-pixel coordinates; SDL reports points. */
void ui_scale_mouse_event(SDL_Event *evt, float ratio);

/* Row label: the basename without its extension. Paths stay untouched; this is
 * display only. A leading dot is part of the name, not an extension. */
void ui_track_label(const char *path, char *out, size_t outlen);

/* SDL frees evt.drop.file when the event is done, so each path is copied.
 * Drops arrive one event per file; this keeps them together for one batch. */
int ui_drop_push(char ***queue, int *count, int *cap, const char *path);

void ui_drop_free_all(char **queue, int count);

/* Save-as prefill: the session's last list path, else $HOME/Music/playlist.m3u
 * when that directory exists, else $HOME/playlist.m3u. */
void ui_save_path_default(char *out, size_t outlen);

/* The content column inside the root window: 720 pt wide at most, centred,
 * with a 24 pt margin either side that shrinks so a narrow window still fills
 * the column without clipping the dock. `frame` is the window's content
 * region, which already has padding applied. */
struct nk_rect ui_column(struct nk_rect frame, float scale);

/* Height left under the playlist buttons, for the list or the empty state. */
float ui_list_height(struct nk_context *ctx, float scale, float row_h);

#endif
