/* dialogs.h - the Save-as and Find-audio dialogs. */
#ifndef UI_DIALOGS_H
#define UI_DIALOGS_H

#include "ui_common.h"

#include "../finder.h"

int ui_save_modal(struct nk_context *ctx, float scale, float screen_w,
    float screen_h, Playlist *pl, char *path, size_t pathlen,
    char *err, size_t errlen, int *focus);

int ui_finder_modal(struct nk_context *ctx, float scale, float screen_w,
    float screen_h, Finder *fd, Playlist *pl, char *root, size_t rootlen,
    unsigned char *checked, int *focus, char *msg, size_t msglen);
#endif
