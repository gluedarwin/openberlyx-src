#include "desktop/apps.h"
#include "desktop/compositor.h"
#include <string.h>
static int anchor, first_row;
static bool follow = true, reflow = true;

static int folder = HOME, selection = -1, page, rows = 8, dialog, edit_id = -1, position;
static char name[NAMELEN], content[SIZE];
bool modal, modified;
static const char *save_error;
static const char *document_name(void) {
    return edit_id < 0 ? tr("Untitled", "بی‌نام") : nodes[edit_id].name;
}
#include "theropoda/edit.h"
static const char *place(int i) {
    if (i == HOME)
        return tr("Home", "خانه");
    if (i == DOCS)
        return tr("Documents", "اسناد");
    if (i == DOWNLOADS)
        return tr("Downloads", "دانلودها");
    if (i == PORTS)
        return tr("Ports", "برنامه‌ها");
    return nodes[i].name;
}
static void prompt(int action) {
    dialog = action;
    save_error = NULL;
    name[0] = 0;
    modal = true;
    if (action == RENAME)
        copy(name, nodes[selection].name);
    if (action == EDIT_SAVE_CLOSE && edit_id >= 0)
        copy(name, nodes[edit_id].name);
}
static void load_document(int id) {
    head = count = redone = 0;
    edit_id = id;
    copy(content, id < 0 ? "" : files[id]);
    anchor = position = strlen(content);
    follow = reflow = true;
    first_row = 0;
    modified = false;
}
void edit_file(int id) {
    if (id >= 0 && (!desktop_access(id, 4) || nodes[id].kind != TEXT ||
                    (meta[id].mode & 0170000) != 0100000 || meta[id].link)) {
        notice("Permission denied or unsupported file type");
        return;
    }
    scroll_reset(EDITOR);
    if (modified && id != edit_id) {
        notice("Save the current document first");
        open_app(EDITOR);
        return;
    }
    if (id != edit_id || !modified)
        load_document(id);
    open_app(EDITOR);
}
void detach_file(int id) {
    if (edit_id == id) {
        edit_id = -1;
        modified = true;
    }
    if (selection == id)
        selection = -1;
    if (folder == id)
        folder = HOME;
}
// A changed name creates a new document. Never overwrite an unrelated file.
static bool save_document(const char *filename) {
    if (edit_id >= 0 && eq(filename, nodes[edit_id].name)) {
        if (!desktop_access(edit_id, 2) || !write_file(edit_id, content))
            return false;
        notice(tr("Saved", "ذخیره شد"));
    } else {
        if (!desktop_access(DOCS, 3))
            return false;
        int id = create(DOCS, filename, TEXT, content);
        if (id < 0)
            return false;
        selection = edit_id = id;
        notice(tr("Saved in Documents", "در اسناد ذخیره شد"));
    }
    modified = false;
    return true;
}
static void save(void) {
    if (modal && dialog == EDIT_CLOSE)
        prompt(EDIT_SAVE_CLOSE);
    else if (edit_id < 0)
        prompt(EDIT_SAVE);
    else if (!save_document(nodes[edit_id].name))
        notice(fs_error);
}
static void submit(void) {
    if (dialog == EDIT_CLOSE) {
        save();
        return;
    }
    if (dialog == EDIT_SAVE || dialog == EDIT_SAVE_CLOSE) {
        if (!save_document(name)) {
            save_error = fs_error;
            return;
        }
        modal = false;
        if (dialog == EDIT_SAVE_CLOSE)
            close_window();
        return;
    }
    if (dialog == DELETE_ITEM) {
        if (selection == edit_id && modified) {
            notice("Save this file first");
            return;
        }
        if (!desktop_remove(selection) || !erase(selection)) {
            notice(fs_error);
            return;
        }
        if (selection == edit_id)
            edit_id = -1;
        if (selection == cwd)
            cwd = HOME;
        selection = -1;
    } else if (dialog == RENAME) {
        if (!desktop_remove(selection) || !rename_node(selection, name)) {
            notice(fs_error);
            return;
        }
    } else if (dialog == DISCARD) {
        modified = false;
        edit_file(-1);
    } else {
        if (!desktop_access(folder, 3)) {
            notice(fs_error);
            return;
        }
        int id = create(folder, name, dialog == NEW_FOLDER ? DIR : TEXT, "");
        if (id < 0) {
            notice(fs_error);
            return;
        }
        selection = id;
        if (dialog == NEW_FILE)
            edit_file(id);
    }
    modal = false;
}
void file_action(int id) {
    if (id == DIALOG_CANCEL) {
        modal = false;
        return;
    }
    if (id == SUBMIT) {
        submit();
        return;
    }
    if (id == EDIT_CLOSE) {
        prompt(EDIT_CLOSE);
        return;
    }
    if (id == DISCARD_CLOSE) {
        if (modal && dialog == EDIT_CLOSE) {
            scroll_reset(EDITOR);
            load_document(-1);
            close_window();
        }
        return;
    }
    if (id == EDIT_SAVE) {
        save();
        return;
    }
    if (id == EDIT_NEW) {
        if (modified)
            prompt(DISCARD);
        else
            edit_file(-1);
        return;
    }
    if (id == NEW_FILE || id == NEW_FOLDER) {
        if (folder == PORTS || !desktop_access(folder, 3)) {
            notice("Permission denied. Use dosu in Terminal for system files.");
            return;
        }
        prompt(id);
        return;
    }
    if (id == PREV) {
        page = MAX(0, page - 1);
        return;
    }
    if (id == NEXT) {
        page++;
        return;
    }
    if (id >= ROW) {
        if (binary_dir(folder)) {
            int i = id - ROW;
            if (binary_name(i))
                notice(fmt("%s/%s  •  %d bytes", path(folder), binary_name(i), binary_size(i)));
            return;
        }
        if (selection != id - ROW) {
            selection = id - ROW;
            return;
        }
        id = OPEN_ITEM;
    }
    if (id == RENAME || id == DELETE_ITEM) {
        if (selection < FIRST || nodes[selection].kind == PACKAGE) {
            notice("Select a personal file or folder");
            return;
        }
        prompt(id);
        return;
    }
    if (id == GO_SYSTEM || id == GO_BIN || id == GO_USR_BIN)
        folder = id == GO_SYSTEM ? ROOT : id == GO_BIN ? bin_dir : usr_bin_dir;
    else if (id == GO_UP)
        folder = nodes[folder].parent;
    else if (id >= GO_HOME && id <= GO_PORTS)
        folder = HOME + id - GO_HOME;
    else if (id == OPEN_ITEM && selection >= 0) {
        if (nodes[selection].kind == DIR && !desktop_access(selection, 5)) {
            notice(fs_error);
            return;
        }
        if (nodes[selection].kind == DIR)
            folder = selection;
        else if (nodes[selection].kind == TEXT) {
            edit_file(selection);
            return;
        } else {
            open_app(STORE);
            return;
        }
    } else
        return;
    page = 0;
    selection = -1;
}
void file_key(int act, const char *s) {
    if (modal) {
        if (act == ESC)
            modal = false;
        else if (act == ENTER ||
                 (act == SAVE &&
                  (dialog == EDIT_CLOSE || dialog == EDIT_SAVE_CLOSE || dialog == EDIT_SAVE)))
            submit();
        else if (dialog != DELETE_ITEM && dialog != DISCARD && dialog != EDIT_CLOSE) {
            save_error = NULL;
            if (act == BACK)
                backspace(name);
            else
                add(name, s);
        }
        return;
    }
    if (act == ENTER)
        file_action(OPEN_ITEM);
    if (act == BACK)
        file_action(GO_UP);
    if (act == DEL)
        file_action(DELETE_ITEM);
    if (act == UP || act == DOWN) {
        int delta = act == UP ? -1 : 1;
        int i = selection >= 0 ? selection : act == UP ? SLOTS : 0;
        do
            i += delta;
        while (i > 0 && i < SLOTS && (!nodes[i].kind || nodes[i].parent != folder));
        if (i > 0 && i < SLOTS) {
            selection = i;
            int n = 0;
            for (int j = 1; j < i; j++)
                if (nodes[j].kind && nodes[j].parent == folder)
                    n++;
            page = n / rows;
        }
    }
}
void dialog_draw(void) {
    int x = width / 2 - 250, y = height / 2 - 110;
    glass(0, 0, width, height, 0, 0x0b1628, 98);
    roundbox(x, y, 500, 220, 20, bg);
    if (dialog == EDIT_CLOSE) {
        label(x + 26, y + 43, TITLE, ink,
              tr("Save changes before closing?", "پیش از بستن ذخیره شود؟"));
        cut(x + 26, y + 99, 448, BODY, muted, document_name());
        button(x + 24, y + 154, 120, tr("Cancel", "لغو"), DIALOG_CANCEL, false);
        button(x + 196, y + 154, 140, tr("Discard", "دور انداختن"), DISCARD_CLOSE, false);
        button(x + 350, y + 154, 124, tr("Save", "ذخیره"), EDIT_SAVE, true);
        return;
    }
    bool saving = dialog == EDIT_SAVE || dialog == EDIT_SAVE_CLOSE;
    const char *heading = tr("New document", "سند جدید");
    if (dialog == NEW_FOLDER)
        heading = tr("New folder", "پوشه جدید");
    if (dialog == RENAME)
        heading = tr("Rename item", "تغییر نام");
    if (saving)
        heading = edit_id < 0 ? tr("Save in Documents", "ذخیره در اسناد")
                              : tr("Save document", "ذخیره سند");
    if (dialog == DELETE_ITEM)
        heading = tr("Delete this item?", "حذف شود؟");
    if (dialog == DISCARD)
        heading = tr("Discard unsaved changes?", "تغییرات حذف شود؟");
    label(x + 26, y + 43, TITLE, ink, heading);
    if (dialog == DELETE_ITEM || dialog == DISCARD)
        cut(x + 40, y + 102, 420, BODY, ink,
            dialog == DELETE_ITEM ? nodes[selection].name : "Unsaved document");
    else
        ui_entry(x + 24, y + 72, 452, name,
                 saving ? tr("File name", "نام پرونده") : tr("Name", "نام"), PICK, true);
    if (saving && save_error)
        cut(x + 26, y + 143, 448, NORMAL, ink, save_error);
    button(x + 215, y + 154, 120, tr("Cancel", "لغو"), DIALOG_CANCEL, false);
    button(x + 350, y + 154, 124,
           saving                  ? tr("Save", "ذخیره")
           : dialog == DELETE_ITEM ? tr("Delete", "حذف")
                                   : tr("Confirm", "تایید"),
           SUBMIT, true);
}
void file_draw(int x, int y, int w, int h) {
    if (folder < 0 || nodes[folder].kind != DIR || !desktop_access(folder, 5))
        folder = HOME;
    if (selection >= 0 && (!nodes[selection].kind || nodes[selection].parent != folder))
        selection = -1;
    box(x, y, 224, h, side);
    box(x + 223, y, 1, h, stroke);
    label(x + 22, y + 34, BOLD, muted, tr("Places", "مکان‌ها"));
    for (int i = HOME; i <= PORTS; i++) {
        int row = y + 52 + (i - 1) * 52;
        ui_select(x + 12, row, 200, 44, GO_HOME + i - HOME, folder == i);
        icon(i == PORTS ? STORE : 11, x + 24, row + 8, 28);
        label(x + 66, row + 28, folder == i ? BOLD : NORMAL, ink, place(i));
    }
    const int paths[] = {ROOT, bin_dir, usr_bin_dir};
    for (int i = 0; i < 3; i++) {
        int row = y + 258 + i * 42;
        if (paths[i] < 0 || row + 38 > y + h - 93)
            continue;
        ui_select(x + 12, row, 200, 38, GO_SYSTEM + i, folder == paths[i]);
        icon(i ? TERMINAL : 11, x + 24, row + 6, 26);
        label(x + 66, row + 25, BOLD, ink, i ? path(paths[i]) : tr("System  /", "سیستم  /"));
    }
    label(x + 22, y + h - 73, BOLD, ink,
          mounted ? tr("Local disk", "دیسک محلی") : tr("Live session", "حافظه موقت"));
    label(x + 22, y + h - 44, NORMAL, muted, fmt("%d KiB free", available() * 32));
    ui_bar(x + 22, y + h - 26, 176, 7, (SLOTS - available()) * 100 / SLOTS, accent);
    x += 248;
    w -= 272;
    button(x, y + 15, 64, tr("Up", "بالا"), GO_UP, false);
    cut(x + 80, y + 41, w - 376, BODY, ink, path(folder));
    if (desktop_access(folder, 3) && folder != PORTS) {
        button(x + w - 282, y + 15, 136, tr("New folder", "پوشه جدید"), NEW_FOLDER, false);
        button(x + w - 134, y + 15, 134, tr("New file", "سند جدید"), NEW_FILE, true);
    } else
        label(x + w - 125, y + 41, NORMAL, muted, tr("Read only", "فقط خواندنی"));
    box(x, y + 71, w, 1, stroke);
    label(x + 12, y + 98, BOLD, muted, tr("Name", "نام"));
    label(x + w - 264, y + 98, BOLD, muted, tr("Type", "نوع"));
    label(x + w - 125, y + 98, BOLD, muted, tr("Size", "اندازه"));
    rows = (h - 176) / 46;
    bool bin = binary_dir(folder);
    int n = 0;
    for (int i = 1; i < SLOTS; i++)
        if (nodes[i].kind && nodes[i].parent == folder)
            n++;
    if (bin)
        n = binary_count();
    if (page * rows >= n)
        page = 0;
    if (bin)
        for (int j = 0; j < rows && page * rows + j < n; j++) {
            int i = page * rows + j, row = y + 110 + j * 46;
            ui_select(x, row, w, 44, ROW + i, false);
            icon(TERMINAL, x + 10, row + 5, 34);
            cut(x + 58, row + 28, w - 330, BODY, ink, binary_name(i));
            label(x + w - 264, row + 28, NORMAL, muted, tr("Executable", "اجرایی"));
            label(x + w - 125, row + 28, NORMAL, muted,
                  fmt("%d KiB", (binary_size(i) + 1023) / 1024));
        }
    int k = 0;
    for (int i = 1; i < SLOTS; i++)
        if (nodes[i].kind && nodes[i].parent == folder) {
            int index = k++ - page * rows;
            if (index < 0 || index >= rows)
                continue;
            int row = y + 110 + 46 * index, kind = nodes[i].kind;
            ui_select(x, row, w, 44, ROW + i, selection == i);
            icon(kind == DIR ? 11 : kind == PACKAGE ? STORE : 12, x + 10, row + 5, 34);
            cut(x + 58, row + 28, w - 330, BODY, ink, place(i));
            label(x + w - 264, row + 28, NORMAL, muted,
                  kind == DIR       ? tr("Folder", "پوشه")
                  : kind == PACKAGE ? "Port"
                                    : tr("Text", "متن"));
            if (kind != DIR)
                label(x + w - 125, row + 28, NORMAL, muted, fmt("%d B", nodes[i].len));
        }
    if (!n)
        center(x + w / 2, y + h / 2, BODY, muted, tr("This folder is empty", "این پوشه خالی است"));
    box(x, y + h - 60, w, 1, stroke);
    if (n > rows) {
        button(x, y + h - 50, 48, "<", PREV, false);
        button(x + 58, y + h - 50, 48, ">", NEXT, false);
        label(x + 124, y + h - 24, NORMAL, ink, fmt("%d / %d", page + 1, (n + rows - 1) / rows));
    } else
        label(x, y + h - 24, NORMAL, muted, fmt("%d %s", n, tr("items", "مورد")));
    if (bin)
        return;
    if (desktop_access(folder, 3)) {
        button(x + w - 370, y + h - 50, 116, tr("Delete", "حذف"), DELETE_ITEM, false);
        button(x + w - 244, y + h - 50, 116, tr("Rename", "تغییر نام"), RENAME, false);
    }
    button(x + w - 118, y + h - 50, 118, tr("Open", "باز کردن"), OPEN_ITEM, true);
}
void file_scroll(int amount) {
    int n = binary_dir(folder) ? binary_count() : 0;
    for (int i = 1; i < SLOTS; i++)
        if (nodes[i].kind && nodes[i].parent == folder)
            n++;
    page = CLAMP(page + amount, 0, MAX(0, (n - 1) / MAX(1, rows)));
    dirty = true;
}
static uint16_t starts[SIZE + 1];
static int nrows, visible_rows, wrap_width;
static int after(int at) {
    if (content[at])
        do
            at++;
        while (((unsigned char)content[at] & 192) == 128);
    return at;
}
static int before(int at) {
    if (at)
        do
            at--;
        while (at && ((unsigned char)content[at] & 192) == 128);
    return at;
}
static int endof(int i) {
    int end = starts[i + 1];
    return end > starts[i] && content[end - 1] == '\n' ? end - 1 : end;
}
static int measure(int a, int b) {
    char old = content[b];
    content[b] = 0;
    int w = string_width(BODY, content + a);
    content[b] = old;
    return w;
}
static int rowof(int p) {
    int i = 0;
    while (i + 1 < nrows && starts[i + 1] <= p)
        i++;
    return i;
}
// Search on UTF-8 boundaries and measure the shaped run including joined Persian forms.
static void wrap(int pixels) {
    if (!reflow && wrap_width == pixels)
        return;
    reflow = false;
    wrap_width = pixels;
    nrows = 0;
    int at = 0;
    do {
        starts[nrows++] = at;
        int stop = at;
        while (content[stop] && content[stop] != '\n' && stop - at < 996)
            stop = after(stop);
        if (measure(at, stop) > pixels) {
            int lo = at, hi = stop;
            while (after(lo) < hi) {
                int mid = (lo + hi) / 2;
                while (mid > lo && ((unsigned char)content[mid] & 192) == 128)
                    mid--;
                if (mid == lo)
                    mid = after(lo);
                if (measure(at, mid) <= pixels)
                    lo = mid;
                else
                    hi = mid;
            }
            at = lo > at ? lo : after(at);
        } else if (content[stop] == '\n')
            at = stop + 1;
        else if (content[stop])
            at = stop;
        else {
            at = stop;
            break;
        }
    } while (nrows < SIZE);
    starts[nrows] = at;
}
static bool rtl(int a, int b) {
    for (int i = a; i < b; i = after(i)) {
        unsigned c = (unsigned char)content[i];
        if (c >= 0xd8 && c <= 0xdb)
            return true;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
            return false;
    }
    return prefs.layout;
}
static int xof(int row, int p) {
    int a = starts[row], b = endof(row), d = measure(a, CLAMP(p, a, b));
    return rtl(a, b) ? wrap_width - d : d;
}
static int nearest(int row, int x) {
    int a = starts[row], b = endof(row);
    if (rtl(a, b))
        x = wrap_width - x;
    int prev = 0;
    while (a < b) {
        int next = after(a), dx = measure(starts[row], next);
        if (x < (prev + dx) / 2)
            break;
        a = next;
        prev = dx;
    }
    return a;
}
int edit_step(int n) {
    int old = first_row, end = MAX(0, nrows - visible_rows);
    follow = false;
    if (!n)
        return end - old;
    first_row = CLAMP(first_row + n, 0, end);
    return first_row - old;
}
void edit_scroll(int delta) {
    scroll_reset(EDITOR);
    first_row = CLAMP(first_row + delta, 0, MAX(0, nrows - visible_rows));
    follow = false;
    dirty = true;
}
void editor_pointer(int x, int y, bool start) {
    wrap(MAX(1, wrap_width));
    int row = CLAMP(first_row + (MAX(0, y - 76 + scroll_pixels(EDITOR)) / 29), 0, nrows - 1);
    position = nearest(row, x - 88);
    if (start && !selecting)
        anchor = position;
    follow = dirty = true;
}
void editor_key(int act, const char *s) {
    scroll_reset(EDITOR);
    if (act == SAVE) {
        save();
        return;
    }
    follow = true;
    if (act == EDIT_ALL) {
        anchor = 0;
        position = strlen(content);
        return;
    }
    if (act == EDIT_TAB) {
        act = position == anchor ? 0 : EDIT_INDENT;
        s = "    ";
    }
    if (act >= EDIT_UNDO && act <= EDIT_OUTDENT) {
        code_action(act);
        return;
    }
    if (act == ESC) {
        anchor = position;
        return;
    }
    int a = MIN(anchor, position), b = MAX(anchor, position);
    if (act == LEFT || act == RIGHT || act == UP || act == DOWN || act == PAGE_UP ||
        act == PAGE_DOWN || act == EDIT_HOME || act == EDIT_END) {
        wrap(MAX(1, wrap_width));
        int i = rowof(position);
        if (act == EDIT_HOME)
            position = starts[i];
        else if (act == EDIT_END)
            position = endof(i);
        else if (act == LEFT || act == RIGHT) {
            bool back = (act == LEFT) != rtl(starts[i], endof(i));
            position = (!selecting && a != b) ? (back ? a : b)
                                              : (back ? before(position) : after(position));
        } else {
            int step = (act == PAGE_UP || act == PAGE_DOWN) ? MAX(1, visible_rows - 1) : 1;
            int dest = CLAMP(i + ((act == UP || act == PAGE_UP) ? -step : step), 0, nrows - 1);
            position = nearest(dest, xof(i, position));
        }
        if (!selecting)
            anchor = position;
        return;
    }
    if (!*s && act != ENTER && act != BACK && act != DEL)
        return;
    // Replace a selection atomically, including auto-indentation.
    if (act == ENTER) {
        int start = line_start(a), n = MIN(a, first_code(content, start)) - start;
        int more = a > start && (content[a - 1] == '{' || content[a - 1] == ':') ? 4 : 0;
        if (n + more + 2 > SIZE) {
            notice("Document full");
            return;
        }
        work[0] = '\n';
        memcpy(work + 1, content + start, n);
        memset(work + 1 + n, ' ', more);
        work[1 + n + more] = 0;
        s = work;
    }
    if (strlen(content) - (b - a) + strlen(s) >= SIZE) {
        notice("Document full");
        return;
    }
    if (a == b && ((act == BACK && !a) || (act == DEL && !content[a])))
        return;
    record_edit();
    if (a != b) {
        memmove(content + a, content + b, strlen(content + b) + 1);
        anchor = position = a;
        modified = reflow = true;
        if (act == BACK || act == DEL)
            return;
    }
    if (text_input(content, &position, SIZE, act, s))
        modified = reflow = true;
    anchor = position;
}
// Keep shaped multilingual runs intact. ASCII source can be colored token by token.
static bool word_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}
static void source_line(int x, int y, char *s) {
    static const char *keys[] = {
        "if",   "else", "for",   "while",  "return", "break", "continue", "int",   "char", "static",
        "void", "bool", "const", "struct", "def",    "class", "function", "local", "end",  "import",
        "from", "let",  "var",   "fn",     "pub",    "true",  "false",    "null",  "None"};
    for (char *p = s; *p; p++)
        if ((unsigned char)*p >= 128) {
            label(x, y, BODY, ink, s);
            return;
        }
    const char *token = comment_token();
    for (char *p = s; *p;) {
        char *start = p;
        Color c = ink;
        if (!strncmp(p, token, strlen(token))) {
            label(x, y, BODY, prefs.dark ? 0x99ba94 : 0x38643a, p);
            return;
        }
        if (*p == '"' || *p == 39) {
            char q = *p++;
            while (*p && *p != q) {
                if (*p == 92 && p[1])
                    p++;
                p++;
            }
            if (*p)
                p++;
            c = prefs.dark ? 0xffbc84 : 0x993d08;
        } else if (word_char(*p)) {
            while (word_char(*p))
                p++;
            if (*start >= '0' && *start <= '9')
                c = prefs.dark ? 0x84dad0 : 0x006c62;
            else
                for (int k = 0; k < LEN(keys); k++)
                    if ((int)strlen(keys[k]) == p - start && !strncmp(keys[k], start, p - start)) {
                        c = prefs.dark ? 0xa7bcff : accent;
                        break;
                    }
        } else
            p++;
        char save = *p;
        *p = 0;
        x += label(x, y, BODY, c, start);
        *p = save;
    }
}
void editor_draw(int x, int y, int w, int h) {
    cut(x + 22, y + 39, w - 788, BODY, ink, fmt("%s%s", document_name(), modified ? "  •" : ""));
    const char *tools[] = {"Undo", "Redo", "Comment", "Duplicate", ">>", "<<"};
    int sizes[] = {71, 71, 114, 110, 43, 43};
    int dx = x + w - 778;
    for (int i = 0; i < LEN(tools); i++) {
        button(dx, y + 14, sizes[i], tools[i], EDIT_UNDO + i, false);
        dx += sizes[i] + 4;
    }
    button(x + w - 298, y + 14, 105, tr("New", "جدید"), EDIT_NEW, false);
    button(x + w - 180, y + 14, 153, tr("Save  Ctrl+S", "ذخیره"), EDIT_SAVE, true);
    box(x, y + 66, w, 1, stroke);
    box(x, y + 67, 65, h - 106, side);
    box(x, y + h - 39, w, 39, side);
    hit(x + 65, y + 67, w - 65, h - 106, EDIT_BODY);
    wrap(w - 121);
    visible_rows = MAX(1, (h - 117) / 29);
    int current = rowof(position);
    if (follow)
        first_row = CLAMP(first_row, current - visible_rows + 1, current);
    first_row = CLAMP(first_row, 0, MAX(0, nrows - visible_rows));
    int lo = MIN(anchor, position), hi = MAX(anchor, position);
    int shift = scroll_pixels(EDITOR);
    scroll_clip(y + 67, y + h - 39);
    for (int i = first_row; i < nrows && i < first_row + visible_rows + (shift > 0); i++) {
        int a = starts[i], b = endof(i), base = y + 99 + (i - first_row) * 29 - shift;
        int start = x + 88;
        if (i == current)
            glass(x + 65, base - 22, w - 65, 29, 0, accent, 16);
        if (lo < starts[i + 1] && hi > a) {
            int p = xof(i, lo), q = xof(i, hi);
            roundbox(start + MIN(p, q), base - 21, MAX(3, MAX(p, q) - MIN(p, q)), 27, 4,
                     prefs.dark ? 0x385b88 : 0xbedaff);
        }
        center(x + 32, base, NORMAL, current == i ? accent : muted, fmt("%d", i + 1));
        char old = content[b];
        content[b] = 0;
        source_line(start + (rtl(a, b) ? wrap_width - string_width(BODY, content + a) : 0), base,
                    content + a);
        content[b] = old;
        if (i == current)
            box(start + xof(i, position), base - 18, 2, 23, accent);
    }
    scroll_unclip();
    if (nrows > visible_rows) {
        int track = h - 115, sz = MAX(24, track * visible_rows / nrows);
        roundbox(x + w - 12, y + 71 + (track - sz) * first_row / (nrows - visible_rows), 6, sz, 3,
                 muted);
    }
    label(x + 20, y + h - 13, NORMAL, muted,
          fmt("UTF-8    •    %d B     •    4 spaces     •    %s  Ctrl+/     •    Duplicate  Ctrl+D",
              (int)strlen(content), comment_token()));
    int line = 1, col = 1;
    for (int k = 0; k < position; k = after(k)) {
        if (content[k] == '\n') {
            line++;
            col = 1;
        } else
            col++;
    }
    label(x + w - 185, y + h - 13, NORMAL, muted, fmt("Ln %d    Col %d", line, col));
}
