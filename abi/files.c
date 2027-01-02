#include "internal.h"
#include "web.h"
extern bool write_bytes(int, const char *, size_t);
enum {
    CONSOLE = -1,
    VOID_DEV = -2,
    ZERO_DEV = -3,
    RANDOM_DEV = -4,
    IMAGE = -5,
    PIPE = -6,
    SOCKET = -7, EVENT_COUNTER = -8
};
int bin_dir = -1, usr_bin_dir = -1;
bool binary_dir(int id) {
    return id > 0 && (id == bin_dir || id == usr_bin_dir);
}
enum { CREATE = 64, EXCL = 128, TRUNC = 512, APPEND = 1024, DIRONLY = 65536 };
const char *descriptor_name(File *f) {
    switch (f->node) {
    case EVENT_COUNTER:
        return "anon_inode:[eventfd]";
    case CONSOLE:
        return "/dev/tty";
    case VOID_DEV:
        return "/dev/null";
    case ZERO_DEV:
        return "/dev/zero";
    case RANDOM_DEV:
        return "/dev/urandom";
    case IMAGE:
        return f->image ? f->image->path : "[image]";
    case PIPE:
        return fmt("pipe:[%d]", f->channel);
    case SOCKET:
        return fmt("socket:[%d]", f->channel);
    default:
        return f->node >= 0 && f->node < SLOTS ? path(f->node) : "[unknown]";
    }
}
static File *descriptions;
#define DESCRIPTION_COUNT (FD_COUNT * (PROCESSES + 3))
void allocate_files(void) {
    descriptions = boot_array(DESCRIPTION_COUNT, sizeof *descriptions);
}
typedef struct {
    File *reader, *writer;
    int head, size, fifo;
    byte buf[8192];
} Pipe;
static Pipe pipes[16];
static File *new_file(void) {
    for (int i = 0; i < DESCRIPTION_COUNT; i++)
        if (!descriptions[i].refs)
            return &descriptions[i];
    return NULL;
}
// POSIX record locks are process-owned. SQLite uses several distinct
// single-byte locks above 1 GiB, independent of the current file length.
typedef struct {
    int node, pid, type;
    U lo, hi;
} Record;
static Record records[128], revised[128];
static int record_count;
static void unlock_file(Task *t, File *f) {
    if (f->node < FIRST)
        return;
    for (int i = record_count - 1; i >= 0; i--)
        if (records[i].pid == t->pid && records[i].node == f->node)
            records[i] = records[--record_count];
}
static long record_lock(File *f, U op, U ptr) {
    struct {
        short type, whence;
        int pad;
        U start, len;
        int pid, tail;
    } req;
    if (from_user(&req, ptr, sizeof req))
        return -14;
    if (f->node < FIRST || req.type < 0 || req.type > 2 || req.whence ||
        (long)req.start < 0 || (long)req.len < 0)
        return -22;
    if (op != 5 && ((req.type == 1 && !(f->flags & 3)) ||
                    (req.type == 0 && (f->flags & 3) == 1)))
        return -9;
    U end = req.len ? req.start + req.len : ~0ULL;
    int n = 0;
    for (int i = 0; i < record_count; i++) {
        Record r = records[i];
        bool overlap = r.node == f->node && r.lo < end && req.start < r.hi;
        if (overlap && r.pid != task->pid && req.type != 2 && (r.type || req.type)) {
            if (op == 5) {
                req.type = r.type;
                req.pid = r.pid;
                req.start = r.lo;
                req.len = r.hi == ~0ULL ? 0 : r.hi - r.lo;
                return to_user(ptr, &req, sizeof req);
            }
            if (op == 7)
                task->state = TASK_RETRY;
            return -11;
        }
        if (op == 5)
            continue;
        if (!overlap || r.pid != task->pid) {
            if (n == LEN(records))
                return -37;
            revised[n++] = r;
        } else {
            if (r.lo < req.start) {
                if (n == LEN(records))
                    return -37;
                revised[n++] = (Record){r.node, r.pid, r.type, r.lo, req.start};
            }
            if (end < r.hi) {
                if (n == LEN(records))
                    return -37;
                revised[n++] = (Record){r.node, r.pid, r.type, end, r.hi};
            }
        }
    }
    if (op == 5) {
        req.type = 2;
        return to_user(ptr, &req, sizeof req);
    }
    if (req.type != 2) {
        if (n == LEN(records))
            return -37;
        revised[n++] = (Record){f->node, task->pid, req.type, req.start, end};
    }
    memcpy(records, revised, n * sizeof(Record));
    record_count = n;
    return 0;
}
static void drop(File *f) {
    if (--f->refs)
        return;
    if (f->node == SOCKET)
        socket_drop(f);
    if (f->node == PIPE || f->fifo) {
        Pipe *q = pipes + f->channel;
        if (f == q->reader)
            q->reader = NULL;
        else
            q->writer = NULL;
    }
}
void close_all(Task *t) {
    for (int i = 0; i < FD_COUNT; i++)
        if (t->fd[i]) {
            unlock_file(t, t->fd[i]);
            drop(t->fd[i]);
            t->fd[i] = NULL;
        }
    t->cloexec = 0;
}
void abi_files(void) {
    for (int i = 0; i < 3; i++) {
        task->fd[i] = new_file();
        *task->fd[i] = (File){.node = CONSOLE, .refs = 1, .flags = 2};
    }
}
static File *file(U fd) {
    return fd < FD_COUNT ? task->fd[fd] : NULL;
}
bool console_input(const Task *t) {
    return t->fd[0] && t->fd[0]->node == CONSOLE;
}
static int close_fd(U fd) {
    File *f = file(fd);
    if (!f)
        return -9;
    unlock_file(task, f);
    drop(f);
    task->fd[fd] = NULL;
    task->cloexec &= ~(1ULL << fd);
    return 0;
}
static int next_fd(U start) {
    for (U i = start; i < MIN(FD_COUNT, task->domain.limit[7][0]); i++)
        if (!task->fd[i])
            return i;
    return -24;
}
static int duplicate(U old, U new, bool exact) {
    if (!file(old))
        return -9;
    if (!exact) {
        int k = next_fd(new);
        if (k < 0)
            return k;
        new = k;
    }
    if (new >= FD_COUNT)
        return -9;
    if (old == new)
        return old;
    close_fd(new);
    task->fd[new] = file(old);
    task->fd[new]->refs++;
    return new;
}
static int pipe_create(U dst, U flags) {
    if (flags & ~0x80800ULL)
        return -22;
    int index = 0;
    while (index < LEN(pipes) && (pipes[index].reader || pipes[index].writer))
        index++;
    if (index == LEN(pipes))
        return -23;
    int readfd = next_fd(0);
    if (readfd < 0)
        return readfd;
    int writefd = next_fd(readfd + 1);
    if (writefd < 0)
        return writefd;
    int pair[] = {readfd, writefd};
    if (to_user(dst, pair, sizeof pair))
        return -14;
    Pipe *q = pipes + index;
    q->head = q->size = q->fifo = 0;
    q->reader = task->fd[readfd] = new_file();
    *q->reader = (File){.refs = 1, .node = PIPE, .flags = flags & 2048, .channel = index};
    q->writer = task->fd[writefd] = new_file();
    *q->writer = (File){.refs = 1, .node = PIPE, .flags = (flags & 2048) | 1, .channel = index};
    if (flags & 0x80000)
        task->cloexec |= (1ULL << readfd) | (1ULL << writefd);
    return 0;
}
static long pipe_io(File *f, U addr, U n, bool write) {
    Pipe *q = pipes + f->channel;
    if (q->fifo && (write ? !q->reader : !q->writer)) {
        for (int i = 0; i < PROCESSES; i++)
            if (processes[i].state == TASK_RETRY &&
                processes[i].rendezvous == (write ? -q->fifo : q->fifo)) {
                task->state = TASK_RETRY;
                return -11;
            }
    }
    if (write && !q->reader) {
        notify_task(task, 13);
        return -32;
    }
    if (!write && !q->size && !q->writer)
        return 0;
    U room = write ? sizeof q->buf - q->size : (U)q->size;
    if (!room || (write && n <= 4096 && room < n)) {
        if (!(f->flags & 2048))
            task->state = TASK_RETRY;
        return -11;
    }
    n = MIN(n, room);
    U at = (q->head + (write ? q->size : 0)) % sizeof q->buf;
    U first = MIN(n, sizeof q->buf - at);
    if (write) {
        if (from_user(q->buf + at, addr, first) || from_user(q->buf, addr + first, n - first))
            return -14;
        q->size += n;
    } else {
        if (to_user(addr, q->buf + at, first) || to_user(addr + first, q->buf, n - first))
            return -14;
        q->head = (at + n) % sizeof q->buf;
        q->size -= n;
    }
    return n;
}
static int walk(int dir, const char *s, int *parent, char *last, bool follow, int depth,
                int relative) {
    if (depth > 12)
        return -40;
    int p;
    if (*s == '/')
        p = task->domain.root;
    else if (relative >= 0)
        p = relative;
    else if (dir == -100)
        p = task->dir;
    else if (file(dir) && file(dir)->node >= 0)
        p = file(dir)->node;
    else
        return -9;
    if (!strncmp(s, "/proc", 5) || p >= FIRST)
        update_proc();
    while (*s) {
        while (*s == '/')
            s++;
        if (!*s)
            break;
        int i = 0;
        while (*s && *s != '/') {
            if (i == NAMELEN - 1)
                return -36;
            last[i++] = *s++;
        }
        last[i] = 0;
        if (nodes[p].kind != DIR)
            return -20;
        *parent = p;
        if (permitted(p, 1))
            return -13;
        if (eq(last, "..")) {
            if (p != task->domain.root)
                p = namespace_parent(p);
            continue;
        }
        if (p == lookup(ROOT, "proc") && eq(last, "self"))
            strcopy(last, fmt("%d", task->pid), NAMELEN);
        p = lookup(p, last);
        if (p >= 0) {
            p = namespace_root(p);
            if (follow || *s) {
                if (meta[p].link)
                    p = meta[p].link;
                if ((meta[p].mode & 0170000) == 0120000) {
                    char expanded[PATH_MAX_OB];
                    if (strlen(files[p]) + strlen(s) >= sizeof expanded)
                        return -36;
                    copy(expanded, files[p]);
                    add(expanded, s);
                    int rel = *parent;
                    *parent = -1;
                    return walk(dir, expanded, parent, last, follow, depth + 1, rel);
                }
            }
        }
        if (p < 0) {
            if (*s)
                *parent = -1;
            return -2;
        }
    }
    return p;
}
int resolve_name(int dir, const char *s, int *parent, char *last, bool follow) {
    if (!s || !*s)
        return -2;
    return walk(dir, s, parent, last, follow, 0, -1);
}
static int resolve(int dir, const char *s, int *parent, char *last) {
    return resolve_name(dir, s, parent, last, false);
}
static int find_mode(int dir, U pathptr, int flags, File *f, unsigned mode, bool stat_only) {
    char name[PATH_MAX_OB], leaf[NAMELEN];
    int parent = -1;
    int rc = user_string(name, pathptr, sizeof name);
    if (rc)
        return rc;
    if (!*name)
        return -2;
    f->flags = flags;
    f->refs = 1;
    if (eq(name, "/proc/self/exe"))
        copy(name, task->executable);
    int base = dir == -100 ? task->dir : file(dir) ? file(dir)->node : -1;
    if (*name != '/' && base > 0 && !task->domain.root && !binary_dir(base) && !strchr(name, '/') &&
        !eq(name, ".") && !eq(name, "..")) {
        const char *folder = path(base);
        if (strlen(folder) + strlen(name) + 2 <= sizeof name) {
            const char *candidate = fmt("%s/%s", folder, name);
            if (image_get(candidate))
                copy(name, candidate);
        }
    }
    if (binary_dir(base) && *name != '/' && !eq(name, ".") && !eq(name, "..")) {
        const char *leafname = name;
        while (!strncmp(leafname, "./", 2))
            leafname += 2;
        if (!strchr(leafname, '/') && *leafname) {
            if (strlen(name) + 6 > sizeof name)
                return -36;
            copy(name, fmt("/bin/%s", leafname));
        }
    }
    if (!task->domain.root && eq(name, "/dev/null"))
        f->node = VOID_DEV;
    else if (!task->domain.root && eq(name, "/dev/zero"))
        f->node = ZERO_DEV;
    else if (!task->domain.root && (eq(name, "/dev/urandom") || eq(name, "/dev/random")))
        f->node = RANDOM_DEV;
    else if (!task->domain.root && (eq(name, "/dev/tty") || eq(name, "/dev/console")))
        f->node = CONSOLE;
    else if ((f->image = image_get(name))) {
        if ((flags & 3) || (flags & TRUNC))
            return -30;
        f->node = IMAGE;
    } else {
        bool follow = !(flags & 0x20000) && !((flags & CREATE) && (flags & EXCL));
        int id = resolve_name(dir, name, &parent, leaf, follow);
        bool born = false;
        if (id == -2 && (flags & CREATE) && parent >= 0) {
            if (permitted(parent, 3))
                return -13;
            id = create(parent, leaf, TEXT, "");
            if (id >= 0) {
                born = true;
                meta[id].mode = 0100000 | (mode & 0777 & ~task->umask);
                meta[id].uid = task->domain.uid;
                meta[id].gid = task->domain.gid;
                if (!ramfile[id] && !save_settings())
                    return -5;
            }
            if (id < 0)
                return -13;
        } else if (id >= 0 && (flags & CREATE) && (flags & EXCL))
            return -17;
        if (id < 0)
            return id;
        if (meta[id].link)
            id = meta[id].link;
        f->node = id;
        refresh_node(id);
        if (!stat_only && !born) {
            if ((meta[id].mode & 0170000) == 0120000)
                return -40;
            int bits = (flags & 3) == 2 ? 6 : (flags & 3) == 1 ? 2 : 4;
            if (flags & TRUNC)
                bits |= 2;
            if (permitted(id, bits))
                return -13;
            if ((bits & 2) && ((meta[id].flags & 16) ||
                               ((meta[id].flags & 32) && (!(flags & APPEND) || (flags & TRUNC)))))
                return -1;
        }
        if ((meta[id].mode & 0170000) == 0020000 && !stat_only) {
            unsigned device = meta[id].rdev;
            if (device == 0x103)
                f->node = VOID_DEV;
            else if (device == 0x105)
                f->node = ZERO_DEV;
            else if (device == 0x108 || device == 0x109)
                f->node = RANDOM_DEV;
            else if (device == 0x500 || device == 0x501)
                f->node = CONSOLE;
            else if (device != 0xfe00 && device != 0xfe01 && device != 0xfe02 && device != 0x107)
                return -19;
        }
        if (nodes[id].kind == DIR && ((flags & 3) || (flags & TRUNC)))
            return -21;
        if ((flags & TRUNC) && (meta[id].mode & 0170000) == 0100000 && !write_file(id, ""))
            return -13;
    }
    if ((flags & DIRONLY) && (f->node < 0 || nodes[f->node].kind != DIR))
        return -20;
    return 0;
}
static int find(int dir, U pathptr, int flags, File *f) {
    return find_mode(dir, pathptr, flags, f, 0, true);
}
static int fifo_open(File *f) {
    int n = f->node, writer = f->flags & 1;
    if ((f->flags & 3) == 2)
        return -95;
    int slot = -1;
    for (int i = 0; i < LEN(pipes); i++) {
        if (pipes[i].reader || pipes[i].writer) {
            if (pipes[i].fifo == n) {
                slot = i;
                break;
            }
        } else if (slot < 0)
            slot = i;
    }
    if (slot < 0)
        return -23;
    Pipe *q = pipes + slot;
    if (!q->reader && !q->writer) {
        q->size = q->head = 0;
        q->fifo = n;
    }
    if (writer ? q->writer : q->reader)
        return -16;
    bool match = writer ? q->reader != NULL : q->writer != NULL;
    for (int i = 0; i < PROCESSES; i++)
        if (processes[i].state == TASK_RETRY && processes[i].rendezvous == (writer ? -n : n))
            match = true;
    if (!match && !(f->flags & 2048)) {
        task->rendezvous = writer ? n : -n;
        task->state = TASK_RETRY;
        return -11;
    }
    if (!match && writer)
        return -6;
    task->rendezvous = 0;
    f->fifo = n;
    f->channel = slot;
    return 0;
}
static int open_at(int dir, U addr, int flags, unsigned mode) {
    int fd = next_fd(0);
    if (fd < 0)
        return fd;
    File f = {0};
    int rc = find_mode(dir, addr, flags, &f, mode, false);
    if (rc)
        return rc;
    if (f.node >= 0 && (meta[f.node].mode & 0170000) == 0010000) {
        rc = fifo_open(&f);
        if (rc)
            return rc;
    }
    task->fd[fd] = new_file();
    if (f.fifo) {
        Pipe *q = pipes + f.channel;
        if (f.flags & 1)
            q->writer = task->fd[fd];
        else
            q->reader = task->fd[fd];
    }
    *task->fd[fd] = f;
    if (flags & 0x80000)
        task->cloexec |= 1ULL << fd;
    return fd;
}
static U length(File *f) {
    if (f->node >= 0 && (meta[f->node].mode & 0170000) == 0060000)
        return device_size(f->node);
    return f->image ? f->image->size : f->node < 0 ? 0 : nodes[f->node].len;
}
void out_text(Task *t) {
    t->line[t->nline] = 0;
    if (t->print)
        t->print(t->line);
    else
        logline(t->line);
    dirty = true;
    t->nline = 0;
}
long random_bytes(U addr, U n) {
    if (n > 0x100000)
        return -22;
    for (U i = 0; i < n; i += 4) {
        uint32_t x;
        if (!hardware_random(&x))
            return -5;
        if (to_user(addr + i, &x, MIN(4, n - i)))
            return -14;
    }
    return n;
}
static long io(File *f, U address, U n, bool write, U *pos) {
    if (!f || (write ? (f->flags & 3) == 0 : (f->flags & 3) == 1))
        return -9;
    if (f->node == EVENT_COUNTER) {
        if (pos != &f->pos)
            return -29;
        if (n < 8)
            return -22;
        U value;
        if (write) {
            if (from_user(&value, address, 8))
                return -14;
            if (value == ~0ULL)
                return -22;
            if (value < ~0ULL - f->pos) {
                f->pos += value;
                return 8;
            }
        } else if (f->pos) {
            value = f->channel ? 1 : f->pos;
            if (to_user(address, &value, 8))
                return -14;
            f->pos -= value;
            return 8;
        }
        if (!(f->flags & 2048))
            task->state = TASK_RETRY;
        return -11;
    }
    if (!n)
        return 0;
    int id = f->node;
    if (id >= 0) {
        if (!nodes[id].kind)
            return -9;
        unsigned type = meta[id].mode & 0170000;
        if (type == 0060000 || type == 0020000)
            return device_io(f, address, n, write, pos);
        if (write) {
            if ((meta[id].flags & 16) || ((meta[id].flags & 32) && !(f->flags & APPEND)))
                return -1;
            if (ramfile[id]) {
                int rc = dynamic_write(id, address, n);
                if (rc != -38)
                    return rc;
            }
            if (*pos >= task->domain.limit[1][0])
                return -27;
            n = MIN(n, task->domain.limit[1][0] - *pos);
        }
    }
    if (id == SOCKET)
        return socket_io(f, address, n, write, 0, 0, 0);
    if (id == PIPE || f->fifo)
        return pipe_io(f, address, n, write);
    if (write) {
        if (id == VOID_DEV || id == ZERO_DEV)
            return n;
        if (id == CONSOLE) {
            n = MIN(n, 8192);
            for (U i = 0; i < n; i++) {
                char c;
                if (from_user(&c, address + i, 1))
                    return -14;
                if (tty_write((byte)c))
                    continue;
                if (c == '\n')
                    out_text(task);
                else if (c != '\r' && c) {
                    if (task->nline == 255)
                        out_text(task);
                    task->line[task->nline++] = c;
                }
            }
            return n;
        }
        if (id < FIRST || nodes[id].kind != TEXT)
            return -13;
        if (f->flags & APPEND)
            *pos = length(f);
        if (*pos >= file_capacity(id) - 1)
            return -27;
        // Complete the copy from user memory before changing any file data.
        static char tmp[256 * 1024];
        n = MIN(n, MIN(sizeof tmp, file_capacity(id) - 1 - *pos));
        if (from_user(tmp, address, n))
            return -14;
        if (!change_bytes(id, *pos, tmp, n, MAX(*pos + n, length(f))))
            return -28;
        task->bytes_out += n;
        *pos += n;
        return n;
    }
    if (id == CONSOLE) {
        if (!task->ninput) {
            if (!task->print)
                return 0;
            if (task->nline)
                out_text(task);
            task->state = TASK_INPUT;
            return -11;
        }
        n = MIN(n, (U)task->ninput);
        if (to_user(address, task->input, n))
            return -14;
        task->ninput -= n;
        memmove(task->input, task->input + n, task->ninput);
        return n;
    }
    if (id == RANDOM_DEV)
        return random_bytes(address, n);
    if (id == ZERO_DEV) {
        static byte zeros[4096];
        U done = 0;
        while (done < n) {
            U step = MIN(n - done, sizeof zeros);
            if (to_user(address + done, zeros, step))
                return done ? (long)done : -14;
            done += step;
        }
        return done;
    }
    if (id == VOID_DEV)
        return 0;
    if (id >= 0 && nodes[id].kind == DIR)
        return -21;
    if (*pos >= length(f))
        return 0;
    n = MIN(n, length(f) - *pos);
    const byte *p = f->image ? f->image->data : (const byte *)files[id];
    if (to_user(address, p + *pos, n))
        return -14;
    task->bytes_in += n;
    *pos += n;
    return n;
}
static long vectored(File *f, U address, U count, bool write) {
    if (count > 1024 || !f)
        return -22;
    U total = 0;
    for (unsigned i = 0; i < count; i++) {
        U v[2];
        if (from_user(v, address + i * 16, 16))
            return -14;
        if (total && ((!write && f->node == CONSOLE && !task->ninput) || f->node == PIPE ||
                      f->node == SOCKET))
            break;
        long n = io(f, v[0], v[1], write, &f->pos);
        if (n < 0)
            return total ? (long)total : n;
        total += n;
        if ((U)n < v[1])
            break;
    }
    return total;
}
typedef struct {
    U dev, ino, nlink;
    uint32_t mode, uid, gid, pad;
    U rdev, size, block, blocks, stamp[6], unused[3];
} Stat;
static int statfile(File *f, U dest) {
    if (!f)
        return -9;
    int n = f->node;
    bool dir = n >= 0 && nodes[n].kind == DIR;
    Stat st = {.dev = 1,
               .ino = n == IMAGE ? 4096 + (f->image - images)
                      : n >= 0   ? n + 1
                                 : 2048 - n,
               .nlink = 1,
               .uid = n == IMAGE ? 0 : 1000,
               .gid = n == IMAGE ? 0 : 1000,
               .block = 4096,
               .size = length(f)};
    st.mode = n == SOCKET  ? 0140600
              : n == PIPE  ? 0010600
              : dir        ? 0040755
              : n == IMAGE ? 0100555
              : n < 0      ? 0020666
                           : 0100644;
    if (n >= 0) {
        struct metadata *m = meta + n;
        st.mode = m->mode;
        st.uid = m->uid;
        st.gid = m->gid;
        st.rdev = m->rdev;
        st.stamp[0] = m->atime;
        st.stamp[2] = m->mtime;
        st.stamp[4] = m->ctime;
        if (ramfile[n])
            st.dev = 2;
        if (n >= FIRST)
            for (int j = FIRST; j < SLOTS; j++)
                if (nodes[j].kind && meta[j].link == n)
                    st.nlink++;
    } else if (n == CONSOLE) {
        st.rdev = 0x500;
        st.uid = tty_uid[task->console];
        st.gid = tty_gid[task->console];
    }
    st.blocks = (st.size + 511) / 512;
    return to_user(dest, &st, sizeof st);
}
static const char *const names[] = {
#include "bin.inc"
};
static const char *binaries[LEN(names) + MAX_IMAGES];
static int entries;
int binary_count(void) {
    if (!entries) {
        for (int i = 2; i < LEN(names); i++)
            binaries[entries++] = names[i];
        for (int i = 0; i < nimages; i++) {
            const char *path = images[i].path;
            if (strncmp(path, "/bin/", 5) || !path[5] || strchr(path + 5, '/') ||
                strlen(path + 5) >= NAMELEN)
                continue;
            int j = 0;
            while (j < entries && !eq(binaries[j], path + 5))
                j++;
            if (j == entries)
                binaries[entries++] = path + 5;
        }
    }
    return entries;
}
const char *binary_name(int i) {
    return i >= 0 && i < binary_count() ? binaries[i] : NULL;
}
int binary_size(int i) {
    const Image *img = image_get(fmt("/bin/%s", binary_name(i)));
    return img ? img->size : 0;
}
static long list_bin(File *f, U dest, U size) {
    U used = 0;
    while (f->pos < (U)binary_count() + 2) {
        U index = f->pos;
        const char *name = index < 2 ? names[index] : binaries[index - 2];
        struct {
            U ino, next;
            uint16_t size;
            byte type;
            char s[NAMELEN];
        } rec = {.ino = 4096 + index,
                 .next = index + 1,
                 .size = (20 + strlen(name) + 7) & ~7,
                 .type = index < 2 ? 4 : 8};
        if (rec.size > size - used)
            return used ? (long)used : -22;
        copy(rec.s, name);
        if (to_user(dest + used, &rec, rec.size))
            return -14;
        used += rec.size;
        f->pos++;
    }
    return used;
}
static long list(File *f, U dest, U size) {
    if (f && binary_dir(f->node))
        return list_bin(f, dest, size);
    if (!f || f->node < 0 || nodes[f->node].kind != DIR)
        return -20;
    update_proc();
    U used = 0;
    while (f->pos < SLOTS + 2) {
        int i = (int)f->pos - 2;
        if (i >= 0 && (!i || !nodes[i].kind || nodes[i].parent != f->node)) {
            f->pos++;
            continue;
        }
        const char *name = i == -2 ? "." : i == -1 ? ".." : nodes[i].name;
        if (i < 0)
            i = i == -2 ? f->node : nodes[f->node].parent;
        struct {
            U ino, next;
            uint16_t size;
            byte type;
            char s[NAMELEN];
        } rec = {.ino = i + 1,
                 .next = f->pos + 1,
                 .size = (20 + strlen(name) + 7) & ~7,
                 .type = meta[i].mode >> 12};
        if (rec.size > size - used)
            return used ? (long)used : -22;
        copy(rec.s, name);
        if (to_user(dest + used, &rec, rec.size))
            return -14;
        used += rec.size;
        f->pos++;
    }
    if (!task->domain.root && f->node > 0) {
        const char *dir = path(f->node);
        size_t n = strlen(dir);
        while (f->pos < (U)(SLOTS + 2 + nimages)) {
            int k = f->pos - (SLOTS + 2);
            const char *src = images[k].path;
            if (strncmp(src, dir, n) || src[n] != '/' || !src[n + 1] || strchr(src + n + 1, '/') ||
                strlen(src + n + 1) >= NAMELEN || lookup(f->node, src + n + 1) >= 0) {
                f->pos++;
                continue;
            }
            struct {
                U ino, next;
                uint16_t size;
                byte type;
                char name[NAMELEN];
            } rec = {.ino = 4096 + k,
                     .next = f->pos + 1,
                     .size = (20 + strlen(src + n + 1) + 7) & ~7,
                     .type = 8};
            copy(rec.name, src + n + 1);
            if (rec.size > size - used)
                return used ? (long)used : -22;
            if (to_user(dest + used, &rec, rec.size))
                return -14;
            used += rec.size;
            f->pos++;
        }
    }
    return used;
}
static int ready(File *f) {
    if (!f)
        return 32;
    if (f->node == EVENT_COUNTER)
        return (f->pos ? 1 : 0) | (f->pos < ~0ULL - 1 ? 4 : 0);
    if (f->node == SOCKET)
        return socket_ready(f);
    if (f->node == PIPE || f->fifo) {
        Pipe *q = pipes + f->channel;
        if (f == q->reader)
            return (!!q->size) | (q->writer ? 0 : 16);
        return (!q->reader ? 8 : 0) | (q->size < (int)sizeof q->buf ? 4 : 0);
    }
    if (f->node == CONSOLE)
        return (task->ninput ? 1 : 0) | 4;
    return 5;
}
// fd_set is a single machine word for the 64 descriptors supported by OB.
static long select_fds(Frame *r) {
    U n = r->di, ptr[] = {r->si, r->dx, r->r10}, wanted[3] = {0}, result[3] = {0};
    U tv[2], timeout = ~0ULL;
    if (n > FD_COUNT)
        return -22;
    if (r->r8) {
        if (from_user(tv, r->r8, sizeof tv))
            return -14;
        if (tv[0] > 0xffffffff || tv[1] >= 1000000)
            return -22;
        timeout = tv[0] * 1000 + (tv[1] + 999) / 1000;
    }
    for (int j = 0; j < 3; j++)
        if (n && ptr[j] && from_user(wanted + j, ptr[j], 8))
            return -14;
    int count = 0, masks[] = {1 | 8 | 16, 4 | 8, 2};
    for (U i = 0; i < n; i++) {
        U bit = 1ULL << i;
        if (!((wanted[0] | wanted[1] | wanted[2]) & bit))
            continue;
        if (!file(i))
            return -9;
        int events = ready(file(i));
        for (int j = 0; j < 3; j++)
            if ((wanted[j] & bit) && (events & masks[j])) {
                result[j] |= bit;
                count++;
            }
    }
    if (!task->deadline)
        task->deadline = r->r8 ? ticks + timeout : ~0ULL;
    U remaining = task->deadline > ticks ? task->deadline - ticks : 0;
    if (!count && remaining) {
        task->state = TASK_RETRY;
        return -11;
    }
    task->deadline = 0;
    for (int j = 0; j < 3; j++)
        if (n && ptr[j] && to_user(ptr[j], result + j, 8))
            return -14;
    tv[0] = remaining / 1000;
    tv[1] = remaining % 1000 * 1000;
    return r->r8 && to_user(r->r8, tv, sizeof tv) ? -14 : count;
}
static long poll_fds(U dst, U count, long timeout) {
    if (count > FD_COUNT)
        return -22;
    int n = 0;
    for (unsigned i = 0; i < count; i++) {
        struct {
            int fd;
            short events, result;
        } item;
        if (from_user(&item, dst + i * 8, 8))
            return -14;
        item.result = item.fd < 0 ? 0 : ready(file(item.fd)) & (item.events | 56);
        if (to_user(dst + i * 8 + 6, &item.result, 2))
            return -14;
        n += !!item.result;
    }
    if (!n && timeout) {
        if (!task->deadline)
            task->deadline = timeout < 0 ? ~0ULL : ticks + timeout;
        if (ticks < task->deadline) {
            task->state = TASK_RETRY;
            return -11;
        }
    }
    task->deadline = 0;
    return n;
}
int new_socket(int i, int flags) {
    int fd = next_fd(0);
    if (fd < 0)
        return fd;
    task->fd[fd] = new_file();
    *task->fd[fd] = (File){.node = SOCKET, .channel = i, .refs = 1, .flags = 2 | (flags & 2048)};
    if (flags & 0x80000)
        task->cloexec |= 1ULL << fd;
    return fd;
}

