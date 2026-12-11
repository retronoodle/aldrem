/* viz_panel.h - the Visualizer band and its fullscreen view. */
#ifndef UI_VIZ_PANEL_H
#define UI_VIZ_PANEL_H

#include "ui_common.h"

#include "../viz.h"
#include "../visualizer.h"

void ui_save_viz(const VizSettings *s, int bottom_tab);

int ui_viz_panel(struct nk_context *ctx, float scale, const struct MpTheme *th,
    VizView *v, VizSettings *s, const char *title, int enabled,
    const struct MpButtonOpts *opt, int fs_slot);

int ui_fullscreen_view(struct nk_context *ctx, float scale,
    const struct MpTheme *th, VizView *v, VizSettings *s, const char *title,
    float w, float h, int show_controls, const struct MpButtonOpts *opt,
    int fs_slot);
#endif
