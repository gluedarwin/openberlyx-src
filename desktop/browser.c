#include "desktop/compositor.h"
/* A lightweight fallback stays visible while the isolated page process lays out HTML. */
#include "desktop/apps.h"
#include "web.h"
#include <string.h>

enum {
    GO = 650,
    CLEAR,
    PREVIOUS,
    PAGEUP,
    PAGEDOWN,
    FORWARD,
    RELOAD,
    HOME_PAGE,
    SITE1,
    SITE2,
    SITE3,
    FOLLOW = 661
};
static char entry[1025], current[1025], history[24][1025], links[512][1025], status[192];
static struct line {
    char text[241];
    int link;
    bool heading;
} lines[4096];
static int count, link_count, top, shown;
static bool selected = true;
static int page = -1, pages, caret;
extern int entity(char **, char *);
static const char *sites[] = {"en.wikipedia.org/wiki/Main_Page", "developer.mozilla.org/en-US/",
                              "www.mozilla.org/en-US/"};

static bool styled;
static int text_rows;
const char *document_url(void) {
    return current;
}
void page_ready(int pixels, int runs) {
    styled = runs > 1;
    count = styled ? (pixels + 29) / 30 : text_rows;
    top = MIN(top, MAX(0, count - shown));
    if (styled)
        copy(status, fmt("HTTPS   •   %d layout items   •   %s", runs, current));
}
void resolve_url(const char *ref, char *dst) {
    dst[0] = 0;
    if (!*ref || *ref == '#')
        return;
    if (!strncmp(ref, "https://", 8))
        ref += 8;
    else if (!strncmp(ref, "//", 2))
        ref += 2;
    else {
        if (strchr(ref, ':'))
            return;
        const char *base = strchr(current, '/'), *tail = base;
        if (*ref != '/' && base)
            for (const char *p = base; *p && *p != '?' && *p != '#'; p++)
                if (*p == '/')
                    tail = p;
        size_t len = tail ? (size_t)(tail - current) : strlen(current);
        if (len + strlen(ref) + 2 > 1024)
            return;
        strcopy(dst, current, len + 1);
        if (*ref != '/')
            dst[len++] = '/';
        dst[len] = 0;
    }
    size_t n = strlen(dst);
    if (n + strlen(ref) > 1024) {
        dst[0] = 0;
        return;
    }
    strcopy(dst + n, ref, 1025 - n);
    char *hash = strchr(dst, '#');
    if (hash)
        *hash = 0;
}
static char lower(char c) {
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}
static bool prefix(const char *p, const char *q) {
    while (*q)
        if (lower(*p++) != *q++)
            return false;
    return true;
}
static int anchor(char *s) {
    while (*s && link_count < LEN(links)) {
        if (*s != ' ' && *s != '\n' && *s != '\t') {
            s++;
            continue;
        }
        s++;
        if (!prefix(s, "href"))
            continue;
        s += 4;
        while (*s == ' ')
            s++;
        if (*s != '=')
            continue;
        s++;
        while (*s == ' ')
            s++;
        char end = (*s == '"' || *s == '\'') ? *s++ : ' ';
        char *p = strchr(s, end);
        if (p)
            *p = 0;
        resolve_url(s, links[link_count]);
        if (*links[link_count])
            return link_count++;
        break;
    }
    return -1;
}
static void parse(char *s) {
    int link = -1, col = 0, bytes = 0;
    bool heading = false, space = false;
    char skip[16] = {0};
    count = top = link_count = 0;
    while (*s && count < LEN(lines)) {
        if (*s == '<') {
            char *p = strchr(s, '>');
            if (!p)
                break;
            *p = 0;
            s++;
            char name[16] = {0};
            for (int j = 0; j < 15 && s[j] > 32; j++)
                name[j] = lower(s[j]);
            if (eq(skip, "head") && eq(name, "body"))
                *skip = 0;
            if (*skip) {
                if (*name == '/' && eq(name + 1, skip))
                    *skip = 0;
            } else if (eq(name, "script") || eq(name, "style") || eq(name, "head") ||
                       eq(name, "svg"))
                copy(skip, name);
            else if (eq(name, "p") || eq(name, "/p") || eq(name, "br") || eq(name, "br/") ||
                     eq(name, "div") || eq(name, "li") || eq(name, "tr") || eq(name, "a") ||
                     eq(name, "/a") || (name[0] == 'h' && name[1] >= '1' && name[1] <= '6') ||
                     prefix(name, "/h")) {
                if (bytes)
                    count++;
                bytes = col = 0;
                space = false;
                if (eq(name, "a"))
                    link = anchor(s);
                if (eq(name, "/a"))
                    link = -1;
                if (name[0] == 'h')
                    heading = true;
                if (prefix(name, "/h"))
                    heading = false;
            }
            s = p + 1;
            continue;
        }
        if (*skip) {
            s++;
            continue;
        }
        if ((unsigned char)*s <= 32) {
            space = true;
            s++;
            continue;
        }
        char c = *s++;
        char decoded[8];
        int size = c == '&' ? entity(&s, decoded) : 0;
        if (col >= 84 || (space && col > 69) || bytes >= 231) {
            count++;
            bytes = col = 0;
            if (count == LEN(lines))
                break;
        }
        struct line *r = &lines[count];
        if (space && bytes) {
            r->text[bytes++] = ' ';
            col++;
        }
        space = false;
        r->link = link;
        r->heading = heading;
        if (size) {
            memcpy(r->text + bytes, decoded, size);
            bytes += size;
            r->text[bytes] = 0;
            col++;
            continue;
        }
        r->text[bytes++] = c;
        col++;
        if ((unsigned char)c >= 192)
            for (int i = 0; i < 3 && (*s & 192) == 128; i++)
                r->text[bytes++] = *s++;
        r->text[bytes] = 0;
    }
    if (bytes && count < LEN(lines))
        count++;
}
static int wanted;
static bool pending_visit;
static void received(bool ok) {
    if (!pending_visit || !(running & (1u << WEB)))
        return;
    pending_visit = false;
    dirty = true;
    if (!ok || strlen(web_location) >= sizeof current) {
        copy(status, ok ? "Redirect too long" : web_status);
        return;
    }
    copy(status, web_status);
    copy(current, web_location);
    copy(entry, current);
    caret = strlen(entry);
    styled = false;
    page_copy();
    parse((char *)web_body);
    text_rows = count;
    logline(fmt("Reader %d lines, %d links", count, link_count));
    page_start(current, CLAMP(ww, 960, 1920));
    if (wanted >= 0) {
        page = wanted;
        return;
    }
    if (page >= 0 && eq(history[page], current))
        return;
    if (page == LEN(history) - 1) {
        memmove(history, history + 1, sizeof history - sizeof history[0]);
        page--;
    }
    page++;
    copy(history[page], current);
    pages = page + 1;
}
static void visit(const char *url, int target) {
    if (!web_start(url, false, NULL, 0, received)) {
        copy(status, "Another download is active");
        return;
    }
    pending_visit = selected = true;
    wanted = target;
    copy(entry, url);
    caret = strlen(entry);
    copy(status, "Loading • See notifications");
}
void browse(const char *url) {
    scroll_reset(WEB);
    if (!strncmp(url, "https://", 8))
        url += 8;
    if (!*url)
        return;
    char dest[1025];
    copy(dest, url);
    if (!strchr(url, '.') || strchr(url, ' ')) {
        copy(dest, "html.duckduckgo.com/html/?q=");
        int at = strlen(dest);
        const char *hex = "0123456789ABCDEF";
        for (const unsigned char *p = (const unsigned char *)url; *p; p++) {
            if (at > 1020) {
                copy(status, "Search too long");
                return;
            }
            if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9'))
                dest[at++] = *p;
            else {
                dest[at++] = '%';
                dest[at++] = hex[*p >> 4];
                dest[at++] = hex[*p & 15];
            }
        }
        dest[at] = 0;
    }
    visit(dest, -1);
}
int browser_step(int rows) {
    int old = top, end = MAX(0, count - shown);
    if (!rows)
        return end - top;
    top = CLAMP(top + rows, 0, end);
    return top - old;
}
void browser_scroll(int amount) {
    scroll_reset(WEB);
    top = CLAMP(top + amount, 0, MAX(0, count - shown));
    dirty = true;
}
void browser_action(int id) {
    scroll_reset(WEB);
    if (id == GO)
        browse(entry);
    else if (id == CLEAR) {
        selected = true;
        caret = strlen(entry);
    } else if (id == HOME_PAGE) {
        pending_visit = false;
        page_close();
        styled = false;
        *current = *entry = *status = 0;
        top = count = caret = 0;
        selected = true;
    } else if (id == RELOAD && *current)
        visit(current, page);
    else if (id == PREVIOUS || id == FORWARD) {
        int target = page + (id == PREVIOUS ? (*current ? -1 : 0) : 1);
        if (target >= 0 && target < pages)
            visit(history[target], target);
    } else if (id == PAGEUP || id == PAGEDOWN)
        browser_scroll(id == PAGEUP ? -shown : shown);
    else if (id >= SITE1 && id <= SITE3)
        browse(sites[id - SITE1]);
    else if (id >= FOLLOW && styled)
        page_follow(id - FOLLOW);
    else if (id >= FOLLOW && top + id - FOLLOW < count) {
        int i = lines[top + id - FOLLOW].link;
        if (i >= 0 && i < link_count)
            browse(links[i]);
    }
}
void browser_key(int act, const char *s) {
    if (act == ENTER) {
        browse(entry);
        return;
    }
    if (act == PAGE_UP || act == PAGE_DOWN || act == UP || act == DOWN) {
        browser_scroll(act == UP ? -1 : act == DOWN ? 1 : act == PAGE_UP ? -shown : shown);
        return;
    }
    if (selected && (act == BACK || act == DEL || *s)) {
        entry[0] = 0;
        caret = 0;
    }
    selected = false;
    text_input(entry, &caret, sizeof entry, act, s);
}
static void omnibox(int x, int y, int w, int h) {
    roundbox(x, y, w, h, h / 2, prefs.dark ? 0x353639 : 0xeff3fa);
    symbol(*current ? SYMBOL_WORLD : SYMBOL_SEARCH, x + 16, y + (h - 23) / 2, 23, muted);
    int end = MIN((int)strlen(entry), caret), off = 0;
    char tmp[1025];
    copy(tmp, entry);
    tmp[end] = 0;
    while (off < end && string_width(BODY, tmp + off) > w - 92) {
        do
            off++;
        while (((unsigned char)tmp[off] & 192) == 128);
    }
    int px = string_width(BODY, tmp + off);
    if (selected && *entry)
        roundbox(x + 49, y + h / 2 - 14, MIN(w - 80, px + 6), 28, 5, tint);
    cut(x + 52, y + h / 2 + 6, w - 78, BODY, *entry ? ink : muted,
        *entry ? entry + off : tr("Search or enter an HTTPS address", "جستجو یا نشانی وب"));
    if (!selected)
        box(x + 52 + px, y + h / 2 - 11, 2, 23, accent);
    hit(x, y, w, h, CLEAR);
}
void browser_draw(int x, int y, int w, int h) {
    box(x, y, w, 67, side);
    int ids[] = {PREVIOUS, FORWARD, RELOAD, HOME_PAGE};
    int symbols[] = {SYMBOL_PREV, SYMBOL_NEXT, SYMBOL_REFRESH, SYMBOL_HOME};
    for (int i = 0; i < 4; i++) {
        int dx = x + 12 + 46 * i;
        if (over(dx, y + 9, 43, 43))
            roundbox(dx, y + 9, 43, 43, 21, stroke);
        symbol(symbols[i], dx + 9, y + 19, 24,
               (i == 0 && page <= 0 && *current) || (i == 1 && page + 1 >= pages) ? muted : ink);
        hit(dx, y + 9, 43, 43, ids[i]);
    }
    omnibox(x + 205, y + 7, w - 283, 48);
    ui_button(x + w - 66, y + 8, 50, 45, 22, "Go", GO, accent, WHITE, BOLD);
    shown = CLAMP((h - 121) / 30, 1, 39);
    if (!count) {
        int cx = x + w / 2, cy = y + h / 2;
        icon(13, cx - 37, cy - 146, 74);
        center(cx, cy - 30, TITLE, ink, tr("Search the web", "جستجو در وب"));
        omnibox(cx - 336, cy - 3, 672, 58);
        const char *names[] = {"Wikipedia", "MDN Web Docs", "Mozilla"};
        for (int i = 0; i < 3; i++) {
            int a = cx - 336 + i * 228;
            ui_button(a, cy + 88, 216, 58, 18, names[i], SITE1 + i, side, ink, BOLD);
        }
    }
    int column = MIN(1000, w - 76), a = x + (w - column) / 2;
    int shift = scroll_pixels(WEB);
    top = MIN(top, MAX(0, count - shown));
    if (styled)
        page_draw(x, y + 67, w, h - 105, top * 30 + shift);
    scroll_clip(y + 67, y + h - 38);
    for (int i = 0; !styled && i < shown + (shift > 0) && top + i < count; i++) {
        struct line *r = lines + top + i;
        int b = y + 99 + i * 30 - shift;
        if (r->link >= 0) {
            if (over(a - 9, b - 21, column + 18, 29))
                roundbox(a - 9, b - 21, column + 18, 29, 9, tint);
            int first = MAX(y + 67, b - 21), end = MIN(y + h - 38, b + 8);
            if (first < end)
                hit(a - 9, first, column + 18, end - first, FOLLOW + i);
        }
        cut(a, b, column, r->heading ? BOLD : BODY,
            r->link >= 0 ? (prefs.dark ? 0x9bc2ff : accent) : ink, r->text);
    }
    scroll_unclip();
    if (count > shown) {
        int track = h - 117, sz = MAX(22, track * shown / count);
        roundbox(x + w - 14, y + 74 + (track - sz) * top / (count - shown), 6, sz, 3, muted);
    }
    box(x, y + h - 38, w, 38, side);
    cut(x + 25, y + h - 14, w - 222, NORMAL, muted, status);
    if (count)
        label(x + w - 178, y + h - 14, NORMAL, muted,
              fmt("%d - %d  /  %d", top + 1, MIN(count, top + shown), count));
}
