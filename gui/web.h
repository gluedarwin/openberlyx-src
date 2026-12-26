#ifndef OB_PAGE_H
#define OB_PAGE_H
enum { PAGE_IO = 0x4f55, SOURCE, RESOURCE, ENTITY, BITMAP, LINK, COMMIT, ERROR_LOG };
enum { WEB_RUNS = 6144, WEB_IMAGES = 12, WEB_PIXELS = 1024 * 1024 };
typedef struct {
    int kind, x, y, w, h, color, style, link;
    char text[256];
} WebRun;
#endif
