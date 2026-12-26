#include "desktop/apps.h"
#include "lvgl.h"
#include "src/draw/sw/lv_draw_sw_blend.h"
static lv_disp_drv_t driver;
static lv_disp_draw_buf_t fb;
static lv_disp_t *display;
static lv_area_t bounds;
static lv_draw_ctx_t *ctx;
static void flush(lv_disp_drv_t *d, const lv_area_t *a, lv_color_t *c) {
    (void)a;
    (void)c;
    lv_disp_flush_ready(d);
}
void lv_surface(uint32_t *buf, int w, int h) {
    if (!display) {
        lv_init();
        lv_disp_drv_init(&driver);
        driver.hor_res = 1920;
        driver.ver_res = 1080;
        lv_disp_draw_buf_init(&fb, buf, NULL, 1920 * 1080);
        driver.draw_buf = &fb;
        driver.flush_cb = flush;
        display = lv_disp_drv_register(&driver);
        lv_disp_enable_invalidation(display, false);
        _lv_refr_set_disp_refreshing(display);
        ctx = driver.draw_ctx;
        ctx->buf_area = &bounds;
        ctx->clip_area = &bounds;
        logline("LVGL widget display ready");
    }
    bounds = (lv_area_t){0, 0, w - 1, h - 1};
    ctx->buf = buf;
}
void lv_panel(int x, int y, int w, int h, int r, uint32_t color, int alpha) {
    if (w <= 0 || h <= 0 || alpha <= 0)
        return;
    lv_area_t a = {x, y, x + w - 1, y + h - 1};
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(color);
    d.radius = r;
    d.bg_opa = alpha;
    lv_draw_rect(ctx, &d, &a);
}

