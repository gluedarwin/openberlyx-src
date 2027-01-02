#include "abi/abi.h"
#include "desktop/apps.h"
#include "desktop/compositor.h"
#include "desktop/draw.h"
#include "web.h"

int cwd = HOME;
static struct session {
    char output[128][256], line[256], history[16][256];
    unsigned count, hist;
    int recall, pos, folder, scroll, console;
} *sessions;
void allocate_sessions(void) {
    sessions = boot_array(terminal_capacity, sizeof *sessions);
}
static int active, total = 1;
static bool owns_elf(void) {
    return cli_active();
}
void terminal_bar(int x, int y) {
    int first = total <= 4 ? 0 : (active / 2) * 2;
    if (total > 4) {
        button(x, y, 44, "<", SELECT_TERMINAL + 4, false);
        button(x + 162, y, 44, ">", SELECT_TERMINAL + 5, false);
        x += 54;
    }
    for (int i = first; i < MIN(total, first + (total > 4 ? 2 : 4)); i++)
        button(x + (i-first) * 54, y, 48, fmt("%d", i + 1), SELECT_TERMINAL + i-first, i == active);
}
void terminal_action(int id) {
    scroll_reset(TERMINAL);
    sessions[active].folder = cwd;
    if (id == NEW_TERMINAL) {
        if (total == terminal_capacity) {
            notice("No free terminal slots in this memory configuration");
            return;
        }
        bool used[terminal_capacity];
        memset(used, 0, sizeof used);
        for (int i = 0; i < total; i++)
            used[sessions[i].console] = true;
        int free_id = 0;
        while (used[free_id])
            free_id++;
        active = total++;
        memset(&sessions[active], 0, sizeof sessions[0]);
        sessions[active].folder = HOME;
        sessions[active].console = free_id;
        if (app != TERMINAL)
            open_app(TERMINAL);
    } else if (id == CLOSE) {
        if (owns_elf())
            cli_key(ESC, "");
        for (int i = active; i < total - 1; i++)
            sessions[i] = sessions[i + 1];
        if (!--total) {
            total = 1;
            active = cli_session = 0;
            cwd = HOME;
            memset(sessions, 0, terminal_capacity * sizeof *sessions);
            running &= ~(1u << TERMINAL);
            open_app(peer);
            return;
        }
        active = MIN(active, total - 1);
    } else if (id == SELECT_TERMINAL + 4)
        active = (active + total - 1) % total;
    else if (id == SELECT_TERMINAL + 5)
        active = (active + 1) % total;
    else if (id >= SELECT_TERMINAL && id < SELECT_TERMINAL + 4)
        active = MIN(total-1, (total > 4 ? active / 2 * 2 : 0) + id - SELECT_TERMINAL);
    cli_session = sessions[active].console;
    cwd = sessions[active].folder;
    if (nodes[cwd].kind != DIR)
        cwd = HOME;
    dirty = true;
    logline(fmt("Terminal tab %d of %d", active + 1, total));
}
#define output sessions[active].output
#define line sessions[active].line
#define history sessions[active].history
#define count sessions[active].count
#define hist sessions[active].hist
#define recall sessions[active].recall
#define pos sessions[active].pos
static void say(const char *s) {
    char buf[256];
    do {
        int n = 0;
        while (s[n] && s[n] != '\n' && n < 88)
            n++;
        while (n && ((unsigned char)s[n] & 192) == 128)
            n--;
        if (!n && *s && *s != '\n')
            n = 1;
        memcpy(buf, s, n);
        buf[n] = 0;
        s += n;
        if (*s == '\n')
            s++;
        copy(output[count++ % 128], buf);
        serial_line(buf);
    } while (*s);
}
static void elf_output(const char *s) {
    int saved = active;
    for (active = 0; active < total && sessions[active].console != cli_session; active++) {}
    if (active == total) {
        active = saved;
        return;
    }
    // BusyBox clear/reset and watch issue ANSI controls in line mode.
    char visible[256];
    int used = 0;
    while (*s && used < 255) {
        if (*s != '\033') {
            visible[used++] = *s++;
            continue;
        }
        s++;
        if (*s == '[') {
            s++;
            while (*s && *s < '@')
                s++;
            if (*s == 'J') {
                count = 0;
                used = 0;
            }
        } else if (*s == 'c') {
            count = 0;
            used = 0;
        } else if (*s == '(')
            s++;
        if (*s)
            s++;
    }
    visible[used] = 0;
    say(visible);
    active = saved;
}
static char *word(char **p) {
    char *s = *p;
    while (*s == ' ')
        s++;
    bool quoted = *s == '"';
    if (quoted)
        s++;
    char *end = s;
    while (*end && *end != (quoted ? '"' : ' '))
        end++;
    if (*end)
        *end++ = 0;
    while (*end == ' ')
        end++;
    *p = end;
    return s;
}
static int resolve(const char *s) {
    int id = *s == '/' ? ROOT : cwd;
    char part[NAMELEN];
    while (*s) {
        if (*s == '/') {
            s++;
            continue;
        }
        int n = 0;
        while (*s && *s != '/') {
            if (n >= NAMELEN - 1)
                return -1;
            part[n++] = *s++;
        }
        part[n] = 0;
        if (nodes[id].kind != DIR || !desktop_access(id, 1) || (id = lookup(id, part)) < 0)
            return -1;
    }
    return id;
}
static char fetch_file[256];
static int fetch_dir, fetch_tab;
static void got_file(bool ok) {
    const char *result = web_status;
    if (ok && *fetch_file) {
        if (web_size >= SIZE || strlen((char *)web_body) != (size_t)web_size)
            result = "Expected text below 32 KiB";
        else if (!desktop_access(fetch_dir, 3) ||
                 create(fetch_dir, fetch_file, TEXT, (char *)web_body) < 0)
            result = fs_error;
    }
    copy(notification, result);
    if (active == fetch_tab)
        say(result);
}
static void execute(char *input) {
    char *cmd = word(&input);
    if (eq(cmd, "berlyxoffice") && !*input) {
        if (office_launcher())
            open_app(OFFICE);
        else
            say("Install BerlyxOffice with fix install berlyxoffice");
        return;
    }
    if (eq(cmd, "luma") && !luma_launcher()) {
        say("Install Luma first with fixpkg install luma");
        return;
    }
    if (eq(cmd, "compositor")) {
        display_stats(say);
        return;
    }
    if (eq(cmd, "exit")) {
        terminal_action(CLOSE);
        return;
    }
    if (!*cmd)
        return;
    if (eq(cmd, "berlyx-utils") || eq(cmd, "busybox") || eq(cmd, "gui")) {
        if (cli_active()) {
            say("A command is already running in this tab");
            return;
        }
        abi_command(cmd, input, elf_output);
        return;
    }
    if (eq(cmd, "ports")) {
        char list[] = "list";
        cmd = "fix";
        if (!*input) {
            if (cli_active())
                say("Finish the current terminal job first");
            else
                abi_direct(cmd, list, elf_output);
            return;
        }
    }
    if (eq(cmd, "commands")) {
        static const char names[] =
#include "requested.inc"
            ;
        char row[128] = "";
        int page = number(input);
        int k = 0;
        for (const char *p = names; *p; p += strlen(p) + 1, k++) {
            if (page && k / 80 != page - 1)
                continue;
            if (strlen(row) + strlen(p) > 78) {
                say(row);
                row[0] = 0;
            }
            if (row[0])
                add(row, "  ");
            add(row, p);
        }
        if (row[0])
            say(row);
        say("235 commands    commands 1 / 2 / 3    Esc stops a running command");
        return;
    }
    if (eq(cmd, "halt")) {
        shutdown(false);
        return;
    }
    bool native = eq(cmd, "clear") || eq(cmd, "poweroff") || eq(cmd, "reboot") ||
                  (eq(cmd, "install") && !*input) || eq(cmd, "taskmng") ||
                  (eq(cmd, "uname") && !*input) || (eq(cmd, "date") && !*input) ||
                  (eq(cmd, "time") && !*input);
    if (!native && !cli_active()) {
        if (abi_direct(cmd, input, elf_output))
            return;
    } else if (!native && cli_active() && !eq(cmd, "cd") && !eq(cmd, "pwd") && !eq(cmd, "help")) {
        say("Finish the current command first");
        return;
    }
    char *a = word(&input), *b = word(&input);
    if (eq(cmd, "dns")) {
        say(dns_lookup(a));
        return;
    }
    if (eq(cmd, "web")) {
        open_app(WEB);
        if (*a)
            browse(a);
        return;
    }
    if (eq(cmd, "screenshot")) {
        capture_screen();
        return;
    }
    if (eq(cmd, "beep")) {
        tone();
        return;
    }
    if (eq(cmd, "get")) {
        if (!web_start(a, false, NULL, 0, got_file))
            say("Another download is active");
        else {
            copy(fetch_file, b);
            fetch_dir = cwd;
            fetch_tab = active;
            say("Transfer started • See notifications");
        }
        return;
    }
    int i = resolve(a);
    if (eq(cmd, "help")) {
        say("exit  •  Ctrl+T new tab  •  Win+Space launcher  •  Win+Esc activity");
        say("commands 1 / 2 / 3    sh    berlyx-utils FILE [args]    gui FILE.lua");
        say("su    dosu COMMAND    ls /bin    ls /usr/bin");
        say("web host/path    dns host    screenshot    beep");
        say("ls  pwd  cd  mkdir  touch  cat  echo  cp  mv  rm  edit  theropoda  clear  history");
        say("fetch  date  time  df  free  obtop  taskmng  net  lang en|fa  ports  settings  files");
        say("bixie   fix ls   fix mpv   python3   cc   make");
        say("store  install  reboot  poweroff     F2 Terminal     Ctrl+S Save");
    } else if (eq(cmd, "clear"))
        count = 0;
    else if (eq(cmd, "history")) {
        for (unsigned k = MIN(hist, 16u); k; k--)
            say(history[(hist - k) % 16]);
    } else if (eq(cmd, "pwd"))
        say(path(cwd));
    else if (eq(cmd, "cd")) {
        if (!*a)
            cwd = HOME;
        else if (i >= 0 && nodes[i].kind == DIR && desktop_access(i, 1))
            cwd = i;
        else
            say("No such folder");
    } else if (eq(cmd, "free"))
        say(fmt("%d MiB physical RAM • %d KiB of file slots free", ram_mb, available() * 32));
    else if (eq(cmd, "df"))
        say(fmt("%s • %d KiB available • %d free slots", mounted ? "Disk" : "RAM", available() * 32,
                available()));
    else if (eq(cmd, "date") || eq(cmd, "time"))
        say(fmt("%s  %s", date_str(), time_str(true)));
    else if (eq(cmd, "lang")) {
        if (eq(a, "fa") || eq(a, "en"))
            layout(eq(a, "fa"));
        say(keyboard_is_persian() ? "FA" : "EN");
    } else if (eq(cmd, "bixie"))
        bixie_open();
    else if (eq(cmd, "files"))
        open_app(FILES);
    else if (eq(cmd, "edit") || eq(cmd, "theropoda")) {
        if (!*a)
            edit_file(-1);
        else {
            if (i < 0 && desktop_access(cwd, 3))
                i = create(cwd, a, TEXT, "");
            if (i < 0 || nodes[i].kind != TEXT)
                say("Cannot edit file");
            else
                edit_file(i);
        }
    } else if (eq(cmd, "store"))
        open_app(STORE);
    else if (eq(cmd, "settings"))
        open_app(SETTINGS);
    else if (eq(cmd, "taskmng"))
        open_app(MONITOR);
    else if (eq(cmd, "install"))
        open_app(INSTALLER);
    else if (eq(cmd, "fetch") || eq(cmd, "uname")) {
        say("OpenBerlyx  •  Native kernel  •  x86_64");
        say(fmt("%d x %d   %d MiB RAM   %d s uptime", width, height, ram_mb, (int)(ticks / 1000)));
        say(fmt("%s   %s", disk_status, address));
        say(fmt("Virtualization   %s", virtualization()));
    } else if (eq(cmd, "net")) {
        if (eq(a, "up") || eq(a, "down")) {
            prefs.offline = eq(a, "down");
            connect_network();
            save_settings();
        }
        if (eq(a, "ui"))
            open_app(NETWORK);
        say(fmt("%s %s", net_state, address));
    } else if (eq(cmd, "reboot") || eq(cmd, "poweroff"))
        shutdown(eq(cmd, "reboot"));
    else
        say(fmt("Unknown command '%s'. Type help.", cmd));
}
void source_request(const char *port, int action) {
    if (eq(port, "misc/berlyxoffice")) {
        if (action == 34 && office_launcher()) {
            open_app(OFFICE);
            return;
        }
        if ((running & (1u << OFFICE)) && action != 34) {
            notice("Close BerlyxOffice before changing its installation");
            return;
        }
    }
    if (cli_active()) {
        if (total == terminal_capacity) {
            notice("Select an idle terminal tab");
            return;
        }
        terminal_action(NEW_TERMINAL);
    }
    int separators = 0;
    const char *name = NULL;
    for (const char *p = port; *p; p++) {
        if (*p == '/') {
            separators++;
            name = p + 1;
        } else if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                     (*p >= '0' && *p <= '9') || *p == '.' || *p == '-' || *p == '+' || *p == '_'))
            return;
    }
    if (separators != 1 || strlen(port) > 72 || !name || !*name || *name == '.' || *name == '-' ||
        *port == '.' || *port == '-')
        return;
    char request[128];
    if (action == 34)
        copy(request, fmt("fix run %s", port));
    else if (action == 33) {
        if (eq(port, "archivers/lzip"))
            copy(request, "lzip --version");
        else if (eq(port, "graphics/pngcheck"))
            copy(request, "pngcheck -h");
        else if (eq(port, "archivers/pigz"))
            copy(request, "pigz --version");
        else
            copy(request, fmt("fix info %s", port));
    } else if (action == 32)
        copy(request, fmt("fix remove %s", port));
    else if (action == 31)
        copy(request, fmt("fix install %s", port));
    else
        copy(request, fmt("fix install --online %s", port));
    open_app(TERMINAL);
    say(fmt("$ %s", request));
    execute(request);
}
void source_action(int id) {
    if (cli_active()) {
        if (total == terminal_capacity) {
            notice("Select an idle terminal tab");
            return;
        }
        terminal_action(NEW_TERMINAL);
    }
    const char *command =
        id == 8    ? "fix install misc/figlet"
        : id == 9  ? "fix install textproc/par"
        : id == 18 ? "figlet OpenBerlyx"
        : id == 19 ? "echo 'Par formats a paragraph of text to the requested width.' | par w24"
        : id == 28 ? "fix remove figlet"
                   : "fix remove par";
    open_app(TERMINAL);
    char request[128];
    copy(request, command);
    say(fmt("$ %s", request));
    execute(request);
}
static int previous(const char *text, int n) {
    if (n > 0) {
        n--;
        while (n && ((unsigned char)text[n] & 192) == 128)
            n--;
    }
    return n;
}
static int following(const char *text, int n) {
    if (text[n]) {
        n++;
        while (((unsigned char)text[n] & 192) == 128)
            n++;
    }
    return n;
}
int text_input(char *s, int *at, int size, int action, const char *text) {
    int a = *at, n = strlen(s);
    if (action == LEFT) {
        *at = previous(s, a);
        return 0;
    }
    if (action == RIGHT) {
        *at = following(s, a);
        return 0;
    }
    if (action == BACK || action == DEL) {
        int from = action == BACK ? previous(s, a) : a, end = action == BACK ? a : following(s, a);
        if (from == end)
            return 0;
        *at = from;
        for (int k = end; k <= n; k++)
            s[from++] = s[k];
        return 1;
    }
    int len = strlen(text);
    if (!len || n + len >= size)
        return 0;
    for (int k = n; k >= a; k--)
        s[k + len] = s[k];
    memcpy(s + a, text, len);
    *at += len;
    return 1;
}
static int visible = 12;
int shell_step(int amount) {
    if (owns_elf() && tty_raw()) {
        if (amount)
            tty_key(amount < 0 ? PAGE_UP : PAGE_DOWN, "");
        return INT32_MIN;
    }
    int old = sessions[active].scroll;
    if (!amount)
        return old;
    sessions[active].scroll = CLAMP(old - amount, 0, MAX(0, (int)MIN(128u, count) - visible));
    return old - sessions[active].scroll;
}
void shell_scroll(int amount) {
    scroll_reset(TERMINAL);
    if (owns_elf() && tty_raw()) {
        tty_key(amount < 0 ? PAGE_UP : PAGE_DOWN, "");
        return;
    }
    sessions[active].scroll =
        CLAMP(sessions[active].scroll - amount, 0, MAX(0, (int)MIN(128u, count) - visible));
    dirty = true;
}
void shell_input(int action, const char *text) {
    scroll_reset(TERMINAL);
    if ((action == PAGE_UP || action == PAGE_DOWN) && !(owns_elf() && tty_raw())) {
        shell_scroll(action == PAGE_UP ? -visible : visible);
        return;
    }
    sessions[active].scroll = 0;
    if (owns_elf() && action == 3) {
        cli_key(ESC, "");
        line[0] = 0;
        pos = 0;
        return;
    }
    if (owns_elf() && tty_raw()) {
        tty_key(action, text);
        return;
    }
    if (owns_elf() && action == ESC) {
        cli_key(action, "");
        line[0] = 0;
        pos = 0;
        return;
    }
    if (action == ENTER) {
        char buf[256];
        copy(buf, line);
        bool hidden = owns_elf() && !tty_echo();
        if (!hidden)
            say(fmt("$ %s", line));
        if (*line && !hidden) {
            copy(history[hist % 16], line);
            hist++;
        }
        recall = pos = 0;
        line[0] = 0;
        if (owns_elf())
            cli_key(ENTER, buf);
        else
            execute(buf);
    } else if (action == UP || action == DOWN) {
        recall = CLAMP(recall + (action == UP ? 1 : -1), 0, (int)MIN(hist, 16u));
        copy(line, recall ? history[(hist - recall) % 16] : "");
        pos = strlen(line);
    } else if (action == ESC) {
        pos = 0;
        line[0] = 0;
    } else
        text_input(line, &pos, sizeof(line), action, text);
}
Rect shell_damage(int width) {
    if (owns_elf() || sessions[active].scroll || scroll_pixels(TERMINAL))
        return (Rect){0};
    int row = 59 + 67 + MIN((int)count, visible) * 25;
    return (Rect){16, row - 25, width - 32, 39};
}
void shell_draw(int x, int y, int w, int h) {
    box(x, y, w, h, 0x101a2b);
    visible = (h - 87) / 25;
    int num = MIN((int)count, visible);
    int offset = MIN(sessions[active].scroll, (int)MIN(128u, count) - num);
    box(x, y, w, 44, 0x17253a);
    label(x + 24, y + 29, BOLD, 0x94bafe, "OB Shell");
    label(x + 141, y + 29, NORMAL, 0xc0ccde, "x86_64     /     Type help for commands");
    center(x + w - 99, y + 29, NORMAL, 0x74e4c9, fmt("Session  %d / %d", active + 1, total));
    int row = y + 67;
    if (owns_elf() && video_draw(x, y + 44, w, h - 44))
        return;
    if (owns_elf() && tty_raw()) {
        tty_draw(x + 24, row, w - 48);
        return;
    }
    int shift = scroll_pixels(TERMINAL);
    row -= shift;
    scroll_clip(y + 44, y + h);
    for (int i = num; i > 0; i--, row += 25) {
        const char *s = output[(count - i - offset) % 128];
        cut(x + 24, row, w - 48, MONO, *s == '$' ? 0x74e4c9 : 0xe6edf9, s);
    }
    if (offset && shift > 0) {
        const char *next = output[(count - offset) % 128];
        cut(x + 24, row, w - 48, MONO, 0xe6edf9, next);
        row += 25;
    }
    scroll_unclip();
    if (offset) {
        label(x + 24, row, MONO, 0x94bafe, fmt("%d lines above latest", offset));
        return;
    }
    const char *prompt = owns_elf() ? "> " : fmt("%s $ ", nodes[cwd].name);
    int l = label(x + 24, row, MONO, 0x74e4c9, prompt);
    if (owns_elf() && !tty_echo())
        return;
    char before[256];
    copy(before, line);
    before[pos] = 0;
    int off = 0;
    while (off < pos && string_width(MONO, before + off) > w - 65 - l)
        off = following(before, off);
    cut(x + 24 + l, row, w - l - 48, MONO, WHITE, line + off);
    box(x + 24 + l + string_width(MONO, before + off), row - 17, 2, 21, 0x74e4c9);
}
