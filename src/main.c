/* Aldrem's entry point: the SDL window, the event loop with its global
 * shortcuts, and teardown. The panels and dialogs live under src/ui/; this file
 * owns the frame's layout and the app-wide state they are driven with. It is
 * also the one translation unit that defines the Nuklear implementation.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <SDL.h>
#ifdef HAVE_X11
#include <SDL_syswm.h>
#include <X11/Xlib.h>
#endif

#define NK_IMPLEMENTATION
#include "nuklear_config.h"
#define NK_SDL_RENDERER_IMPLEMENTATION
#include "nuklear_sdl_renderer.h"

#include "file_browser.h"
#include "finder.h"
#include "net.h"
#include "playback.h"
#include "playlist.h"
#include "radio.h"
#include "radio_search.h"
#include "favorites.h"
#include "settings.h"
#include "theme.h"
#include "track.h"
#include "viz.h"
#include "visualizer.h"

#include "ui/dialogs.h"
#include "ui/meter.h"
#include "ui/playlist_panel.h"
#include "ui/radio_dialog.h"
#include "ui/transport.h"
#include "ui/ui_common.h"
#include "ui/viz_panel.h"

#define UI_DENSITY 0.8f
#define UI_FONT_BASE 19.0f
#define APP_DISPLAY_NAME "Aldrem"

/* nk_sdl_handle_event feeds NK_BUTTON_DOUBLE for every left click with
 * `clicks > 1`, so a triple click would look like a second double click and
 * replay the row. Hand SDL only two-click downs to Nuklear and swallow the
 * rest: the app's only double-click consumer (playlist rows) then fires once
 * per double click. Clicks above 2 would reset SDL's counter, so they are
 * dropped entirely rather than forwarded as plain left presses.
 * `forward` holds the event as Nuklear should see it. */
static int
ui_handle_event(const SDL_Event *evt)
{
    SDL_Event forward = *evt;

    if (evt->type == SDL_MOUSEBUTTONDOWN &&
        evt->button.button == SDL_BUTTON_LEFT && evt->button.clicks > 1) {
        if (evt->button.clicks > 2)
            return 0;
        forward.button.clicks = 2;
    }
    return nk_sdl_handle_event(&forward);
}

/* The window icon is a BMP baked into the binary by the Makefile (objcopy of
 * build/icon-256.bmp, rendered from packaging/aldrem.svg). SDL_LoadBMP reads
 * BMP only, which keeps SDL_image out of the dependency list. Defined only on
 * platforms where the Makefile embeds it (not macOS, which uses the bundle). */
#ifdef HAVE_EMBED_ICON
extern const unsigned char aldrem_icon_start[];
extern const unsigned char aldrem_icon_end[];
#endif

/* Supplied by the Makefile from `git describe`; a bare compiler invocation
 * (or a checkout with no tags) still builds. */
#ifndef APP_VERSION
#define APP_VERSION "dev"
#endif

/* SDL_HINT_APP_NAME is newer than some SDL2 builds; the literal value is
 * stable, so fall back to it rather than failing to compile. */
#ifndef SDL_HINT_APP_NAME
#define SDL_HINT_APP_NAME "SDL_APP_NAME"
#endif

#ifdef HAVE_X11
/* Tells the launcher the app has started (freedesktop startup-notification
 * "remove" message). GNOME passes DESKTOP_STARTUP_ID even when the .desktop
 * says StartupNotify=false, and SDL2's X11 backend ignores it, so without this
 * the busy cursor and the missing dock icon last until the shell times out. */
static void
x11_startup_complete(SDL_Window *win)
{
    const char *id = getenv("DESKTOP_STARTUP_ID");
    SDL_SysWMinfo wm;
    char msg[512];
    size_t n, len, off;

    if (!id || !*id)
        return;
    SDL_VERSION(&wm.version);
    if (!SDL_GetWindowWMInfo(win, &wm) || wm.subsystem != SDL_SYSWM_X11)
        return; /* the Wayland backend handles XDG_ACTIVATION_TOKEN itself */

    /* Spec escaping: backslash before space, double quote and backslash. */
    n = (size_t)snprintf(msg, sizeof msg, "remove: ID=");
    for (const char *p = id; *p && n < sizeof msg - 3; p++) {
        if (*p == ' ' || *p == '"' || *p == '\\')
            msg[n++] = '\\';
        msg[n++] = *p;
    }
    msg[n] = '\0';
    len = n + 1; /* the terminating NUL is part of the message */

    Display *dpy = wm.info.x11.display;
    Atom begin = XInternAtom(dpy, "_NET_STARTUP_INFO_BEGIN", False);
    Atom more = XInternAtom(dpy, "_NET_STARTUP_INFO", False);
    for (off = 0; off < len; off += 20) {
        XEvent ev;
        size_t chunk = len - off < 20 ? len - off : 20;

        memset(&ev, 0, sizeof ev);
        ev.xclient.type = ClientMessage;
        ev.xclient.display = dpy;
        ev.xclient.window = wm.info.x11.window;
        ev.xclient.message_type = off == 0 ? begin : more;
        ev.xclient.format = 8;
        memcpy(ev.xclient.data.b, msg + off, chunk);
        XSendEvent(dpy, DefaultRootWindow(dpy), False, PropertyChangeMask,
                   &ev);
    }
    XFlush(dpy);
}
#endif

