/* meter.h - the level meter band pinned to the frame's top-right corner. */
#ifndef UI_METER_H
#define UI_METER_H

#include <SDL.h>

#include "ui_common.h"

#include "../playback.h"
#include "../settings.h"

/* Level meter band width, its meter cell, the header row height it matches
 * and the margin; main.c reserves UI_VU_RESERVE on the header's right. */
#define UI_VU_W        240.0f /* meter plus toggle, logical px */
#define UI_VU_METER_W 160.0f
#define UI_VU_H        46.0f  /* matches the header row it sits in */
#define UI_VU_MARGIN   16.0f
#define UI_VU_RESERVE (UI_VU_W + UI_VU_MARGIN)

void ui_vu_overlay(struct nk_context *ctx, float scale, struct MpTheme *th,
    float frame_w, float top_y, MeterStyle *style, struct UiButtons *ub,
    const PlaybackStatus *st, int enabled);
#endif
