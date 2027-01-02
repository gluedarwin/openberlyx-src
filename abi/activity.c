#define OB_KERNEL
#include "tools/activity.h"
#include "desktop/apps.h"
#include "internal.h"
extern Task *gui_client(int);
extern void drop_client(int);
extern char kernel_end[];
static Task *slot(int i) {
    return i < PROCESSES ? processes + i : gui_client(i - PROCESSES);
}
static struct Sample {
    int pid, percent;
    U start, cycles;
} *samples;
void allocate_activity(void) {
    samples = boot_array(PROCESSES + LAST_GUI + 1, sizeof *samples);
}

void sample_jobs(void) {
    static U then;
    U now = cpu_cycles(), elapsed = now - then;
    for (int i = 0; i < (PROCESSES + LAST_GUI + 1); i++) {
        Task *t = slot(i);
        struct Sample *s = samples + i;
        if (!t || !t->pid) {
            *s = (struct Sample){0};
            continue;
        }
        U delta = t->domain.user_cycles;
        if (t->pid == s->pid && s->start == t->domain.started && delta >= s->cycles)
            delta -= s->cycles;
        *s = (struct Sample){t->pid,
                             elapsed ? MIN(100ULL, (delta * 100 + elapsed / 2) / elapsed) : 0,
                             t->domain.started, t->domain.user_cycles};
    }
    then = now;
}
void snapshot(Activity *out, unsigned uid) {
    memset(out, 0, sizeof *out);
    out->uptime = ticks;
    out->cpu = CLAMP(load_samples[59], 0, 100);
    out->total = ram_mb * 1024;
    out->used = (U)kernel_end / 1024 - USER_MIB * 1024 + user_total_kib() - user_free_kib();
    if (user_total_kib() > USER_MIB * 1024)
        out->used += USER_MIB * 1024;
    if (image_get("/bin/rustc"))
        out->used += (RUST_SDK_BYTES + 1023) / 1024;
    if (image_get("/usr/src/berlyxoffice/Cargo.toml"))
        out->used += (OFFICE_SOURCE_BYTES + 1023) / 1024;
    out->video = scanout_kib();
    out->vram = vram_kib();
    out->rx = rx;
    out->tx = tx;
    out->capacity = FILE_POOL / 1024;
    for (int i = FIRST; i < SLOTS; i++) {
        if (nodes[i].kind && ramfile[i])
            continue;
        out->capacity += SIZE / 1024;
        if (nodes[i].kind) {
            out->allocated += (nodes[i].len / SIZE + 1) * (SIZE / 1024);
            out->payload += nodes[i].len;
        }
    }
    const char *states[] = {"Exiting", "Running", "Input",    "Event", "Sleeping", "Waiting",
                            "Zombie",  "vfork",   "Download", "Futex", "Joined"};
    for (int i = 0; i < (PROCESSES + LAST_GUI + 1) && out->count < OB_ROWS; i++) {
        Task *t = slot(i);
        if (!t || !t->pid)
            continue;
        int id = i < PROCESSES ? 0 : i - PROCESSES;
        Job *p = &out->jobs[out->count++];
        p->pid = t->pid;
        p->parent = t->ppid;
        p->uid = t->domain.uid;
        p->nice = t->domain.nice;
        p->window = id;
        p->background = id ? app != id : t->daemon || app != TERMINAL || t->console != cli_session;
        p->start = t->domain.started;
        p->killable = t->pid != 1 && t->state != TASK_ZOMBIE && t->state != TASK_EXIT &&
                      (!uid || uid == t->domain.uid);
        p->kib = t->pages * 4;
        p->cpu_cs = centiseconds(t->domain.user_cycles);
        if (samples[i].pid == t->pid && samples[i].start == p->start)
            p->cpu = samples[i].percent;
        p->read = t->bytes_in;
        p->written = t->bytes_out;
        for (int j = 0; j < FD_COUNT; j++)
            p->fds += !!t->fd[j];
        copy(p->name, id ? app_name(id) : *t->domain.name ? t->domain.name : "(exited)");
        copy(p->state, states[t->state]);
    }
}
int stop_job(int pid, U start, unsigned uid) {
    if (pid <= 1)
        return -1;
    for (int i = 0; i < (PROCESSES + LAST_GUI + 1); i++) {
        Task *t = slot(i);
        if (!t || t->pid != pid || t->domain.started != start || t->state == TASK_ZOMBIE)
            continue;
        if (uid && uid != t->domain.uid)
            return -1;
        if (i >= PROCESSES)
            drop_client(i - PROCESSES);
        else
            notify_task(t, 9);
        logline(fmt("Terminated PID %d", pid));
        dirty = true;
        return 0;
    }
    return -3;
}
