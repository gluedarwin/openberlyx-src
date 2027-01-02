#include "internal.h"
// Kernel-generated directories share the path walker with ordinary files.
// ramfile entries are excluded from both catalogues and the IDE data banks.
int proc, dev;
static int *pid_dirs, *pid_cache, sys_kernel;
void allocate_proc(void) {
    pid_dirs = boot_array(PROCESSES, sizeof(int));
    pid_cache = boot_array(PROCESSES, sizeof(int));
}
int new_ram(int parent, const char *name, unsigned mode, int device) {
    if (parent < 0 || nodes[parent].kind != DIR)
        return -1;
    int x = lookup(parent, name);
    if (x >= 0)
        return ramfile[x] ? x : -1;
    for (int i = SLOTS - 1; i >= FIRST; i--)
        if (!nodes[i].kind) {
            ramfile[i] = true;
            nodes[i] =
                (struct node){.parent = parent, .kind = (mode & 0170000) == 0040000 ? DIR : TEXT};
            copy(nodes[i].name, name);
            meta[i] = (struct metadata){.mode = mode, .rdev = device, .mtime = ob_time()};
            reset_file_slot(i);
            return i;
        }
    return -1;
}
static int dir(int parent, const char *name) {
    return new_ram(parent, name, 0040555, 0);
}
static int readonly(int parent, const char *name) {
    return new_ram(parent, name, 0100444, 0);
}
static int folder(int parent, const char *name) {
    return system_child(parent, name, DIR, "", 0040755);
}
void system_init(void) {
    meta[ROOT].uid = meta[ROOT].gid = 0;
    int etc = folder(ROOT, "etc");
    system_child(
        etc, "passwd", TEXT,
        "root:x:0:0:Administrator:/root:/bin/sh\nob:x:1000:1000:OpenBerlyx:/Home:/bin/sh\n",
        0100644);
    system_child(etc, "group", TEXT, "root:x:0:\nusers:x:100:\nob:x:1000:ob\n", 0100644);
    system_child(etc, "shadow", TEXT, "root:*setup*:19000:0:99999:7:::\nob:!:19000:0:99999:7:::\n",
                 0100600);
    system_child(etc, "gshadow", TEXT, "root:!::\nusers:!::\nob:!::ob\n", 0100600);
    system_child(etc, "shells", TEXT, "/bin/sh\n/bin/ash\n", 0100644);
    system_child(etc, "inittab", TEXT, "::shutdown:/bin/sync\n", 0100644);
    system_child(etc, "fstab", TEXT, "", 0100644);
    system_child(etc, "hosts", TEXT, "127.0.0.1 localhost openberlyx\n::1 localhost\n", 0100644);
    system_child(ROOT, "root", DIR, "", 0040700);
    folder(ROOT, "home");
    folder(ROOT, "mnt");
    bin_dir = dir(ROOT, "bin");
    int usr = folder(ROOT, "usr");
    usr_bin_dir = dir(usr, "bin");
    int lib = dir(usr, "lib");
    dir(dir(dir(usr, "share"), "mk"), "sys");
    dir(dir(lib, "python3.12"), "lib-dynload");
    dir(dir(lib, "tcc"), "include");
    int syslib = dir(ROOT, "lib");
    if (image_get("/bin/rustc")) {
        int target = dir(dir(syslib, "rustlib"), "x86_64-unknown-linux-musl");
        dir(dir(target, "lib"), "self-contained");
    }
    int include = dir(usr, "include");
    const char *headers[] = {"arpa", "bits", "net", "netinet", "netpacket", "scsi", "sys"};
    for (int i = 0; i < LEN(headers); i++)
        dir(include, headers[i]);
    int pkgsrc = dir(usr, "pkgsrc");
    dir(pkgsrc, "distfiles");
    dir(dir(dir(pkgsrc, "misc"), "figlet"), "patches");
    dir(dir(pkgsrc, "textproc"), "par");
    // GCC checks directories for existence before searching their headers.
    for (int i = 0; i < nimages; i++) {
        const char *p = images[i].path;
        // ncurses checks terminfo directories before opening a terminal entry.
        int parent = !strncmp(p, "/usr/", 5) ? usr : !strncmp(p, "/etc/", 5) ? etc : -1;
        if (parent < 0)
            continue;
        p += 5;
        const char *end;
        while ((end = strchr(p, '/')) && parent >= 0) {
            char component[NAMELEN];
            if (end == p || end - p >= NAMELEN)
                break;
            memcpy(component, p, end - p);
            component[end - p] = 0;
            parent = dir(parent, component);
            p = end + 1;
        }
    }
    int var = folder(ROOT, "var");
    folder(var, "log");
    folder(var, "run");
    folder(folder(var, "lib"), "misc");
    system_child(etc, "ntp.conf", TEXT, "", 0100644);
    folder(folder(folder(var, "spool"), "cron"), "crontabs");
    new_ram(ROOT, "tmp", 0041777, 0);
    dir(ROOT, "run");
    proc = dir(ROOT, "proc");
    dev = dir(ROOT, "dev");
    usb_nodes(dir(dir(dir(dir(ROOT, "sys"), "bus"), "usb"), "devices"));
    int net = dir(proc, "net");
    readonly(net, "arp");
    readonly(net, "dev");
    sys_kernel = dir(dir(proc, "sys"), "kernel");
    new_ram(sys_kernel, "hostname", 0100644, 0);
    readonly(sys_kernel, "ostype");
    readonly(sys_kernel, "osrelease");
    const char *names[] = {"mounts", "modules",    "uptime",      "meminfo", "cpuinfo", "stat",
                           "swaps",  "partitions", "filesystems", "version", "loadavg"};
    for (int i = 0; i < LEN(names); i++)
        readonly(proc, names[i]);
    new_ram(dev, "null", 0020666, 0x103);
    new_ram(dev, "zero", 0020666, 0x105);
    new_ram(dev, "tty", 0020666, 0x500);
    new_ram(dev, "console", 0020666, 0x501);
    new_ram(dev, "random", 0020666, 0x108);
    new_ram(dev, "urandom", 0020666, 0x109);
    new_ram(dev, "rtc", 0020644, 0xfe00);
    if (audio_ready())
        new_ram(dev, "dsp", 0020222, 0xfe02);
    new_ram(dev, "rfkill", 0020644, 0xfe01);
    new_ram(dev, "ram0", 0060644, 0x100);
    if (usb_sectors()) {
        new_ram(dev, "sda", 0060600, 0x800);
        usb_scan();
    }
    new_ram(dev, "loop0", 0060644, 0x700);
}
void update_proc(void) {
    if (proc < 0)
        return;
    for (int i = 0; i < PROCESSES; i++) {
        Task *t = processes + i;
        int n = pid_dirs[i];
        if (n && pid_cache[i] != t->pid) {
            for (int j = FIRST; j < SLOTS; j++)
                if (ramfile[j] && (nodes[j].parent == n || nodes[nodes[j].parent].parent == n))
                    nodes[j].kind = 0;
            nodes[n].kind = 0;
            n = pid_dirs[i] = 0;
        }
        if (!t->pid)
            continue;
        if (!n) {
            n = dir(proc, fmt("%d", t->pid));
            if (n < 0)
                continue;
            pid_dirs[i] = n;
            pid_cache[i] = t->pid;
            const char *names[] = {"stat", "status", "cmdline", "comm",
                                   "maps", "smaps",  "io",      "statm"};
            for (int j = 0; j < LEN(names); j++)
                readonly(n, names[j]);
            dir(n, "fd");
            int ns = dir(n, "ns");
            readonly(ns, "uts");
            readonly(ns, "mnt");
        }
        meta[n].uid = t->domain.uid;
        meta[n].gid = t->domain.gid;
    }
}
static const char *proc_stat(Task *t) {
    Domain *d = &t->domain;
    const char *state = t->state == TASK_RUN ? "R" : t->state == TASK_ZOMBIE ? "Z" : "S";
    return fmt("%d (%s) %s %d %d %d 1280 %d 0 0 0 0 0 %d 0 0 0 %d %d 1 0 %d %d %d 0 0 0 0 0 0 0 0 "
               "0 0 0 0 0 0 0 0 0 0 0\n",
               t->pid, d->name, state, t->ppid, d->pgid, d->sid, d->pgid,
               (int)centiseconds(d->user_cycles), 20 + d->nice, d->nice, (int)(d->started / 10),
               t->pages * 4096, t->pages);
}
extern void mount_list(char *, int);
extern void arp_list(char *, int);
extern void block_report(char *, int, bool);
void refresh_node(int n) {
    if (n < FIRST || !ramfile[n] || nodes[n].kind != TEXT)
        return;
    int parent = nodes[n].parent;
    const char *s = nodes[n].name, *v = NULL;
    char *buf = files[n];
    if (parent == sys_kernel)
        v = eq(s, "hostname") ? fmt("%s\n", hostnames[task->domain.uts])
            : eq(s, "ostype") ? "berlyx-utils\n"
                              : "5.15.0-ob\n";
    else if (parent == proc) {
        if (eq(s, "uptime"))
            v = fmt("%d.%02d %d.%02d\n", (int)(ticks / 1000), (int)(ticks / 10 % 100),
                    (int)(idle_time() / 100), (int)(idle_time() % 100));
        else if (eq(s, "meminfo"))
            v = fmt("MemTotal: %d kB\nMemFree: %d kB\nMemAvailable: %d kB\n", ram_mb * 1024,
                    user_free_kib(), user_free_kib());
        else if (eq(s, "cpuinfo"))
            v = "processor\t: 0\nmodel name\t: OpenBerlyx x86_64\n";
        else if (eq(s, "filesystems"))
            v = "berlyxfs\nnodev\ttmpfs\nnodev\tproc\n";
        else if (eq(s, "version"))
            v = "OpenBerlyx x86_64 berlyx-utils ABI\n";
        else if (eq(s, "mounts")) {
            mount_list(buf, SIZE);
            v = buf;
        } else if (eq(s, "partitions") || eq(s, "swaps")) {
            block_report(buf, SIZE, eq(s, "swaps"));
            v = buf;
        } else if (eq(s, "stat")) {
            int user = centiseconds(all_user_cycles), wait = idle_time(),
                kernel = MAX(0, (int)(ticks / 10) - wait - user);
            v = fmt("cpu  %d 0 %d %d 0 0 0 0 0 0\ncpu0 %d 0 %d %d 0 0 0 0 0 0\nbtime %d\n", user,
                    kernel, wait, user, kernel, wait, (int)(ob_time() - ticks / 1000));
        } else if (eq(s, "modules"))
            v = module_status();
        else if (eq(s, "loadavg"))
            v = fmt("%d.%02d 0.00 0.00 1/8 %d\n", load_samples[59] / 100, load_samples[59] % 100,
                    task->pid);
    } else if (parent >= FIRST && nodes[parent].parent == proc && eq(nodes[parent].name, "net")) {
        if (eq(s, "arp")) {
            arp_list(buf, SIZE);
            v = buf;
        }
        if (eq(s, "dev"))
            v = fmt("Inter-| Receive | Transmit\n face | packets | packets\n eth0: %d %d\n", rx,
                    tx);
    }
    for (int i = 0; i < PROCESSES; i++)
        if (parent == pid_dirs[i] && parent) {
            Task *t = processes + i;
            Domain *d = &t->domain;
            if (eq(s, "stat"))
                v = proc_stat(t);
            if (eq(s, "comm"))
                v = fmt("%s\n", d->name);
            if (eq(s, "status"))
                v = fmt("Name:\t%s\nPid:\t%d\nPPid:\t%d\nUid:\t%d\t%d\t%d\t%d\nGid:\t%d\t%d\t%d\t%"
                        "d\nVmRSS:\t%d kB\n",
                        d->name, t->pid, t->ppid, d->uid, d->uid, d->uid, d->uid, d->gid, d->gid,
                        d->gid, d->gid, t->pages * 4);
            if (eq(s, "io"))
                v = fmt("read_bytes: %d\nwrite_bytes: %d\n", (int)t->bytes_in, (int)t->bytes_out);
            if (eq(s, "statm"))
                v = fmt("%d %d 0 0 0 0 0\n", t->pages, t->pages);
            if (eq(s, "cmdline")) {
                nodes[n].len = d->cmdlen;
                memcpy(buf, d->cmdline, d->cmdlen);
                return;
            }
            if (eq(s, "maps") || eq(s, "smaps")) {
                nodes[n].len = describe_maps(t, buf, SIZE);
                return;
            }
        }
    if (v) {
        if (v != buf)
            strcopy(buf, v, SIZE);
        nodes[n].len = strlen(buf);
    }
}
int dynamic_write(int n, U addr, U len) {
    if (nodes[n].parent != sys_kernel)
        return -38;
    if (task->domain.uid && !task->domain.uts)
        return -1;
    if (!eq(nodes[n].name, "hostname") || !len || len > 65)
        return -22;
    char s[66] = {0};
    if (from_user(s, addr, len))
        return -14;
    if (s[len - 1] == '\n')
        s[len - 1] = 0;
    if (!*s || strlen(s) > 64)
        return -22;
    copy(hostnames[task->domain.uts], s);
    return len;
}
int virtual_link(const char *s, char *dst, int cap) {
    if (strncmp(s, "/proc/", 6))
        return -2;
    const char *q = s + 6;
    Task *p = !strncmp(q, "self/", 5) ? task : find_pid(number(q));
    if (!p || !(q = strchr(q, '/')))
        return -2;
    if (eq(q, "/exe"))
        strcopy(dst, p->executable, cap);
    else if (eq(q, "/cwd"))
        strcopy(dst, path(p->dir), cap);
    else if (!strncmp(q, "/fd/", 4)) {
        int k = number(q + 4);
        File *f = k < FD_COUNT ? p->fd[k] : NULL;
        if (!f)
            return -2;
        strcopy(dst,
                f->image        ? f->image->path
                : f->node >= 0  ? path(f->node)
                : f->node == -1 ? "/dev/tty"
                : f->node == -2 ? "/dev/null"
                                : "pipe",
                cap);
    } else
        return -2;
    return 0;
}