// Recycle LVGL controls by paint order. The view descriptions are rebuilt
// when their model changes. LVGL owns the widgets, styles and hit testing.
struct binding {
    lv_obj_t *obj;
    int action, owner;
};
static struct binding controls[512];
int target_count;
static int active;
static lv_obj_t *layer;
static uint64_t last_tick;
static void clicked(lv_event_t *e) {
    struct binding *b = lv_event_get_user_data(e);
    int *out = lv_event_get_param(e);
    *out = b->action;
}
static void place(lv_obj_t *obj, int x, int y, int w, int h) {
    // A single coordinate space is shared with the explicit surface layout.
    obj->coords = (lv_area_t){x, y, x + w - 1, y + h - 1};
}
void widgets_begin(void) {
    lv_tick_inc((uint32_t)(ticks - last_tick));
    last_tick = ticks;
    target_count = 0;
}
void widgets_reset(void) {
    target_count = 0;
}
void widgets_end(void) {
    for (int i = target_count; i < active; i++)
        lv_obj_add_flag(controls[i].obj, LV_OBJ_FLAG_HIDDEN);
    active = target_count;
}
static lv_obj_t *control(int x, int y, int w, int h, int id) {
    if (!layer) {
        layer = lv_layer_top();
        lv_obj_clear_flag(layer, LV_OBJ_FLAG_CLICKABLE);
    }
    if (target_count >= LEN(controls))
        return NULL;
    struct binding *b = &controls[target_count++];
    if (!b->obj) {
        b->obj = lv_btn_create(layer);
        lv_obj_add_event_cb(b->obj, clicked, LV_EVENT_CLICKED, b);
    }
    b->action = id;
    b->owner = 0;
    lv_obj_clear_flag(b->obj, LV_OBJ_FLAG_HIDDEN);
    place(b->obj, x, y, w, h);
    active = MAX(active, target_count);
    return b->obj;
}
void hit(int x, int y, int w, int h, int id) {
    control(x, y, w, h, id);
}
int widget_at(int x, int y, int *owner, bool click) {
    *owner = 0;
    if (!layer || !active)
        return 0;
    lv_point_t pt = {x, y};
    lv_obj_t *obj = lv_indev_search_obj(layer, &pt);
    if (!obj)
        return 0;
    for (int i = target_count - 1; i >= 0; i--)
        if (controls[i].obj == obj) {
            *owner = controls[i].owner;
            if (!click)
                return controls[i].action;
            int action = 0;
            lv_event_send(obj, LV_EVENT_CLICKED, &action);
            return action;
        }
    return 0;
}
void widget_transform(int first, int id, int x, int y, int w, int h, int sw, int sh,
                      bool interactive) {
    if (!interactive) {
        target_count = first;
        return;
    }
    for (int i = first; i < target_count; i++) {
        struct binding *b = &controls[i];
        b->owner = id;
        lv_area_t a = b->obj->coords;
        place(b->obj, x + a.x1 * w / sw, y + a.y1 * h / sh, lv_area_get_width(&a) * w / sw + 1,
              lv_area_get_height(&a) * h / sh + 1);
    }
}
void ui_text(int x, int y, int w, Color color, const char *str, const lv_font_t *font) {
    static lv_obj_t *text;
    if (!text) {
        text = lv_label_create(lv_scr_act());
        lv_label_set_long_mode(text, LV_LABEL_LONG_CLIP);
        lv_obj_set_size(text, 1920, 38);
    }
    lv_obj_set_style_text_font(text, font, 0);
    lv_obj_set_style_text_color(text, lv_color_hex(color), 0);
    place(text, x, y, w, 38);
    lv_label_set_text_static(text, str);
    lv_obj_redraw(ctx, text);
}
void ui_button(int x, int y, int w, int h, int r, const char *s, int id, Color fill, Color fg,
               int style) {
    lv_obj_t *obj = control(x, y, w, h, id);
    if (!obj)
        return;
    lv_obj_set_style_bg_color(obj, lv_color_hex(fill), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(obj, r, 0);
    lv_obj_set_style_border_width(obj, fill == side, 0);
    lv_obj_set_style_border_color(obj, lv_color_hex(stroke), 0);
    lv_obj_redraw(ctx, obj);
    center(x + w / 2, y + h / 2 + 6, style, fg, s);
}
void button(int x, int y, int w, const char *s, int id, bool selected) {
    Color fill = selected ? accent : side;
    ui_button(x, y, w, 40, 12, s, id, fill, selected ? WHITE : ink, BOLD);
    if (over(x, y, w, 40))
        glass(x, y, w, 40, 12, selected ? WHITE : accent, 32);
}
static void meter(lv_obj_t *o, int x, int y, int w, int h, int v, Color color) {
    place(o, x, y, w, h);
    lv_obj_set_style_bg_opa(o, 255, 0);
    lv_obj_set_style_radius(o, h / 2, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(stroke), 0);
    lv_obj_set_style_radius(o, h / 2, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(o, 255, LV_PART_INDICATOR);
    lv_bar_set_value(o, CLAMP(v, 0, 100), LV_ANIM_OFF);
    lv_obj_redraw(ctx, o);
}
void ui_slider(int x, int y, int w, int value, int id) {
    static lv_obj_t *sliders[2];
    lv_obj_t **p = &sliders[id == WARM];
    if (!*p) {
        *p = lv_slider_create(lv_scr_act());
        lv_obj_set_style_bg_opa(*p, 255, LV_PART_KNOB);
        lv_obj_set_style_radius(*p, LV_RADIUS_CIRCLE, LV_PART_KNOB);
        lv_obj_set_style_pad_all(*p, 5, LV_PART_KNOB);
    }
    lv_obj_set_style_bg_color(*p, lv_color_hex(accent), LV_PART_KNOB);
    meter(*p, x, y, w, 12, value, accent);
    hit(x - 14, y - 17, w + 28, 46, id);
}
void ui_bar(int x, int y, int w, int h, int v, Color c) {
    static lv_obj_t *bar;
    if (!bar)
        bar = lv_bar_create(lv_scr_act());
    meter(bar, x, y, w, h, v, c);
}

// The application models keep their UTF-8 input. A single-line textarea
// handles clipping, scrolling, placeholder and cursor on the current surface.
extern const char *shaped_text(const char *, int, lv_font_t **);
void ui_entry(int x, int y, int w, const char *value, const char *hint, int id, bool focus) {
    static lv_obj_t *field;
    if (!field) {
        field = lv_textarea_create(lv_obj_create(NULL));
        lv_textarea_set_one_line(field, true);
        lv_obj_set_scrollbar_mode(field, LV_SCROLLBAR_MODE_OFF);
        lv_obj_set_style_bg_opa(field, LV_OPA_COVER, 0);
        lv_obj_set_style_pad_hor(field, 14, 0);
        lv_obj_set_style_radius(field, 13, 0);
        lv_obj_set_style_border_width(field, 2, 0);
        lv_obj_set_style_border_side(field, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR);
        lv_obj_set_style_border_width(field, 2, LV_PART_CURSOR);
        lv_obj_set_style_border_opa(field, 255, LV_PART_CURSOR);
    }
    lv_font_t *f;
    const char *str = shaped_text(value, BODY, &f);
    lv_obj_set_style_text_font(field, f, 0);
    lv_obj_set_style_text_color(field, lv_color_hex(ink), 0);
    lv_obj_set_style_text_color(field, lv_color_hex(muted), LV_PART_TEXTAREA_PLACEHOLDER);
    lv_obj_set_style_bg_color(field, lv_color_hex(bg), 0);
    lv_obj_set_style_border_color(field, lv_color_hex(focus ? accent : stroke), 0);
    lv_obj_set_style_border_color(field, lv_color_hex(accent), LV_PART_CURSOR);
    lv_obj_set_style_pad_ver(field, 3, 0);
    lv_obj_set_pos(field, x, y);
    lv_obj_set_size(field, w, 48);
    lv_textarea_set_text(field, str);
    lv_textarea_set_placeholder_text(field, shaped_text(hint, BODY, &f));
    lv_textarea_set_cursor_pos(field, LV_TEXTAREA_CURSOR_LAST);
    lv_obj_set_style_border_opa(field, focus ? 255 : 0, LV_PART_CURSOR);
    lv_obj_update_layout(field);
    lv_obj_redraw(ctx, field);
    if (id)
        hit(x, y, w, 48, id);
}
void ui_card(int x, int y, int w, int h, Color color) {
    static lv_obj_t *card;
    if (!card) {
        card = lv_obj_create(lv_scr_act());
        lv_obj_set_style_radius(card, 17, 0);
        lv_obj_set_style_bg_opa(card, 255, 0);
        lv_obj_set_style_border_width(card, 1, 0);
    }
    place(card, x, y, w, h);
    lv_obj_set_style_border_color(card, lv_color_hex(stroke), 0);
    lv_obj_set_style_bg_color(card, lv_color_hex(color), 0);
    lv_obj_redraw(ctx, card);
}
void ui_select(int x, int y, int w, int h, int id, bool selected) {
    lv_obj_t *obj = control(x, y, w, h, id);
    if (!obj)
        return;
    lv_obj_set_style_bg_color(obj, lv_color_hex(selected ? tint : stroke), 0);
    lv_obj_set_style_bg_opa(obj, selected ? 255 : over(x, y, w, h) ? 145 : 0, 0);
    lv_obj_set_style_border_width(obj, 0, 0);
    lv_obj_set_style_radius(obj, 11, 0);
    lv_obj_redraw(ctx, obj);
    if (selected)
        roundbox(x + 3, y + h / 2 - 10, 4, 20, 2, accent);
}
void ui_toggle(int x, int y, int w, const char *title, int id, bool on) {
    static lv_obj_t *sw;
    if (!sw) {
        sw = lv_switch_create(lv_scr_act());
        for (int i = 0; i < 3; i++) {
            int part = i == 0 ? LV_PART_MAIN : i == 1 ? LV_PART_KNOB : LV_PART_INDICATOR;
            lv_obj_set_style_radius(sw, LV_RADIUS_CIRCLE, part);
            lv_obj_set_style_bg_opa(sw, 255, part);
        }
        lv_obj_set_style_pad_all(sw, -3, LV_PART_KNOB);
        lv_obj_set_style_bg_color(sw, lv_color_hex(WHITE), LV_PART_KNOB);
    }
    ui_card(x, y, w, 48, bg);
    hit(x, y, w, 48, id);
    cut(x + 14, y + 30, w - 76, BOLD, ink, title);
    place(sw, x + w - 58, y + 11, 46, 26);
    lv_obj_set_style_bg_color(sw, lv_color_hex(0x8492ab), 0);
    lv_obj_set_style_bg_color(sw, lv_color_hex(on ? accent : 0x8492ab), LV_PART_INDICATOR);
    if (on)
        lv_obj_add_state(sw, LV_STATE_CHECKED);
    else
        lv_obj_clear_state(sw, LV_STATE_CHECKED);
    lv_obj_redraw(ctx, sw);
}

// Preserve unscaled hit regions while the last completed surface is moving.
static lv_area_t local_rect[LEN(controls)];
void widgets_save(int first) {
    for (int i = first; i < target_count; i++)
        local_rect[i] = controls[i].obj->coords;
}
void widgets_restore(int first, int id, int x, int y, int w, int h, int sw, int sh) {
    for (int i = first; i < target_count; i++)
        controls[i].obj->coords = local_rect[i];
    widget_transform(first, id, x, y, w, h, sw, sh, true);
}
static lv_area_t scroll_area;
void scroll_clip(int y, int bottom) {
    scroll_area = bounds;
    scroll_area.y1 = MAX(0, y);
    scroll_area.y2 = MIN(bounds.y2, bottom - 1);
    ctx->clip_area = &scroll_area;
}
void scroll_unclip(void) {
    ctx->clip_area = &bounds;
}

int widget_peak(void) {
    lv_mem_monitor_t info;
    lv_mem_monitor(&info);
    return (info.max_used + 1023) / 1024;
}
