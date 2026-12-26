#ifndef OB_COMPOSITOR_H
#define OB_COMPOSITOR_H
#include "desktop/draw.h"
#include "desktop/motion.h"
uint64_t microseconds(void);
void pixel_copy(Color *dst, const Color *src, int pixels);
void display_begin(void);
void pointer_sample(void);
void display_content_damage(Rect r);
void display_idle(void);
Rect shell_damage(int width);
void display_start(Color *fb, int pitch, bool firmware);
unsigned frame_sleep(bool active);
void encode_pq(unsigned c[3]);
bool frame_due(bool active);
bool effects_low(void);
void display_poll(void);
void display_submit(Rect damage);
void display_cursor(void);
void display_stats(void (*emit)(const char *));
void display_update(Rect r, int sw, int sh);
void display_clear_layer(void);
void display_hint(Rect r);
void keep_canvas(void);
void shadow(int x, int y, int w, int h);
extern Color screen[], canvas[];
Color blend_linear(Color a, Color b, unsigned alpha);
int scroll_pixels(int id);
bool scroll_pending(void);
void scroll_reset(int id);
int browser_step(int rows);
int edit_step(int rows);
int shell_step(int rows);
void scroll_release(int speed);
void scroll_stop(void);
void scroll_impulse(int id, int amount);
bool scroll_frame(int dt);
void scroll_update(int id, int pixels);
void scroll_clip(int y, int bottom);
void scroll_unclip(void);
void shell_popup(void);
void popup_save(void);
bool popup_allowed(void);
bool layered_allowed(void);
bool keyboard_visible(void);
int menu_shift(void);
void widgets_save(int first);
void widgets_restore(int first, int id, int x, int y, int w, int h, int sw, int sh);
extern unsigned scene_rasters, scene_reuses, scene_culls, blur_hits, blur_misses;
#endif
