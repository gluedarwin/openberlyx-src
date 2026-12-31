#include "abi/abi.h"
#include "desktop/apps.h"
#include "desktop/compositor.h"
#include "web.h"
#include <string.h>
int overlay, setup, peer;
unsigned running;
char notification[192];
static char query[48];
static int sliding;
static int lamp, night, prior_volume = 80;
static bool quiet, collapsed;
static int recent[5] = {FILES, TERMINAL, WEB, EDITOR, SETTINGS};
static bool user_document(int n) {
    if (n < FIRST || nodes[n].kind != TEXT || ramfile[n] || meta[n].uid != 1000 ||
        (meta[n].mode & 0170000) != 0100000 || !(meta[n].mode & 0400) || meta[n].link ||
        !desktop_access(n, 4))
        return false;
    while (n && n != HOME)
        n = nodes[n].parent;
    return n == HOME;
}

void pin_window(int id) {
    if (id > 0 && id != POWER)
        running |= 1u << id;
    if (id > DESK && id != POWER && id != PORT) {
        int i = 0;
        while (i < 4 && recent[i] != id)
            i++;
        while (i > 0) {
            recent[i] = recent[i - 1];
            i--;
        }
        recent[0] = id;
    }
    overlay = 0;
    query[0] = 0;
}
void ui_start(void) {
    setup = (desktop_flags & 1) ? 0 : 1;
    lamp = (desktop_flags >> 8) & 127;
    night = (desktop_flags >> 16) & 127;
    if (lamp < 20 || lamp > 100)
        lamp = 100;
    night = MIN(night, 100);
    quiet = !!(desktop_flags & 4);
    collapsed = !!(desktop_flags & 8);
    if (desktop_flags & (1u << 31))
        sound_level = MIN(100, (int)((desktop_flags >> 24) & 127));
    if (sound_level)
        prior_volume = sound_level;
}
static void persist(void) {
    desktop_flags = (desktop_flags & 0x72) | (!setup) | (lamp << 8) | (night << 16) |
                    (quiet ? 4 : 0) | (collapsed ? 8 : 0) | (1u << 31) |
                    ((unsigned)sound_level << 24);
    if (!save_settings())
        notice(fs_error);
}
void filters(void) {
    if (night)
        glass(0, 0, width, height, 0, 0xff9338, night * 3 / 4);
    if (lamp < 100)
        glass(0, 0, width, height, 0, 0x000000, (100 - lamp) * 2);
}
static void pill(int x, int y, int w, const char *s, int id, bool on) {
    ui_button(x, y, w, 46, 23, s, id,
              on                  ? accent
              : over(x, y, w, 46) ? tint
                                  : stroke,
              on ? WHITE : ink, BOLD);
}
void welcome_draw(void) {
    int x = width / 2 - 456, y = height / 2 - 268;
    glass(0, 0, width, height, 0, 0x102047, 64);
    roundbox(x, y, 912, 536, 30, bg);
    roundbox(x + 26, y + 26, 374, 484, 22, 0xd6e8ff);
    roundbox(x + 62, y + 102, 300, 300, 150, 0xbbd7ff);
    roundbox(x + 119, y + 159, 186, 186, 93, 0x4783ef);
    roundbox(x + 153, y + 193, 118, 118, 59, 0xf6faff);
    roundbox(x + 271, y + 124, 58, 58, 29, 0x0faca0);
    roundbox(x + 76, y + 328, 43, 43, 21, 0xffce58);
    center(x + 213, y + 451, TITLE, 0x163465, "OpenBerlyx");
    int a = x + 445;
    label(a, y + 98, BOLD, muted, fmt("OPENBERLYX     /     %d of 3", setup));
    ui_bar(a, y + 118, 368, 6, setup * 100 / 3, accent);
    if (setup == 1) {
        label(a, y + 185, TITLE, ink, tr("Welcome", "خوش آمدید"));
        label(a, y + 233, BODY, muted,
              tr("Choose your desktop language", "زبان میز کار را انتخاب کنید"));
        pill(a, y + 274, 177, "English", LANGUAGE, !prefs.farsi);
        pill(a + 191, y + 274, 177, "فارسی", LANGUAGE + 1, prefs.farsi);
    } else if (setup == 2) {
        label(a, y + 185, TITLE, ink, tr("Connect to a network", "اتصال به شبکه"));
        label(a, y + 229, BODY, ink, "Ethernet   /   RTL8139");
        label(a, y + 267, NORMAL, muted, fmt("%s   %s", net_state, address));
        pill(a, y + 298, 210, connected ? "Disconnect" : "Connect", TOGGLE_NET, false);
    } else {
        label(a, y + 185, TITLE, ink, tr("Choose your keyboard", "انتخاب صفحه کلید"));
        pill(a, y + 214, 177, "English", LAYOUT, !keyboard_is_persian());
        pill(a + 191, y + 214, 177, "فارسی", LAYOUT + 1, keyboard_is_persian());
        label(a, y + 313, BODY, muted, "Alt + Shift   /   Shift + Alt");
        label(a, y + 350, NORMAL, muted,
              mounted ? "Preferences saved on this disk"
                      : "Live session • Install to keep changes");
    }
    if (setup > 1)
        pill(a, y + 429, 120, tr("Back", "بازگشت"), PREV_STEP, false);
    pill(a + 173, y + 429, 210,
         setup == 3                 ? tr("Get started", "شروع")
         : setup == 2 && !connected ? "Continue offline"
                                    : tr("Next", "بعدی"),
         NEXT_STEP, true);
}
static bool contains(const char *s, const char *q) {
    if (!*q)
        return true;
    for (; *s; s++) {
        int i = 0;
        while (s[i] && q[i] && ((unsigned char)s[i] | 32) == ((unsigned char)q[i] | 32))
            i++;
        if (!q[i])
            return true;
    }
    return false;
}
static Color panel(void) {
    return prefs.dark ? 0x202124 : 0xe9effb;
}
static Color tile(void) {
    return prefs.dark ? 0x353639 : 0xffffff;
}
static Color selected(void) {
    return prefs.dark ? 0x314d73 : 0xc2dcff;
}
static void bubble(int x, int y, int w, int h) {
    shadow(x, y, w, h);
    frost(x, y, w, h, 22, panel(), 208);
    hit(x, y, w, h, PICK);
}
static int match_app(int i) {
    if (!i)
        return contains("Bixie", query) ? BIXIE : 0;
    if (i == 1)
        return luma_launcher() && contains("Luma", query) ? LUMA : 0;
    if (i == 2)
        return office_launcher() && contains("BerlyxOffice", query) ? OFFICE : 0;
    i -= 2;
    int j = i - (SCRIPT - 1), aid = i < 10 ? i : i + 2;
    if (j >= 0 && installed(j) < 0)
        return 0;
    const char *title = j < 0 ? app_name(aid) : catalog[j].title;
    if (!contains(title, query) && (j < 0 || !contains(catalog[j].name, query)))
        return 0;
    return j < 0 ? aid : SHOW_PORT + j;
}
static void app_icon(int id, int x, int y, int size) {
    if (id == LUMA) {
        roundbox(x, y, size, size, size / 4, 0x2441bc);
        roundbox(x + size / 4, y + size / 4, size / 6, size / 2, size / 15, WHITE);
        roundbox(x + size / 4, y + size * 3 / 5, size / 2, size / 6, size / 15, WHITE);
        roundbox(x + size * 3 / 5, y + size / 5, size / 5, size / 5, size / 10, 0xffd344);
        return;
    }
    if (id == BIXIE) {
        icon(29, x, y, size);
        return;
    }
    if (id < SHOW_PORT)
        icon(id == OFFICE  ? 23
             : id >= TASKS ? 20 + id - TASKS
             : id >= WEB   ? id + 1
                           : id,
             x, y, size);
    else {
        int j = id - SHOW_PORT;
        if (j < 0 || j >= LEN(catalog))
            return;
        icon(16 + j, x, y, size);
    }
}
static const char *app_title(int id) {
    if (id == BIXIE)
        return "Bixie";
    return id >= SHOW_PORT && id < SHOW_PORT + LEN(catalog) ? catalog[id - SHOW_PORT].title
           : id >= 0 && id <= LAST_GUI                      ? app_name(id)
                                                            : "";
}
static int selected_app;
static void launcher(void) {
    int docs = 0, app_count = 0;
    for (int k = FIRST; k < SLOTS && !docs; k++)
        docs = user_document(k);
    for (int k = 0; k < SCRIPT + 1 + LEN(catalog); k++)
        if (match_app(k))
            app_count++;
    int ideal = 254 + 111 * ((app_count + 4) / 5) + (docs ? (collapsed ? 39 : 123) : 0);
    int x = 10, w = 636, h = MIN(*query ? 684 : ideal, height - 92),
        y = height - 74 - h + menu_shift();
    bubble(x, y, w, h);
    int r = x + 22;
    roundbox(r, y + 19, w - 44, 60, 30, prefs.dark ? 0x3c4043 : tile());
    symbol(SYMBOL_SEARCH, r + 18, y + 36, 26, muted);
    const char *hint = tr("Search your apps, files, and more",
                          "جستجو در برنامه‌ها و پرونده‌ها");
    cut(r + 60, y + 55, w - 142, BODY, *query ? ink : muted, *query ? query : hint);
    int caret = MIN(w - 144, string_width(BODY, query));
    box(r + 58 + caret, y + 37, 2, 23, prefs.dark ? 0xa8c7fa : accent);
    if (*query) {
        symbol(SYMBOL_CLOSE, x + w - 65, y + 36, 24, ink);
        hit(x + w - 80, y + 22, 56, 52, CLEAR_QUERY);
    }
    int list[SCRIPT + 1 + LEN(catalog)], n = 0;
    for (int i = 0; i < SCRIPT + 1 + LEN(catalog); i++) {
        int id = match_app(i);
        if (id)
            list[n++] = id;
    }
    if (*query) {
        for (int i = FIRST; i < SLOTS && n < LEN(list); i++)
            if (user_document(i) && contains(nodes[i].name, query))
                list[n++] = FILE_RESULT + i;
        if (!n) {
            center(x + w / 2, y + 166, BODY, muted, tr("No results", "نتیجه پیدا نشد"));
            return;
        }
        selected_app = CLAMP(selected_app, 0, n - 1);
        int visible = (h - 116) / 56, from = MAX(0, selected_app - visible + 1);
        for (int k = from; k < MIN(n, from + visible); k++) {
            int a = y + 96 + 56 * (k - from), id = list[k];
            bool file = id >= FILE_RESULT && id < FILE_RESULT + SLOTS;
            if (k == selected_app || over(r, a, w - 44, 54))
                roundbox(r, a, w - 44, 54, 23, k == selected_app ? selected() : tile());
            if (file)
                symbol(SYMBOL_DOC, r + 15, a + 11, 32, accent);
            else
                app_icon(id, r + 14, a + 10, 34);
            cut(r + 66, a + 33, w - 196, NORMAL, ink,
                file ? nodes[id - FILE_RESULT].name : app_title(id));
            symbol(SYMBOL_RIGHT, x + w - 62, a + 17, 20, muted);
            hit(r, a, w - 44, 54, id);
        }
        return;
    }
    int cards[2] = {-1, -1};
    for (int i = FIRST; i < SLOTS; i++)
        if (user_document(i)) {
            if (cards[0] < 0 || meta[i].mtime >= meta[cards[0]].mtime) {
                cards[1] = cards[0];
                cards[0] = i;
            } else if (cards[1] < 0 || meta[i].mtime >= meta[cards[1]].mtime)
                cards[1] = i;
        }
    int top = y + 96;
    if (cards[0] >= 0) {
        label(r + 4, top + 23, BOLD, ink, tr("Continue", "ادامه"));
        symbol(collapsed ? SYMBOL_EXPAND : SYMBOL_MIN, x + w - 57, top + 3, 24, muted);
        hit(r, top, w - 44, 36, TOGGLE_CONTINUE);
        top += 39;
        if (!collapsed) {
            for (int i = 0; i < 2 && cards[i] >= 0; i++) {
                int a = r + i * 301, f = cards[i];
                roundbox(a, top, 291, 70, 17, over(a, top, 291, 70) ? selected() : tile());
                symbol(SYMBOL_DOC, a + 15, top + 18, 33, prefs.dark ? 0xa8c7fa : accent);
                cut(a + 60, top + 29, 218, BOLD, ink, nodes[f].name);
                cut(a + 60, top + 52, 215, NORMAL, muted, path(nodes[f].parent));
                hit(a, top, 291, 70, FILE_RESULT + f);
            }
            top += 84;
        }
    }
    int cell = 118;
    bool suggestions = h - (top - y) > 442;
    if (suggestions) {
        for (int i = 0; i < 5; i++) {
            int a = r + 1 + i * cell;
            if (over(a, top, cell, 93))
                roundbox(a + 2, top, cell - 4, 93, 18, tile());
            app_icon(recent[i], a + 33, top + 6, 52);
            center(a + 59, top + 82, NORMAL, ink, app_title(recent[i]));
            hit(a, top, cell, 93, recent[i]);
        }
        top += 109;
    }
    box(r + 6, top, w - 56, 1, prefs.dark ? 0x45484e : 0xc9d2e2);
    top += 21;
    int rows = MAX(1, (n + 4) / 5);
    int row = MIN(111, (h - (top - y) - 10) / rows);
    for (int k = 0; k < n; k++) {
        int id = list[k], a = r + 1 + (k % 5) * cell, b = top + (k / 5) * row;
        int size = MIN(58, row - 34);
        if (over(a, b, cell, row) || k == selected_app)
            roundbox(a + 2, b, cell - 4, row - 3, 18, k == selected_app ? selected() : tile());
        app_icon(id, a + (cell - size) / 2, b + 6, size);
        center(a + 59, b + size + 29, NORMAL, ink, app_title(id));
        hit(a, b, cell, row, id);
    }
}
static void circle_control(int x, int y, int sym, int id, bool active) {
    Color c = active ? selected() : tile();
    roundbox(x, y, 44, 44, 22, over(x, y, 44, 44) ? stroke : c);
    symbol(sym, x + 10, y + 10, 24, ink);
    hit(x, y, 44, 44, id);
}
static const char *months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                               "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static Color emphasis(void) {
    return prefs.dark ? 0xa8c7fa : 0x0b57d0;
}
static Color on_color(void) {
    return prefs.dark ? 0x062e6f : WHITE;
}
static void quick_tile(int a, int b, int sym, const char *name, const char *sub, int id, bool on,
                       int arrow) {
    Color fg = on ? on_color() : ink;
    roundbox(a, b, 194, 71, 22, on ? emphasis() : tile());
    if (over(a, b, 194, 71))
        glass(a, b, 194, 71, 22, ink, 20);
    symbol(sym, a + 16, b + 22, 26, fg);
    cut(a + 52, b + (sub ? 31 : 41), arrow ? 103 : 137, BOLD, fg, name);
    if (sub)
        cut(a + 52, b + 53, 124, NORMAL, on ? fg : muted, sub);
    hit(a, b, 194, 71, id);
    if (arrow) {
        symbol(SYMBOL_NEXT, a + 157, b + 23, 24, fg);
        hit(a + 148, b, 46, 71, arrow);
    }
}
static void quick(void) {
    int x = width - 448, y = height - 548 + menu_shift();
    bubble(x, y, 436, 474);
    quick_tile(x + 18, y + 18, SYMBOL_NET, "Ethernet",
               connected ? tr("Connected", "متصل") : tr("Offline", "قطع"), TOGGLE_NET, connected,
               NETWORK);
    quick_tile(x + 224, y + 18, SYMBOL_KEYBOARD, tr("Keyboard", "صفحه کلید"),
               keyboard_is_persian() ? "فارسی" : "English", LANG, false, TOUCH);
    quick_tile(x + 18, y + 101, SYMBOL_CAPTURE, tr("Screen capture", "تصویر صفحه"), NULL, 640,
               false, 0);
    quick_tile(x + 224, y + 101, SYMBOL_BELL, tr("Do not disturb", "مزاحم نشوید"), NULL, TOGGLE_DND,
               quiet, 0);
    quick_tile(x + 18, y + 184, SYMBOL_DARK, tr("Dark theme", "ظاهر تیره"), NULL, TOGGLE_THEME,
               prefs.dark, 0);
    quick_tile(x + 224, y + 184, SYMBOL_NIGHT, tr("Night Light", "نور شب"), NULL, TOGGLE_NIGHT,
               night != 0, 0);
    for (int i = 0; i < 2; i++) {
        int b = y + 277 + 57 * i, v = i ? sound_level : lamp;
        int sym = i ? (sound_level ? SYMBOL_VOLUME : SYMBOL_MUTE) : SYMBOL_BRIGHT;
        int left = x + 19, track = 352;
        roundbox(left, b, track, 44, 22, tile());
        roundbox(left, b, 44 + (track - 44) * v / 100, 44, 22, emphasis());
        symbol(sym, left + 10, b + 10, 24, on_color());
        if (i)
            hit(left, b, 44, 44, TOGGLE_MUTE);
        hit(left + 44, b, track - 44, 44, i ? WARM : BRIGHT);
        circle_control(x + 379, b, i ? SYMBOL_VOLUME : SYMBOL_DISPLAY, i ? 641 : SETTINGS, false);
    }
    box(x + 22, y + 393, 392, 1, stroke);
    circle_control(x + 18, y + 411, SYMBOL_POWER, POWER, false);
    circle_control(x + 72, y + 411, SYMBOL_ACCOUNT, FETCH, false);
    struct date d = now();
    center(x + 226, y + 438, NORMAL, ink, fmt("%s %d", months[d.month - 1], d.day));
    hit(x + 157, y + 410, 135, 45, CALENDAR);
    circle_control(x + 320, y + 411, SYMBOL_OVERVIEW, OVERVIEW, false);
    circle_control(x + 374, y + 411, SYMBOL_SETTINGS, SETTINGS, false);
}
static int month_delta;
static int month_days(int year, int m) {
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return days[m - 1] + (m == 2 && year % 4 == 0 && (year % 100 || year % 400 == 0));
}
static void calendar(void) {
    int x = width - 448, y = height - 509 + menu_shift();
    bubble(x, y, 436, 431);
    struct date d = now();
    int m = d.month - 1 + month_delta, year = d.year;
    while (m < 0) {
        m += 12;
        year--;
    }
    year += m / 12;
    m = m % 12 + 1;
    static const char *names[] = {"January",   "February", "March",    "April",
                                  "May",       "June",     "July",     "August",
                                  "September", "October",  "November", "December"};
    label(x + 28, y + 53, BODY, ink, fmt("%s %d", names[m - 1], year));
    circle_control(x + 312, y + 23, SYMBOL_PREV, MONTH_PREV, false);
    circle_control(x + 370, y + 23, SYMBOL_NEXT, MONTH_NEXT, false);
    int n = year - 1, offset = (n + n / 4 - n / 100 + n / 400 + 1) % 7;
    for (int i = 1; i < m; i++)
        offset = (offset + month_days(year, i)) % 7;
    for (int i = 0; i < 7; i++)
        center(x + 53 + i * 55, y + 111, BOLD, muted,
               ((const char *[]){"S", "M", "T", "W", "T", "F", "S"})[i]);
    for (int day = 1; day <= month_days(year, m); day++) {
        int k = offset + day - 1, a = x + 53 + k % 7 * 55, b = y + 148 + k / 7 * 44;
        bool today = month_delta == 0 && day == d.day;
        if (today)
            roundbox(a - 19, b - 19, 38, 38, 19, accent);
        center(a, b + 6, NORMAL, today ? WHITE : ink, fmt("%d", day));
    }
    label(x + 25, y + 405, NORMAL, muted, tr("Today", "امروز"));
    hit(x + 13, y + 373, 115, 52, MONTH_TODAY);
}
static void overview(void) {
    glass(0, 0, width, height, 0, 0x102342, 160);
    center(width / 2, 56, TITLE, WHITE, tr("Overview", "نمای کلی"));
    int n = 0;
    for (int i = 1; i <= LAST_GUI; i++)
        if (running & (1u << i))
            n++;
    int cols = n > 6 ? 4 : n > 4 ? 3 : 2, rows = MAX(1, (n + cols - 1) / cols);
    int w = MIN((width - 130) / cols, (height - 200 - rows * 45) / rows * 1088 / 696);
    int h = w * 696 / 1088, k = 0;
    if (!n)
        center(width / 2, height / 2, BODY, WHITE,
               tr("No open windows", "پنجره‌ای باز نیست"));
    for (int i = 1; i <= LAST_GUI; i++)
        if (running & (1u << i)) {
            int x = (width - cols * (w + 22)) / 2 + (k % cols) * (w + 22) + 11;
            int y = (height - rows * (h + 45)) / 2 + (k / cols) * (h + 45);
            label(x + 4, y - 12, BOLD, WHITE, app_name(i));
            if (over(x, y, w, h))
                roundbox(x - 4, y - 4, w + 8, h + 8, 16, 0x9fceff);
            live_preview(i, x, y, w, h, false);
            hit(x, y, w, h, i);
            k++;
        }
}
void shelf(void) {
    int y = height - 64;
    Color bar = prefs.dark ? 0x202124 : 0xd9e7fa;
    frost(0, y, width, 64, 0, bar, prefs.dark ? 156 : 164);
    glass(0, y, width, 1, 0, WHITE, 69);
    if (overlay == LAUNCH || over(5, y + 4, 56, 56))
        glass(7, y + 6, 52, 52, 26, WHITE, 90);
    roundbox(12, y + 11, 42, 42, 21, prefs.dark ? 0x3c4043 : 0xe6edf8);
    roundbox(21, y + 20, 24, 24, 12, ink);
    roundbox(24, y + 23, 18, 18, 9, prefs.dark ? 0x3c4043 : 0xe6edf8);
    hit(3, y + 1, 60, 62, LAUNCH);
    icon(29, 75, y + 12, 40);
    if (bixie_listening()) {
        roundbox(107, y + 10, 13, 13, 7, 0x162638);
        roundbox(109, y + 12, 9, 9, 5, 0x66ffc0);
    }
    hit(66, y + 3, 58, 58, BIXIE);
    int ids[LAST_GUI + 1] = {WEB, FILES, TERMINAL, STORE, EDITOR, SETTINGS}, n = 6;
    for (int i = 1; i <= LAST_GUI; i++) {
        if (!(running & (1u << i)))
            continue;
        bool pinned = false;
        for (int j = 0; j < n; j++)
            if (ids[j] == i)
                pinned = true;
        if (!pinned)
            ids[n++] = i;
    }
    int step = MIN(60, (width - 560) / n), size = MIN(44, step - 6), a = width / 2 - n * step / 2;
    for (int i = 0; i < n; i++, a += step) {
        int id = ids[i], cx = a + step / 2;
        bool hover = over(a, y, step, 64);
        if (hover) {
            glass(a + 3, y + 5, step - 6, 52, 26, WHITE, 80);
            const char *t = app_name(id);
            int w = string_width(NORMAL, t) + 30;
            roundbox(cx - w / 2, y - 46, w, 36, 13, 0x253048);
            center(cx, y - 22, NORMAL, WHITE, t);
        }
        app_icon(id, cx - size / 2, y + 30 - size / 2, size);
        if (running & (1u << id)) {
            int l = app == id ? 20 : 6;
            roundbox(cx - l / 2, y + 56, l, 4, 2, ink);
        }
        hit(a, y, step, 64, PINNED + id);
    }
    int t = width - 148;
    Color chip = prefs.dark ? 0x3c4043 : 0xe2edff;
    roundbox(t - 193, y + 12, 40, 40, 20, overlay == NOTIFICATIONS ? selected() : chip);
    symbol(SYMBOL_BELL, t - 184, y + 21, 22, ink);
    if ((*notification || web_busy) && !quiet)
        roundbox(t - 166, y + 16, 10, 10, 5, emphasis());
    if (quiet)
        box(t - 182, y + 31, 18, 2, chip);
    hit(t - 193, y + 12, 40, 40, NOTIFICATIONS);
    roundbox(t - 147, y + 12, 54, 40, 20, chip);
    center(t - 120, y + 38, BOLD, ink, keyboard_is_persian() ? "FA" : "EN");
    hit(t - 147, y + 12, 54, 40, LANG);
    struct date d = now();
    roundbox(t - 87, y + 12, 81, 40, 20, overlay == CALENDAR ? selected() : chip);
    center(t - 47, y + 38, BOLD, ink, fmt("%s %d", months[d.month - 1], d.day));
    hit(t - 87, y + 12, 81, 40, CALENDAR);
    roundbox(t, y + 12, 138, 40, 20, overlay == QUICK ? selected() : chip);
    symbol(connected ? SYMBOL_NET : SYMBOL_OFFLINE, t + 10, y + 21, 22, ink);
    symbol(SYMBOL_POWERED, t + 34, y + 21, 22, ink);
    center(t + 93, y + 38, BOLD, ink, time_str(false));
    hit(t, y + 12, 138, 40, QUICK);
}
void shell_popup(void) {
    if (overlay && overlay != OVERVIEW) {
        hit(0, 0, width, height - 64, 0);
        if (overlay == LAUNCH)
            launcher();
        if (overlay == BIXIE)
            bixie_draw();
        if (overlay == CALENDAR)
            calendar();
        if (overlay == QUICK)
            quick();
    }
}
void shell_overlay(void) {
    if (overlay == OVERVIEW)
        overview();
    shelf();
    if (popup_allowed())
        popup_save();
    shell_popup();
    menubar();
    if (overlay == NOTIFICATIONS && web_busy) {
        int x = width - 440, y = height - 200 - (*notification ? 120 : 0);
        bubble(x, y, 428, 120);
        cut(x + 24, y + 34, 380, BOLD, ink, web_status);
        cut(x + 24, y + 70, 380, NORMAL, muted,
            web_total ? fmt("%d / %d KiB   •   %d%%", (int)(web_size / 1024), (int)(web_total / 1024),
                            (int)((uint64_t)web_size * 100 / web_total))
                      : fmt("%d KiB received", (int)(web_size / 1024)));
        roundbox(x + 24, y + 90, 380, 5, 2, stroke);
        if (web_total && web_size)
            roundbox(x + 24, y + 90, (int)((uint64_t)380 * web_size / web_total), 5, 2, accent);
    } else if (overlay == NOTIFICATIONS && !*notification) {
        bubble(width - 440, height - 196, 428, 120);
        center(width - 226, height - 130, BODY, muted, tr("No notifications", "اعلانی نیست"));
    }
    if (*notification &&
        (overlay == NOTIFICATIONS || (!quiet && !overlay && ticks < notify_until))) {
        int x = width - 442, y = height - 192;
        bubble(x, y, 424, 105);
        icon(0, x + 16, y + 18, 42);
        label(x + 70, y + 35, BOLD, ink, "OpenBerlyx");
        cut(x + 24, y + 79, 374, NORMAL, ink, notification);
        center(x + 390, y + 35, TITLE, muted, "×");
        hit(x + 354, y, 70, 60, DISMISS);
    }
}
void ui_slide(int x, bool down) {
    if (!sliding)
        return;
    if (!down) {
        if (sliding == WARM && sound_level) {
            prior_volume = sound_level;
            tone();
        }
        sliding = 0;
        persist();
        return;
    }
    int v = CLAMP((x - width + 385) * 100 / 308, 0, 100);
    if (sliding == BRIGHT)
        lamp = MAX(20, v);
    else
        sound_level = v;
    dirty = true;
}
bool ui_action(int id) {
    if (bixie_action(id))
        return true;
    if (id >= PINNED && id <= PINNED + LAST_GUI) {
        int win = id - PINNED;
        if (app == win && !overlay)
            minimize();
        else
            open_app(win);
        return true;
    }
    if (id == TOGGLE_CONTINUE) {
        collapsed = !collapsed;
        persist();
        return true;
    }
    if (id == TOGGLE_DND) {
        quiet = !quiet;
        persist();
        return true;
    }
    if (id == TOGGLE_NIGHT) {
        night = night ? 0 : 68;
        persist();
        return true;
    }
    if (id == TOGGLE_MUTE) {
        if (sound_level) {
            prior_volume = sound_level;
            sound_level = 0;
        } else {
            sound_level = prior_volume;
            tone();
        }
        persist();
        return true;
    }
    if (id == MENU_TOGGLE) {
        desktop_flags ^= 2;
        persist();
        return true;
    }
    if (id >= FIRST_MENU && id <= WINDOW_MENU) {
        menu_open(id);
        return true;
    }
    if (menu_active())
        overlay = 0;
    if (id == PICK)
        return true;
    if (id == NEXT_STEP || id == PREV_STEP) {
        setup += id == NEXT_STEP ? 1 : -1;
        if (setup == 4) {
            setup = 0;
            persist();
            notice(mounted ? "Desktop preferences saved" : "Live session • Files are in memory");
            logline("Setup complete");
        }
        return true;
    }
    if (id == TOGGLE_NET) {
        panel_action(prefs.offline || !connected ? RECONNECT : DISCONNECT);
        return true;
    }
    if (id == TOGGLE_THEME) {
        panel_action(THEME + !prefs.dark);
        return true;
    }
    if (id == WARM || id == BRIGHT) {
        sliding = id;
        ui_slide(mx, true);
        return true;
    }
    if (id == DISMISS) {
        notification[0] = 0;
        return true;
    }
    if (id == CLEAR_QUERY) {
        query[0] = 0;
        selected_app = -1;
        return true;
    }
    if (id == MONTH_PREV || id == MONTH_NEXT || id == MONTH_TODAY) {
        month_delta =
            id == MONTH_TODAY ? 0 : CLAMP(month_delta + (id == MONTH_NEXT ? 1 : -1), -120, 120);
        return true;
    }
    if (id >= FILE_RESULT && id < FILE_RESULT + SLOTS) {
        overlay = 0;
        edit_file(id - FILE_RESULT);
        return true;
    }
    if (id == NOTIFICATIONS || id == OVERVIEW || id == QUICK || id == LAUNCH || id == CALENDAR) {
        month_delta = 0;
        selected_app = -1;
        overlay = overlay == id ? 0 : id;
        query[0] = 0;
        logline(fmt("Overlay %d", overlay));
        return true;
    }
    overlay = 0;
    if (id >= SHOW_PORT && id < SHOW_PORT + LEN(catalog)) {
        run_port(id - SHOW_PORT);
        return true;
    }
    return false;
}
bool ui_key(int act, const char *s) {
    if (setup) {
        if (act == ENTER)
            ui_action(NEXT_STEP);
        return true;
    }
    if (overlay == BIXIE) {
        bixie_key(act, s);
        return true;
    }
    if (act == F1 + 10 || act == F1 + 11) {
        ui_action(act == F1 + 10 ? LAUNCH : OVERVIEW);
        return true;
    }
    if (!overlay)
        return false;
    if (act == ESC) {
        overlay = 0;
        return true;
    }
    if (overlay == LAUNCH) {
        int list[SCRIPT + 1 + LEN(catalog)], n = 0;
        for (int i = 0; i < SCRIPT + 1 + LEN(catalog); i++) {
            int id = match_app(i);
            if (id)
                list[n++] = id;
        }
        if (*query)
            for (int i = FIRST; i < SLOTS && n < LEN(list); i++)
                if (user_document(i) && contains(nodes[i].name, query))
                    list[n++] = FILE_RESULT + i;
        if (act == ENTER && n) {
            int id = list[CLAMP(selected_app, 0, n - 1)];
            if (id < SHOW_PORT)
                open_app(id);
            else
                ui_action(id);
        } else if (act >= LEFT && act <= DOWN && n) {
            int inc = act == RIGHT || act == DOWN ? 1 : -1;
            if (!*query && (act == UP || act == DOWN))
                inc *= 5;
            selected_app = selected_app < 0 ? 0 : CLAMP(selected_app + inc, 0, n - 1);
        } else {
            if (act == BACK)
                backspace(query);
            else
                add(query, s);
            selected_app = *query ? 0 : -1;
        }
    }
    return true;
}

bool popup_allowed(void) {
    return !modal && !setup && !web_busy && !night && lamp == 100 &&
           (overlay == LAUNCH || overlay == QUICK || overlay == CALENDAR);
}
bool layered_allowed(void) {
    return !overlay && !modal && !setup && !web_busy && !peer && !night && lamp == 100 &&
           !(desktop_flags & 2) && !keyboard_visible() && !(ticks < notify_until && !quiet);
}
