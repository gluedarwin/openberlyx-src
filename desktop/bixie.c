// Native assistant surface and a line-oriented local device on COM2.
// Only explicit user intents reach desktop actions. TEXT is always just text.
#include "desktop/apps.h"
#include "desktop/compositor.h"
#include <string.h>
enum {
    MODELS = BIXIE + 1,
    SEND,
    CLEAR_CHAT,
    MIC,
    QUIT_CHAT,
    TIME_NOW,
    NET_INFO,
    OPEN_FILES,
    CHOOSE = BIXIE + 20,
    WIFI = BIXIE + 40,
    WIFI_BACK,
    WIFI_NEXT,
    WIFI_PREV,
    JOIN = BIXIE + 50
};
static const char *names[] = {"Bixie 190M", "Bixie 360M", "Bixie 0.5B", "Bixie 1.5B",
                              "Bixie 7B",   "Bixie 14B",  "Bixie 32B"};
static const char *sizes[] = {"383 MB · Basic completion",
                              "271 MB · Small chat",
                              "398 MB",
                              "986 MB",
                              "4.68 GB",
                              "8.99 GB",
                              "19.85 GB"};
static char input[381], prompt[381], answer[8192], status[160] = "Desktop controls",
                                                   mic[100] = "Off";
static char nets[24][120], wifi_info[140];
static int selected = 1, mask, caret, offset, nnet, first;
static bool models, online, busy, voice, wifi, scanning, uart;
static uint64_t last_hello, last_rx, redraw_at;
static const char *skip_word(const char *s) {
    while (*s && *s != ' ')
        s++;
    return *s ? s + 1 : s;
}
static void send(const char *line) {
    if (!uart)
        return;
    for (;; line++) {
        int left = 5000;
        while (!(inb(0x2fd) & 32) && --left)
            ;
        if (!left)
            return;
        outb(0x2f8, *line ? *line : '\n');
        if (!*line)
            return;
    }
}
void bixie_init(void) {
    char flag[4] = {0};
    if (!fw("opt/ob/bixie", flag, sizeof flag) || !eq(flag, "1"))
        return;
    if (inb(0x2fd) == 255)
        return;
    outb(0x2f9, 0);
    outb(0x2fb, 128);
    outb(0x2f8, 1);
    outb(0x2f9, 0);
    outb(0x2fb, 3);
    outb(0x2fa, 7);
    outb(0x2fc, 3);
    uart = true;
}
void bixie_open(void) {
    if (setup || modal)
        return;
    overlay = BIXIE;
    models = false;
    dirty = true;
    if (!online)
        send("HELLO");
    logline("Open Bixie");
}
static void local_response(const char *s, bool spoken) {
    copy(answer, s);
    if (spoken && voice)
        send(fmt("SAY %s", answer));
    copy(status, "OpenBerlyx");
    logline("Bixie desktop response");
}
static void submit(const char *text, bool spoken) {
    if (busy || !*text)
        return;
    copy(prompt, text);
    input[0] = answer[0] = 0;
    caret = offset = 0;
    models = false;
    char q[sizeof prompt];
    copy(q, prompt);
    int n = strlen(q);
    while (n && (q[n - 1] == '?' || q[n - 1] == '.' || q[n - 1] == ' '))
        q[--n] = 0;
    for (int i = 0; i < n; i++)
        if (q[i] >= 'A' && q[i] <= 'Z')
            q[i] += 32;
    if (eq(q, "what time is it") || eq(q, "time") || eq(q, "date") || eq(q, "what is the date")) {
        local_response(fmt("%s   •   %s", date_str(), time_str(false)), spoken);
        return;
    }
    if (eq(q, "network status") || eq(q, "what is my ip") || eq(q, "am i online")) {
        local_response(connected ? fmt("%s   •   %s", net_state, address) : net_state, spoken);
        return;
    }
    if (eq(q, "system info") || eq(q, "storage") || eq(q, "memory")) {
        local_response(fmt("%d MiB RAM   •   %d KiB free in file slots\n%s", ram_mb,
                           available() * 32, disk_status),
                       spoken);
        return;
    }
    if (eq(q, "list documents") || eq(q, "show documents")) {
        copy(answer, "Documents");
        int count = 0;
        for (int i = FIRST; i < SLOTS; i++) {
            if (nodes[i].kind != TEXT || nodes[i].parent != DOCS || !desktop_access(i, 4))
                continue;
            if (strlen(answer) + NAMELEN + 2 >= sizeof answer) {
                add(answer, "\n…");
                break;
            }
            add(answer, "\n");
            add(answer, nodes[i].name);
            count++;
        }
        if (!count)
            add(answer, " is empty.");
        copy(status, "OpenBerlyx");
        return;
    }
    if (!strncmp(q, "read ", 5)) {
        int id = lookup(DOCS, prompt + 5);
        if (id < FIRST || id >= SLOTS || nodes[id].kind != TEXT || !desktop_access(id, 4) ||
            !files[id]) {
            local_response("Choose a readable text file in Documents.", false);
            return;
        }
        strcopy(answer, files[id], sizeof answer);
        copy(status,
             nodes[id].len >= sizeof answer ? "Local preview · First 8 KiB" : "Local preview");
        return;
    }
    if (!strncmp(q, "open ", 5) || !strncmp(q, "launch ", 7)) {
        const char *target = skip_word(q);
        static const struct {
            const char *name;
            int id;
        } apps[] = {{"browser", WEB},
                    {"files", FILES},
                    {"file manager", FILES},
                    {"theropoda", EDITOR},
                    {"editor", EDITOR},
                    {"terminal", TERMINAL},
                    {"settings", SETTINGS},
                    {"store", STORE},
                    {"task manager", MONITOR},
                    {"network", NETWORK},
                    {"network manager", NETWORK}};
        for (int i = 0; i < LEN(apps); i++)
            if (eq(target, apps[i].name)) {
                overlay = 0;
                prompt[0] = 0;
                open_app(apps[i].id);
                return;
            }
    }
    if (!online) {
        local_response("Local AI is disconnected. Start OpenBerlyx with sh run.sh --bixie. You can "
                       "still open apps or check system info.",
                       false);
        return;
    }
    if (!(mask & (1 << selected))) {
        copy(input, prompt);
        caret = strlen(input);
        models = true;
        copy(status, "Download a model, then send your question again.");
        return;
    }
    busy = true;
    copy(status, "Thinking locally");
    send(fmt("ASK %s", prompt));
}
static bool prefix(const char *s, const char *p) {
    return !strncmp(s, p, strlen(p));
}
static void receive(const char *s) {
    const char *v = skip_word(s);
    last_rx = ticks;
    if (prefix(s, "READY ")) {
        int i = number(v);
        if (i >= LEN(names))
            return;
        selected = i;
        v = skip_word(v);
        mask = number(v);
        v = skip_word(v);
        voice = number(v);
        wifi = number(skip_word(v));
        if (!online) {
            logline("Bixie local link ready");
            copy(status, "Local AI");
        }
        online = true;
    } else if (prefix(s, "MIC "))
        copy(mic, v);
    else if (eq(s, "WAKE") && !busy && !modal && !setup) {
        bixie_open();
        copy(status, "Listening for a question");
    } else if (prefix(s, "HEARD ") && overlay == BIXIE && !busy && !modal && !setup)
        submit(v, true);
    else if (prefix(s, "AP ")) {
        int k = number(v);
        if (k < LEN(nets)) {
            copy(nets[k], skip_word(v));
            nnet = MAX(nnet, k + 1);
        }
    } else if (prefix(s, "NET "))
        copy(wifi_info, v);
    else if (prefix(s, "TEXT ") && busy) {
        char chunk[512];
        int i = 0;
        while (*v && i < LEN(chunk) - 1) {
            if (*v == '\\' && v[1]) {
                v++;
                chunk[i++] = *v == 'n' ? '\n' : *v;
            } else
                chunk[i++] = *v;
            v++;
        }
        chunk[i] = 0;
        if (strlen(answer) + strlen(chunk) < sizeof answer)
            add(answer, chunk);
        copy(status, "Writing");
        if (!redraw_at)
            redraw_at = ticks + 45;
        return;
    } else if (prefix(s, "STATUS "))
        copy(status, v);
    else if (prefix(s, "DONE ") || prefix(s, "ERROR ")) {
        busy = false;
        copy(status, v);
        if (eq(v, "Model selected")) {
            models = false;
            answer[0] = prompt[0] = 0;
        }
        if (eq(v, "Ready"))
            logline("Bixie completion received");
        if (prefix(s, "ERROR ") && !models)
            copy(answer, v);
    } else
        return;
    if (overlay == BIXIE || app == NETWORK || prefix(s, "MIC "))
        dirty = true;
}
bool bixie_listening(void) {
    return online && voice && prefix(mic, "Listening");
}
void bixie_poll(void) {
    static char line[2048];
    static unsigned used;
    if (!uart)
        return;
    if (!last_hello || ticks - last_hello > 10000) {
        send("HELLO");
        last_hello = ticks;
    }
    for (int i = 0; i < 768 && (inb(0x2fd) & 1); i++) {
        char c = inb(0x2f8);
        if (c == '\n') {
            if (used < sizeof line) {
                line[used] = 0;
                receive(line);
            }
            used = 0;
        } else if (c >= 32 || (unsigned char)c >= 128) {
            if (used < sizeof line)
                line[used++] = c;
        }
    }
    if (online && ticks - last_rx > 35000) {
        online = busy = voice = wifi = false;
        copy(status, "Local AI disconnected");
        dirty = true;
    }
    if (redraw_at && ticks >= redraw_at) {
        redraw_at = 0;
        if (overlay == BIXIE)
            dirty = true;
    }
}
void bixie_scroll(int rows) {
    offset = MAX(0, offset - rows);
    dirty = true;
}
void bixie_key(int act, const char *s) {
    if (act == ESC) {
        if (models)
            models = false;
        else
            overlay = 0;
        return;
    }
    if (models)
        return;
    if (act == ENTER)
        submit(input, false);
    else if (act == UP || act == PAGE_UP)
        bixie_scroll(-3);
    else if (act == DOWN || act == PAGE_DOWN)
        bixie_scroll(3);
    else if (!busy)
        text_input(input, &caret, sizeof input, act, s);
}
static void scan(void) {
    scanning = true;
    nnet = first = 0;
    copy(wifi_info, "Scanning nearby networks…");
    send("SCAN");
}
bool bixie_action(int id) {
    if (id < BIXIE || id >= BIXIE + 80)
        return false;
    if (id == BIXIE) {
        if (overlay == BIXIE)
            overlay = 0;
        else
            bixie_open();
    } else if (id == WIFI) {
        if (online && wifi)
            scan();
        else
            notice("Start with OB_WIFI=1 sh run.sh --bixie and NetworkManager on the host");
    } else if (id == WIFI_BACK)
        scanning = false;
    else if (id == WIFI_NEXT && first + 5 < nnet)
        first += 5;
    else if (id == WIFI_PREV)
        first = MAX(0, first - 5);
    else if (id >= JOIN && id < JOIN + nnet)
        send(fmt("JOIN %d", id - JOIN));
    else if (id == QUIT_CHAT)
        overlay = 0;
    else if (id == MODELS)
        models = !models;
    else if (id == SEND) {
        if (busy)
            send("STOP");
        else
            submit(input, false);
    } else if (id == MIC) {
        if (!voice)
            copy(status, "Enable voice with OB_VOICE=1 on launch");
        else
            send(prefix(mic, "Listening") ? "MIC 0" : "MIC 1");
    } else if (id == CLEAR_CHAT && !busy) {
        prompt[0] = input[0] = answer[0] = 0;
        offset = caret = 0;
        models = false;
        if (online)
            send("CLEAR");
    } else if (id == TIME_NOW)
        submit("What time is it?", false);
    else if (id == NET_INFO)
        submit("Network status", false);
    else if (id == OPEN_FILES)
        submit("Open files", false);
    else if (id >= CHOOSE && id < CHOOSE + LEN(names) && !busy) {
        if (!online)
            copy(status, "Start with sh run.sh --bixie for local models");
        else {
            busy = true;
            copy(status, "Preparing model");
            send(fmt("MODEL %d", id - CHOOSE));
        }
    }
    return true;
}
void wifi_draw(int x, int y, int w) {
    if (!scanning) {
        button(x + w - 536, y + 44, 120, "Wi-Fi", WIFI, false);
        return;
    }
    button(x + w - 274, y + 44, 138, "Ethernet", WIFI_BACK, false);
    button(x + w - 124, y + 44, 120, "Refresh", WIFI, true);
    cut(x, y + 151, w, BOLD, ink, wifi_info);
    for (int j = first; j < MIN(first + 5, nnet); j++) {
        int z = y + 173 + (j - first) * 51;
        cut(x, z + 27, w - 160, BODY, ink, nets[j]);
        button(x + w - 126, z, 119, "Join", JOIN + j, false);
    }
    if (first)
        button(x, y + 471, 98, "Previous", WIFI_PREV, false);
    if (first + 5 < nnet)
        button(x + w - 103, y + 471, 98, "Next", WIFI_NEXT, false);
    center(x + w / 2, y + 499, NORMAL, muted,
           "Wi-Fi on host   •   Confirm connections in the host terminal");
}
bool wifi_visible(void) {
    return scanning;
}

