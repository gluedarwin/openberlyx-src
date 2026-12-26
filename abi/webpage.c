#include "desktop/apps.h"
#include "desktop/compositor.h"
#include "gui/channel.h"
#include "gui/web.h"
#include "internal.h"
#include "web.h"

Task web_client;
static bool sealed;
static uint64_t budget;
static int requests, source_size, render_width, next_width, run_count, link_total, photo_count,
    pixel_count;
static byte source[8388608];
static WebRun commands[WEB_RUNS];
static char urls[512][1025];
static struct Picture {
    int w, h;
    Color *data;
} photos[WEB_IMAGES];
static Color pixels[WEB_PIXELS];
static int visible[39], visible_count;
extern int entity(char **, char *);
extern void resolve_url(const char *, char *);
extern void page_ready(int, int);
extern bool page_resource(const char *);
extern void web_bitmap(int, int, int, int, int, int, int, int, const Color *);
extern const char *document_url(void);
bool page_restricted(void) {
    return task == &web_client;
}
void page_close(void) {
    if (web_client.pid)
        release_task(&web_client);
    if (run_count)
        page_ready(0, 0);
    sealed = false;
    run_count = 0;
    visible_count = 0;
}
static bool same_origin(const char *u) {
    const char *base = document_url();
    size_t len = 0;
    while (base[len] && base[len] != '/')
        len++;
    return len && !strncmp(base, u, len) && (!u[len] || u[len] == '/');
}
long page_call(Frame *r) {
    U op = r->di, a = r->si, b = r->dx, c = r->r10;
    if (task != &web_client)
        return -1;
    char ref[1025], dest[1025];
    switch (op) {
    case SOURCE:
        if (sealed || b < (U)source_size)
            return -1;
        sealed = true;
        return to_user(a, source, source_size) ? -14 : source_size;
    case ENTITY: {
        char input[41], decoded[9] = {0};
        if (user_string(input, a, sizeof input))
            return -1;
        char *s = input;
        int len = entity(&s, decoded);
        return len && !to_user(b, decoded, len + 1) ? len : 0;
    }
    case LINK:
    case RESOURCE:
        if (user_string(ref, a, sizeof ref))
            return -1;
        resolve_url(ref, dest);
        if (!*dest)
            return -1;
        if (op == LINK) {
            for (int i = 0; i < link_total; i++)
                if (eq(urls[i], dest))
                    return i;
            if (link_total == LEN(urls))
                return -1;
            copy(urls[link_total], dest);
            return link_total++;
        }
        if (!same_origin(dest) || web_busy || requests >= 9)
            return -1;
        requests++;
        Task *caller = task;
        bool ok = page_resource(dest);
        task = caller;
        if (!ok || web_size < 1 || web_size > 2097152 || (U)web_size > c)
            return -1;
        return to_user(b, web_body, web_size) ? -14 : web_size;
    case BITMAP:
        if (photo_count == WEB_IMAGES || b < 1 || b > 960 || c < 1 || c > 768 ||
            b * c > (unsigned)(WEB_PIXELS - pixel_count))
            return -1;
        if (from_user(pixels + pixel_count, a, b * c * 4))
            return -14;
        photos[photo_count] = (struct Picture){b, c, pixels + pixel_count};
        pixel_count += b * c;
        return photo_count++;
    case COMMIT:
        if (!b || b > WEB_RUNS || c > 1000000 || from_user(commands, a, b * sizeof(WebRun)))
            return -22;
        run_count = b;
        for (int i = 0; i < run_count; i++) {
            WebRun *v = commands + i;
            v->text[sizeof v->text - 1] = 0;
            if (v->x < 0 || v->x > 4096 || v->y < 0 || v->y > 1000000 || v->w < 1 || v->w > 4096 ||
                v->h < 1 || v->h > 1000000 || v->kind < 1 || v->kind > 3)
                v->kind = 0;
        }
        task->state = TASK_UI;
        page_ready(c, run_count);
        logline(fmt("Web layout %d runs, %d images, %d links", run_count, photo_count, link_total));
        dirty = true;
        return 0;
    case ERROR_LOG:
        if (!user_string(ref, a, 128))
            logline(fmt("QuickJS: %s", ref));
        return 0;
    default:
        return -1;
    }
}
// A static executable needs neither a file descriptor nor a dynamic linker.
// Even if a page compromises the interpreter it cannot invoke the shell or
// arbitrary file, socket, GUI or process system calls.
bool page_allows(U n) {
    switch (n) {
    case PAGE_IO:
    case OB_MEASURE:
    case 10:
    case 11:
    case 12:
    case 13:
    case 14:
    case 15:
    case 24:
    case 25:
    case 28:
    case 39:
    case 60:
    case 96:
    case 131:
    case 158:
    case 186:
    case 218:
    case 228:
    case 231:
    case 273:
    case 318:
        return true;
    default:
        return false;
    }
}
void page_start(const char *url, int w) {
    page_close();
    render_width = next_width = w;
    char num[16];
    copy(num, fmt("%d", w));
    char high[16];
    copy(high, fmt("%d", CLAMP(wh - 178, 300, 1080)));
    char *v[] = {"/bin/obweb", num, (char *)url, high};
    const Image *img = image_get(v[0]);
    Task *old = task;
    if (!img || spawn(&web_client, img, v, 4, ROOT, NULL)) {
        release_task(&web_client);
        logline("Web renderer unavailable");
    } else {
        close_all(&web_client);
        web_client.pid = 2000000 + WEB;
        copy(web_client.domain.name, "Web");
        link_total = photo_count = pixel_count = requests = 0;
        budget = 0;
    }
    task = old;
}
void page_copy(void) {
    source_size = web_size;
    memcpy(source, web_body, source_size);
}
void page_event(int event) {
    if (web_client.state != TASK_UI)
        return;
    web_client.regs.ax = event;
    web_client.state = TASK_RUN;
    budget = 0;
}
void page_poll(void) {
    if (web_client.state == TASK_UI && next_width != render_width) {
        render_width = next_width;
        page_event(10000 + render_width);
    }
    if (web_client.state != TASK_RUN)
        return;
    Task *old = task;
    U before = web_client.domain.user_cycles;
    run_task(&web_client, 8);
    budget += web_client.domain.user_cycles - before;
    task = old;
    if (web_client.state == TASK_UI)
        return;
    if (web_client.state != TASK_RUN ||
        centiseconds(budget) > (source_size > 100000 ? 1100u : 500u)) {
        logline(fmt("Web renderer stopped (%d, %d ms CPU)", web_client.status,
                    (int)centiseconds(budget) * 10));
        release_task(&web_client);
        dirty = true;
    }
}
bool page_follow(int i) {
    if (i < 0 || i >= visible_count)
        return false;
    int action = visible[i];
    if (action >= 0 && action < link_total)
        browse(urls[action]);
    else if (action >= 1000 && action < 10000)
        page_event(action);
    return true;
}
void page_draw(int x, int y, int w, int h, int scroll) {
    next_width = w;
    visible_count = 0;
    int painted = 0;
    for (int i = 0; i < run_count && painted < 512; i++) {
        WebRun *r = commands + i;
        int a = x + r->x, b = y + r->y - scroll;
        if (!r->kind || a >= x + w)
            continue;
        int ww = MIN(r->w, x + w - a);
        if (r->kind == 2)
            b -= r->h - 7;
        int first = MAX(b, y), last = MIN(b + r->h, y + h);
        if (last <= first)
            continue;
        painted++;
        if (r->kind == 1)
            box(a, first, ww, last - first, r->color & 0xffffff);
        if (r->kind == 2 && ww > 0) {
            scroll_clip(y, y + h);
            cut(a, b + r->h - 7, ww + 2, CLAMP(r->style, 0, 4), r->color & 0xffffff, r->text);
            scroll_unclip();
        }
        if (r->kind == 3 && r->color >= 0 && r->color < photo_count) {
            struct Picture p = photos[r->color];
            web_bitmap(a, b, ww, r->h, first, last, p.w, p.h, p.data);
        }
        if (r->link >= 0 && visible_count < LEN(visible)) {
            if (over(a, first, ww, last - first))
                box(a, last - 1, ww, 1, accent);
            hit(a, first, ww, last - first, 661 + visible_count);
            visible[visible_count++] = r->link;
        }
    }
}
