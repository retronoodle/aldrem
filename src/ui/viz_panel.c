/* viz_panel.c - the Visualizer band and its fullscreen view. See
 * viz_panel.h. */
#include "viz_panel.h"

#include <SDL.h>
#include "../settings.h"
#include "../visualizer.h"
#include "../viz.h"

/* Persists the visualizer settings and the active bottom tab. */
void
ui_save_viz(const VizSettings *s, int bottom_tab)
{
    int bad = 0;

    bad |= settings_set_int("viz_mode", s->mode) != 0;
    bad |= settings_set_int("viz_gain", s->gain_pct) != 0;
    bad |= settings_set_int("viz_smooth", s->smooth_pct) != 0;
    bad |= settings_set_int("viz_bars", s->bars) != 0;
    bad |= settings_set_int("viz_hue", s->hue_pct) != 0;
    bad |= settings_set_int("active_tab", bottom_tab) != 0;
    if (bad)
        SDL_Log("settings: cannot save visualizer settings");
}

/* The Visualizer tab in the lower band: the visual, then its controls. Returns
 * the VIZ_CTRL_* bits for the caller to act on. */
int
ui_viz_panel(struct nk_context *ctx, float scale, const struct MpTheme *th,
    VizView *v, VizSettings *s, const char *title, int enabled,
    const struct MpButtonOpts *opt, int fs_slot)
{
    float row_h = mp_s(PL_ROW_H, scale);
    float canvas_h;

    if (!v) {
        nk_layout_row_dynamic(ctx, row_h, 1);
        mp_label_muted(ctx, th, "Visualizer unavailable", NK_TEXT_LEFT);
        return 0;
    }
    canvas_h = ui_list_height(ctx, scale, row_h)
        - viz_view_controls_height(ctx, scale) - mp_s(4.0f, scale);
    if (canvas_h < mp_s(120.0f, scale))
        canvas_h = mp_s(120.0f, scale);
    nk_layout_row_dynamic(ctx, canvas_h, 1);
    viz_view_draw(ctx, th, v, s, title);
    return viz_view_controls(ctx, scale, th, v, s, fs_slot, enabled, opt);
}

/* Fullscreen: the visual fills the window and carries the track name. The
 * controls float along the bottom while the pointer is moving. */
int
ui_fullscreen_view(struct nk_context *ctx, float scale, const struct MpTheme *th,
    VizView *v, VizSettings *s, const char *title, float w, float h,
    int show_controls, const struct MpButtonOpts *opt, int fs_slot)
{
    const float margin = mp_s(16.0f, scale);
    int flags = 0;

    nk_style_push_style_item(ctx, &ctx->style.window.fixed_background,
                             nk_style_item_hide());
    nk_style_push_vec2(ctx, &ctx->style.window.padding, nk_vec2(0.0f, 0.0f));
    nk_style_push_vec2(ctx, &ctx->style.window.spacing, nk_vec2(0.0f, 0.0f));
    if (nk_begin(ctx, "vizfull", nk_rect(0.0f, 0.0f, w, h),
                 NK_WINDOW_NO_SCROLLBAR)) {
        nk_layout_row_dynamic(ctx, h, 1);
        viz_view_draw(ctx, th, v, s, title);
    }
    nk_end(ctx);
    nk_style_pop_vec2(ctx);
    nk_style_pop_vec2(ctx);
    nk_style_pop_style_item(ctx);

    if (show_controls) {
        const float pad = mp_s(12.0f, scale);
        const float ch = viz_view_controls_height(ctx, scale) + 2.0f * pad;
        struct nk_rect r = nk_rect(margin, h - ch - margin,
                                   w - 2.0f * margin, ch);

        nk_style_push_style_item(ctx, &ctx->style.window.fixed_background,
            nk_style_item_color(mp_col_alpha(th->surface, 235)));
        nk_style_push_vec2(ctx, &ctx->style.window.padding,
                           nk_vec2(pad, pad));
        if (nk_begin(ctx, "vizctl", r, NK_WINDOW_NO_SCROLLBAR))
            flags = viz_view_controls(ctx, scale, th, v, s, fs_slot, 1, opt);
        nk_end(ctx);
        nk_style_pop_vec2(ctx);
        nk_style_pop_style_item(ctx);
    }
    return flags;
}
