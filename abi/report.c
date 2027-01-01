#include "tools/obtools/report.h"
#include "internal.h"
_Static_assert(LEN(((Report *)0)->procs) == PROCESSES, "process report capacity");
long read_report(U dest, U len) {
    if (len != sizeof(Report))
        return -22;
    Report info = {.mem = ram_mb * 1024,
                   .available = user_free_kib(),
                   .capacity = SLOTS - FIRST,
                   .slots = available(),
                   .storage = mounted ? 2 : can_install,
                   .diskWrites = writes,
                   .rx = rx,
                   .tx = tx,
                   .uptime = ticks};
    copy(info.address, address);
    copy(info.dns, dns);
    copy(info.router, router);
    copy(info.status, net_state);
    for (int i = 0; i < 32; i++)
        info.pci[i] = pci(i, 0);
    for (int i = 0; i < PROCESSES; i++) {
        Task *t = processes + i;
        if (!t->pid)
            continue;
        ProcessInfo *p = &info.procs[i];
        p->pid = t->pid;
        p->ppid = t->ppid;
        p->state = t->state;
        p->kib = t->pages * 4;
        p->in = t->bytes_in;
        p->out = t->bytes_out;
        for (int j = 0; j < FD_COUNT; j++)
            p->fds += !!t->fd[j];
        copy(p->name, t->executable);
    }
    return to_user(dest, &info, sizeof info);
}
long control(U op, U arg, U size) {
    if (op == OB_CHECK) {
        extern int check_volume(void);
        return check_volume();
    }
    if (op == OB_LINK) {
        if (task->domain.uid)
            return -1;
        if (arg > 1)
            return -22;
        prefs.offline = !arg;
        connect_network();
        dirty = true;
        return save_settings() ? 0 : -5;
    }
    if (op == OB_FILE) {
        extern const char *descriptor_name(File *);
        for (U i = arg; i < PROCESSES * FD_COUNT; i++) {
            Task *p = processes + i / FD_COUNT;
            if (!p->pid || (task->domain.uid && task->domain.uid != p->domain.uid))
                continue;
            File *f = p->fd[i % FD_COUNT];
            if (!f)
                continue;
            OpenFile info = {.pid = p->pid, .fd = i % FD_COUNT};
            copy(info.name, descriptor_name(f));
            return to_user(size, &info, sizeof info) ? -14 : (long)i + 1;
        }
        return 0;
    }
    if (op == OB_USERS) {
        if (arg >= FD_COUNT || !task->fd[arg])
            return -9;
        File *f = task->fd[arg];
        int list[PROCESSES] = {0}, count = 0;
        for (int i = 0; i < PROCESSES; i++) {
            Task *p = processes + i;
            if (!p->pid || p == task)
                continue;
            bool found = p->dir == f->node;
            for (int j = 0; j < FD_COUNT; j++) {
                File *x = p->fd[j];
                if (x && x->node == f->node && x->image == f->image && x->channel == f->channel)
                    found = true;
            }
            if (found)
                list[count++] = p->pid;
        }
        return to_user(size, list, count * sizeof(int)) ? -14 : count;
    }
    return -22;
}
