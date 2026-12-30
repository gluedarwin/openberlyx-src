#ifndef OB_DRAW_H
#define OB_DRAW_H
#include "kernel/native.h"
typedef uint32_t Color;
enum { NORMAL, BOLD, BODY, TITLE, MONO };
enum { WHITE = 0xffffff, RED = 0xe45159, GREEN = 0x059973 };
extern Color bg, ink, muted, side, stroke, accent, tint;
void web_bitmap(int, int, int, int, int, int, int, int, const Color *);
void clear_screen(void);
void present(void);
void cursor(void);
void box(int x, int y, int w, int h, Color c);
void roundbox(int x, int y, int w, int h, int radius, Color c);
void frost(int x, int y, int w, int h, int radius, Color color, int opacity);
void glass(int x, int y, int w, int h, int radius, Color c, int opacity);
void icon(int id, int x, int y, int size);
enum {
#define GLYPH(name, filename) SYMBOL_##name,
#include "desktop/symbols.def"
#undef GLYPH
    SYMBOL_COUNT
};
void symbol(int id, int x, int y, int size, Color color);
int string_width(int style, const char *s);
int label(int x, int y, int style, Color c, const char *s);
void center(int x, int y, int style, Color c, const char *s);
void cut(int x, int y, int w, int style, Color c, const char *s);
void button(int x, int y, int w, const char *s, int action, bool highlight);
void hit(int x, int y, int w, int h, int action);
bool over(int x, int y, int w, int h);
#endif
