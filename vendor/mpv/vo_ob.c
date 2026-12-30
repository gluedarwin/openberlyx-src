// SPDX-License-Identifier: GPL-2.0-or-later
#include "video/mp_image.h"
#include "vo.h"
#include <unistd.h>
static int init(struct vo *vo) {
    return syscall(0x4f64, 0, 0, 0, 0) < 0 ? -1 : 0;
}
static int query(struct vo *vo, int fmt) {
    return fmt == IMGFMT_BGR0;
}
static int configure(struct vo *vo, struct mp_image_params *p) {
    vo->dwidth = p->w;
    vo->dheight = p->h;
    return 0;
}
static void display(struct vo *vo, mp_image_t *im) {
    if (im) {
        syscall(0x4f64, im->planes[0], im->w, im->h, im->stride[0]);
        talloc_free(im);
    }
}
static void done(struct vo *vo) {
    syscall(0x4f64, 0, 0, 0, 0);
}
static void flip(struct vo *vo) {}
static int control(struct vo *vo, uint32_t request, void *data) {
    return VO_NOTIMPL;
}
const struct vo_driver video_out_ob = {.description = "OpenBerlyx terminal surface",
                                       .name = "ob",
                                       .preinit = init,
                                       .query_format = query,
                                       .reconfig = configure,
                                       .control = control,
                                       .draw_image = display,
                                       .flip_page = flip,
                                       .uninit = done};
