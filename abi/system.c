#include "internal.h"
#include "web.h"

char (*hostnames)[65];
void allocate_system(void) {
    hostnames = boot_array(PROCESSES + 1, sizeof *hostnames);
    copy(hostnames[0], "openberlyx");
}
char system_log[8192];
unsigned log_used;
void kernel_log(const char *s) {
    size_t n = strlen(s);
    if (n > sizeof system_log - 2) {
        s += n - sizeof system_log + 2;
        n = sizeof system_log - 2;
    }
    if (log_used + n + 2 > sizeof system_log) {
        unsigned trim = log_used + n + 2 - sizeof system_log;
        while (trim < log_used && system_log[trim - 1] != '\n')
            trim++;
        memmove(system_log, system_log + trim, log_used - trim);
        log_used -= trim;
    }
    memcpy(system_log + log_used, s, n);
    log_used += n;
    system_log[log_used++] = '\n';
    system_log[log_used] = 0;
}
long log_call(int op, U dst, int len) {
    if (op == 10)
        return sizeof system_log;
    if (op == 9)
        return log_used;
    if (op == 5) {
        if (task->domain.uid)
            return -1;
        log_used = 0;
        system_log[0] = 0;
        return 0;
    }
    if (op < 2 || op > 4 || len < 0)
        return -22;
    if (op == 4 && task->domain.uid)
        return -1;
    unsigned n = MIN((unsigned)len, log_used);
    if (to_user(dst, system_log + log_used - n, n))
        return -14;
    if (op == 4) {
        log_used = 0;
        system_log[0] = 0;
    }
    return n;
}
void domain_init(Task *t, char **v, int argc) {
    Domain *d = &t->domain;
    d->uid = d->gid = d->groups[0] = 1000;
    d->ngroups = 1;
    d->sid = d->pgid = t->pid;
    d->started = ticks;
    for (int i = 0; i < 16; i++)
        d->limit[i][0] = d->limit[i][1] = i == 3   ? STACK_MAX
                                          : i == 7 ? FD_COUNT
                                          : i == 6 ? (U)PROCESSES
                                                   : ~0ULL;
    const char *name = argc ? v[0] : "";
    for (const char *p = name; *p; p++)
        if (*p == '/')
            name = p + 1;
    copy(d->name, name);
    for (int i = 0; i < argc && d->cmdlen < 255; i++) {
        size_t cap = sizeof d->cmdline - d->cmdlen;
        strcopy(d->cmdline + d->cmdlen, v[i], cap);
        d->cmdlen += strlen(d->cmdline + d->cmdlen) + 1;
    }
}
int permitted(int id, int bits) {
    if (id < 0 || id >= SLOTS || !nodes[id].kind)
        return -2;
    Domain *d = &task->domain;
    struct metadata *m = meta + id;
    if (!d->uid)
        return (bits & 1) && nodes[id].kind != DIR && !(m->mode & 0111) ? -13 : 0;
    int group = m->gid == d->gid;
    for (int i = 0; i < d->ngroups; i++)
        group |= m->gid == d->groups[i];
    int mode = m->mode >> (m->uid == d->uid ? 6 : group ? 3 : 0);
    return (mode & bits) == bits ? 0 : -13;
}
static long limits(Task *t, U resource, U set, U get) {
    U pair[2];
    if (!t)
        return -3;
    if (resource > 15)
        return -22;
    U *prev = t->domain.limit[resource];
    if (set) {
        if (task->domain.uid && task->domain.uid != t->domain.uid)
            return -1;
        if (from_user(pair, set, sizeof pair))
            return -14;
        if (pair[0] > pair[1])
            return -22;
        if ((task->domain.uid && pair[1] > prev[1]) || (resource == 7 && pair[1] > FD_COUNT) ||
            (resource == 6 && pair[1] > (U)PROCESSES))
            return -1;
    }
    if (get && to_user(get, prev, sizeof pair))
        return -14;
    if (set)
        memcpy(prev, pair, sizeof pair);
    return 0;
}
static int timer(U ptr, U old) {
    Domain *d = &task->domain;
    U left = d->alarm > ticks ? d->alarm - ticks : 0;
    U tv[4] = {d->interval / 1000, d->interval % 1000 * 1000, left / 1000, left % 1000 * 1000};
    if (old && to_user(old, tv, sizeof tv))
        return -14;
    if (ptr) {
        if (from_user(tv, ptr, sizeof tv))
            return -14;
        if (tv[1] >= 1000000 || tv[3] >= 1000000 || tv[0] > 0xffffffff || tv[2] > 0xffffffff)
            return -22;
        d->interval = tv[0] * 1000 + (tv[1] + 999) / 1000;
        U delay = tv[2] * 1000 + (tv[3] + 999) / 1000;
        d->alarm = delay ? ticks + delay : 0;
    }
    return 0;
}
static Task *target(int pid) {
    return pid ? find_pid(pid) : task;
}
static int set_clock(U ptr) {
    U time[2];
    if (task->domain.uid)
        return -1;
    if (from_user(time, ptr, sizeof time))
        return -14;
    if (time[0] < 946684800 || time[0] > 4102444799ULL)
        return -22;
    prefs.offset = (int64_t)time[0] - 946684800 - (int64_t)rtc_seconds();
    dirty = true;
    return save_settings() ? 0 : -5;
}
extern long fs_call(Frame *);
extern int namespace_call(Frame *);
long system_call(Frame *r) {
    U a = r->di, b = r->si, c = r->dx;
    Domain *d = &task->domain;
    Task *p;
    int v;
    switch (r->ax) {
    case 36:
        return a ? -22 : timer(0, b);
    case 37: {
        U left = d->alarm > ticks ? d->alarm - ticks : 0;
        d->alarm = a ? ticks + 1000 * (unsigned)a : 0;
        d->interval = 0;
        return (left + 999) / 1000;
    }
    case 38:
        return a ? -22 : timer(b, c);
    case 97:
        return limits(task, a, 0, b);
    case 160:
        return limits(task, a, b, 0);
    case 302:
        return limits(target(a), b, c, r->r10);
    case 98: {
        U u[18] = {0};
        u[4] = task->peak * 4;
        u[9] = task->bytes_in / 512;
        u[10] = task->bytes_out / 512;
        return to_user(b, u, sizeof u);
    }
    case 100: {
        U t[4] = {0};
        if (a && to_user(a, t, sizeof t))
            return -14;
        return ticks / 10;
    }
    case 122: /* setfsuid: filesystem identity always follows effective uid */
        return d->uid;
    case 123: /* setfsgid */
        return d->gid;
    case 102:
    case 107:
        return d->uid;
    case 104:
    case 108:
        return d->gid;
    case 103:
        return log_call(a, b, c);
    case 105:
    case 106:
    case 113:
    case 114:
    case 117:
    case 119: {
        unsigned *id = (r->ax == 105 || r->ax == 113 || r->ax == 117) ? &d->uid : &d->gid;
        unsigned next = (unsigned)a;
        if (r->ax >= 113 && (int)b != -1)
            next = b;
        if (next == 0xffffffff)
            return r->ax < 113 ? -22 : 0;
        if (d->uid && next != *id)
            return -1;
        *id = next;
        return 0;
    }
    case 118:
    case 120: {
        unsigned id = r->ax == 118 ? d->uid : d->gid;
        return to_user(a, &id, 4) || to_user(b, &id, 4) || to_user(c, &id, 4) ? -14 : 0;
    }
    case 115:
        if (!a)
            return d->ngroups;
        if (a < (unsigned)d->ngroups)
            return -22;
        return to_user(b, d->groups, d->ngroups * 4) ? -14 : d->ngroups;
    case 116:
        if (d->uid)
            return -1;
        if (a > LEN(d->groups))
            return -22;
        if (a && from_user(d->groups, b, a * 4))
            return -14;
        d->ngroups = a;
        return 0;
    case 109:
        p = target(a);
        if (!p || (p != task && p->ppid != task->pid))
            return -3;
        if ((int)b < 0)
            return -22;
        p->domain.pgid = b ? (int)b : p->pid;
        return 0;
    case 111:
        return d->pgid;
    case 112:
        if (task->pid == d->pgid)
            return -1;
        d->pgid = d->sid = task->pid;
        return task->pid;
    case 121:
    case 124:
        p = target(a);
        if (!p)
            return -3;
        return r->ax == 121 ? p->domain.pgid : p->domain.sid;
    case 125: {
        unsigned ver = 0x20080522, caps[6] = {0};
        if (to_user(a, &ver, 4))
            return -14;
        return b ? to_user(b, caps, sizeof caps) : 0;
    }
    case 140:
    case 141:
    case 251:
    case 252:
        if (a != (r->ax >= 251 ? 1 : 0))
            return -22;
        p = target(b);
        if (!p)
            return -3;
        if (r->ax == 140)
            return 20 - p->domain.nice;
        if (r->ax == 252)
            return p->domain.ioprio;
        if (d->uid && (d->uid != p->domain.uid || (r->ax == 141 && (int)c < p->domain.nice)))
            return -1;
        if (r->ax == 141)
            p->domain.nice = CLAMP((int)c, -20, 19);
        else {
            if (c >= 32768 || (c & 8191) > 7)
                return -22;
            p->domain.ioprio = c;
        }
        return 0;
    case 142:
    case 143:
    case 144:
    case 145:
        p = target(a);
        if (!p)
            return -3;
        if (r->ax == 145)
            return p->domain.policy;
        if (r->ax == 143)
            return to_user(b, &p->domain.priority, 4);
        if (d->uid && d->uid != p->domain.uid)
            return -1;
        if (from_user(&v, r->ax == 142 ? b : c, 4))
            return -14;
        if (r->ax == 142)
            b = p->domain.policy;
        if (b > 5 || b == 4 || ((b == 1 || b == 2) ? (v < 1 || v > 99) : v != 0))
            return -22;
        p->domain.priority = v;
        p->domain.policy = b;
        return 0;
    case 146:
    case 147:
        return a == 1 || a == 2 ? (r->ax == 146 ? 99 : 1) : a == 0 || a == 3 || a == 5 ? 0 : -22;
    case 157:
        if (a == 15) {
            if (from_user(d->name, b, 16))
                return -14;
            d->name[15] = 0;
            return 0;
        }
        if (a == 16)
            return to_user(b, d->name, 16);
        if (a == 38 && b == 1) {
            d->no_privs = true;
            return 0;
        }
        if (a == 39)
            return d->no_privs;
        if (a == 23 || a == 47)
            return b < 41 ? 0 : -22;
        return -22;
    case 167:
    case 168: {
        extern int swap_control(U, bool);
        return swap_control(a, r->ax == 167);
    }
    case 169:
        if (task->domain.uid)
            return -1;
        if ((unsigned)a != 0xfee1dead || (unsigned)b != 0x28121969)
            return -22;
        if (c == 0 || c == 0x89abcdef)
            return 0;
        if ((unsigned)c == 0x1234567 || (unsigned)c == 0xcdef0123 || (unsigned)c == 0x4321fedc) {
            if (!volume_sync())
                return -5;
            shutdown((unsigned)c == 0x1234567);
            return 0;
        }
        return -22;
    case 175:
    case 176:
    case 313:
        return module_call(r);
    case 162:
        return volume_sync() && !usb_sync() ? 0 : -5;
    case 164:
        return set_clock(a);
    case 227:
        return a ? -22 : set_clock(b);
    case 170: {
        if (d->uid && !d->uts)
            return -1;
        if (!b || b > 64)
            return -22;
        char tmp[65] = {0};
        if (from_user(tmp, a, b))
            return -14;
        copy(hostnames[d->uts], tmp);
        return 0;
    }
    case 203: {
        U mask = 0;
        if (!target(a))
            return -3;
        if (from_user(&mask, c, MIN(b, 8)))
            return -14;
        return mask & 1 ? 0 : -22;
    }
    case 165:
    case 166:
    case 155:
    case 272:
    case 308:
        return namespace_call(r);
    default:
        return fs_call(r);
    }
}
