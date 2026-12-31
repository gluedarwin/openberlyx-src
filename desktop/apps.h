#ifndef OB_APPS_H
#define OB_APPS_H
#include "desktop/draw.h"

enum {
    MINIMIZE = LAST_GUI + 1,
    ZOOM,
    DRAG,
    LANG,
    RESTART,
    OFF,
    RECONNECT,
    DISCONNECT,
    INSTALL,
    CONFIRM,
    CANCEL,
    RESIZE_CORNER,
    ACCESS_MOTION = 290,
    ACCESS_ALPHA,
    ACCESS_CONTRAST,
    FIRST_MENU = 40,
    ABOUT_MENU,
    FILE_MENU,
    EDIT_MENU,
    VIEW_MENU,
    WINDOW_MENU,
    NEW_FILE = 100,
    NEW_FOLDER,
    RENAME,
    DELETE_ITEM,
    OPEN_ITEM,
    GO_UP,
    GO_HOME,
    GO_DOCS,
    GO_DOWNLOADS,
    GO_PORTS,
    PREV,
    NEXT,
    EDIT_SAVE,
    EDIT_NEW,
    DISCARD,
    EDIT_CLOSE,
    EDIT_SAVE_CLOSE,
    DISCARD_CLOSE,
    GO_SYSTEM,
    GO_BIN,
    GO_USR_BIN,
    SUBMIT,
    DIALOG_CANCEL,
    EDIT_BODY = 125,
    EDIT_ALL,
    EDIT_UNDO,
    EDIT_REDO,
    EDIT_COMMENT,
    EDIT_DUPLICATE,
    EDIT_INDENT,
    EDIT_OUTDENT,
    EDIT_TAB,
    EDIT_HOME,
    EDIT_END,
    SET_TAB = 200,
    THEME = 210,
    ACCENT = 220,
    LANGUAGE = 230,
    SOURCES = 240,
    LAYOUT = 250,
    RES = 260,
    CLOCK12 = 270,
    TIME = 280,
    PORT_FIELD = 600,
    NEW_TERMINAL = 470,
    SELECT_TERMINAL,
    ROW = 1000
};
enum { TOUCH = 700, TOUCH_FRAME };
void touch_draw(void);
void touch_action(int id);
extern bool modal, modified;
extern int app, wx, wy, ww, wh;
const char *app_name(int id);
void file_draw(int x, int y, int w, int h);
void file_action(int id);
void file_key(int act, const char *s);
void editor_draw(int x, int y, int w, int h);
extern bool selecting;
void edit_scroll(int delta);
void editor_pointer(int x, int y, bool start);
void file_scroll(int amount);
void shell_scroll(int amount);
void browser_scroll(int amount);
void editor_key(int act, const char *s);
void dialog_draw(void);
void panel_draw(int x, int y, int w, int h);
void radio_cancel(void);
bool radio_key(int,const char *);
void panel_action(int action);
void redraw(void);
void minimize(void);
void close_window(void);
void drop_client(int id);
static inline int office_icon(int id) {
    static const unsigned char icons[] = {23, 21, 24, 25, 12, 27, 15};
    return icons[id - OFFICE];
}
extern int target_count;
void widgets_begin(void);
void widgets_end(void);
void widgets_reset(void);
void widget_transform(int, int, int, int, int, int, int, int, bool);
int widget_at(int, int, int *, bool);
void ui_button(int, int, int, int, int, const char *, int, Color, Color, int);
void ui_slider(int, int, int, int, int);
void ui_select(int x, int y, int w, int h, int id, bool selected);
void ui_toggle(int x, int y, int w, const char *title, int id, bool on);
void ui_entry(int x, int y, int w, const char *text, const char *hint, int id, bool focus);
void ui_card(int x, int y, int w, int h, Color color);
int desktop_width(void);
int desktop_height(void);
void ui_bar(int, int, int, int, int, Color);
void lv_surface(uint32_t *, int, int);
void terminal_bar(int x, int y);
void terminal_action(int id);
void source_action(int id);

void wheel(int amount);
void shortcut(int code);
void start_canvas(int w, int h);
void finish_canvas(int, int, int, int);
void menubar(void);
void menu_open(int id);
int menu_key(int act);
bool menu_active(void);
void shelf(void);
void welcome_draw(void);
void shell_overlay(void);
enum { BIXIE = 8000 };
void bixie_init(void);
void bixie_open(void);
void bixie_poll(void);
bool bixie_listening(void);
void bixie_draw(void);
void bixie_scroll(int);
void bixie_key(int, const char *);
bool bixie_action(int);

bool ui_action(int);
bool ui_key(int, const char *);
void ui_slide(int x, bool down);
void live_preview(int id, int x, int y, int w, int h, bool interactive);
void pin_window(int id);
extern int overlay, setup, peer;
extern unsigned running;
extern char notification[192];
extern uint64_t notify_until;
void filters(void);
void ui_start(void);
enum {
    LAUNCH = 500,
    QUICK,
    OVERVIEW,
    SPLIT,
    CLOSE,
    NEXT_STEP,
    PREV_STEP,
    TOGGLE_NET,
    TOGGLE_THEME,
    BRIGHT,
    WARM,
    DISMISS,
    MENU_TOGGLE,
    PICK,
    CALENDAR,
    MONTH_PREV,
    MONTH_NEXT,
    MONTH_TODAY,
    CLEAR_QUERY,
    TOGGLE_CONTINUE,
    TOGGLE_NIGHT,
    TOGGLE_DND,
    TOGGLE_MUTE,
    NOTIFICATIONS,
    PINNED = 560,
    FILE_RESULT = 3000,
    SHOW_PORT = 540
};

void browser_key(int, const char *);
void browser_action(int);
void browser_draw(int, int, int, int);
void page_poll(void);
void page_close(void);
void page_draw(int, int, int, int, int);
bool page_follow(int);
void page_start(const char *, int);
void page_copy(void);
void browse(const char *);
void capture_screen(void);
void capture_load(void);
void capture_draw(int, int, int, int);
extern int sound_level;
void tone(void);
void tone_poll(void);
bool shot_io(void *, int *, int *, bool);
void desktop_keycode(int key, bool down);
#endif
