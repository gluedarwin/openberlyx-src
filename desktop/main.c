#include "abi/abi.h"
#include "desktop/apps.h"
#include "desktop/compositor.h"
#include "web.h"

int app, wx, wy, ww, wh;
bool dirty, pressed;
unsigned inputs;
static int hover, drag_x, drag_y, previous_app;
static bool dragging, zoom, resizing;
bool composing_capture;
static struct {
    int id, first, sw, sh;
    Rect visible;
} front;
static Spring transform[4], pop;
static bool moving, geom_dirty, opening, menu_anim, exiting, client_dirty;
static int last_overlay, snap;
static Rect popup_damage;
static int popup_first;
static uint64_t last_frame;
static void warp(Rect r) {
    int v[] = {r.x, r.y, r.w, r.h};
    for (int i = 0; i < 4; i++)
        spring_set(transform + i, v[i]);
    moving = false;
}
static void animate(Rect r) {
    int v[] = {r.x, r.y, r.w, r.h};
    if (desktop_flags & REDUCE_MOTION) {
        warp(r);
        return;
    }
    for (int i = 0; i < 4; i++)
        transform[i].target = v[i];
    moving = true;
    last_frame = ticks;
}
int menu_shift(void) {
    return spring_px(&pop);
}
static Rect bounds(void) {
    return (Rect){wx, wy, ww, wh};
}
static Rect visual(void) {
    int w = CLAMP(spring_px(transform + 2), 1, width);
    int h = CLAMP(spring_px(transform + 3), 1, height - 64);
    return (Rect){CLAMP(spring_px(transform), 0, width - w),
                  CLAMP(spring_px(transform + 1), 0, height - 64 - h), w, h};
}
uint64_t notify_until;
static int owner;
const char *app_name(int id) {
    static const char *const names[][2] = {{"OpenBerlyx", "OpenBerlyx"},
                                           {"Files", "فایل‌ها"},
                                           {"Terminal", "پایانه"},
                                           {"Theropoda", "تروپودا"},
                                           {"Port Store", "فروشگاه"},
                                           {"Settings", "تنظیمات"},
                                           {"Network Manager", "مدیر شبکه"},
                                           {"Task Manager", "مدیریت وظایف"},
                                           {"Fetch", "درباره سیستم"},
                                           {"Installer", "نصاب"},
                                           {"Port", "برنامه"},
                                           {"Power", "خاموش کردن"},
                                           {"Browser", "مرورگر"},
                                           {"Screenshot", "تصویر صفحه"},
                                           {"LuaJIT", "لواجیت"},
                                           {"Tasks", "کارها"},
                                           {"Color studio", "رنگ‌ها"},
                                           {"Word count", "شمارش واژه"},
                                           {"BerlyxOffice", "برلیکس آفیس"},
                                           {"Kesh", "کش"},
                                           {"Khoon", "خون"},
                                           {"Chin", "چین"},
                                           {"Nevis", "نویس"},
                                           {"Neshoon", "نشون"},
                                           {"Vizi", "ویزی"}};
    return names[id][!!prefs.farsi];
}
void notice(const char *msg) {
    copy(notification, msg);
    notify_until = ticks + 2800;
    dirty = true;
}
void layout(int fa) {
    if (prefs.sources)
        fa = prefs.sources == 2;
    prefs.layout = !!fa;
    keyboard_set_persian(fa);
    if (!save_settings())
        notice(fs_error);
    logline(fa ? "Layout FA" : "Layout EN");
    dirty = true;
}
static void geometry(void) {
    ww = zoom ? width : MIN(1088, width - 72);
    wh = zoom ? height - 64 : MIN(696, height - 184);
    wx = (width - ww) / 2;
    wy = zoom ? 0 : 54 + (height - 170 - wh) / 2;
}
// The front window keeps the input focus. The remaining windows retain their
// own position and state, ordered back to front without per-window surfaces.
static struct frame {
    int x, y;
    bool maximized, placed;
    int w, h;
} frameset[LAST_GUI + 1];
static int order[LAST_GUI + 1], depth;
static bool selecting_text;
static void forget(int id) {
    for (int i = 0; i < depth; i++)
        if (order[i] == id) {
            for (int j = i + 1; j < depth; j++)
                order[j - 1] = order[j];
            depth--;
            break;
        }
}
static void remember(void) {
    if (app && !peer)
        frameset[app] = (struct frame){wx, wy, zoom, true, ww, wh};
}
static void restore(int id) {
    struct frame f = frameset[id];
    zoom = f.maximized;
    geometry();
    if (f.placed && !zoom) {
        ww = CLAMP(f.w, MIN(960, width), width);
        wh = CLAMP(f.h, MIN(536, height - 64), height - 64);
        wx = CLAMP(f.x, 0, width - ww);
        wy = CLAMP(f.y, 0, height - wh - 64);
    }
}
void open_app(int id) {
    if (id < 0 || id > LAST_GUI)
        return;
    scroll_stop();
    resizing = exiting = false;
    snap = 0;
    remember();
    if (app && app != id && app != POWER)
        previous_app = app;
    if (app == POWER)
        forget(POWER);
    if (!id) {
        forget(app);
        if (app && !(running & (1u << app)))
            frameset[app] = (struct frame){0};
        while (depth && !(running & (1u << order[depth - 1])))
            depth--;
        if (depth)
            id = order[depth - 1];
    }
    forget(id);
    if (id) {
        // Stagger the windows underneath a newly launched application.
        if (!frameset[id].placed)
            for (int i = 0; i < depth; i++) {
                struct frame *f = frameset + order[i];
                if (!f->maximized && f->placed && f->x <= (width - ww) / 2 &&
                    f->x >= (width - ww) / 2 - 58 * depth) {
                    f->x = MAX(10, f->x - 58);
                    f->y = MAX(8, f->y - 38);
                }
            }
        order[depth++] = id;
    }
    opening = id && id != app && !frameset[id].placed && !setup;
    if (id != app)
        moving = false;
    app = id;
    pin_window(id);
    peer = 0;
    modal = dragging = selecting_text = false;
    restore(id);
    dirty = true;
    logline(fmt("Open %s", app_name(id)));
}
bool over(int x, int y, int w, int h) {
    return mx >= x && my >= y && mx < x + w && my < y + h;
}
static int target(void) {
    return widget_at(mx, my, &owner, false);
}
static void window(void) {
    int x = wx, y = wy, w = ww, h = wh;
    roundbox(x, y, w, h, 13, bg);
    roundbox(x, y, w, 60, 13, side);
    box(x, y + 30, w, 29, side);
    box(x, y + 58, w, 1, stroke);
    hit(x, y, w, 58, DRAG);
    static const Color colors[] = {0xce291e, 0xf99149, 0x00ae66};
    static const int commands[] = {CLOSE, MINIMIZE, ZOOM};
    static const int marks[] = {SYMBOL_CLOSE, SYMBOL_MIN, SYMBOL_MAX};
    for (int i = 0; i < 3; i++) {
        int cx = x + 42 + i * 39;
        roundbox(cx - 15, y + 14, 30, 30, 15, colors[i]);
        if (over(cx - 18, y + 9, 36, 40))
            glass(cx - 15, y + 14, 30, 30, 15, WHITE, 55);
        symbol(marks[i], cx - 10, y + 19, 20, WHITE);
        hit(cx - 18, y + 9, 36, 40, commands[i]);
    }
    center(x + w / 2, y + 36, BOLD, ink, app_name(app));
    if (app == TERMINAL) {
        ui_button(x + 165, y + 9, 46, 40, 8, "+", NEW_TERMINAL, bg, accent, TITLE);
        terminal_bar(x + w - 410, y + 9);
    }
    symbol(SYMBOL_SPLIT, x + w - 52, y + 18, 22, ink);
    hit(x + w - 62, y + 9, 42, 40, SPLIT);
    y += 59;
    h -= 73;
    if (app == TERMINAL)
        box(x, y, w, h + 14, 0x101a2b);
    switch (app) {
    case TASKS:
    case PALETTE:
    case WORDS:
    case OFFICE:
    case KESH:
    case KHOON:
    case CHIN:
    case NEVIS:
    case NESHOON:
    case VIZI:
    case SCRIPT:
    case STORE:
        gui_draw(x, y, w, h);
        break;
    case WEB:
        browser_draw(x, y, w, h);
        break;
    case CAPTURE:
        capture_draw(x, y, w, h);
        break;
    case FILES:
        file_draw(x, y, w, h);
        break;
    case TERMINAL:
        shell_draw(x, y, w, h);
        break;
    case EDITOR:
        editor_draw(x, y, w, h);
        break;
    default:
        panel_draw(x, y, w, h);
    }
}

