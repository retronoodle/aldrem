/* meter.c - the level meter band pinned to the frame's top-right corner.
 * See meter.h. */
#include "meter.h"

#include "../playback.h"
#include "../settings.h"

/* Level meter pinned to the top-right corner of the frame. It is its own
 * window so it ignores the centred column; the header row reserves the same
 * width on its right (UI_VU_RESERVE) so the status text stops short of it.
 * The UI_VU_* sizes live in meter.h, which main.c reads for that reservation. */

void
ui_vu_overlay(struct nk_context *ctx, float scale, struct MpTheme *th,
    float frame_w, float top_y, MeterStyle *style, struct UiButtons *ub,
    const PlaybackStatus *st, int enabled)
{
    float w = mp_s(UI_VU_W, scale), h = mp_s(UI_VU_H, scale);
    float margin = mp_s(UI_VU_MARGIN, scale);
    struct nk_rect r = nk_rect(frame_w - w - margin, top_y, w, h);
    struct MpVuLevels lv;
    int needle = *style == METER_NEEDLE;

    lv.peak_l = st->level_peak_l;
    lv.peak_r = st->level_peak_r;
    lv.rms_l = st->level_rms_l;
    lv.rms_r = st->level_rms_r;

    /* Transparent, unpadded window: only the meter and toggle show. Pushes
     * are popped after nk_end whether or not the window opened. */
    nk_style_push_style_item(ctx, &ctx->style.window.fixed_background,
                             nk_style_item_color(nk_rgba(0, 0, 0, 0)));
    nk_style_push_vec2(ctx, &ctx->style.window.padding, nk_vec2(0.0f, 0.0f));
    nk_style_push_vec2(ctx, &ctx->style.window.spacing, nk_vec2(0.0f, 0.0f));

    if (nk_begin(ctx, "vu", r, NK_WINDOW_NO_SCROLLBAR)) {
        nk_layout_row_template_begin(ctx, h);
        nk_layout_row_template_push_static(ctx, mp_s(UI_VU_METER_W, scale));
        nk_layout_row_template_push_dynamic(ctx);
        nk_layout_row_template_end(ctx);

        mp_vu_meter(ctx, scale, th, needle, &lv, ub->opt.dt, &ub->meter);
        if (mp_button(ctx, scale, th, needle ? "Needle" : "LED",
                      MP_BTN_NEUTRAL, MP_ICON_PLAY, UI_TAB_VU, enabled,
                      &ub->vu, &ub->opt)) {
            *style = needle ? METER_LED : METER_NEEDLE;
            if (settings_set_meter_style(*style) != 0)
                SDL_Log("settings: cannot save meter style");
        }
    }
    nk_end(ctx);

    nk_style_pop_vec2(ctx);
    nk_style_pop_vec2(ctx);
    nk_style_pop_style_item(ctx);
}
