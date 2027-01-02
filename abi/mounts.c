#include "internal.h"
// Mounts are per namespace. A tmpfs subtree is allocated from volatile nodes.
// Bind mounts share backing inodes and do not duplicate file contents.
typedef struct {
    int src, dst;
    bool temporary;
} Mount;
static Mount (*mounts)[8];
static bool *in_use;
void allocate_mounts(void) {
    in_use = boot_array(PROCESSES + 1, sizeof *in_use);
    mounts = boot_array(PROCESSES + 1, sizeof *mounts);
}
static int tree;
static Mount *table(void) {
    return mounts[task->domain.mnt];
}
int namespace_root(int id) {
    for (int i = 0; i < 8; i++)
        if (table()[i].dst == id && id)
            return table()[i].src;
    return id;
}
int namespace_parent(int id) {
    for (int i = 0; i < 8; i++)
        if (table()[i].src == id && id)
            return nodes[table()[i].dst].parent;
    return nodes[id].parent;
}
void mount_list(char *buf, int cap) {
    strcopy(buf, mounted ? "/dev/ide0 / berlyxfs rw 0 0\n" : "ram / berlyxfs rw 0 0\n", cap);
    strcopy(buf + strlen(buf), "proc /proc proc ro 0 0\ntmpfs /tmp tmpfs rw 0 0\n",
            cap - strlen(buf));
    for (int i = 0; i < 8; i++) {
        Mount m = table()[i];
        if (!m.dst)
            continue;
        char src[PATH_MAX_OB];
        copy(src, m.temporary ? "tmpfs" : path(m.src));
        size_t used = strlen(buf);
        strcopy(buf + used,
                fmt("%s %s %s rw 0 0\n", src, path(m.dst), m.temporary ? "tmpfs" : "bind"),
                cap - used);
    }
}
static void release_mount(Mount *m) {
    int src = m->src;
    bool tmp = m->temporary;
    *m = (Mount){0};
    if (!tmp)
        return;
    for (int n = 0; n <= PROCESSES; n++)
        for (int k = 0; k < 8; k++)
            if (mounts[n][k].src == src)
                return;
    for (int d = 32; d >= 0; d--)
        for (int k = FIRST; k < SLOTS; k++)
            if (nodes[k].kind && ramfile[k]) {
                int p = k;
                for (int j = 0; j < d && p; j++)
                    p = nodes[p].parent;
                if (p == src)
                    nodes[k].kind = 0;
            }
}
static int free_space(bool uts) {
    for (int id = 1; id <= PROCESSES; id++) {
        int used = 0;
        for (int j = 0; j < PROCESSES; j++)
            if (processes[j].pid && (uts ? processes[j].domain.uts : processes[j].domain.mnt) == id)
                used++;
        if (!used)
            return id;
    }
    return -1;
}
void namespace_gc(void) {
    memset(in_use, 0, (PROCESSES + 1) * sizeof *in_use);
    for (int j = 0; j < PROCESSES; j++)
        if (processes[j].pid)
            in_use[processes[j].domain.mnt] = true;
    for (int id = 1; id <= PROCESSES; id++) {
        if (!in_use[id])
            for (int j = 0; j < 8; j++)
                if (mounts[id][j].src)
                    release_mount(&mounts[id][j]);
    }
}
int namespace_call(Frame *r) {
    Domain *d = &task->domain;
    if (r->ax == 272) {
        U flags = r->di;
        if (flags & ~0x4020600ULL)
            return -95;
        if (flags & 0x4000000) {
            int id = free_space(true);
            if (id < 0)
                return -28;
            copy(hostnames[id], hostnames[d->uts]);
            d->uts = id;
        }
        if (flags & 0x20000) {
            namespace_gc();
            int id = free_space(false);
            if (id < 0)
                return -28;
            memcpy(mounts[id], table(), sizeof mounts[0]);
            d->mnt = id;
        }
        return 0;
    }
    if (r->ax == 308) {
        if (r->di >= FD_COUNT || !task->fd[r->di])
            return -9;
        int n = task->fd[r->di]->node;
        if (n < FIRST || !ramfile[n] || !eq(nodes[nodes[n].parent].name, "ns"))
            return -22;
        Task *p = find_pid(number(nodes[nodes[nodes[n].parent].parent].name));
        if (!p || (d->uid && p->domain.uid != d->uid))
            return -1;
        if (eq(nodes[n].name, "uts"))
            d->uts = p->domain.uts;
        else if (eq(nodes[n].name, "mnt"))
            d->mnt = p->domain.mnt;
        else
            return -22;
        return 0;
    }
    if (d->uid && !d->mnt)
        return -1;
    char name[PATH_MAX_OB], last[NAMELEN], type[48] = {0};
    int parent = -1;
    if (user_string(name, r->ax == 165 ? r->si : r->di, sizeof name))
        return -14;
    int dst = resolve_name(-100, name, &parent, last, true);
    if (dst < 0)
        return dst;
    if (r->ax == 166) {
        for (int i = 0; i < 8; i++)
            if (table()[i].src == dst && dst) {
                for (int j = 0; j < PROCESSES; j++)
                    if (processes[j].pid) {
                        for (int p = processes[j].dir; p; p = nodes[p].parent)
                            if (p == dst)
                                return -16;
                        for (int k = 0; k < FD_COUNT; k++)
                            if (processes[j].fd[k])
                                for (int p = processes[j].fd[k]->node; p > 0; p = nodes[p].parent)
                                    if (p == dst)
                                        return -16;
                    }
                release_mount(table() + i);
                return 0;
            }
        return -22;
    }
    if (r->ax == 155) {
        if (!d->mnt || d->root || !dst || d->uid)
            return -1;
        if (user_string(name, r->si ? r->si : 0, sizeof name))
            return -14;
        int old = resolve_name(-100, name, &parent, last, true);
        if (old <= 0 || nodes[old].kind != DIR)
            return -22;
        int j = old;
        while (j && j != dst)
            j = nodes[j].parent;
        if (!j || old == dst)
            return -22;
        for (int i = 0; i < 8; i++)
            if (table()[i].src == dst) {
                for (int k = 0; k < 8; k++)
                    if (!table()[k].dst) {
                        table()[k] = (Mount){0, old, false};
                        for (int p = 0; p < PROCESSES; p++)
                            if (processes[p].pid && processes[p].domain.mnt == d->mnt) {
                                processes[p].domain.root = dst;
                                processes[p].dir = dst;
                            }
                        return 0;
                    }
            }
        return -22;
    }
    if ((r->r10 & 0x40000) && d->mnt)
        return 0; // Already private.
    if (!dst || nodes[dst].kind != DIR)
        return -20;
    if (r->dx && user_string(type, r->dx, sizeof type))
        return -14;
    for (int i = 0; i < 8; i++)
        if (table()[i].src == dst)
            return -16;
    int slot = 0;
    while (slot < 8 && table()[slot].dst)
        slot++;
    if (slot == 8)
        return -28;
    int src;
    bool tmp = eq(type, "tmpfs") || eq(type, "ramfs");
    if (tmp) {
        if (!tree)
            tree = new_ram(ROOT, ".mounts", 0040700, 0);
        if (tree < 0)
            return -28;
        int idx = 0;
        while (lookup(tree, fmt("%d", idx)) >= 0)
            idx++;
        src = new_ram(tree, fmt("%d", idx), 0041777, 0);
        if (src < 0)
            return -28;
        meta[src].uid = d->uid;
    } else if (r->r10 & 4096) {
        if (user_string(name, r->di, sizeof name))
            return -14;
        src = resolve_name(-100, name, &parent, last, true);
        if (src <= 0 || src == dst || nodes[src].kind != DIR || permitted(src, 1))
            return -22;
    } else
        return -19;
    table()[slot] = (Mount){src, dst, tmp};
    return 0;
}
