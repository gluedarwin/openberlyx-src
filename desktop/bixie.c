// Native Bixie. Only explicit user input can initiate desktop actions.
#include "bearssl.h"
#include "desktop/apps.h"
#include "desktop/compositor.h"
#include "desktop/llm.h"
#include "desktop/qwen.h"
#include "kernel/work.h"
#include "vendor/bixie/weights.h"
#include "voice.h"
#include "web.h"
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
    TALK,
    ENGLISH,
    CHOOSE = BIXIE + 20,
};
static char input[381], prompt[381], answer[8192], status[160] = "Desktop controls • Offline";
static int caret, offset;
static bool models, busy, ready, downloading, stop, verify_model;
static unsigned char *arena;
extern void *model_region(uint64_t, uint64_t);
static int selected, loaded = -1, first_model;
static unsigned char *regions[7];
static const char *model_name(int i) {
    return i ? qwen[i - 1].label : "Bixie 190M";
}
static uint64_t model_size(int i) {
    return i ? qwen[i - 1].bytes : MODEL_BYTES;
}
static Work cpu;
static uint64_t deadline;
static bool checkpoint(void) {
    clock_poll();
    if (ticks >= deadline)
        work_yield(&cpu);
    return stop;
}
static void compute(void) {
    if (verify_model) {
        br_sha256_context sha;
        unsigned char actual[32];
        br_sha256_init(&sha);
        uint64_t size = model_size(selected);
        for (uint64_t i = 0; i < size; i += 32768) {
            br_sha256_update(&sha, arena + i, MIN(32768ULL, size - i));
            if (checkpoint())
                break;
        }
        br_sha256_out(&sha, actual);
        ready = !stop && !memcmp(actual, selected ? qwen[selected - 1].sha : digest, 32);
        loaded = ready ? selected : -1;
        copy(status, ready  ? fmt("%s • Verified and ready", model_name(selected))
                     : stop ? "Stopped"
                            : "Model checksum mismatch");
        logline(status);
        copy(notification, status);
        if (ready)
            models = false;
    } else {
        if (selected) {
            if (!qwen_reply(qwen + selected - 1, arena, prompt, answer, sizeof answer,
                            checkpoint) &&
                !stop) {
                copy(status, "Decoder error");
                busy = false;
                dirty = true;
                work_yield(&cpu);
                __builtin_unreachable();
            }
        } else
            generate((const uint16_t *)arena, prompt, answer, sizeof answer, checkpoint);
        copy(status, stop ? "Stopped" : fmt("%s • Local reply", model_name(selected)));
        if (!stop) {
            logline("Bixie completion received");
            if (!*answer)
                copy(answer, "The model produced no text.");
            if (bixie_listening())
                speech(answer);
        }
    }
    busy = false;
    dirty = true;
    work_yield(&cpu);
    __builtin_unreachable();
}
static void start_cpu(bool verify) {
    verify_model = verify;
    busy = true;
    stop = false;
    copy(status, fmt("%s • %s", model_name(selected), verify ? "Verifying…" : "Thinking…"));
    work_start(&cpu, compute);
}
static void downloaded(bool ok) {
    downloading = busy = false;
    if (stop || !ok || (uint64_t)web_size != model_size(selected)) {
        copy(status, stop ? "Download cancelled" : ok ? "Incomplete model" : web_status);
        copy(notification, status);
        return;
    }
    start_cpu(true);
}
static void download_model(int id) {
    if (!regions[id]) {
        copy(status, "Insufficient continuous RAM for this model");
        return;
    }
    if (loaded == id && ready) {
        models = false;
        return;
    }
    if (!web_start(id ? qwen[id - 1].url : CHECKPOINT_URL, false, regions[id], model_size(id),
                   downloaded)) {
        copy(status, "Another download is active");
        return;
    }
    ready = false;
    loaded = -1;
    selected = id;
    arena = regions[id];
    stop = false;
    busy = downloading = true;
    copy(status, "Downloading • See notifications");
}
void bixie_init(void) {
    regions[0] = model_region(0x40000000, MODEL_BYTES + (12 << 20));
    voice_init(model_region(0x59000000, 72 << 20));
    if (!regions[0])
        return;
    logline("Bixie native model memory ready");
    char rust[4] = {0};
    bool compiler = fw("opt/ob/rust", rust, sizeof rust) == 1 && rust[0] == '1';
    for (int i = 1; i <= 6; i++) {
        if (i == 2 && compiler)
            continue; // developer memory occupies this model's address range
        uint64_t addr = i == 1 ? 0x40000000ULL : i == 2 ? 0x60000000ULL : 0x100000000ULL;
        uint64_t bytes = qwen_space(qwen + i - 1);
        if (addr < extra_end && addr + bytes > extra_base)
            continue;
        regions[i] = model_region(addr, bytes);
        if (regions[i])
            logline(fmt("%s memory available", model_name(i)));
    }
    char id[4] = {0};
    if (fw("opt/ob/model", id, sizeof id) == 1 && *id >= '1' && *id <= '6' && regions[*id - '0'])
        selected = *id - '0';
    arena = regions[selected];
    if (selected || *(const uint64_t *)arena == 2 * HEAD - 8)
        start_cpu(true);
}
void bixie_poll(void) {
    voice_poll();
    if (!busy || downloading)
        return;
    static uint64_t paint;
    deadline = ticks + 4;
    work_resume(&cpu);
    if (ticks >= paint && overlay == BIXIE) {
        paint = ticks + 180;
        dirty = true;
    }
}
static const char *skip_word(const char *s) {
    while (*s && *s != ' ')
        s++;
    return *s ? s + 1 : s;
}
void bixie_open(void) {
    if (setup || modal)
        return;
    overlay = BIXIE;
    models = false;
    dirty = true;

    logline("Open Bixie");
}
static void local_response(const char *s, bool spoken) {
    copy(answer, s);
    if (spoken || bixie_listening())
        speech(answer);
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
    if (eq(q, "what time") || eq(q, "tell me the time") || eq(q, "what time is it") ||
        eq(q, "time") || eq(q, "date") || eq(q, "what is the date")) {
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
        if (spoken)
            speech(answer);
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
                if (spoken)
                    speech(fmt("Opening %s", target));
                open_app(apps[i].id);
                return;
            }
    }
    if (!ready) {
        copy(input, prompt);
        caret = strlen(input);
        models = !spoken;
        copy(status, "Choose a local model to answer questions");
        return;
    }
    start_cpu(false);
}
void bixie_heard(const char *text) {
    if (setup || modal || busy || !*text)
        return;
    bixie_open();
    submit(text, true);
}
void bixie_scroll(int rows) {
    if (models) {
        first_model = CLAMP(first_model - rows, 0, 3);
        dirty = true;
        return;
    }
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
    if (models) {
        if (act == UP || act == PAGE_UP)
            bixie_scroll(1);
        if (act == DOWN || act == PAGE_DOWN)
            bixie_scroll(-1);
        return;
    }
    if (act == ENTER)
        submit(input, false);
    else if (act == UP || act == PAGE_UP)
        bixie_scroll(-3);
    else if (act == DOWN || act == PAGE_DOWN)
        bixie_scroll(3);
    else if (!busy)
        text_input(input, &caret, sizeof input, act, s);
}
bool bixie_action(int id) {
    if (id < BIXIE || id >= BIXIE + 80)
        return false;
    if (id == BIXIE) {
        if (overlay == BIXIE)
            overlay = 0;
        else
            bixie_open();
    } else if (id == QUIT_CHAT)
        overlay = 0;
    else if (id == MODELS)
        models = !models;
    else if (id == SEND) {
        if (busy) {
            stop = true;
            if (downloading)
                web_cancel();
        } else
            submit(input, false);
    } else if (id == MIC) {
        voice_toggle();
        copy(status, voice_status());
    } else if (id == TALK && !busy) {
        voice_talk();
        copy(status, audio_ready() ? voice_pack_status() : voice_status());
    } else if (id == ENGLISH && !busy) {
        voice_download();
    } else if (id == CLEAR_CHAT && !busy) {
        prompt[0] = input[0] = answer[0] = 0;
        offset = caret = 0;
        models = false;

    } else if (id == TIME_NOW)
        submit("What time is it?", false);
    else if (id == NET_INFO)
        submit("Network status", false);
    else if (id == OPEN_FILES)
        submit("Open files", false);
    else if (id >= CHOOSE && id < CHOOSE + 7 && !busy)
        download_model(id - CHOOSE);
    else if (id == CHOOSE + 8)
        first_model = first_model ? 0 : 3;
    dirty = true;
    return true;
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

    frost(x + 1, y + 1, w - 2, h - 2, 33, 0x101722, 219);
    hit(x, y, w, h, BIXIE + 19);
    icon(29, x + 23, y + 20, 32);
    label(x + 66, y + 43, TITLE, WHITE, "Bixie");
    pill(x + w - 267, y + 16, 147, models ? "Back to chat" : model_name(selected), MODELS);
    symbol(SYMBOL_EXPAND, x + w - 146, y + 28, 16, 0xb5c6de);
    symbol(SYMBOL_CLOSE, x + w - 50, y + 25, 22, WHITE);
    hit(x + w - 65, y + 13, 48, 46, QUIT_CHAT);
    center(x + w - 90, y + 44, TITLE, WHITE, "+");
    hit(x + w - 111, y + 13, 43, 46, CLEAR_CHAT);
    if (models) {
        label(x + 32, y + 98, BOLD, 0xa5c8ea, "Local models   /   This session");
        pill(x + w - 144, y + 72, 116, first_model ? "Smaller" : "Larger", CHOOSE + 8);
        for (int r = 0; r < 4; r++) {
            int id = first_model + r, cy = y + 120 + r * 60;
            roundbox(x + 20, cy, w - 40, 54, 18, id == loaded ? 0x284560 : 0x202d42);
            label(x + 38, cy + 33, BOLD, WHITE, model_name(id));
            label(x + 203, cy + 33, NORMAL, 0xb9c6d8,
                  fmt("%d MB", (int)(model_size(id) / 1000000)));
            bool current = busy && selected == id;
            pill(x + w - 170, cy + 8, 130,
                 current        ? "Stop"
                 : id == loaded ? "Use"
                 : regions[id]  ? "Download"
                                : "Low RAM",
                 current ? SEND : CHOOSE + id);
        }
        pill(x + 20, y + 371, w - 40, voice_pack_status(), ENGLISH);
        cut(x + 30, y + 449, w - 60, NORMAL, 0x94dbff,
            downloading ? fmt("%s • %d of %d MB", model_name(selected), (int)(web_size / 1000000),
                              (int)(model_size(selected) / 1000000))
                        : status);
        return;
    }
    if (!*prompt && !*answer && !busy) {
        for (int r = 73; r >= 48; r -= 13)
            glass(mid - r, y + 162 - r, r * 2, r * 2, r, 0x2b9dff, 20);
        icon(29, mid - 40, y + 122, 80);
        center(mid, y + 268, TITLE, WHITE, "How can I help?");
        center(mid, y + 299, BODY, 0xb0bfd6,
               ready ? "Ask a question or open an app" : "Choose a model above to start chatting");
        pill(mid - 220, y + 325, 132, "Open files", OPEN_FILES);
        pill(mid - 79, y + 325, 158, "Network status", NET_INFO);
        pill(mid + 88, y + 325, 132, "Local time", TIME_NOW);
    } else {
        roundbox(x + 25, y + 80, w - 50, 52, 20, 0x26364c);
        cut(x + 46, y + 113, w - 92, BODY, WHITE, prompt);
        response(x + 34, y + 171, w - 68, (h - 270) / 27);
    }
    if (!bixie_listening())
        cut(x + 32, foot - 18, w - 60, NORMAL, 0x82ddf0,
            voice_transfer() ? voice_pack_status() : status);
    if (bixie_listening())
        cut(x + 30, foot - 18, w - 60, NORMAL, 0xb3c8e0, voice_status());
    roundbox(x + 21, foot, w - 42, 57, 29, 0x293447);
    int start = 0;
    char ch = input[caret];
    input[caret] = 0;
    while (string_width(BODY, input + start) > w - 296) {
        start++;
        while ((input[start] & 192) == 128)
            start++;
    }
    int dx = string_width(BODY, input + start);
    input[caret] = ch;
    cut(x + 42, foot + 36, w - 286, BODY, *input ? WHITE : 0xa9b8cc,
        *input ? input + start : "Ask Bixie");
    if (!busy)
        box(x + 40 + dx, foot + 18, 2, 22, 0x79d9ff);
    pill(x + w - 227, foot + 9, 66, "Talk", TALK);
    pill(x + w - 153, foot + 9, 66, bixie_listening() ? "Mute" : "Mic", MIC);
    roundbox(x + w - 75, foot + 6, 45, 45, 23, 0x74e0f2);
    if (busy)
        roundbox(x + w - 61, foot + 20, 17, 17, 4, 0x122137);
    else
        symbol(SYMBOL_RIGHT, x + w - 65, foot + 16, 25, 0x122137);
    hit(x + w - 79, foot + 3, 53, 51, SEND);
}