static int edit_x, edit_y, edit_w, edit_h, edit_sw, edit_sh;
void live_preview(int id, int x, int y, int w, int h, bool interactive) {
    int old[] = {app, wx, wy, ww, wh, mx, my, target_count};
    shadow(x, y, w, h);
    scene_rasters++;
    bool full = interactive && !peer;
    start_canvas(full ? w : 1088, full ? h : 696);
    app = id;
    wx = wy = 0;
    ww = width;
    wh = height;
    mx = (old[5] - x) * ww / w;
    my = (old[6] - y) * wh / h;
    hit(0, 0, ww, wh, PICK);
    window();
    if (interactive && (id >= SCRIPT || id == STORE))
        gui_viewport(id, x, y, w, h);
    if (interactive && id == EDITOR) {
        edit_x = x;
        edit_y = y;
        edit_w = w;
        edit_h = h;
        edit_sw = ww;
        edit_sh = wh;
    }
    finish_canvas(x, y, w, h);
    widget_transform(old[7], id, x, y, w, h, ww, wh, interactive);
    app = old[0];
    wx = old[1];
    wy = old[2];
    ww = old[3];
    wh = old[4];
    mx = old[5];
    my = old[6];
}
static int left_id;

static void position_layer(Rect r) {
    int sw = front.sw, sh = front.sh;
    front.visible = r;
    widgets_restore(front.first, app, r.x, r.y, r.w, r.h, sw, sh);
    if (app == STORE || app >= SCRIPT)
        gui_viewport(app, r.x, r.y, r.w, r.h);
    if (app == EDITOR) {
        edit_x = r.x;
        edit_y = r.y;
        edit_w = r.w;
        edit_h = r.h;
        edit_sw = sw;
        edit_sh = sh;
    }
    display_update(r, sw, sh);
}
// The pinned foreground is the existing application canvas. Reuse it during
// geometry changes and issue new client layout only at the committed size.
static void raster_foreground(Rect r) {
    int x = wx, y = wy, px = mx, py = my;
    front.id = app;
    front.first = target_count;
    front.sw = ww;
    front.sh = wh;
    start_canvas(ww, wh);
    wx = wy = 0;
    mx = (px - r.x) * ww / r.w;
    my = (py - r.y) * wh / r.h;
    hit(0, 0, ww, wh, PICK);
    window();
    if (!zoom)
        hit(ww - 20, wh - 20, 20, 20, RESIZE_CORNER);
    keep_canvas();
    wx = x;
    wy = y;
    mx = px;
    my = py;
    widgets_save(front.first);
    position_layer(r);
    scene_rasters++;
}
static void paint_stack(bool retain) {
    remember();
    // Include shadow bounds in the damage and only use opaque strips for culling.
    Rect opaque[2 * (LAST_GUI + 1)], dest[LAST_GUI + 1];
    bool visible[LAST_GUI + 1] = {0};
    int count = 0;
    if (!dragging && !resizing && !exiting && !opening && !moving) {
        opaque[count++] = (Rect){wx + 20, wy, ww - 40, wh};
        opaque[count++] = (Rect){wx, wy + 20, ww, wh - 40};
    }
    for (int i = depth - 1; i >= 0; i--) {
        int id = order[i];
        if (id == app || !(running & (1u << id)))
            continue;
        restore(id);
        dest[i] = bounds();
        if (covered((Rect){wx - 12, wy - 12, ww + 24, wh + 24}, opaque, count)) {
            scene_culls++;
            continue;
        }
        opaque[count++] = (Rect){wx + 20, wy, ww - 40, wh};
        opaque[count++] = (Rect){wx, wy + 20, ww, wh - 40};
        visible[i] = true;
    }
    restore(app);
    for (int i = 0; i < depth; i++)
        if (visible[i]) {
            Rect r = dest[i];
            live_preview(order[i], r.x, r.y, r.w, r.h, true);
        }
    if (!retain)
        live_preview(app, wx, wy, ww, wh, true);
}
// Popups take exclusive input. While one slides in, reuse the idle client
// canvas to keep just its backdrop. Only the panel and its halo move.
static void popup_copy(bool save) {
    Rect r = popup_damage;
    for (int i = 0; i < r.h; i++) {
        Color *a = screen + (r.y + i) * width + r.x;
        Color *b = canvas + i * r.w;
        pixel_copy(save ? b : a, save ? a : b, r.w);
    }
}
void popup_save(void) {
    if (!popup_damage.w)
        return;
    popup_first = target_count;
    popup_copy(true);
}
static void popup_frame(void) {
    display_begin();
    widgets_begin();
    popup_copy(false);
    target_count = popup_first;
    shell_popup();
    widgets_end();
    hover = target();
    scene_reuses++;
    display_submit(popup_damage);
}
void redraw(void) {
    display_begin();
    dirty = false;
    client_dirty = false;
    geom_dirty = false;
    bool retain = app && layered_allowed() && !composing_capture;
    if (overlay != last_overlay) {
        bool show = overlay == LAUNCH || overlay == QUICK || overlay == CALENDAR;
        menu_anim = show && !(desktop_flags & REDUCE_MOTION);
        if (menu_anim)
            last_frame = ticks;
        spring_set(&pop, menu_anim ? 10 : 0);
        pop.target = 0;
        last_overlay = overlay;
    }
    if (desktop_flags & REDUCE_MOTION) {
        spring_set(&pop, 0);
        moving = menu_anim = false;
    }
    if (!retain) {
        front.id = 0;
        moving = exiting = false;
    }
    display_clear_layer();
    widgets_begin();
    clear_screen();
    input_buffer();
    if (setup)
        welcome_draw();
    else {
        if (peer && app && overlay != OVERVIEW) {
            int w = width / 2 - 16, h = w * 696 / 1088, y = (height - 72 - h) / 2;
            int right = app == left_id ? peer : app;
            glass(0, 0, width, height, 0, 0x102342, 100);
            roundbox(app == left_id ? 6 : width / 2 + 2, y - 4, w + 8, h + 8, 18, 0xb1d3ff);
            live_preview(left_id, 10, y, w, h, true);
            live_preview(right, width / 2 + 6, y, w, h, true);
        } else if (app && overlay != OVERVIEW) {
            // Maximized clients obscure all other windows except while transitioning.
            if (zoom && !moving && !exiting) {
                if (depth > 1)
                    scene_culls += depth - 1;
                if (!retain)
                    live_preview(app, wx, wy, ww, wh, true);
            } else
                paint_stack(retain);
        }
        popup_damage = (Rect){0};
        if (menu_anim && popup_allowed()) {
            int w = overlay == LAUNCH ? 672 : 476;
            int h = MIN(height, overlay == LAUNCH ? 786 : 594);
            popup_damage = (Rect){overlay == LAUNCH ? 0 : width - w, height - h, w, h};
        }
        if (overlay)
            widgets_reset();
        input_buffer();
        shell_overlay();
        if (modal) {
            widgets_reset();
            dialog_draw();
        }
        if (!overlay)
            touch_draw();
        if (retain) {
            if (opening) {
                Rect from = bounds();
                from.y += 26;
                warp(from);
                animate(bounds());
            } else if (!moving)
                warp(bounds());
            raster_foreground(visual());
        }
    }
    opening = false;
    if (web_busy) {
        glass(0, 0, width, height, 0, 0x101828, 95);
        roundbox(width / 2 - 320, height / 2 - 65, 640, 130, 26, bg);
        center(width / 2, height / 2 - 4, BODY, ink, web_status);
        center(width / 2, height / 2 + 34, NORMAL, muted,
               fmt("HTTPS    •    %d bytes received", web_size));
    }
    input_buffer();
    filters();
    widgets_end();
    hover = target();
    present();
}
static void quick_frame(bool refresh_client) {
    display_begin();
    Rect r = visual();
    if (refresh_client) {
        target_count = front.first;
        raster_foreground(r);
        widgets_end();
    } else {
        position_layer(r);
        scene_reuses++;
    }
    if (snap) {
        int x = snap == 1 ? 12 : width / 2 + 6;
        display_hint(snap == 3 ? (Rect){12, 12, width - 24, height - 88}
                               : (Rect){x, 12, width / 2 - 18, height - 88});
    } else
        display_hint((Rect){0});
    hover = target();
    geom_dirty = false;
    display_submit((Rect){0});
}
void minimize(void) {
    if (front.id == app && app && layered_allowed() && !(desktop_flags & REDUCE_MOTION)) {
        exiting = true;
        animate((Rect){width / 2 - 48, height - 126, 96, 60});
        dirty = true;
    } else
        open_app(DESK);
}
static void toggle_max(void) {
    peer = 0;
    zoom = !zoom;
    geometry();
    if (front.id == app && layered_allowed())
        animate(bounds());
}
void drop_client(int id) {
    if (id == WEB) {
        page_close();
        running &= ~(1u << WEB);
        forget(WEB);
        if (peer == WEB)
            peer = 0;
        if (previous_app == WEB)
            previous_app = 0;
        return;
    }
    if (id != STORE && (id < SCRIPT || id > LAST_GUI))
        return;
    gui_close(id);
    running &= ~(1u << id);
    forget(id);
    if (previous_app == id)
        previous_app = 0;
    if (peer == id)
        peer = 0;
    if (app == id)
        open_app(0);
}
void close_window(void) {
    if (gui_request_close(app))
        return;
    if (app == WEB)
        page_close();
    if (app == EDITOR && modified) {
        file_action(EDIT_CLOSE);
        return;
    }
    if (app >= SCRIPT || app == STORE)
        gui_close(app);
    running &= ~(1u << app);
    forget(app);
    open_app(peer);
}
static void action(int id) {

    dirty = true;
    if (owner && peer && owner != app) {
        peer = app;
        app = owner;
    }
    if (owner && !peer && owner != app)
        open_app(owner);
    if (id == EDIT_BODY) {
        selecting_text = true;
        editor_pointer((mx - edit_x) * edit_sw / edit_w, (my - edit_y) * edit_sh / edit_h - 59,
                       true);
        return;
    }
    if (id >= EDIT_ALL && id <= EDIT_END) {
        editor_key(id, "");
        return;
    }
    if (ui_action(id))
        return;
    if ((id >= NEW_TERMINAL && id < SELECT_TERMINAL + 4) || (id == CLOSE && app == TERMINAL)) {
        terminal_action(id);
        return;
    }
    if (id == CLOSE) {
        close_window();
        return;
    }
    if (id == SPLIT) {
        if (peer) {
            peer = 0;
            geometry();
        } else {
            left_id = app;
            peer = previous_app && previous_app != app && (running & (1u << previous_app))
                       ? previous_app
                   : app == FILES ? TERMINAL
                                  : FILES;
            pin_window(peer);
            logline("Split enabled");
        }
        return;
    }
    if (id >= TOUCH && id < ROW) {
        touch_action(id);
        return;
    }
    if (id == 640)
        capture_screen();
    else if (id == 641)
        tone();
    else if (id >= 650 && id < 700)
        browser_action(id);
    else if (id > DESK && id <= LAST_GUI)
        open_app(id);
    else if (id == MINIMIZE)
        minimize();
    else if (id == ZOOM) {
        toggle_max();
    } else if (id == RESIZE_CORNER && !zoom && !peer) {
        resizing = true;
        drag_x = wx + ww - mx;
        drag_y = wy + wh - my;
        warp(bounds());
        dirty = true;
    } else if (id == DRAG && !zoom && !peer) {
        if (front.id == app && moving) {
            wx = front.visible.x;
            wy = front.visible.y;
        }
        warp(bounds());
        dragging = true;
        drag_x = mx - wx;
        drag_y = my - wy;
    } else if (id == LANG)
        layout(!keyboard_is_persian());
    else if ((id >= NEW_FILE && id <= DIALOG_CANCEL) || id >= ROW)
        file_action(id);
    else
        panel_action(id);
}
void pointer(int x, int y, bool down) {
    inputs++;
    mx = CLAMP(x, 0, width - 1);
    my = CLAMP(y, 0, height - 1);
    bool click = !pressed && down;
    pressed = down;
    if (click) {
        scroll_stop();
        if (exiting) {
            exiting = false;
            animate(bounds());
        }
    }
    if (selecting_text && down && edit_w && edit_h)
        editor_pointer((mx - edit_x) * edit_sw / edit_w, (my - edit_y) * edit_sh / edit_h - 59,
                       false);
    if (!down)
        selecting_text = false;
    if (click && !peer) {
        int win;
        widget_at(mx, my, &win, false);
        if (win && win != app)
            open_app(win);
    }
    gui_pointer(down, click);
    ui_slide(mx, down);
    if (dragging || resizing) {
        if (down)
            pointer_sample();
        if (dragging) {
            wx = CLAMP(mx - drag_x, 0, width - ww);
            wy = CLAMP(my - drag_y, 0, height - wh - 64);
            snap = my < 7 ? 3 : mx < 7 ? 1 : mx > width - 8 ? 2 : 0;
        } else {
            ww = CLAMP(mx + drag_x - wx, 960, width - wx);
            wh = CLAMP(my + drag_y - wy, 536, height - 64 - wy);
        }
        warp(bounds());
        if (!down) {
            resizing = dragging = false;
            remember();
            if (snap == 3)
                toggle_max();
            else if (snap) {
                action(SPLIT);
                if (snap == 2)
                    left_id = peer;
            }
            snap = 0;
            dirty = true;
        } else if (front.id == app && layered_allowed())
            geom_dirty = true;
        else
            dirty = true;
        cursor();
        return;
    }
    if (click)
        action(widget_at(mx, my, &owner, true));
    if (!dragging && !resizing && target() != hover)
        dirty = true;
    cursor();
}
void wheel(int amount) {
    if (overlay == BIXIE) {
        bixie_scroll(amount);
        return;
    }
    if (setup || overlay || modal)
        return;
    int window;
    widget_at(mx, my, &window, false);
    if (!window)
        return;
    switch (window) {
    case EDITOR:
    case TERMINAL:
    case WEB:
        scroll_impulse(window, amount);
        break;
    case FILES:
        file_scroll(amount);
        break;
    case TASKS:
    case PALETTE:
    case WORDS:
    case OFFICE:
    case KESH:
    case KHOON:
    case CHIN:
    case NEVIS:
    case NESHOON:
    case VIZI:
    case SCRIPT:
    case STORE:
        gui_wheel(window, amount);
        break;
    }
}
void shortcut(int code) {
    if (setup || modal)
        return;
    dirty = true;
    if (code == 48) {
        ui_action(BIXIE);
        return;
    }
    if (code == 15) {
        if (previous_app && previous_app != app && (running & (1u << previous_app)))
            open_app(previous_app);
        else
            for (int i = FILES; i <= LAST_GUI; i++)
                if (i != app && (running & (1u << i))) {
                    open_app(i);
                    break;
                }
    } else if (code == 57)
        ui_action(LAUNCH);
    else if (code == 1)
        open_app(MONITOR);
    else if (code == 20) {
        if ((app == TERMINAL) && !overlay)
            terminal_action(NEW_TERMINAL);
        else
            open_app(TERMINAL);
    } else if (code == 83 || code == 84) {
        if (modified) {
            notice("Save or discard edits before shutting down");
            return;
        }
        shutdown(code == 84);
    }
}
void key(int act, const char *text) {
    bool local = !dirty && app && front.id == app && layered_allowed() && act != ENTER &&
                 act != SAVE && act != ESC;
    scroll_stop();
    if (exiting) {
        exiting = false;
        animate(bounds());
    }
    inputs++;
    dirty = true;
    if (modal) {
        file_key(act, text);
        return;
    }
    if (act == F1 + 12 && !setup) {
        capture_screen();
        return;
    }
    if (menu_active() && (act == UP || act == DOWN || act == ENTER)) {
        int cmd = menu_key(act);
        if (cmd) {
            owner = 0;
            action(cmd);
        }
        return;
    }
    if (ui_key(act, text))
        return;
    if (act >= F1 && act < F1 + 9) {
        open_app(FILES + act - F1);
        return;
    }
    if (act == F1 + 9) {
        if (app) {
            depth = 0;
            open_app(DESK);
        } else
            open_app(previous_app);
        return;
    }
    if (act == ESC && app == EDITOR) {
        editor_key(ESC, "");
        return;
    }
    if (act == ESC && app != TERMINAL) {
        open_app(DESK);
        return;
    }
    if (!app && (*text || act == ENTER))
        open_app(TERMINAL);
    if (app == TERMINAL) {
        if (local && !moving && !scroll_pending() && !resizing && !dragging)
            display_content_damage(shell_damage(ww));
        shell_input(act, text);
    } else if (app == FILES)
        file_key(act, text);
    else if (app == EDITOR)
        editor_key(act, text);
    else if (app == WEB)
        browser_key(act, text);
    else if (app == STORE || app >= SCRIPT)
        gui_key(act, text);
    else if (app == PORT)
        port_key(act, text);
    if (local && front.id == app && layered_allowed() &&
        (app == EDITOR || app == WEB || app == TERMINAL)) {
        dirty = false;
        client_dirty = true;
    }
}
void desktop_start(void) {
    logline("OpenBerlyx native x86_64");
    clock_init();
    storage_init();
    capture_load();
    logline(disk_status);
    keyboard_set_persian(prefs.layout);
    video_init();
    input_init();
    usb_init();
    audio_init();
    network_init();
    web_init();
    ui_start();
    bixie_init();
    idle_init();
    abi_init();
    redraw();
    logline("Desktop ready");
    uint64_t last = ticks;
    last_frame = ticks;
    for (;;) {
        clock_poll();
        input_poll();
        usb_poll();
        abi_poll();
        page_poll();
        if (ticks != last) {
            network_poll();
            bixie_poll();
            tone_poll();
            if (notify_until && ticks >= notify_until) {
                notify_until = 0;
                dirty = true;
            }
            if (last / 1000 != ticks / 1000) {
                extern void sample_jobs(void);
                sample_jobs();
            }
            if (last / 1000 != ticks / 1000 &&
                (peer || app == MONITOR || app == FETCH || app == SETTINGS ||
                 (overlay == OVERVIEW && (running & ((1u << MONITOR) | (1u << FETCH)))) ||
                 now().second == 0))
                dirty = true;
            last = ticks;
        }
        display_poll();
        bool scrolling = scroll_pending();
        bool active = dragging || resizing || moving || scrolling || menu_anim;
        bool requested = dirty || client_dirty || geom_dirty || moving || menu_anim || scrolling;
        if (!requested)
            display_idle();
        if (requested && frame_due(active)) {
            int dt = MIN(ticks - last_frame, 600ULL);
            last_frame = ticks;
            bool rebuild = dirty;
            bool update = (scrolling && scroll_frame(dt)) || client_dirty;
            client_dirty = false;
            if (moving) {
                moving = false;
                for (int i = 0; i < 4; i++)
                    moving |= spring_step(transform + i, dt, WINDOW_MOVE);
                if (!moving && exiting) {
                    exiting = false;
                    open_app(DESK);
                    rebuild = true;
                }
            }
            bool panel_only = menu_anim && !rebuild && popup_damage.w && popup_allowed();
            if (menu_anim) {
                menu_anim = spring_step(&pop, dt, MENU_SLIDE);
                rebuild = true;
            }
            if (panel_only)
                popup_frame();
            else if (rebuild || front.id != app || !app || !layered_allowed())
                redraw();
            else {
                dirty = false;
                quick_frame(update);
            }
        }
        desktop_timer(frame_sleep(active));
        idle();
    }
}