static void pill(int x, int y, int w, const char *title, int id) {
    roundbox(x, y, w, 39, 20, over(x, y, w, 39) ? 0x364864 : 0x263142);
    center(x + w / 2, y + 25, NORMAL, 0xe4f1ff, title);
    hit(x, y, w, 39, id);
}
static void response(int x, int y, int w, int rows) {
    static int starts[1025];
    int n = 0, i = 0;
    while (answer[i] && n < 1024) {
        int start = starts[n++] = i, space = -1;
        while (answer[i] && answer[i] != '\n') {
            if (answer[i] == ' ')
                space = i;
            int end = i + 1;
            while ((answer[end] & 192) == 128)
                end++;
            char c = answer[end];
            answer[end] = 0;
            int advance = string_width(BODY, answer + start);
            answer[end] = c;
            if (advance > w && i > start) {
                if (space > start)
                    i = space + 1;
                break;
            }
            i = end;
        }
        if (answer[i] == '\n')
            i++;
    }
    starts[n] = i;
    offset = CLAMP(offset, 0, MAX(0, n - rows));
    int from = MAX(0, n - rows - offset);
    for (int j = from; j < MIN(n, from + rows); j++) {
        int end = starts[j + 1];
        if (end > 0 && answer[end - 1] == '\n')
            end--;
        char c = answer[end];
        answer[end] = 0;
        label(x, y + (j - from) * 27, BODY, 0xe4ecfa, answer + starts[j]);
        answer[end] = c;
    }
    if (n > rows)
        roundbox(x + w + 9, y - 17 + from * rows * 27 / n, 4, MAX(9, rows * rows * 27 / n), 2,
                 0x65bced);
}
void bixie_draw(void) {
    int w = 596, h = MIN(494, desktop_height() - 96), x = (desktop_width() - w) / 2,
        y = desktop_height() - h - 86;
    int mid = x + w / 2, foot = y + h - 77;
    shadow(x, y, w, h);
    roundbox(x, y, w, h, 34, 0x49677e);
    frost(x + 1, y + 1, w - 2, h - 2, 33, 0x101722, 241);
    hit(x, y, w, h, BIXIE + 19);
    icon(29, x + 23, y + 20, 32);
    label(x + 66, y + 43, TITLE, WHITE, "Bixie");
    pill(x + w - 267, y + 16, 147, models ? "Back to chat" : names[selected], MODELS);
    symbol(SYMBOL_EXPAND, x + w - 146, y + 28, 16, 0xb5c6de);
    symbol(SYMBOL_CLOSE, x + w - 50, y + 25, 22, WHITE);
    hit(x + w - 65, y + 13, 48, 46, QUIT_CHAT);
    center(x + w - 90, y + 44, TITLE, WHITE, "+");
    hit(x + w - 111, y + 13, 43, 46, CLEAR_CHAT);
    if (models) {
        label(x + 30, y + 89, BOLD, 0xa5c8ea, "Local models   /   Stored on this computer");
        for (int i = 0; i < LEN(names); i++) {
            int yy = y + 102 + i * 44;
            bool installed = mask & (1 << i), active = i == selected && installed;
            if (active || over(x + 19, yy, w - 38, 43))
                roundbox(x + 19, yy, w - 38, 42, 13, 0x233854);
            label(x + 31, yy + 27, BOLD, WHITE, names[i]);
            label(x + 187, yy + 27, NORMAL, 0xb9c6d8, sizes[i]);
            label(x + w - 124, yy + 27, BOLD, 0x76e5ed,
                  active      ? "Selected"
                  : installed ? "Use"
                              : "Download");
            hit(x + 19, yy, w - 38, 43, CHOOSE + i);
        }
        cut(x + 30, y + h - 33, w - 148, NORMAL, 0x94dbff,
            online ? status : "Start with sh run.sh --bixie to enable downloads");
        if (busy)
            pill(x + w - 111, y + h - 57, 85, "Stop", SEND);
        return;
    }
    if (!*prompt && !*answer && !busy) {
        for (int r = 73; r >= 48; r -= 13)
            glass(mid - r, y + 162 - r, r * 2, r * 2, r, 0x2b9dff, 20);
        icon(29, mid - 40, y + 122, 80);
        center(mid, y + 268, TITLE, WHITE, "How can I help?");
        center(mid, y + 299, BODY, 0xb0bfd6,
               online ? (mask & (1 << selected) ? "Ask a question or open an app"
                                                : "Choose a model above to start chatting")
                      : "Desktop controls are available offline");
        pill(mid - 220, y + 325, 132, "Open files", OPEN_FILES);
        pill(mid - 79, y + 325, 158, "Network status", NET_INFO);
        pill(mid + 88, y + 325, 132, "Local time", TIME_NOW);
    } else {
        roundbox(x + 25, y + 80, w - 50, 52, 20, 0x26364c);
        cut(x + 46, y + 113, w - 92, BODY, WHITE, prompt);
        response(x + 34, y + 171, w - 68, (h - 270) / 27);
    }
    cut(x + 32, foot - 18, w - 260, NORMAL, 0x82ddf0, status);
    if (voice)
        cut(x + w - 218, foot - 18, 189, NORMAL, 0xb3c8e0, mic);
    roundbox(x + 21, foot, w - 42, 57, 29, 0x293447);
    int start = 0;
    char ch = input[caret];
    input[caret] = 0;
    while (string_width(BODY, input + start) > w - 222) {
        start++;
        while ((input[start] & 192) == 128)
            start++;
    }
    int dx = string_width(BODY, input + start);
    input[caret] = ch;
    cut(x + 42, foot + 36, w - 212, BODY, *input ? WHITE : 0xa9b8cc,
        *input ? input + start : "Ask Bixie");
    if (!busy)
        box(x + 40 + dx, foot + 18, 2, 22, 0x79d9ff);
    pill(x + w - 153, foot + 9, 66, bixie_listening() ? "Mute" : "Mic", MIC);
    roundbox(x + w - 75, foot + 6, 45, 45, 23, 0x74e0f2);
    if (busy)
        roundbox(x + w - 61, foot + 20, 17, 17, 4, 0x122137);
    else
        symbol(SYMBOL_RIGHT, x + w - 65, foot + 16, 25, 0x122137);
    hit(x + w - 79, foot + 3, 53, 51, SEND);
}