/* Fullscreen follows the window's own flag, so an exit by the window manager
 * is seen as well as F11 and the Fullscreen button. */
static int
win_fullscreen(SDL_Window *win)
{
    return (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN_DESKTOP)
        == SDL_WINDOW_FULLSCREEN_DESKTOP;
}

static void
viz_set_fullscreen(SDL_Window *win, int on)
{
    SDL_SetWindowFullscreen(win, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
}

int
main(int argc, char **argv)
{
    /* Answer --version before touching SDL: it needs no window, no audio and
     * no display, so it works in a bare CI container. */
    if (argc > 1 && (strcmp(argv[1], "--version") == 0 ||
                     strcmp(argv[1], "-V") == 0)) {
        printf("%s %s\n", "aldrem", APP_VERSION); /* matches packaging/TARGET */
        return 0;
    }

    /* Name the app for volume mixers and screensaver inhibitors. Set before
     * the first SDL_Init so the audio backend picks it up on device open. */
    SDL_SetHint(SDL_HINT_APP_NAME, APP_DISPLAY_NAME);

    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }

    /* Audio is optional: without it the UI still runs with transport disabled. */
    if (SDL_Init(SDL_INIT_AUDIO) != 0)
        SDL_Log("SDL audio init failed: %s", SDL_GetError());

    SDL_Window *win = SDL_CreateWindow(APP_DISPLAY_NAME,
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 900, 640,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!win) {
        SDL_Log("SDL_CreateWindow failed: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    /* Below about 280 pt the header's fixed cells (Open + meter reserve) cover
     * the whole row and the meter overlay sits over the Open button. Keep the
     * window wide enough that they never meet. */
    SDL_SetWindowMinimumSize(win, 360, 0);

    /* Set the window icon from the bundled BMP so the title bar and task
     * switcher show the app icon even when it is run outside a desktop
     * entry (e.g. `make run`). Failure is non-fatal: the UI is unaffected. */
#ifdef HAVE_EMBED_ICON
    SDL_RWops *icon_rw = SDL_RWFromConstMem(aldrem_icon_start,
        (int)(aldrem_icon_end - aldrem_icon_start));
    if (icon_rw) {
        SDL_Surface *icon = SDL_LoadBMP_RW(icon_rw, 1);
        if (icon) {
            SDL_SetWindowIcon(win, icon);
            SDL_FreeSurface(icon);
        } else {
            SDL_Log("icon load failed: %s", SDL_GetError());
        }
    }
#endif
#ifdef HAVE_X11
    x11_startup_complete(win);
#endif

    SDL_Renderer *ren = SDL_CreateRenderer(win, -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren)
        /* Headless CI (SDL_VIDEODRIVER=dummy) and machines without a GL
         * driver have no accelerated renderer; the software one still runs
         * the full event loop. */
        ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!ren) {
        SDL_Log("SDL_CreateRenderer failed: %s", SDL_GetError());
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }

    struct nk_context *ctx = nk_sdl_init(win, ren);
    struct nk_font_atlas *atlas;
    struct nk_font *font_1x, *font_2x;
    struct nk_font_config cfg = nk_font_config(0);
    char prev_quality[16];
    const char *quality = SDL_GetHint(SDL_HINT_RENDER_SCALE_QUALITY);
    int had_quality = 0;

    /* Nearest filtering keeps 1:1 glyphs crisp; the font texture is created
     * inside nk_sdl_font_stash_end, so set it now and restore afterwards. */
    if (quality) {
        snprintf(prev_quality, sizeof prev_quality, "%s", quality);
        had_quality = 1;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");

    cfg.pixel_snap = 1;
    nk_sdl_font_stash_begin(&atlas);
    font_1x = nk_font_atlas_add_default(atlas, UI_FONT_BASE * UI_DENSITY, &cfg);
    font_2x = nk_font_atlas_add_default(atlas,
        UI_FONT_BASE * UI_DENSITY * 2.0f, &cfg);
    nk_sdl_font_stash_end();

    if (had_quality)
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, prev_quality);
    else
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, NULL);

    int px_w, px_h;
    float ratio = ui_get_pixel_size(win, ren, &px_w, &px_h);
    float ui_scale = ratio * UI_DENSITY;
    struct MpTheme theme;

    mp_theme_init(&theme, ren);
    MeterStyle meter_style = settings_meter_style();
    nk_style_default(ctx);
    mp_theme_apply(ctx, ui_scale, &theme);
    ui_select_font(ctx, ratio, font_1x, font_2x);
    float style_scale = ui_scale;

    if (playback_init() != 0)
        SDL_Log("playback_init failed: %s", SDL_GetError());

    FileBrowser *browser = file_browser_create();
    if (!browser)
        SDL_Log("file browser allocation failed; Open is disabled");

    Finder *finder = finder_create();
    if (!finder)
        SDL_Log("finder allocation failed; Find audio is disabled");

    RadioSearch *radio = radio_search_create();
    favorites_load();
    if (!radio)
        SDL_Log("radio allocation failed; Radio is disabled");

    /* Restores the autosaved queue (never plays) before anything is added. */
    Playlist *pl = playlist_create();
    if (!pl)
        SDL_Log("playlist allocation failed; the queue is disabled");

    if (argc > 1) {
        /* Appending is the load path now; it autoplays because the player is
         * idle, and the entry stays in the list. */
        if (!playlist_add(pl, argv[1]))
            SDL_Log("cannot add %s to the playlist", argv[1]);
    }

    int running = 1;
    int seek_dragging = 0;
    float seek_preview = 0.0f;
    double pending_seek = 0.0;
    char window_title[1280] = "";
    char **drops = NULL;
    int drop_count = 0, drop_cap = 0;
    int browser_list_mode = 0;
    int modal_active = 0;
    int save_modal_open = 0;
    int save_focus = 0;
    char save_path[4096] = "";
    char save_err[256] = "";
    int finder_open = 0;
    int finder_focus = 0;
    char finder_root[4096] = "";
    char finder_msg[256] = "";
    unsigned char finder_checked[FINDER_MAX_RESULT];
    int radio_open = 0;
    int radio_focus = 0;
    int radio_searched = 0;
    int radio_sel = -1;
    int radio_last_click = -1;
    Uint32 radio_last_click_ms = 0;
    char radio_query[256] = "";
    char radio_msg[256] = "";
    int radio_mode = RADIO_MODE_SEARCH;
    int radio_just_opened = 0;
    unsigned char radio_checked[FAV_MAX];

    struct UiButtons buttons;
    memset(&buttons, 0, sizeof buttons);
    /* The handles sit at their resting scale from the first frame; only hover
     * and glow ease in from zero. */
    buttons.seek.handle = 1.0f;
    buttons.vol.handle = 1.0f;

    /* Visualizer state: restored from settings, saved once the user settles. */
    VizSettings vs;
    int bottom_tab;
    int vs_dirty = 0;
    Uint32 vs_dirty_ms = 0;
    Uint32 mouse_ms = 0;
    VizView *vview = viz_view_create(ren);

    vs.mode = settings_get_int("viz_mode", VIZ_SPECTRUM);
    vs.gain_pct = settings_get_int("viz_gain", 100);
    vs.smooth_pct = settings_get_int("viz_smooth", 60);
    vs.bars = settings_get_int("viz_bars", 48);
    vs.hue_pct = settings_get_int("viz_hue", 0);
    viz_settings_clamp(&vs);
    bottom_tab = settings_get_int("active_tab", 0) == 1 ? 1 : 0;

    /* Per-frame dt comes from the high-resolution counter (see the loop). */
    Uint64 last_ticks = SDL_GetPerformanceCounter();

    while (running) {
        /* Derive sizes fresh each frame: the resize event values are points,
         * while Nuklear lays out in physical pixels. */
        ratio = ui_get_pixel_size(win, ren, &px_w, &px_h);
        ui_scale = ratio * UI_DENSITY;
        if (ui_scale != style_scale) {
            nk_style_default(ctx);
            mp_theme_apply(ctx, ui_scale, &theme);
            ui_select_font(ctx, ratio, font_1x, font_2x);
            style_scale = ui_scale;
        }

        SDL_Event evt;
        nk_input_begin(ctx);
        while (SDL_PollEvent(&evt)) {
            int consumed = 0;

            /* Recomputed per event: Esc can close a modal mid-batch. */
            modal_active = save_modal_open || finder_open || radio_open ||
                file_browser_is_open(browser);

            /* A click is a pointer gesture, so it drops keyboard focus: the
             * ring should not linger on a button the mouse did not pick. */
            if (evt.type == SDL_MOUSEBUTTONDOWN)
                buttons.focus = UI_TAB_NONE;
            if (evt.type == SDL_MOUSEMOTION)
                mouse_ms = SDL_GetTicks(); /* shows fullscreen controls */

            if (evt.type == SDL_QUIT) {
                running = 0;
            } else if (evt.type == SDL_DROPFILE) {
                /* SDL owns the path string: copy each one, then free it. */
                if (evt.drop.file) {
                    if (ui_drop_push(&drops, &drop_count, &drop_cap,
                                     evt.drop.file) != 0)
                        SDL_Log("drop queue allocation failed; file skipped");
                    SDL_free(evt.drop.file);
                }
            } else if (!modal_active && evt.type == SDL_KEYDOWN &&
                       !evt.key.repeat &&
                       evt.key.keysym.scancode == SDL_SCANCODE_F11) {
                consumed = 1;
                viz_set_fullscreen(win, !win_fullscreen(win));
            } else if (evt.type == SDL_KEYDOWN && !evt.key.repeat &&
                       evt.key.keysym.scancode == SDL_SCANCODE_ESCAPE) {
                /* Esc closes the newest modal first, then the browser, then
                 * the window. */
                if (win_fullscreen(win)) {
                    /* Esc leaves fullscreen first, then behaves as before. */
                    viz_set_fullscreen(win, 0);
                } else if (save_modal_open) {
                    save_modal_open = 0;
                    SDL_StopTextInput();
                } else if (finder_open) {
                    finder_cancel(finder);
                    finder_open = 0;
                    SDL_StopTextInput();
                } else if (radio_open) {
                    radio_search_cancel(radio);
                    radio_open = 0;
                    SDL_StopTextInput();
                } else if (file_browser_is_open(browser))
                    file_browser_close(browser);
                else
                    running = 0;
            } else if (!modal_active && evt.type == SDL_KEYDOWN &&
                       !evt.key.repeat &&
                       evt.key.keysym.scancode == SDL_SCANCODE_TAB) {
                /* Tab walks the converted buttons in reading order and wraps.
                 * Consumed so Nuklear's edit fields never see it; the modal
                 * gate above keeps Tab in text entry while a dialog is up. */
                consumed = 1;
                if (win_fullscreen(win)) {
                    /* Fullscreen draws only its own view and Fullscreen
                     * button, so that is the one slot Tab can land on. */
                    buttons.focus = UI_TAB_FULLSCREEN;
                } else {
                    buttons.focus++;
                    /* Fullscreen's button is only drawn on the Visualizer tab;
                     * skip its slot elsewhere so Tab never stalls on an
                     * invisible button. */
                    if (buttons.focus == UI_TAB_FULLSCREEN && bottom_tab != 1)
                        buttons.focus++;
                    if (buttons.focus >= UI_TAB_LAST)
                        buttons.focus = UI_TAB_OPEN;
                }
            } else if (!modal_active && evt.type == SDL_KEYDOWN &&
                       evt.key.repeat &&
                       (evt.key.keysym.scancode == SDL_SCANCODE_RETURN ||
                        evt.key.keysym.scancode == SDL_SCANCODE_KP_ENTER)) {
                /* Each Enter repeat adds a key edge in Nuklear, so a held Enter
                 * would re-fire the focused transport button. Dropped here; the
                 * modal gate keeps repeats flowing into a dialog's text entry. */
                consumed = 1;
            } else if (!modal_active && evt.type == SDL_KEYDOWN &&
                       evt.key.keysym.scancode == SDL_SCANCODE_LEFT) {
                pending_seek -= 5.0;
            } else if (!modal_active && evt.type == SDL_KEYDOWN &&
                       evt.key.keysym.scancode == SDL_SCANCODE_RIGHT) {
                pending_seek += 5.0;
            } else if (!modal_active && evt.type == SDL_KEYDOWN &&
                       evt.key.keysym.scancode == SDL_SCANCODE_SPACE) {
                /* Space/up/down are global: consumed so Nuklear never sees
                 * them. Space toggles once per press; up/down repeat so a held
                 * key ramps the volume. A text field needs these keys, so the
                 * modal gate above skips the whole block. */
                consumed = 1;
                if (!evt.key.repeat)
                    playback_toggle();
            } else if (!modal_active && evt.type == SDL_KEYDOWN &&
                       evt.key.keysym.scancode == SDL_SCANCODE_UP) {
                consumed = 1;
                playback_adjust_volume(5);
            } else if (!modal_active && evt.type == SDL_KEYDOWN &&
                       evt.key.keysym.scancode == SDL_SCANCODE_DOWN) {
                consumed = 1;
                playback_adjust_volume(-5);
            } else if (evt.type == SDL_WINDOWEVENT &&
                       (evt.window.event == SDL_WINDOWEVENT_RESIZED ||
                        evt.window.event == SDL_WINDOWEVENT_SIZE_CHANGED ||
                        evt.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED)) {
                /* Refresh now so later events in this batch are scaled with
                 * the new backing ratio; the top of the next frame re-derives
                 * ui_scale and reapplies the style. */
                ratio = ui_get_pixel_size(win, ren, &px_w, &px_h);
            }
            ui_scale_mouse_event(&evt, ratio);
            if (!consumed)
                ui_handle_event(&evt);
        }
        nk_input_end(ctx);

        /* A drop supersedes the browser and appends in arrival order. */
        if (drop_count > 0) {
            int i;

            file_browser_close(browser);
            for (i = 0; i < drop_count; i++)
                playlist_add(pl, drops[i]);
            ui_drop_free_all(drops, drop_count);
            drops = NULL;
            drop_count = 0;
            drop_cap = 0;
        }

        PlaybackStatus st;
        char curbuf[16];
        char totbuf[16];
        char volbuf[32];
        char title[1280];
        char chbuf[16];
        char bitsbuf[16];
        char ratebuf[24];
        char nowbuf[1024]; /* station (up to 512) + ": " + title (up to 255) */
        const char *chips[4];
        int nchips = 0;
        enum mp_play_state play_ps;
        const char *base;
        float progress;
        double shown;
        int browser_open;
        int panel_actions = PL_ACTION_NONE;
        int dock_open;

        browser_open = file_browser_is_open(browser);
        modal_active = save_modal_open || finder_open || radio_open ||
            browser_open;

        /* One dt per frame for the easing and the theme clock, clamped so a
         * stalled window (a drag, a resize) cannot jump an animation to its
         * end. */
        {
            Uint64 now = SDL_GetPerformanceCounter();
            double span = (double)(now - last_ticks) /
                          (double)SDL_GetPerformanceFrequency();

            last_ticks = now;
            if (span > 0.1)
                span = 0.1;
            buttons.opt.dt = (float)span;
            mp_theme_tick(&theme, buttons.opt.dt);
        }
        buttons.opt.focus_slot = buttons.focus;

        /* Fullscreen is read from the window every frame, so a window-manager
         * exit is seen too. The visual is only fed while it is on screen. */
        const int fs_now = win_fullscreen(win);
        if (vview)
            viz_view_update(vview, &vs, buttons.opt.dt,
                            fs_now || bottom_tab == 1, theme.reduce_motion);

        /* Coalesce arrow-key repeats into one decoder rebuild per frame; this
         * runs before the status fetch so the label reflects the new position
         * immediately. */
        if (pending_seek != 0.0) {
            playback_seek_relative(pending_seek);
            pending_seek = 0.0;
        }

        playback_get_status(&st);

        /* EOF is consumed by this read; advance before the label is built so
         * the frame shows the next track rather than the finished one. */
        if (st.finished) {
            playlist_track_finished(pl);
            playback_get_status(&st);
        }

        /* A Stop or failed load while dragging must not leave a stale preview. */
        if (!st.has_track)
            seek_dragging = 0;

        /* While dragging the label previews the target. The label is laid out
         * before the bar in the same frame, so the preview is one frame old at
         * most, which is imperceptible. */
        shown = seek_dragging && st.duration > 0.0
            ? (double)seek_preview * st.duration
            : st.position;

        if (st.has_track && st.is_live) {
            /* No length: elapsed time since the stream opened, and LIVE. */
            int cur = (int)st.position;

            if (cur < 0)
                cur = 0;
            snprintf(curbuf, sizeof curbuf, "%d:%02d", cur / 60, cur % 60);
            snprintf(totbuf, sizeof totbuf, "LIVE");
        } else if (st.has_track) {
            int cur = (int)shown;
            int dur = (int)st.duration;
            if (cur < 0)
                cur = 0;
            if (cur > dur)
                cur = dur;
            snprintf(curbuf, sizeof curbuf, "%d:%02d", cur / 60, cur % 60);
            snprintf(totbuf, sizeof totbuf, "%d:%02d", dur / 60, dur % 60);
        } else {
            snprintf(curbuf, sizeof curbuf, "--:--");
            snprintf(totbuf, sizeof totbuf, "--:--");
        }

        progress = st.duration > 0.0 ? (float)(st.position / st.duration) : 0.0f;
        if (progress < 0.0f)
            progress = 0.0f;
        if (progress > 1.0f)
            progress = 1.0f;

        snprintf(volbuf, sizeof volbuf, "%d%%", st.volume_percent);

        base = "";
        if (st.has_track) {
            const char *slash = strrchr(st.name, '/');
            base = slash ? slash + 1 : st.name;
            if (!st.is_live && st.now_playing[0])
                base = st.now_playing; /* embedded tags beat the filename */
            if (st.is_live) {
                /* A stream's URL means little to a reader: show the station,
                 * and the song on it once the server has sent one. */
                const char *label = playlist_label_at(pl, playlist_current(pl));

                base = label ? label : st.name;
                if (st.now_playing[0]) {
                    snprintf(nowbuf, sizeof nowbuf, "%s: %s", base,
                             st.now_playing);
                    base = nowbuf;
                }
            }
        }

        /* The visual names the track; with nothing loaded it says so. */
        const char *viz_title = st.has_track ? base : "Nothing playing";

        /* Header chips: the same decoded fields as before, one chip each. */
        if (st.has_track) {
            if (st.codec[0])
                chips[nchips++] = st.codec;
            if (st.bits_per_sample > 0) {
                snprintf(bitsbuf, sizeof bitsbuf, "%d-bit",
                         st.bits_per_sample);
                chips[nchips++] = bitsbuf;
            }
            snprintf(ratebuf, sizeof ratebuf, "%d Hz", st.sample_rate);
            chips[nchips++] = ratebuf;

            if (st.channels == 1)
                snprintf(chbuf, sizeof chbuf, "mono");
            else if (st.channels == 2)
                snprintf(chbuf, sizeof chbuf, "stereo");
            else
                snprintf(chbuf, sizeof chbuf, "%d ch", st.channels);
            chips[nchips++] = chbuf;
        }

        if (st.state == MP_PLAYING)
            play_ps = MP_PS_PLAYING;
        else if (st.state == MP_PAUSED)
            play_ps = MP_PS_PAUSED;
        else
            play_ps = MP_PS_STOPPED;

        /* The OS renders the title, so the em dash is safe here (the default
         * Nuklear font has no glyph for it). Only update on change. */
        if (base[0])
            snprintf(title, sizeof title, "%s — %s", base, APP_DISPLAY_NAME);
        else
            snprintf(title, sizeof title, "%s", APP_DISPLAY_NAME);
        if (strcmp(title, window_title) != 0) {
            SDL_SetWindowTitle(win, title);
            snprintf(window_title, sizeof window_title, "%s", title);
        }

        if (!fs_now) {
            /* The root window is the frame itself, so hide its fill here (not in
             * the shared style) to let the backdrop show through. Panels and
             * dialogs drawn inside keep their surface. */
            nk_style_push_style_item(ctx, &ctx->style.window.fixed_background,
                                     nk_style_item_hide());
            float header_y = 0.0f;

            if (nk_begin(ctx, "aldrem",
                         nk_rect(0, 0, (float)px_w, (float)px_h),
                         NK_WINDOW_NO_SCROLLBAR))
            {
                /* Everything lays out inside the centred column; the window and
                 * the backdrop still cover the whole frame. */
                struct nk_rect col = ui_column(nk_window_get_content_region(ctx),
                                               ui_scale);

                /* header: Open button + status; inert while a dialog is up. The
                 * right cell is left blank for the level meter overlay. */
                header_y = nk_window_get_content_region(ctx).y;
                nk_layout_row_template_begin(ctx, mp_s(UI_VU_H, ui_scale));
                nk_layout_row_template_push_static(ctx, mp_s(90.0f, ui_scale));
                nk_layout_row_template_push_dynamic(ctx);
                nk_layout_row_template_push_static(ctx,
                                                   mp_s(UI_VU_RESERVE, ui_scale));
                nk_layout_row_template_end(ctx);
                if (mp_button(ctx, ui_scale, &theme, "Open", MP_BTN_PRIMARY,
                              MP_ICON_PLAY, UI_TAB_OPEN,
                              browser && !modal_active, &buttons.open,
                              &buttons.opt)) {
                    browser_list_mode = 0;
                    file_browser_open(browser,
                                      st.has_track && !st.is_live ? st.name : NULL);
                }
                if (st.error[0])
                    mp_error_panel(ctx, ui_scale, &theme, st.error);
                else
                    mp_status_row(ctx, ui_scale, &theme,
                                  st.has_track ? base : NULL, chips, nchips,
                                  play_ps);

                /* The dock holds time, seek, transport and volume; its content
                 * height is the four rows plus the three 4 pt gaps between them.
                 * The rows only draw when the group opened, and mp_dock_end must
                 * follow only when it did: a skipped begin never opened the group
                 * or pushed the group styles, so an unconditional end would pop
                 * an empty stack and close a group that was never begun. */
                dock_open = mp_dock_begin(ctx, ui_scale, col,
                    mp_s(157.0f, ui_scale) + 3.0f * mp_s(4.0f, ui_scale),
                    &theme);
                if (dock_open) {
                    double seek = 0.0;

                    if (ui_transport_panel(ctx, ui_scale, &theme, &st, pl,
                                           modal_active,
                                           st.has_track ? base : NULL,
                                           curbuf, totbuf, progress,
                                           volbuf, &seek_dragging,
                                           &seek_preview, &buttons, &seek))
                        playback_seek(seek);
                }

                /* The playlist band sits below the dock, in the same column, and
                 * takes whatever height is left. Only touched once the dock
                 * closed: mp_dock_end restores the shared style before it draws. */
                if (dock_open)
                    mp_dock_end(ctx);
                nk_layout_row_dynamic(ctx, mp_s(4.0f, ui_scale), 1);

                /* Playlist / Visualizer tabs: one row, two equal cells. */
                nk_layout_row_dynamic(ctx,
                    mp_s(mp_button_height(MP_BTN_NEUTRAL), ui_scale), 2);
                if (mp_button(ctx, ui_scale, &theme, "Playlist",
                              bottom_tab == 0 ? MP_BTN_PRIMARY : MP_BTN_NEUTRAL,
                              MP_ICON_PLAY, UI_TAB_SHOW_PL, !modal_active,
                              &buttons.tab_pl, &buttons.opt) && bottom_tab != 0) {
                    bottom_tab = 0;
                    vs_dirty = 1;
                    vs_dirty_ms = SDL_GetTicks();
                }
                if (mp_button(ctx, ui_scale, &theme, "Visualizer",
                              bottom_tab == 1 ? MP_BTN_PRIMARY : MP_BTN_NEUTRAL,
                              MP_ICON_PLAY, UI_TAB_SHOW_VIZ, !modal_active,
                              &buttons.tab_viz, &buttons.opt) && bottom_tab != 1) {
                    bottom_tab = 1;
                    vs_dirty = 1;
                    vs_dirty_ms = SDL_GetTicks();
                }

                if (bottom_tab == 0) {
                    panel_actions = ui_playlist_panel(pl, ctx, ui_scale,
                                                      modal_active, finder != NULL,
                                                      radio != NULL && net_available(),
                                                      &theme, st.has_track);
                } else {
                    int vflags = ui_viz_panel(ctx, ui_scale, &theme, vview, &vs,
                                              viz_title, !modal_active,
                                              &buttons.opt, UI_TAB_FULLSCREEN);
                    if (vflags & VIZ_CTRL_CHANGED) {
                        vs_dirty = 1;
                        vs_dirty_ms = SDL_GetTicks();
                    }
                    if (vflags & VIZ_CTRL_FULLSCREEN)
                        viz_set_fullscreen(win, 1);
                }
            }
            nk_end(ctx);
            nk_style_pop_style_item(ctx);

            /* Meter overlay sits above the main window, pinned to the frame's top
             * right. It stays live while a dialog is up; only its toggle is gated. */
            ui_vu_overlay(ctx, ui_scale, &theme, (float)px_w, header_y,
                          &meter_style, &buttons, &st, !modal_active);
        }
        if (fs_now && vview) {
            int fs_flags = ui_fullscreen_view(ctx, ui_scale, &theme,
                vview, &vs, viz_title, (float)px_w, (float)px_h,
                SDL_GetTicks() - mouse_ms < 3000, &buttons.opt,
                UI_TAB_FULLSCREEN);
            if (fs_flags & VIZ_CTRL_CHANGED) {
                vs_dirty = 1;
                vs_dirty_ms = SDL_GetTicks();
            }
            if (fs_flags & VIZ_CTRL_FULLSCREEN)
                viz_set_fullscreen(win, 0);
        }

        /* Toolbar consequences run after the main window closes so dialogs are
         * never opened from inside another window's draw. */
        if (panel_actions & PL_ACTION_OPEN_LIST) {
            browser_list_mode = 1;
            file_browser_open_for(browser,
                                  st.has_track && !st.is_live ? st.name : NULL,
                                  playlist_ext_supported, "Open playlist");
        }
        if (panel_actions & PL_ACTION_SAVE_AS) {
            ui_save_path_default(save_path, sizeof save_path);
            save_err[0] = '\0';
            save_focus = 1;
            save_modal_open = 1;
            SDL_StartTextInput();
        }
        if (panel_actions & PL_ACTION_RADIO) {
            radio_msg[0] = '\0';
            /* Drop the rows' stale selection so Play cannot act on a row
             * left over from the last time the dialog was open. */
            ui_radio_reset_rows(radio_checked, &radio_sel, &radio_last_click);
            radio_focus = 1;
            radio_open = 1;
            radio_just_opened = 1;
            SDL_StartTextInput();
        }
        if (panel_actions & PL_ACTION_FIND) {
            const char *home = getenv("HOME");

            /* Remember the last folder for the session; default to $HOME. */
            if (finder_root[0] == '\0')
                snprintf(finder_root, sizeof finder_root, "%s",
                         home && home[0] ? home : "/");
            finder_msg[0] = '\0';
            finder_focus = 1;
            finder_open = 1;
            SDL_StartTextInput();
        }

        /* Drawn as a second window after the main layout, which is what makes
         * "disable the main controls while open" sufficient to stop clicks
         * leaking through to the seek bar and transport. */
        if (browser_open && browser) {
            char chosen[4096];

            if (file_browser_draw(browser, ctx, ui_scale, &theme,
                                  buttons.opt.dt, (float)px_w, (float)px_h,
                                  chosen, sizeof chosen) == 1) {
                if (browser_list_mode) {
                    char err[256];

                    /* Open list replaces the queue and plays nothing. */
                    if (playlist_load_file(pl, chosen, err, sizeof err) != 0)
                        SDL_Log("playlist_load_file failed: %s", err);
                } else {
                    playlist_add(pl, chosen);
                }
            }
        }

        /* Same layering rule for the Save-as dialog: it is drawn last, above
         * the main window and the playlist. */
        if (save_modal_open) {
            if (!ui_save_modal(ctx, ui_scale, (float)px_w, (float)px_h, pl,
                               save_path, sizeof save_path,
                               save_err, sizeof save_err, &save_focus)) {
                save_modal_open = 0;
                SDL_StopTextInput();
            }
        }

        /* Find-audio scans a slice per frame, then draws over the main window
         * like the other dialogs. Closing cancels the walk. */
        if (finder_running(finder))
            finder_step(finder, 256);
        if (finder_open) {
            if (!ui_finder_modal(ctx, ui_scale, (float)px_w, (float)px_h,
                                 finder, pl, finder_root, sizeof finder_root,
                                 finder_checked, &finder_focus,
                                 finder_msg, sizeof finder_msg)) {
                finder_cancel(finder);
                finder_open = 0;
                SDL_StopTextInput();
            }
        }

        /* Radio polls its worker thread each frame; the dialog only reads. */
        if (radio_open) {
            /* The click that opened the dialog is still pending in Nuklear's
             * input; without this it lands on whatever widget sits under the
             * cursor inside the centred dialog. Clear it for this frame. */
            if (radio_just_opened) {
                nk_input_begin(ctx);
                nk_input_end(ctx);
                radio_just_opened = 0;
            }
            if (!ui_radio_modal(ctx, ui_scale, (float)px_w, (float)px_h, radio,
                                pl, radio_query, sizeof radio_query,
                                radio_checked, &radio_sel, &radio_searched,
                                &radio_focus, radio_msg, sizeof radio_msg,
                                &radio_last_click, &radio_last_click_ms,
                                &radio_mode, &theme)) {
                radio_search_cancel(radio);
                radio_open = 0;
                SDL_StopTextInput();
            }
        }

        /* Settings are written once the slider settles, not on every frame. */
        if (vs_dirty && SDL_GetTicks() - vs_dirty_ms > 500) {
            ui_save_viz(&vs, bottom_tab);
            vs_dirty = 0;
        }

        mp_theme_backdrop(ren, px_w, px_h, &theme);
        nk_sdl_render(NK_ANTI_ALIASING_ON);
        SDL_RenderPresent(ren);
    }

    /* Final autosave before the engine and SDL go away; the playlist only
     * touches playback_stop/load, both of which need a live engine. */
    if (vs_dirty)
        ui_save_viz(&vs, bottom_tab);
    ui_drop_free_all(drops, drop_count);
    playlist_destroy(pl);

    /* Join the decoder thread and close the device before tearing down
     * SDL/Nuklear; otherwise macOS complains about an open audio device. */
    radio_search_free(radio);
    finder_free(finder);
    file_browser_destroy(browser);
    playback_shutdown();
    nk_sdl_shutdown();
    mp_theme_shutdown(&theme);
    viz_view_destroy(vview);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
