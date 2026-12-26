#include "internal.h"
#include <stddef.h>

Task processes[PROCESSES];
static Task staging;
static int next_pid = 110;
Task *find_pid(int pid) {
    for (int i = 0; i < PROCESSES; i++)
        if (processes[i].pid == pid && pid)
            return processes + i;
    return NULL;
}
static void unpark(Task *t) {
    Task *p = find_pid(t->vparent);
    if (p && p->state == TASK_VFORK)
        p->state = TASK_RUN;
    t->vparent = 0;
}
static int fork_task(U flags, U sp, U child_tid) {
    // SIGCHLD, child TID, and the synchronous vfork form. No threads.
    if ((flags & 255) != 17 || (flags & ~0x012041ffULL) || ((flags & 256) && !(flags & 0x4000)))
        return -38;
    Task *p = task, *c = NULL;
    for (int i = 1; i < PROCESSES; i++)
        if (!processes[i].pid) {
            c = &processes[i];
            break;
        }
    if (!c)
        return -11;
    int count = 0;
    for (int i = 0; i < PROCESSES; i++)
        count += processes[i].pid && processes[i].domain.uid == p->domain.uid;
    if ((U)count >= p->domain.limit[6][0])
        return -11;
    if (fork_memory(p, c))
        return -12;
    size_t off = offsetof(Task, signals);
    int pages = c->pages;
    memcpy((byte *)c + off, (byte *)p + off, sizeof *p - off);
    c->pages = c->peak = pages;
    for (int i = 0; i < FD_COUNT; i++)
        if (c->fd[i])
            c->fd[i]->refs++;
    c->pid = next_pid++;
    c->bytes_in = c->bytes_out = 0;
    c->domain.alarm = c->domain.interval = 0;
    c->domain.started = ticks;
    c->domain.user_cycles = 0;
    c->ppid = p->pid;
    c->vparent = 0;
    c->pending = 0;
    c->regs.ax = 0;
    c->nline = c->ninput = 0;
    c->child_tid = flags & 0x200000 ? child_tid : 0;
    if (sp)
        c->regs.sp = sp;
    if (flags & 0x1000000) {
        task = c;
        int rc = to_user(child_tid, &c->pid, 4);
        task = p;
        if (rc) {
            release_task(c);
            return rc;
        }
    }
    if (flags & 0x4000) {
        c->vparent = p->pid;
        p->state = TASK_VFORK;
    }
    return c->pid;
}
static int vector(U src, char **v, char *buf, int *used) {
    if (!src)
        return 0;
    for (int i = 0; i <= OB_EXEC_VECTOR_LIMIT; i++) {
        U s;
        if (from_user(&s, src + i * 8, 8))
            return -14;
        if (!s)
            return i;
        if (i == OB_EXEC_VECTOR_LIMIT || *used >= 32768)
            return -7;
        v[i] = buf + *used;
        int rc = user_string(v[i], s, 32768 - *used);
        if (rc)
            return rc == -36 ? -7 : rc;
        *used += strlen(v[i]) + 1;
    }
    return -7;
}
static int exec_task(U pathptr, U argv, U env) {
    char name[PATH_MAX_OB], *args[OB_EXEC_VECTOR_LIMIT], *vars[OB_EXEC_VECTOR_LIMIT];
    static char data[32768];
    int rc = user_string(name, pathptr, sizeof name);
    if (rc)
        return rc;
    const Image *img = image_get(name);
    if (!img && binary_dir(task->dir) && *name != '/') {
        const char *leaf = !strncmp(name, "./", 2) ? name + 2 : name;
        if (!strchr(leaf, '/'))
            img = image_get(fmt("/bin/%s", leaf));
    }
    char interpreter[PATH_MAX_OB] = {0};
    Image local;
    if (!img) {
        char leaf[NAMELEN];
        int parent = -1;
        int id = resolve_name(-100, name, &parent, leaf, true);
        if (id < 0)
            return id;
        if (nodes[id].kind != TEXT || permitted(id, 1))
            return -13;
        if (!strncmp(files[id], "#!", 2)) {
            const char *q = files[id] + 2;
            while (*q == ' ' || *q == '\t')
                q++;
            int k = 0;
            while (*q && *q > ' ' && k < PATH_MAX_OB - 1)
                interpreter[k++] = *q++;
            if (!k || (*q != '\n' && *q != '\r'))
                return -8;
            img = image_get(interpreter);
            if (!img)
                return -2;
        } else {
            copy(local.path, path(id));
            local.data = (const byte *)files[id];
            local.size = nodes[id].len;
            img = &local;
        }
    }
    int used = 0, n = vector(argv, args, data, &used);
    if (n < 0)
        return n;
    int m = vector(env, vars, data, &used);
    if (m < 0)
        return m;
    if (!n)
        args[n++] = name;
    if (*interpreter) {
        if (n >= OB_EXEC_VECTOR_LIMIT)
            return -7;
        for (int i = n; i > 1; i--)
            args[i] = args[i - 1];
        args[0] = interpreter;
        args[1] = name;
        n++;
    }
    Task *old = task;
    // Only the fixed, statically linked verifier may authenticate an ob shell.
    // Never trust a caller-selected interpreter, mount table or alternate root.
    bool auth = !*interpreter && old->domain.uid == 1000 && old->print && !old->daemon &&
                !old->domain.root && !old->domain.mnt && !old->domain.no_privs &&
                console_input(old);
    if (auth && (eq(name, "/bin/su") || eq(name, "/usr/bin/su"))) {
        if (n >= OB_EXEC_VECTOR_LIMIT)
            return -7;
        for (int i = n; i > 1; i--)
            args[i] = args[i - 1];
        args[0] = "/bin/dosu";
        args[1] = "--su";
        n++;
        img = image_get("/bin/dosu");
    }
    auth = auth && img == image_get("/bin/dosu");
    if (auth)
        m = 0;
    rc = spawn_env(&staging, img, args, n, old->dir, old->print, (const char **)vars, m, old);
    task = old;
    if (rc) {
        release_task(&staging);
        return rc;
    }
    unpark(old);
    close_all(&staging);
    for (int i = 0; i < FD_COUNT; i++)
        if (old->fd[i] && !(old->cloexec & (1ULL << i))) {
            staging.fd[i] = old->fd[i];
            old->fd[i] = NULL;
        }
    Domain fresh = staging.domain;
    staging.domain = old->domain;
    if (auth) {
        staging.domain.uid = staging.domain.gid = staging.domain.groups[0] = 0;
        staging.domain.ngroups = 1;
    }
    memcpy(staging.domain.name, fresh.name, sizeof fresh.name);
    memcpy(staging.domain.cmdline, fresh.cmdline, sizeof fresh.cmdline);
    staging.domain.cmdlen = fresh.cmdlen;
    staging.pid = old->pid;
    staging.daemon = old->daemon;
    staging.bytes_in = old->bytes_in;
    staging.bytes_out = old->bytes_out;
    staging.ppid = old->ppid;
    staging.umask = old->umask;
    staging.mask = old->mask;
    staging.pending = old->pending;
    staging.peak = MAX(staging.peak, old->peak);
    for (int i = 0; i < 64; i++)
        if (old->signals[i][0] == 1)
            staging.signals[i][0] = 1;
    if (old->nline)
        out_text(old);
    move_task(old, &staging);
    return 0;
}
static long wait_for(int pid, U status, int options, U usage) {
    if (options & ~11)
        return -22;
    bool has = false;
    for (int i = 1; i < PROCESSES; i++) {
        Task *c = processes + i;
        if (!c->pid || c->ppid != task->pid || (pid > 0 && pid != c->pid))
            continue;
        has = true;
        if (c->state != TASK_ZOMBIE)
            continue;
        int code = c->sig ? c->sig : c->status << 8;
        if (status && to_user(status, &code, 4))
            return -14;
        if (usage) {
            U stats[18] = {0};
            stats[4] = c->peak * 4;
            if (to_user(usage, stats, sizeof stats))
                return -14;
        }
        int result = c->pid;
        release_task(c);
        return result;
    }
    if (!has)
        return -10;
    if (options & 1)
        return 0;
    task->state = TASK_RETRY;
    return -11;
}
long process_call(Frame *r) {
    // The two GUI tasks have only the display event loop.
    if (!task->print || find_pid(task->pid) != task)
        return -38;
    switch (r->ax) {
    case 56:
        return fork_task(r->di, r->si, r->r10);
    case 57:
        return fork_task(17, 0, 0);
    case 58:
        return fork_task(0x4111, 0, 0);
    case 59:
        return exec_task(r->di, r->si, r->dx);
    case 61:
        return wait_for(r->di, r->si, r->dx, r->r10);
    case 62:
    case 200:
    case 234: {
        int sig = r->ax == 234 ? r->dx : r->si;
        Task *t = find_pid(r->ax == 234 ? r->si : r->di);
        if (!t)
            return -3;
        if (task->domain.uid && task->domain.uid != t->domain.uid)
            return -1;
        return notify_task(t, sig);
    }
    }
    return -38;
}
static void retire(Task *t) {
    unpark(t);
    if (t->nline)
        out_text(t);
    Task *p = find_pid(t->ppid);
    if (p)
        notify_task(p, 17);
    int pid = t->pid, status = t->status, ppid = t->ppid, sig = t->sig, peak = t->peak;
    for (int i = 1; i < PROCESSES; i++)
        if (processes[i].ppid == pid)
            processes[i].ppid = t->daemon ? 1 : 100;
    bool reap = t->daemon && !p;
    release_task(t);
    if (reap)
        return;
    t->state = TASK_ZOMBIE;
    t->pid = pid;
    t->ppid = ppid;
    t->status = status;
    t->sig = sig;
    t->peak = peak;
}
void processes_poll(void) {
    for (int i = 0; i < PROCESSES; i++) {
        Task *t = processes + i;
        if (!t->pid)
            continue;
        Domain *d = &t->domain;
        if (d->alarm && ticks >= d->alarm) {
            d->alarm = d->interval ? ticks + d->interval : 0;
            notify_task(t, 14);
        }
        if (t->state == TASK_SLEEP && ticks >= t->wake)
            t->state = TASK_RUN;
        if (t->state == TASK_RETRY) {
            task = t;
            t->state = TASK_RUN;
            long result = berlyx_utils_call(&t->regs);
            if (t->state != TASK_INPUT && t->state != TASK_RETRY)
                t->regs.ax = result;
        }
        if (t->state == TASK_RUN)
            run_task(t, CLAMP(3 - d->nice / 5 + d->priority / 12 - d->ioprio / 8192, 1, 10));
        if (i && t->state == TASK_EXIT)
            retire(t);
    }
}