static long extra_file_call(Frame *r);
long fs_call(Frame *r) {
    U a = r->di, b = r->si, c = r->dx, d = r->r10;
    File *f = file(a), temp = {0};
    char name[PATH_MAX_OB], leaf[NAMELEN];
    int rc, parent = -1;
    switch (r->ax) {
    case 23:
        return select_fds(r);
    case 7:
        return poll_fds(a, b, (int)c);
    case 271: {
        if (!c)
            return poll_fds(a, b, -1);
        U ts[2];
        if (from_user(ts, c, 16))
            return -14;
        if (ts[0] > 0xffffffff || ts[1] >= 1000000000)
            return -22;
        return poll_fds(a, b, ts[0] * 1000 + (ts[1] + 999999) / 1000000);
    }
    case 40: {
        File *in = file(b);
        if (!in || !f)
            return -9;
        if (f->node != CONSOLE || (in->node < 0 && !in->image))
            return -22;
        U off = in->pos;
        if (c && from_user(&off, c, 8))
            return -14;
        if (off >= length(in))
            return 0;
        U len = MIN(d, MIN(8192, length(in) - off));
        const byte *p = in->image ? in->image->data : (const byte *)files[in->node];
        for (U j = 0; j < len; j++) {
            byte ch = p[off + j];
            if (tty_write(ch))
                continue;
            if (ch == '\n')
                out_text(task);
            else if (ch && ch != '\r') {
                if (task->nline == 255)
                    out_text(task);
                task->line[task->nline++] = ch;
            }
        }
        off += len;
        if (c) {
            if (to_user(c, &off, 8))
                return -14;
        } else
            in->pos = off;
        task->bytes_in += len;
        return len;
    }
    case 53: {
        int pair[2], fd[2];
        int first = next_fd(0);
        if (first < 0 || next_fd(first+1) < 0)
            return -24;
        int result = socket_pair(a,b,c,pair);
        if (result)
            return result;
        fd[0] = new_socket(pair[0],b);
        fd[1] = new_socket(pair[1],b);
        if (to_user(d,fd,sizeof fd)) {
            close_fd(fd[0]);
            close_fd(fd[1]);
            return -14;
        }
        return 0;
    }
    case 41: {
        int fd = next_fd(0);
        if (fd < 0)
            return fd;
        int i = socket_create(a, b, c);
        if (i < 0)
            return i;
        return new_socket(i, b);
    }
    case 43:
    case 288:
        return !f ? -9 : f->node != SOCKET ? -88 : socket_accept(f, b, c, r->ax == 288 ? d : 0);
    case 46:
    case 47:
    case 50:
    case 42:
    case 44:
    case 45:
    case 48:
    case 49:
    case 51:
    case 52:
    case 54:
    case 55:
        return !f ? -9 : f->node != SOCKET ? -88 : socket_call(f, r);
    case 0:
    case 1:
    case 17:
    case 18:
        if (!f)
            return -9;
        return io(f, b, c, r->ax == 1 || r->ax == 18, r->ax >= 17 ? &d : &f->pos);
    case 19:
    case 20:
        return vectored(f, b, c, r->ax == 20);
    case 2:
        return open_at(-100, a, b, c);
    case 257:
        return open_at(a, b, c, d);
    case 85:
        return open_at(-100, a, CREATE | TRUNC | 1, b);
    case 284:
    case 290: {
        U flags = r->ax == 284 ? 0 : b;
        if (flags & ~(U)(1 | 2048 | 0x80000))
            return -22;
        int fd = next_fd(0);
        if (fd < 0)
            return fd;
        File *event = new_file();
        if (!event)
            return -23;
        *event = (File){.node = EVENT_COUNTER, .channel = flags & 1, .refs = 1,
                        .flags = 2 | (flags & 2048), .pos = (unsigned)a};
        task->fd[fd] = event;
        if (flags & 0x80000)
            task->cloexec |= 1ULL << fd;
        return fd;
    }
    case 436:
        // Descriptor tables are already private to each OB process.
        if ((unsigned)a > (unsigned)b || (c & ~6ULL))
            return -22;
        for (unsigned i = a; i < FD_COUNT && i <= (unsigned)b; i++)
            if (task->fd[i]) {
                if (c & 4)
                    task->cloexec |= 1ULL << i;
                else
                    close_fd(i);
            }
        return 0;
    case 191:
    case 192:
    case 194:
    case 195:
        rc = find(-100, a, r->ax == 192 || r->ax == 195 ? 0x20000 : 0, &temp);
        if (rc)
            return rc;
        return r->ax >= 194 ? 0 : -61;
    case 193:
    case 196:
        return !f ? -9 : r->ax == 196 ? 0 : -61;
    case 3:
        return close_fd(a);
    case 5:
        return statfile(f, b);
    case 4:
    case 6:
    case 21:
    case 262:
    case 269:
    case 439:
        if (r->ax == 262 && (d & 4096) && f) {
            char ch;
            if (!from_user(&ch, b, 1) && !ch)
                return statfile(f, c);
        }
        rc = find(r->ax >= 257 ? (int)a : -100, r->ax >= 257 ? b : a,
                  r->ax == 6 || (r->ax == 262 && (d & 256)) ? 0x20000 : 0, &temp);
        if (rc)
            return rc;
        if (r->ax == 21 || r->ax == 269 || r->ax == 439) {
            int mask = r->ax == 21 ? b : c;
            return temp.node >= 0 ? permitted(temp.node, mask) : temp.image && (mask & 2) ? -30 : 0;
        }
        return statfile(&temp, r->ax == 262 ? c : b);
    case 8:
        if (!f)
            return -9;
        if (f->node < 0 && !f->image)
            return -29;
        if (c > 2)
            return -22;
        b += c == 2 ? length(f) : c == 1 ? f->pos : 0;
        if ((long)b < 0)
            return -22;
        f->pos = b;
        return b;
    case 16:
        if (!f)
            return -9;
        if (b == 0x5421 && (f->node == SOCKET || f->node == PIPE || f->fifo)) {
            int on;
            if (from_user(&on, c, sizeof on))
                return -14;
            f->flags = (f->flags & ~2048) | (on ? 2048 : 0);
            return 0;
        }
        if (b == 0x541b && (f->node == PIPE || f->fifo))
            return to_user(c, &pipes[f->channel].size, sizeof(int));
        if (f->node == SOCKET) {
            extern int net_ioctl(U, U);
            return net_ioctl(b, c);
        }
        if (f->node >= 0)
            return device_control(f, b, c);
        if (f->node != CONSOLE)
            return -25;
        return tty_control(b, c);
    case 22:
    case 293:
        return pipe_create(a, r->ax == 293 ? b : 0);
    case 32:
        return duplicate(a, 0, false);
    case 33:
        return duplicate(a, b, true);
    case 292:
        if (a == b || (c & ~0x80000ULL))
            return -22;
        rc = duplicate(a, b, true);
        if (rc >= 0 && c)
            task->cloexec |= 1ULL << rc;
        return rc;
    case 72:
        if (!f)
            return -9;
        if (!b || b == 1030) {
            rc = duplicate(a, c, false);
            if (rc >= 0 && b)
                task->cloexec |= 1ULL << rc;
            return rc;
        }
        if (b == 1)
            return (task->cloexec >> a) & 1;
        if (b == 2) {
            task->cloexec = (task->cloexec & ~(1ULL << a)) | ((c & 1) << a);
            return 0;
        }
        if (b >= 5 && b <= 7)
            return record_lock(f, b, c);
        if (b == 3)
            return f->flags;
        if (b == 4) {
            f->flags = (f->flags & 3) | (c & ~3);
            return 0;
        }
        return -22;
    case 137:
    case 138: {
        if (r->ax == 137) {
            f = &temp;
            rc = find(-100, a, 0, &temp);
            if (rc)
                return rc;
        } else if (!f)
            return -9;
        U info[15] = {0x4f42,
                      SIZE,
                      file_capacity(f->node) / SIZE,
                      file_free_units(f->node),
                      file_free_units(f->node),
                      SLOTS,
                      available(),
                      1,
                      NAMELEN - 1,
                      SIZE,
                      0};
        return to_user(b, info, sizeof info);
    }
    case 285:
        if (!f || !(f->flags & 3) || f->node < FIRST)
            return -9;
        if (b & ~1ULL)
            return -95;
        if (!d || c >= file_capacity(f->node) || d >= file_capacity(f->node) - c)
            return -27;
        if (b == 1 || c + d <= length(f))
            return 0;
        b = c + d;
        /* fall through */
    case 76:
    case 77: {
        if (r->ax == 76) {
            rc = find(-100, a, 0, &temp);
            if (rc)
                return rc;
            f = &temp;
        } else if (!f || !(f->flags & 3))
            return -9;
        if (f->node < FIRST || nodes[f->node].kind != TEXT ||
            (meta[f->node].mode & 0170000) != 0100000)
            return -13;
        if (permitted(f->node, 2) || meta[f->node].flags & 48)
            return -13;
        if (b >= file_capacity(f->node))
            return -27;
        return change_bytes(f->node, 0, NULL, 0, b) ? 0 : -28;
    }
    case 82:
    case 264:
    case 316: {
        if (r->ax == 316 && r->r8 > 1)
            return -22;
        if (user_string(name, r->ax == 82 ? a : b, sizeof name))
            return -14;
        int src = resolve(r->ax == 82 ? -100 : (int)a, name, &parent, leaf);
        if (src < 0)
            return src;
        if (parent < 0 || eq(leaf, ".") || eq(leaf, "..") || lookup(parent, leaf) != src)
            return -16;
        if (src < FIRST || parent < 0 || permitted(parent, 3))
            return -13;
        if ((meta[parent].mode & 01000) && task->domain.uid && task->domain.uid != meta[src].uid)
            return -1;
        if (user_string(name, r->ax == 82 ? b : d, sizeof name))
            return -14;
        parent = -1;
        rc = resolve(r->ax == 82 ? -100 : (int)c, name, &parent, leaf);
        if (parent < 0 || eq(leaf, ".") || eq(leaf, "..") ||
            (rc >= 0 && lookup(parent, leaf) != rc))
            return -16;
        if (rc == src)
            return 0;
        if (rc >= 0 && r->ax == 316 && r->r8)
            return -17;
        if (rc < 0 && rc != -2)
            return rc;
        if (rc >= 0 && (meta[parent].mode & 01000) && task->domain.uid &&
            task->domain.uid != meta[rc].uid)
            return -1;
        if (parent < 0 || permitted(parent, 3))
            return -13;
        if (ramfile[src] != ramfile[parent])
            return -18;
        return move_node(src, parent, leaf, rc) ? 0 : -13;
    }
    case 74:
    case 75:
    case 306:
        if (f && f->node >= 0 && meta[f->node].rdev >= 0x800 && meta[f->node].rdev <= 0x804)
            return usb_sync() ? -5 : 0;
        return !f ? -9 : volume_sync() ? 0 : -5;
    case 79: {
        const char *s = path(task->dir);
        char full[32 * NAMELEN + 1];
        copy(full, s);
        if (task->domain.root) {
            const char *base = path(task->domain.root);
            int len = strlen(base);
            if (strncmp(full, base, len) || (full[len] && full[len] != '/'))
                return -2;
            s = full[len] ? full + len : "/";
        }
        U n = strlen(s) + 1;
        if (n > b)
            return -34;
        return to_user(a, s, n) ? -14 : (long)n;
    }
    case 80:
    case 81:
        if (r->ax == 80) {
            rc = find(-100, a, DIRONLY, &temp);
            if (rc)
                return rc;
            f = &temp;
        }
        if (!f || f->node < 0 || nodes[f->node].kind != DIR)
            return -20;
        if (permitted(f->node, 1))
            return -13;
        task->dir = f->node;
        return 0;
    case 83:
    case 84:
    case 87:
    case 258:
    case 263: {
        bool at = r->ax >= 258;
        if (user_string(name, at ? b : a, sizeof name))
            return -14;
        rc = resolve(at ? (int)a : -100, name, &parent, leaf);
        if (r->ax == 83 || r->ax == 258) {
            if (rc >= 0)
                return -17;
            if (rc != -2 || parent < 0)
                return rc;
            if (permitted(parent, 3))
                return -13;
            int k = create(parent, leaf, DIR, "");
            if (k < 0)
                return -13;
            meta[k].uid = task->domain.uid;
            meta[k].gid = task->domain.gid;
            meta[k].mode = 0040000 | ((at ? c : b) & 07777 & ~task->umask);
            return ramfile[k] || save_settings() ? 0 : -5;
        }
        if (rc < 0)
            return rc;
        if (parent < 0 || eq(leaf, ".") || eq(leaf, "..") ||
            namespace_root(lookup(parent, leaf)) != lookup(parent, leaf))
            return -16;
        if (rc < FIRST || parent < 0 || permitted(parent, 3) || nodes[rc].kind == PACKAGE ||
            (meta[rc].flags & 48))
            return -13;
        if ((nodes[rc].kind == DIR) != (r->ax == 84 || (r->ax == 263 && (c & 512))))
            return -21;
        if ((meta[parent].mode & 01000) && task->domain.uid && task->domain.uid != meta[rc].uid)
            return -1;
        extern bool loop_backing(int);
        if (loop_backing(rc))
            return -16;
        if (namespace_parent(rc) != nodes[rc].parent)
            return -16;
        return erase(rc) ? 0 : nodes[rc].kind == DIR ? -39 : -13;
    }
    case 89:
    case 267: {
        if (user_string(name, r->ax == 89 ? a : b, sizeof name))
            return -14;
        char target[PATH_MAX_OB];
        if (virtual_link(name, target, sizeof target)) {
            int id = resolve(r->ax == 89 ? -100 : (int)a, name, &parent, leaf);
            if (id < 0)
                return id;
            if ((meta[id].mode & 0170000) != 0120000)
                return -22;
            copy(target, files[id]);
        }
        U n = MIN(r->ax == 89 ? c : d, strlen(target));
        return to_user(r->ax == 89 ? b : c, target, n) ? -14 : (long)n;
    }
    case 217:
        return list(f, b, c);
    default:
        return extra_file_call(r);
    }
}
static long make_link(Frame *r) {
    U a = r->di, b = r->si, c = r->dx, d = r->r10;
    bool sym = r->ax == 88 || r->ax == 266, hard = r->ax == 86 || r->ax == 265;
    int at = r->ax >= 259, dir = -100, parent = -1, from = 0;
    char name[PATH_MAX_OB], leaf[NAMELEN], content[PATH_MAX_OB] = {0};
    unsigned mode = 0, device = 0;
    U target;
    if (sym || hard) {
        if (user_string(content, hard && at ? b : a, sizeof content))
            return -14;
        if (!*content)
            return -2;
        if (hard) {
            from = resolve_name(at ? (int)a : -100, content, &parent, leaf, true);
            if (from < 0)
                return from;
            if (from < FIRST || nodes[from].kind != TEXT)
                return -1;
            if (task->domain.uid && task->domain.uid != meta[from].uid)
                return -1;
            content[0] = 0;
        }
        if (at)
            dir = hard ? c : b;
        target = at ? (hard ? d : c) : b;
        mode = sym ? 0120777 : meta[from].mode;
    } else {
        if (at)
            dir = a;
        target = at ? b : a;
        mode = (at ? c : b) & ~task->umask;
        device = at ? d : c;
        unsigned type = mode & 0170000;
        if (type != 0010000 && type != 0020000 && type != 0060000)
            return -22;
        if (type != 0010000 && task->domain.uid)
            return -1;
    }
    if (user_string(name, target, sizeof name))
        return -14;
    parent = -1;
    int id = resolve(dir, name, &parent, leaf);
    if (id >= 0)
        return -17;
    if (id != -2 || parent < 0)
        return id;
    if (permitted(parent, 3))
        return -13;
    if (hard && ramfile[parent] != ramfile[from])
        return -18;
    id = create(parent, leaf, TEXT, content);
    if (id < 0)
        return -28;
    struct metadata *m = meta + id;
    m->mode = mode;
    m->rdev = device;
    m->link = from;
    m->uid = task->domain.uid;
    m->gid = task->domain.gid;
    return ramfile[id] || save_settings() ? 0 : -5;
}
static long extra_file_call(Frame *r) {
    U a = r->di, b = r->si, c = r->dx, d = r->r10;
    File temp = {0}, *f = file(a);
    int rc;
    switch (r->ax) {
    case 73: {
        if (!f)
            return -9;
        if (f->node < 0 && !f->image)
            return -22;
        if (b & 8) {
            f->lock = 0;
            return 0;
        }
        if ((b & 3) != 1 && (b & 3) != 2)
            return -22;
        for (int i = 0; i < DESCRIPTION_COUNT; i++) {
            File *g = descriptions + i;
            if (g != f && g->refs && g->node == f->node && g->image == f->image &&
                g->lock && ((b & 2) || g->lock == 2)) {
                if (!(b & 4))
                    task->state = TASK_RETRY;
                return -11;
            }
        }
        f->lock = b & 3;
        return 0;
    }
    case 86:
    case 88:
    case 133:
    case 259:
    case 265:
    case 266:
        return make_link(r);
    case 161: {
        if (task->domain.uid)
            return -1;
        rc = find(-100, a, DIRONLY, &temp);
        if (rc < 0)
            return rc;
        if (temp.node < 0)
            return -20;
        task->dir = task->domain.root = temp.node;
        return 0;
    }
    case 90:
    case 91:
    case 92:
    case 93:
    case 94:
    case 132:
    case 235:
    case 260:
    case 261:
    case 268:
    case 280:
    case 452:
        break;
    default:
        return -38;
    }
    bool at = r->ax >= 260;
    if (r->ax != 91 && r->ax != 93 && !(at && !b)) {
        rc =
            find(at ? (int)a : -100, at ? b : a,
                 r->ax == 94 || ((r->ax == 280 || r->ax == 452) && (d & 256)) ? 0x20000 : 0, &temp);
        if (rc)
            return rc;
        f = &temp;
    }
    if (!f)
        return -9;
    if (f->node == CONSOLE && r->ax == 93) {
        if (task->domain.uid)
            return -1;
        if ((unsigned)b != ~0U)
            tty_uid[task->console] = b;
        if ((unsigned)c != ~0U)
            tty_gid[task->console] = c;
        return 0;
    }
    if (f->node < 0 || nodes[f->node].kind == PACKAGE)
        return -30;
    struct metadata *m = meta + f->node;
    if (frozen || m->flags & 16)
        return -1;
    if (task->domain.uid && task->domain.uid != m->uid)
        return -1;
    if (r->ax == 90 || r->ax == 91 || r->ax == 268 || r->ax == 452)
        m->mode = (m->mode & 0170000) | ((at ? c : b) & 07777);
    else if (r->ax == 92 || r->ax == 93 || r->ax == 94 || r->ax == 260) {
        unsigned user = at ? c : b, group = at ? d : c;
        if (task->domain.uid &&
            ((user != ~0U && user != m->uid) || (group != ~0U && group != task->domain.gid)))
            return -1;
        if (user != ~0U)
            m->uid = user;
        if (group != ~0U)
            m->gid = group;
        m->mode &= ~06000;
    } else {
        U ptr = at ? c : b, t[4] = {ob_time(), 0, ob_time(), 0};
        if (ptr) {
            if (r->ax == 132) {
                if (from_user(t, ptr, 16))
                    return -14;
                t[2] = t[1];
                t[1] = 0;
            } else if (from_user(t, ptr, sizeof t))
                return -14;
        }
        for (int i = 0; i < 4; i += 2) {
            if (t[i + 1] == 1073741823)
                t[i] = ob_time();
            else if (t[i + 1] == 1073741822)
                t[i] = i ? m->mtime : m->atime;
            else if (t[i + 1] >= 1000000000 || t[i] > 0xffffffff)
                return -22;
        }
        m->atime = t[0];
        m->mtime = t[2];
    }
    m->ctime = ob_time();
    return ramfile[f->node] || save_settings() ? 0 : -5;
}
