#define OB_KERNEL
#include "tools/activity.h"
#include "desktop/apps.h"
static Activity live;
static int offset, rows, selected = -1;
static uint64_t cookie;
static bool asking, windows;
enum { PICK_TASK = 330, BACK_TASK = 350, MORE_TASK, END_TASK, CANCEL_TASK };
static const char *mib(unsigned kib) {
    return fmt("%d.%d", kib / 1024, kib % 1024 * 10 / 1024);
}
static void metric(int x, int y, int w, const char *name, const char *value, int percent, Color c) {
    ui_card(x, y, w, 108, bg);
    label(x + 16, y + 27, BOLD, muted, name);
    if (percent >= 0)
        label(x + w - 62, y + 27, BOLD, c, fmt("%d%%", percent));
    cut(x + 16, y + 62, w - 32, BODY, ink, value);
    if (percent >= 0)
        ui_bar(x + 16, y + 80, w - 32, 7, percent, c);
    else
        label(x + 16, y + 87, NORMAL, muted, "Software rendering");
}
static Job *choice(void) {
    for (unsigned i = 0; i < live.count; i++)
        if (live.jobs[i].pid == selected && live.jobs[i].start == cookie)
            return live.jobs + i;
    return NULL;
}
void activity_draw(int x, int y, int w, int h) {
    snapshot(&live, 1000);
    x += 24;
    w -= 48;
    int col = (w + 12) / 4;
    metric(x, y + 18, col - 12, "CPU", fmt("1 core   •   %d s up", (int)(ticks / 1000)), live.cpu,
           accent);
    metric(x + col, y + 18, col - 12, "Memory",
           fmt("%s / %d MiB", mib(live.used), live.total / 1024),
           live.used * 100 / MAX(1u, live.total), GREEN);
    metric(x + col * 2, y + 18, col - 12, "Storage",
           fmt("%s / %s MiB", mib(live.allocated), mib(live.capacity)),
           live.allocated * 100 / MAX(1u, live.capacity), accent);
    if (live.vram && live.vram >= live.video)
        metric(x + col * 3, y + 18, col - 12, "GPU memory",
               fmt("%s / %d MiB", mib(live.video), live.vram / 1024), live.video * 100 / live.vram,
               GREEN);
    else
        metric(x + col * 3, y + 18, col - 12, "GPU", fmt("%s MiB scanout", mib(live.video)), -1,
               muted);
    button(x, y + 136, 166, fmt("Processes   %d", live.count), 354, !windows);
    button(x + 176, y + 136, 140, "Windows", 355, windows);
    cut(x + 338, y + 164, w - 342, NORMAL, muted,
        fmt("Files   %d KiB   •   Network   %d RX   %d TX", live.payload / 1024, rx, tx));
    if (windows) {
        label(x + 6, y + 214, NORMAL, muted,
              "Select a window to bring it forward. Built-in tools share the kernel.");
        int n = 0;
        for (int i = FILES; i <= LAST_GUI; i++)
            if ((running & (1u << i)) && i != POWER) {
                int a = x + n % 4 * (w / 4), b = y + 230 + n / 4 * 50;
                button(a, b, w / 4 - 12, app_name(i), i, i == MONITOR);
                n++;
            }
        return;
    }
    const char *names[] = {"Name", "PID", "State", "Owner", "CPU", "Memory", "I/O"};
    int cols[] = {12,           w * 26 / 100, w * 38 / 100, w * 54 / 100,
                  w * 65 / 100, w * 74 / 100, w * 88 / 100, w - 4};
    for (int i = 0; i < 7; i++)
        label(x + cols[i], y + 202, BOLD, muted, names[i]);
    rows = MAX(1, (h - 286) / 40);
    offset = CLAMP(offset, 0, MAX(0, (int)live.count - rows));
    for (int i = 0; i < rows && i + offset < (int)live.count; i++) {
        Job *j = live.jobs + i + offset;
        int b = y + 214 + i * 40;
        bool on = j == choice();
        if (on || over(x, b, w, 38))
            roundbox(x, b, w, 38, 12, on ? tint : bg);
        const char *values[] = {j->name,
                                fmt("%d", j->pid),
                                j->state,
                                j->uid ? "ob" : "root",
                                fmt("%d%%", j->cpu),
                                fmt("%d KiB", j->kib),
                                fmt("%d KiB", (int)((j->read + j->written) / 1024))};
        for (int k = 0; k < 7; k++)
            cut(x + cols[k], b + 25, cols[k + 1] - cols[k] - 4, k ? NORMAL : BOLD, ink, values[k]);
        hit(x, b, w, 38, PICK_TASK + i);
    }
    int bottom = y + h - 54;
    if (offset)
        button(x, bottom, 54, "<", BACK_TASK, false);
    if (offset + rows < (int)live.count)
        button(x + 62, bottom, 54, ">", MORE_TASK, false);
    Job *j = choice();
    if (!j)
        asking = false;
    const char *hint = !j             ? "Select a process   •   Desktop windows share the kernel"
                       : !j->killable ? "Protected process"
                       : asking
                           ? fmt("Force terminate %s (PID %d)?", j->name, j->pid)
                           : fmt("%s   •   Parent %d   •   %d files   •   %s", j->name, j->parent,
                                 j->fds, j->background ? "Background" : "Foreground");
    cut(x + 134, bottom + 27, w - 470, BODY, ink, hint);
    if (j && j->killable) {
        if (asking)
            button(x + w - 285, bottom, 94, "Cancel", CANCEL_TASK, false);
        ui_button(x + w - 180, bottom, 180, 42, 21, asking ? "Force terminate" : "End process",
                  END_TASK, asking ? 0xbf4141 : accent, WHITE, BOLD);
    }
}
void activity_action(int id) {
    if (id == 354 || id == 355) {
        windows = id == 355;
        selected = -1;
    } else if (id == END_TASK) {
        Job *j = choice();
        if (!j || !j->killable)
            return;
        if (!asking) {
            asking = true;
            return;
        }
        if (stop_job(selected, cookie, 1000))
            notice("Process changed or protected");
        else
            notice("Process terminated");
        selected = -1;
    } else if (id >= PICK_TASK && id < PICK_TASK + (int)live.count - offset) {
        Job *j = live.jobs + offset + id - PICK_TASK;
        selected = j->pid;
        cookie = j->start;
    } else if (id == BACK_TASK || id == MORE_TASK)
        offset += id == BACK_TASK ? -rows : rows;
    asking = false;
}
