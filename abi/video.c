// Single foreground terminal video surface. Copy user pixels into owned
// memory at submission, never retain a pointer into a changing address space.
#include "desktop/draw.h"
#include "internal.h"
static Color frame[960 * 540];
static int fw_px, fh_px, surface = -1;
void video_done(void) {
    if (surface != cli_session)
        return;
    surface = -1;
    fw_px = fh_px = 0;
    dirty = true;
}
long video_present(U ptr, U width, U height, long stride) {
    if (cli_session >= CLI_COUNT || task != processes + cli_session || task->daemon ||
        (surface >= 0 && surface != cli_session))
        return -1;
    if (!ptr) {
        video_done();
        return 0;
    }
    if (!width || !height || width > 4096 || height > 4096 ||
        (stride > -(long)(width * 4) && stride < (long)(width * 4)) || stride > 65536 ||
        stride < -65536)
        return -22;
    int w = width, h = height;
    if (w > 960) {
        h = MAX(1, h * 960 / w);
        w = 960;
    }
    if (h > 540) {
        w = MAX(1, w * 540 / h);
        h = 540;
    }
    surface = cli_session;
    static Color row[4096];
    for (int y = 0; y < h; y++) {
        if (from_user(row, ptr + (y * height / h) * stride, width * 4))
            return -14;
        for (int x = 0; x < w; x++)
            frame[y * w + x] = row[x * width / w] | 0xff000000;
    }
    if (!fw_px)
        logline(fmt("OB video %d x %d", w, h));
    fw_px = w;
    fh_px = h;
    dirty = true;
    return 0;
}
bool video_draw(int x, int y, int w, int h) {
    if (surface != cli_session || !fw_px || !fh_px || w <= 0 || h <= 0)
        return false;
    int dw = MIN(w, h * fw_px / fh_px), dh = MIN(h, w * fh_px / fw_px);
    if (!dw || !dh)
        return false;
    x += (w - dw) / 2;
    y += (h - dh) / 2;
    web_bitmap(x, y, dw, dh, y, y + dh, fw_px, fh_px, frame);
    return true;
}
