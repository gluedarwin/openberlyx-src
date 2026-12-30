#include "abi.h"
#include "bearssl.h"
#include "desktop/apps.h"
#include "gui/channel.h"
#include "internal.h"
#include "luma.h"

typedef struct {
    Task client;
    Draw draw[MAX_DRAW];
    U event;
    int count, width, height, mask, accent, flags, open;
    bool pressed, failed;
    int ox, oy, vw, vh, lastx, lasty;
    char error[192];
} Window;
static Window store, scripts[LAST_GUI - SCRIPT + 1];
static char remote_port[74];
static char script_path[LEN(scripts)][PATH_MAX_OB];
static int script_dir[LEN(scripts)];
static bool luma_job, luma_busy;
static char luma_command[512], transcript[16384];
static unsigned used;
#define IDE (scripts + (LUMA - SCRIPT))
static char pending_gui[NAMELEN];
static bool is_luma(Window *g) {
    return g == IDE;
}
static int package_script(const char *name) {
    int dir = lookup(HOME, ".fix");
    if (dir < FIRST || nodes[dir].kind != DIR || !desktop_access(dir, 1))
        return -1;
    int record = lookup(dir, fmt(".%s", name));
    int src = lookup(dir, fmt("%s.lua", name));
    if (record < FIRST || !desktop_access(record, 4) || !files[record] || src < FIRST ||
        !files[src] || !desktop_access(src, 4))
        return -1;
    const char *prefix = fmt("%s/%s\n", eq(name, "luma") ? "devel" : "lua", name);
    return !strncmp(files[record], prefix, strlen(prefix)) ? src : -1;
}
bool luma_launcher(void) {
    return package_script("luma") >= FIRST;
}
bool luma_active(void) {
    return app == LUMA;
}
long queue_lua(U ptr) {
    char name[NAMELEN];
    if (find_pid(task->pid) != task || task->daemon || task->domain.uid != 1000 ||
        user_string(name, ptr, sizeof name) || !*name || strchr(name, '/') ||
        package_script(name) < FIRST)
        return -1;
    if (*pending_gui)
        return -16;
    copy(pending_gui, name);
    return 0;
}
void luma_line(const char *s) {
    while (*s && used + 1 < sizeof transcript)
        transcript[used++] = *s++;
    if (used < sizeof transcript)
        transcript[used++] = '\n';
}
long luma_output(unsigned long dest, unsigned long size) {
    if (task != &IDE->client || size < used)
        return -1;
    if (to_user(dest, transcript, used))
        return -14;
    return used;
}
static Window *window_for(int id) {
    return id == STORE ? &store : id >= SCRIPT && id <= LAST_GUI ? scripts + (id - SCRIPT) : NULL;
}
static Window *current(void) {
    return window_for(app);
}
Task *gui_client(int id) {
    extern Task web_client;
    if (id == WEB)
        return &web_client;
    Window *g = window_for(id);
    return g ? &g->client : NULL;
}
static Window *client_window(void) {
    if (task == &store.client)
        return &store;
    for (int i = 0; i < LEN(scripts); i++)
        if (task == &scripts[i].client)
            return scripts + i;
    return NULL;
}
static int mask(void) {
    int m = 0;
    for (int i = 0; i <= 7; i++)
        if (installed(i) >= 0)
            m |= 1 << (i == 7 ? 11 : i);
    int dir = lookup(HOME, ".fix");
    if (dir >= 0 && nodes[dir].kind == DIR && desktop_access(dir, 1)) {
        if (lookup(dir, "figlet") >= FIRST)
            m |= 1 << 7;
        if (lookup(dir, "par") >= FIRST)
            m |= 1 << 8;
        // Changing any package receipt invalidates the cached Store view.
        unsigned revision = 0;
        for (int i = FIRST; i < SLOTS; i++)
            if (nodes[i].kind == TEXT && nodes[i].parent == dir && nodes[i].name[0] == '.')
                revision = revision * 33 + nodes[i].checksum;
        m |= (revision & 0xfffff) << 12;
    }
    return m;
}
long gui_exchange(Frame *r) {
    Window *g = client_window();
    if (!g)
        return -1;
    if (r->si > MAX_DRAW)
        return -7;
    if (from_user(g->draw, r->di, r->si * sizeof(Draw)))
        return -14;
    g->event = r->dx;
    g->count = r->si;
    int a = r->r10;
    if (is_luma(g)) {
        if (a == 80 && !luma_job && !user_string(luma_command, r->r8, sizeof luma_command))
            g->open = a;
        if (a == 70 || (a == 82 && luma_job))
            g->open = a;
    }
    if (g == &store && a >= 30 && a <= 34 && !user_string(remote_port, r->r8, sizeof remote_port))
        g->open = a;
    // Restrict management to the dedicated manager, never a generic script.
    if (g == window_for(OFFICE) && a >= 50 && a < 68)
        g->open = a;
    if (g != &store && g >= window_for(KESH) && a == 70)
        g->open = a;
    // Office uses actions 41..43 since 8 and 9 belong to source packages.
    if (g == &store && a >= 41 && a <= 43) {
        if (a == 42)
            g->open = 40;
        else if (!package(7, a == 43))
            notice(fs_error);
    }
    if (g == &store && a > 0 && a < 30) {
        int i = a % 10 - 1;
        if (i == 7 || i == 8)
            g->open = a;
        else if (i >= 0 && i < LEN(catalog)) {
            if (a / 10 == 1)
                g->open = i + 1;
            else if (!package(i, a >= 20))
                notice(fs_error);
        }
    }
    task->state = TASK_UI;
    return 0;
}
static void report(const char *s) {
    logline(s);
    Window *g = client_window();
    copy(g->error, s);
}
static bool resume(Window *g) {
    Task *t = &g->client;
    t->state = TASK_RUN;
    // First launch parses the editor, scans the project and writes starter files.
    run_task(t, is_luma(g) ? (g->width ? 1600 : 6000) : 400);
    if (t->state == TASK_UI)
        return true;
    if (t->nline)
        out_text(t);
    if (!g->error[0])
        copy(g->error, t->state == TASK_EXIT ? fmt("Script exited (%d)", t->status)
                                             : "Script did not yield to the display");
    logline(g->error);
    release_task(t);
    g->failed = true;
    dirty = true;
    return false;
}
static void dispatch(Window *g, int kind, int x, int y, int key, const char *text) {
    if (g->client.state != TASK_UI)
        return;
    task = &g->client;
    Event e = {kind, g->width, g->height, x, y, key, g->flags, g->mask, g->accent, {0}};
    if (is_luma(g))
        e.mask = luma_modifiers();
    if (text)
        copy(e.text, text);
    if (to_user(g->event, &e, sizeof e)) {
        g->failed = true;
        release_task(task);
        return;
    }
    if (!resume(g))
        return;
    if (kind != 1)
        dirty = true;
    if (is_luma(g) && g->open == 80) {
        g->open = 0;
        used = 0;
        if (cli_active()) {
            luma_busy = true;
            luma_line("A terminal command is already running");
            luma_line("berlyx-utils exit 1");
        } else {
            luma_job = true;
            luma_launch(luma_command);
        }
    } else if (is_luma(g) && g->open == 82) {
        g->open = 0;
        if (cli_active())
            cli_key(ESC, "");
    }
    if (kind != 1 && g != &store && g->open == 70) {
        g->open = 0;
        drop_client(SCRIPT + (int)(g - scripts));
        return;
    }
    if (kind != 1 && g == window_for(OFFICE) && g->open) {
        int action = g->open - 50;
        g->open = 0;
        int i = action % 6, id = KESH + i, port = 8 + i;
        if (action < 6) {
            if (running & (1u << id))
                open_app(id);
            else if (installed(port) >= 0 || package(port, false))
                run_port(port);
            else
                notice(fs_error);
        } else if (action < 12) {
            if (running & (1u << id)) {
                open_app(id);
                if (!gui_request_close(id))
                    drop_client(id);
            }
        } else if (!package(port, true))
            notice(fs_error);
    }
    if (g == &store && kind != 1) {
        int id = g->open;
        g->open = 0;
        if (id == 40)
            run_port(7);
        else if (id >= 30) {
            extern void source_request(const char *, int);
            source_request(remote_port, id);
        } else if (id >= 8)
            source_action(id);
        else if (id && installed(id - 1) >= 0)
            run_port(id - 1);
    }
}
void luma_poll(void) {
    if (*pending_gui) {
        if (eq(pending_gui, "luma"))
            open_app(LUMA);
        else
            gui_start(fmt("/Home/.fix/%s.lua", pending_gui));
        pending_gui[0] = 0;
    }
    if (luma_busy || (luma_job && !cli_active())) {
        luma_busy = false;
        luma_job = false;
        if (IDE->client.state == TASK_UI)
            dispatch(IDE, 8, 0, 0, 0, NULL);
    }
}
bool gui_request_close(int id) {
    if (id < KESH || id > LUMA)
        return false;
    Window *g = window_for(id);
    if (g->failed || g->client.state != TASK_UI)
        return false;
    dispatch(g, 7, 0, 0, 0, NULL);
    return true;
}
void gui_close(int id) {
    Window *g = window_for(id);
    release_task(&g->client);
    memset(g, 0, sizeof *g);
    if (id >= SCRIPT)
        script_path[id - SCRIPT][0] = 0;
}
void gui_start(const char *path) {
    int id = SCRIPT;
    if (path)
        for (int i = 4; i < LEN(catalog); i++)
            if (eq(path, fmt("/Ports/%s", catalog[i].name)))
                id = TASKS + i - 4;
    int slot = id - SCRIPT;
    if (id == SCRIPT || !scripts[slot].client.state) {
        gui_close(id);
        script_dir[slot] = cwd;
        if (path)
            copy(script_path[slot], path);
    }
    open_app(id);
}
void gui_draw(int x, int y, int w, int h) {
    Window *g = current();
    if (!g->client.state && !g->failed) {
        int index = app == STORE ? 0 : app - SCRIPT;
        if (app == LUMA) {
            int i = package_script("luma");
            unsigned char actual[32] = {0};
            if (i >= FIRST) {
                br_sha256_context sha;
                br_sha256_init(&sha);
                br_sha256_update(&sha, files[i], nodes[i].len);
                br_sha256_out(&sha, actual);
            }
            if (memcmp(actual, luma_hash, sizeof actual)) {
                g->failed = true;
                copy(g->error, "Reinstall the verified IDE with fixpkg install luma");
                return;
            }
            copy(script_path[index], "/Home/.fix/luma.lua");
            script_dir[index] = HOME;
        }
        char *argv[] = {"/bin/obgui", g == &store ? "--store" : script_path[index]};
        g->error[0] = 0;
        int rc = spawn(&g->client, image_get(argv[0]), argv, 1 + !!argv[1][0],
                       g != &store && script_path[index][0] ? script_dir[index] : cwd, report);
        if (rc) {
            copy(g->error, fmt("Cannot start LuaJIT (%d)", rc));
            release_task(&g->client);
            g->failed = true;
        } else {
            g->client.pid = 2000000 + app;
            resume(g);
        }
    }
    int m = g == &store ? mask() : 0, flags = !!prefs.dark + 2 * !!prefs.farsi;
    if (app == OFFICE)
        for (int i = 0; i < 6; i++) {
            if (installed(8 + i) >= 0)
                m |= 1 << i;
            if (running & (1u << (KESH + i)))
                m |= 1 << (6 + i);
        }
    if (!g->failed && (w != g->width || h != g->height || flags != g->flags || m != g->mask ||
                       g->accent != (int)accent)) {
        bool first = !g->width;
        g->width = w;
        g->height = h;
        g->flags = flags;
        g->mask = m;
        g->accent = accent;
        dispatch(g, 1, 0, 0, 0, NULL);
        if (first && !g->failed)
            logline(fmt("LuaJIT window %d KiB, %d commands", g->client.pages * 4, g->count));
    }
    if (g->failed) {
        cut(x + 30, y + 65, w - 60, BOLD, RED, g->error);
        return;
    }
    for (int i = 0; i < g->count; i++) {
        Draw *d = &g->draw[i];
        if (d->x < 0 || d->y < 0 || d->x >= w || d->y >= h || d->w < 1 || d->h < 1)
            continue;
        int a = x + d->x, b = y + d->y, dw = MIN(d->w, w - d->x), dh = MIN(d->h, h - d->y);
        d->text[sizeof d->text - 1] = 0;
        if (d->kind == DRAW_BOX)
            roundbox(a, b, dw, dh, CLAMP(d->aux, 0, MIN(dw, dh) / 2), d->color);
        else if (d->kind == DRAW_TEXT && dh >= 18 && dw >= 10)
            cut(a, b + dh / 2 + 6, dw, CLAMP(d->aux, 0, 4), d->color, d->text);
        else if (d->kind == DRAW_ICON && d->aux >= 0 && d->aux < 29)
            icon(d->aux, a, b, MIN(64, MIN(dw, dh)));
    }
}
void gui_viewport(int id, int x, int y, int w, int h) {
    Window *g = window_for(id);
    g->ox = x;
    g->oy = y;
    g->vw = w;
    g->vh = h;
}
static int local_x(Window *g) {
    return (mx - g->ox) * g->width / MAX(1, g->vw);
}
static int local_y(Window *g) {
    return (my - g->oy) * (g->height + 73) / MAX(1, g->vh) - 59;
}
void gui_pointer(bool down, bool click) {
    if (modal || overlay || setup || menu_active())
        return;
    Window *g = current();
    if (peer == STORE || peer >= SCRIPT) {
        Window *other = window_for(peer);
        if (other->pressed ||
            ((!g || !g->pressed) && over(other->ox, other->oy, other->vw, other->vh)))
            g = other;
    }
    if (!g)
        return;
    int x = local_x(g), y = local_y(g);
    if (click)
        g->pressed = false;
    if (!g->pressed && (!click || x < 0 || y < 0 || x >= g->width || y >= g->height))
        return;
    int kind = down ? (g->pressed ? 3 : 2) : 4;
    if (kind == 3 && g->lastx == x && g->lasty == y)
        return;
    g->pressed = down;
    g->lastx = x;
    g->lasty = y;
    dispatch(g, kind, x, y, 0, NULL);
}
void gui_key(int a, const char *t) {
    Window *g = current();
    if (g)
        dispatch(g, 5, 0, 0, a, t);
}
void gui_wheel(int id, int amount) {
    Window *g = window_for(id);
    if (g)
        dispatch(g, 6, local_x(g), local_y(g), amount, NULL);
}
