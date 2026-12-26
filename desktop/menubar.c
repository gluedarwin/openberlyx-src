// The shell owns this menu. Entries dispatch the same actions as the
// corresponding LVGL controls, including the editor's unsaved-file guard.
#include "desktop/apps.h"
static struct item {
    const char *text;
    int action;
} items[9];
static int count, choice;

static void item(const char *text, int action) {
    if (count < LEN(items))
        items[count++] = (struct item){text, action};
}
static void entries(int menu) {
    count = 0;
    switch (menu) {
    case FIRST_MENU:
        item(tr("About OpenBerlyx", "درباره سیستم"), FETCH);
        item(app_name(SETTINGS), SETTINGS);
        item(app_name(STORE), STORE);
        item(app_name(MONITOR), MONITOR);
        item(app_name(POWER), POWER);
        break;
    case FILE_MENU:
        if (app == EDITOR) {
            item(tr("New document", "سند جدید"), EDIT_NEW);
            item(tr("Save", "ذخیره"), EDIT_SAVE);
        } else if (app == FILES) {
            item(tr("New file", "سند جدید"), NEW_FILE);
            item(tr("New folder", "پوشه جدید"), NEW_FOLDER);
            item(tr("Open selection", "باز کردن"), OPEN_ITEM);
            item(tr("Rename", "تغییر نام"), RENAME);
        } else if (app == TERMINAL) {
            item(tr("New tab", "زبانه جدید"), NEW_TERMINAL);
            item(tr("Close tab", "بستن زبانه"), CLOSE);
        } else {
            item(app_name(FILES), FILES);
            item(app_name(EDITOR), EDITOR);
            item(app_name(TERMINAL), TERMINAL);
        }
        break;
    case VIEW_MENU:
        item(tr("Applications", "برنامه‌ها"), LAUNCH);
        item(tr("Overview", "نمای کلی"), OVERVIEW);
        item(tr("Quick settings", "تنظیمات سریع"), QUICK);
        item(tr("Screenshot", "تصویر صفحه"), 640);
        item(tr("On-screen keyboard", "صفحه کلید"), TOUCH);
        break;
    case WINDOW_MENU:
        if (app) {
            item(tr("Minimize", "کوچک کردن"), MINIMIZE);
            item(tr("Toggle size", "تغییر اندازه"), ZOOM);
            item(peer ? tr("End split", "پایان تقسیم") : tr("Split view", "تقسیم صفحه"), SPLIT);
            item(tr("Close", "بستن"), CLOSE);
        }
        for (int i = 1; i <= LAST_GUI; i++)
            if (i != app && (running & (1u << i)))
                item(app_name(i), i);
        if (!count)
            item(tr("Applications", "برنامه‌ها"), LAUNCH);
        break;
    }
}
bool menu_active(void) {
    return overlay >= FIRST_MENU && overlay <= WINDOW_MENU;
}
void menu_open(int id) {
    overlay = overlay == id ? 0 : id;
    choice = 0;
    entries(overlay);
}
int menu_key(int act) {
    if (!count)
        return 0;
    if (act == UP || act == DOWN)
        choice = (choice + count + (act == DOWN ? 1 : -1)) % count;
    if (act == ENTER)
        return items[choice].action;
    return 0;
}
void menubar(void) {
    if (!(desktop_flags & 2) || (overlay && !menu_active()))
        return;
    glass(0, 0, width, 40, 0, 0x081a38, 119);
    glass(0, 39, width, 1, 0, WHITE, 58);
    icon(0, 16, 7, 26);
    int ids[] = {FIRST_MENU, FILE_MENU, VIEW_MENU, WINDOW_MENU};
    const char *labels[] = {app_name(app), tr("File", "پرونده"), tr("View", "نما"),
                            tr("Window", "پنجره")};
    int x = 48, left = 0;
    for (int i = 0; i < 4; i++) {
        int w = string_width(BOLD, labels[i]) + 32;
        bool selected = overlay == ids[i];
        if (selected)
            left = x;
        if (selected || over(x, 3, w, 34))
            glass(x, 3, w, 34, 10, WHITE, 60);
        center(x + w / 2, 26, BOLD, WHITE, labels[i]);
        hit(x, 3, w, 34, ids[i]);
        x += w;
    }
    hit(5, 0, 41, 40, FIRST_MENU);
    const char *date = date_str();
    label(width - 26 - string_width(NORMAL, date), 26, NORMAL, WHITE, date);
    hit(width - 220, 0, 220, 40, QUICK);
    if (!menu_active())
        return;
    int h = count * 43 + 16;
    glass(left - 3, 46, 278, h + 5, 17, 0x102243, 60);
    ui_card(left, 44, 272, h, bg);
    for (int i = 0; i < count; i++) {
        int y = 52 + i * 43;
        ui_select(left + 8, y, 256, 42, items[i].action, choice == i);
        cut(left + 26, y + 28, 228, NORMAL, ink, items[i].text);
    }
}
