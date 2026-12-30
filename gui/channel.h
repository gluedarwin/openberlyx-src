#ifndef OB_CHANNEL_H
#define OB_CHANNEL_H
enum {
    OB_PRESENT = 0x4f42,
    OB_MEASURE,
    OB_LUMA_LOG,
    MAX_DRAW = 1024,
    DRAW_BOX = 1,
    DRAW_TEXT,
    DRAW_ICON
};
typedef struct {
    int kind, x, y, w, h, color, aux;
    char text[120];
} Draw;
typedef struct {
    int kind, w, h, x, y, code, flags, mask, accent;
    char text[12];
} Event;
#endif
