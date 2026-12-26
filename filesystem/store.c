/* Native volume v2. Alternating metadata and per-file blocks make each
 * mutation independent. The last flushed catalogue is kept until commit. */
#include "kernel/native.h"
#include "web.h"
struct metadata meta[SLOTS];
bool frozen, ramfile[SLOTS];
uint32_t ob_time(void) {
    return rtc_seconds() + 946684800ULL + prefs.offset;
}
static struct metadata fresh(int kind) {
    uint32_t stamp = ob_time();
    return (struct metadata){.mode = kind == DIR ? 0040755 : 0100644,
                             .uid = 1000,
                             .gid = 1000,
                             .atime = stamp,
                             .mtime = stamp,
                             .ctime = stamp};
}

struct settings prefs;
uint32_t desktop_flags;
struct node nodes[SLOTS];
static char slots[SLOTS][SIZE], large[LARGE_FILES * 2][TEMP_SIZE];
static uint8_t staging[TEMP_SIZE];
char *files[SLOTS];
void reset_file_slot(int id) {
    files[id] = slots[id];
    memset(slots[id], 0, SIZE);
}
// Low bank bit selects the last committed copy. Higher bits record the
// one-based extent number. Volatile files use a separate half of the pool.
static int extent(int id) {
    if (nodes[id].len >= SIZE)
        return (nodes[id].bank >> 1) - 1;
    for (int i = 0; i < LARGE_FILES; i++) {
        bool available = true;
        for (int j = FIRST; j < SLOTS; j++)
            if (nodes[j].kind && ramfile[j] == ramfile[id] &&
                (nodes[j].bank >> 1) == (unsigned)i + 1) {
                available = false;
                break;
            }
        if (available)
            return i;
    }
    return -1;
}
static char *backing(int id) {
    if (nodes[id].len < SIZE)
        return slots[id];
    return large[(ramfile[id] ? LARGE_FILES : 0) + (nodes[id].bank >> 1) - 1];
}
bool mounted, can_install;
const char *disk_status, *fs_error;
// The desktop is always ob, independent of the last scheduled process.
bool desktop_access(int id, unsigned bits) {
    fs_error = "Permission denied";
    for (int depth = 0; depth <= 32; depth++) {
        if (id < 0 || id >= SLOTS || !nodes[id].kind)
            return false;
        struct metadata *m = &meta[id];
        unsigned allowed = m->mode >> (m->uid == 1000 ? 6 : m->gid == 1000 ? 3 : 0);
        if ((allowed & bits) != bits || (bits & 2 && (m->flags & 48)))
            return false;
        if (id == ROOT)
            return true;
        id = nodes[id].parent;
        bits = 1;
    }
    return false;
}
bool desktop_remove(int id) {
    if (id < FIRST || id >= SLOTS || !nodes[id].kind)
        return false;
    int p = nodes[id].parent;
    return desktop_access(p, 3) && (!(meta[p].mode & 01000) || meta[id].uid == 1000);
}
int writes;
static unsigned generation;
static bool failed;
static uint8_t original_data[65536];
extern uint8_t data_start[], image_end[], mbr[];
enum {
    META = 144 * 2048,
    STRIDE = 256,
    DATA = META + 2 * STRIDE,
    END = 512 * 1024 * 1024 / 512,
    BULK = 224 * 2048,
    GROUP = 16
};
_Static_assert(DATA + SLOTS * 2 * (SIZE / 512) <= 224 * 2048, "volume overlaps EFI partition");
_Static_assert(BULK + LARGE_FILES * 2 * (TEMP_SIZE / 512) <= 352 * 2048, "large files overlap ESP");
struct volume {
    uint32_t checksum, magic, seq, flags;
    struct settings settings;
    struct node list[SLOTS];
    struct metadata attrs[SLOTS];
};
static union {
    struct volume v;
    uint8_t raw[STRIDE * 512];
} block;
_Static_assert(sizeof(struct volume) <= STRIDE * 512, "volume too large");
static uint32_t check(const void *p, size_t n) {
    const uint8_t *b = p;
    uint32_t a = 1, c = 0;
    while (n--) {
        a = (a + *b++) % 65521;
        c = (c + a) % 65521;
    }
    return (c << 16) | a;
}

static bool wait_ide(bool data) {
    // Emulated port reads can finish long before a delayed host I/O completes.
    uint64_t until = microseconds() + 2000000;
    for (unsigned i = 1;; i++) {
        if (!(i & 1023) && microseconds() >= until) {
            logline("IDE request timed out");
            return false;
        }
        uint8_t s = inb(0x1f7);
        if (!s || s == 255)
            return false;
        if (s & 128)
            continue;
        if (s & 0x21)
            return false;
        if (!data || (s & 8))
            return true;
    }
}
static bool transfer(int lba, void *buf, int count, bool write) {
    uint8_t *p = buf;
    while (count > 0) {
        int chunk = MIN(count, 128);
        if (!wait_ide(false))
            return false;
        outb(0x1f6, 0xe0 | (lba >> 24));
        outb(0x1f2, chunk);
        outb(0x1f3, lba);
        outb(0x1f4, lba >> 8);
        outb(0x1f5, lba >> 16);
        outb(0x1f7, write ? 0xc5 : 0xc4);
        for (int i = 0; i < chunk; i += GROUP) {
            if (!wait_ide(true))
                return false;
            int n = 256 * MIN(GROUP, chunk - i);
            if (write)
                asm volatile("rep outsw" : "+S"(p), "+c"(n) : "d"((uint16_t)0x1f0) : "memory");
            else
                asm volatile("rep insw" : "+D"(p), "+c"(n) : "d"((uint16_t)0x1f0) : "memory");
        }
        count -= chunk;
        lba += chunk;
    }
    if (write)
        writes++;
    return wait_ide(false);
}
static bool flush(void) {
    outb(0x1f7, 0xe7);
    return wait_ide(false);
}
static bool identify(void) {
    uint16_t id[256], *p = id;
    int n = 256;
    outb(0x1f6, 0xa0);
    for (int i = 0; i < 4; i++)
        inb(0x3f6);
    outb(0x1f2, 0);
    outb(0x1f3, 0);
    outb(0x1f4, 0);
    outb(0x1f5, 0);
    outb(0x1f7, 0xec);
    if (!wait_ide(true))
        return false;
    asm volatile("rep insw" : "+D"(p), "+c"(n) : "d"((uint16_t)0x1f0) : "memory");
    char serial[21] = {0}, model[14] = {0};
    for (int i = 0; i < 20; i++)
        serial[i] = id[10 + i / 2] >> ((1 - i % 2) * 8);
    for (int i = 0; i < 13; i++)
        model[i] = id[27 + i / 2] >> ((1 - i % 2) * 8);
    for (int i = 19; i >= 0 && serial[i] == ' '; i--)
        serial[i] = 0;
    if (!eq(serial, "OPENBERLYX-VM") || !eq(model, "QEMU HARDDISK") ||
        (id[60] | ((unsigned)id[61] << 16)) != END || (id[47] & 255) < GROUP)
        return false;
    // QEMU IDE supports 16-sector PIO blocks. Fail closed if refused.
    outb(0x1f2, GROUP);
    outb(0x1f7, 0xc6);
    return wait_ide(false);
}
static int sector(int i) {
    if (nodes[i].len >= SIZE)
        return BULK + (nodes[i].bank - 2) * (TEMP_SIZE / 512);
    return DATA + (i * 2 + nodes[i].bank) * (SIZE / 512);
}
static bool store_meta(void) {
    struct volume *v = &block.v;
    v->seq = generation + 1;
    v->magic = 0x3246424f;
    memcpy(v->attrs, meta, sizeof meta);
    v->flags = desktop_flags;
    v->settings = prefs;
    memcpy(v->list, nodes, sizeof(nodes));
    for (int i = FIRST; i < SLOTS; i++)
        if (ramfile[i]) {
            memset(v->list + i, 0, sizeof *v->list);
            memset(v->attrs + i, 0, sizeof *v->attrs);
        }
    v->checksum = check(block.raw + 4, sizeof(*v) - 4);
    if (!transfer(META + (v->seq % 2) * STRIDE, block.raw, STRIDE, true) || !flush())
        return false;
    generation = v->seq;
    return true;
}
bool volume_sync(void) {
    return !mounted || (!failed && flush());
}
static bool commit(void) {
    if (!mounted)
        return true;
    if (failed || !store_meta()) {
        fs_error = disk_status = "Disk error. Volume locked until restart.";
        failed = true;
        return false;
    }
    return true;
}
bool save_settings(void) {
    return commit();
}
static bool load_volume(int bank) {
    if (!transfer(META + bank * STRIDE, block.raw, STRIDE, false))
        return false;
    struct volume *v = &block.v;
    bool old = v->magic == 0x3146424f;
    size_t bytes = old ? offsetof(struct volume, attrs) : sizeof(*v);
    if ((!old && v->magic != 0x3246424f) || v->seq <= generation ||
        v->checksum != check(block.raw + 4, bytes - 4))
        return false;
    struct settings s = v->settings;
    if ((unsigned)s.layout > 1 || (unsigned)s.dark > 1 || (unsigned)s.farsi > 1 ||
        (unsigned)s.clock12 > 1 || (unsigned)s.offline > 1)
        return false;
    if ((unsigned)s.mode >= 4 || (unsigned)s.accent >= 4 || (unsigned)s.sources > 2 ||
        s.offset > 3155760000LL || s.offset < -3155760000LL)
        return false;
    bool taken[LARGE_FILES] = {0};
    for (int i = 0; i < SLOTS; i++) {
        struct node *f = &v->list[i];
        if (i < FIRST && f->kind != DIR)
            return false;
        if (!f->kind)
            continue;
        if ((unsigned)f->kind > PACKAGE || f->len >= TEMP_SIZE || f->name[NAMELEN - 1])
            return false;
        unsigned index = f->bank >> 1;
        if (f->len >= SIZE) {
            if (f->kind != TEXT || !index || index > LARGE_FILES || taken[index - 1])
                return false;
            taken[index - 1] = true;
        } else if (index)
            return false;
        if (old)
            v->attrs[i] = fresh(f->kind);
        int link = v->attrs[i].link;
        if (link && (link < FIRST || link >= SLOTS || v->list[link].kind != TEXT ||
                     v->attrs[link].link || f->kind != TEXT))
            return false;
        int p = i;
        for (int n = 0; p; n++) {
            p = v->list[p].parent;
            if (n >= 32 || (unsigned)p >= SLOTS || v->list[p].kind != DIR)
                return false;
        }
    }
    generation = v->seq;
    desktop_flags = v->flags;
    prefs = s;
    memcpy(nodes, v->list, sizeof(nodes));
    memcpy(meta, v->attrs, sizeof meta);
    return true;
}
static bool read_files(void) {
    for (int i = 0; i < SLOTS; i++)
        if (nodes[i].kind >= TEXT) {
            files[i] = backing(i);
            if (!transfer(sector(i), files[i], nodes[i].len / 512 + 1, false) ||
                files[i][nodes[i].len] || check(files[i], nodes[i].len) != nodes[i].checksum)
                return false;
        }
    return true;
}
static void defaults(void) {
    for (int i = 0; i < SLOTS; i++)
        files[i] = slots[i];
    memset(nodes, 0, sizeof(nodes));
    memset(&prefs, 0, sizeof(prefs));
    prefs.dark = 1;
    memset(meta, 0, sizeof meta);
    const char *names[] = {"", "Home", "Documents", "Downloads", "Ports"};
    for (int i = 0; i < FIRST; i++) {
        nodes[i].kind = DIR;
        meta[i] = fresh(DIR);
        nodes[i].parent = (i == DOCS || i == DOWNLOADS) ? HOME : ROOT;
        copy(nodes[i].name, names[i]);
    }
}
void storage_init(void) {
    for (int i = 0; i < SLOTS; i++)
        files[i] = slots[i];
    memcpy(original_data, data_start, image_end - data_start);
    defaults();
    fs_error = "Invalid operation";
    disk_status = "Live session • No dedicated VM disk";
    if (!identify())
        return;
    disk_status = "Unrecognized disk • Writes disabled";
    if (!transfer(0, block.raw, 1, false))
        return;
    int i = 0;
    while (i < 512 && !block.raw[i])
        i++;
    if (i == 512) {
        can_install = true;
        disk_status = "Blank virtual disk • Ready to install";
        return;
    }
    for (int j = 432; j < 440; j++)
        if (block.raw[j] != mbr[j])
            return;
    load_volume(0);
    load_volume(1);
    if (!generation || !read_files()) {
        defaults();
        disk_status = "Volume damaged • Writes disabled";
        return;
    }
    mounted = true;
    disk_status = "OpenBerlyx volume • Persistent";
}
bool install_system(void) {
    if (!can_install || mounted || !identify())
        return false;
    can_install = false;
    disk_status = "Cannot verify disk • Install cancelled";
    // Check the whole target range before the first write.
    for (int i = 0; i < END; i += STRIDE) {
        if (!transfer(i, block.raw, MIN(STRIDE, END - i), false)) {
            logline(fmt("Install cancelled: cannot read sector %d", i));
            return false;
        }
        for (int j = 0; j < MIN(STRIDE, END - i) * 512; j++)
            if (block.raw[j]) {
                disk_status = "Disk is not empty • Install cancelled";
                logline("Install refused: non-empty disk");
                return false;
            }
    }
    int count = (image_end - (uint8_t *)0x100000 + 511) / 512;
    disk_status = "Install failed • Disk left unbootable";
    for (int i = 0; i < count; i += STRIDE) {
        int n = MIN(count - i, STRIDE);
        uint8_t *base = (uint8_t *)(0x100000UL + i * 512);
        memcpy(block.raw, base, n * 512);
        for (int j = 0; j < n * 512; j++)
            if (base + j >= data_start && base + j < image_end)
                block.raw[j] = original_data[base + j - data_start];
        if (!transfer(i + 1, block.raw, n, true))
            return false;
    }
    for (int i = FIRST; i < SLOTS; i++)
        if (!ramfile[i] && nodes[i].kind >= TEXT &&
            !transfer(sector(i), files[i], nodes[i].len / 512 + 1, true))
            return false;
    if (!flush() || !store_meta())
        return false;
    memcpy(block.raw, mbr, 512);
    memcpy(block.raw + 440, &count, 4);
    if (!transfer(0, block.raw, 1, true) || !flush())
        return false;
    mounted = true;
    disk_status = "OpenBerlyx installed • Ready to restart";
    logline("Install complete");
    return true;
}
int available(void) {
    int n = 0;
    for (int i = FIRST; i < SLOTS; i++)
        if (!nodes[i].kind)
            n++;
    return n;
}
int lookup(int parent, const char *name) {
    if (!*name || eq(name, "."))
        return parent;
    if (eq(name, ".."))
        return nodes[parent].parent;
    for (int i = 1; i < SLOTS; i++)
        if (nodes[i].kind && nodes[i].parent == parent && eq(nodes[i].name, name))
            return i;
    return -1;
}
const char *path(int id) {
    static char full[32 * NAMELEN + 1];
    int chain[32], n = 0;
    while (id && n < 32) {
        chain[n++] = id;
        id = nodes[id].parent;
    }
    full[0] = 0;
    do {
        add(full, "/");
        if (n) {
            n--;
            add(full, nodes[chain[n]].name);
        }
    } while (n);
    return full;
}
static bool valid(int parent, const char *name) {
    fs_error = "Invalid name, protected folder or maximum depth";
    if (!*name || strlen(name) >= NAMELEN || nodes[parent].kind != DIR)
        return false;
    for (int i = 0; name[i]; i++)
        if (name[i] == '/' || (unsigned char)name[i] < 32)
            return false;
    int depth = 0;
    for (int p = parent; p; p = nodes[p].parent)
        if (++depth >= 32)
            return false;
    fs_error = "Name already in use";
    return lookup(parent, name) < 0;
}
static bool put(int id, const char *contents, size_t len) {
    fs_error = "File exceeds volume limit";
    if (len >= TEMP_SIZE || (len >= SIZE && nodes[id].kind != TEXT))
        return false;
    struct node old = nodes[id];
    struct metadata saved = meta[id];
    if (frozen || (meta[id].flags & 16)) {
        fs_error = "Read-only file";
        return false;
    }
    int slot = len >= SIZE ? extent(id) : -1;
    if (len >= SIZE && slot < 0) {
        fs_error = "Large file pool full";
        return false;
    }
    meta[id].mtime = meta[id].ctime = ob_time();
    nodes[id].bank = ((nodes[id].bank ^ 1) & 1) | ((slot + 1) << 1);
    nodes[id].len = len;
    nodes[id].checksum = ramfile[id] ? 0 : check(contents, nodes[id].len);
    if (mounted && !ramfile[id]) {
        memcpy(staging, contents, len);
        memset(staging + len, 0, 512 - (len % 512));
        if (failed || !transfer(sector(id), staging, nodes[id].len / 512 + 1, true) || !flush() ||
            !commit()) {
            nodes[id] = old;
            meta[id] = saved;
            failed = true;
            fs_error = "Disk error • Restart required";
            return false;
        }
    }
    files[id] = backing(id);
    memcpy(files[id], contents, len);
    files[id][len] = 0;
    return true;
}
bool write_bytes(int id, const char *s, size_t len) {
    return id >= FIRST && id < SLOTS && nodes[id].kind == TEXT && put(id, s, len);
}
bool write_file(int id, const char *s) {
    fs_error = "Protected file";
    return id >= FIRST && nodes[id].kind == TEXT && put(id, s, strlen(s));
}
static int new_item(int parent, const char *name, int kind, const char *s, unsigned mode) {
    fs_error = "Protected folder";
    if (parent < 0 || parent >= SLOTS || binary_dir(parent) || frozen ||
        (meta[parent].flags & 16) || (parent == PORTS) != (kind == PACKAGE) || !valid(parent, name))
        return -1;
    for (int i = FIRST; i < SLOTS; i++)
        if (!nodes[i].kind) {
            nodes[i] = (struct node){.parent = parent, .kind = kind};
            ramfile[i] = ramfile[parent];
            meta[i] = fresh(kind);
            if (mode) {
                meta[i].mode = mode;
                meta[i].uid = meta[i].gid = 0;
            }
            copy(nodes[i].name, name);
            if (put(i, s, strlen(s)))
                return i;
            nodes[i].kind = EMPTY;
            return -1;
        }
    fs_error = "Volume full";
    return -1;
}
int create(int p, const char *name, int kind, const char *s) {
    return new_item(p, name, kind, s, 0);
}
int system_child(int p, const char *name, int kind, const char *s, unsigned mode) {
    if (p < 0 || nodes[p].kind != DIR)
        return -1;
    int n = lookup(p, name);
    if (n >= 0)
        return nodes[n].kind == kind ? n : -1;
    return new_item(p, name, kind, s, mode);
}
bool erase(int id) {
    fs_error = "Protected folder";
    if (id < FIRST || frozen || (meta[id].flags & 48))
        return false;
    fs_error = "Folder is not empty";
    for (int i = 1; i < SLOTS; i++)
        if (nodes[i].kind && nodes[i].parent == id)
            return false;
    // Retain a shared inode when the original directory entry is removed.
    for (int k = FIRST; k < SLOTS; k++)
        if (nodes[k].kind && meta[k].link == id) {
            struct node old = nodes[id];
            nodes[id].parent = nodes[k].parent;
            copy(nodes[id].name, nodes[k].name);
            nodes[k].kind = EMPTY;
            if (commit())
                return true;
            nodes[k].kind = TEXT;
            nodes[id] = old;
            return false;
        }
    int old = nodes[id].kind;
    nodes[id].kind = EMPTY;
    if (ramfile[id] || commit()) {
        files[id] = slots[id];
        return true;
    }
    nodes[id].kind = old;
    return false;
}
bool move_node(int id, int parent, const char *name, int replace) {
    fs_error = "Invalid rename";
    if (frozen || id < FIRST || nodes[id].kind == PACKAGE || parent == PORTS || parent < 0 ||
        (meta[id].flags & 48) || (meta[parent].flags & 16))
        return false;
    for (int j = parent; j; j = nodes[j].parent)
        if (j == id)
            return false;
    int kind = 0, promote = 0;
    struct node old_target = {0};
    if (replace >= 0) {
        if (replace < FIRST || nodes[replace].kind != nodes[id].kind || (meta[replace].flags & 48))
            return false;
        for (int i = 1; i < SLOTS; i++)
            if (nodes[i].kind) {
                if (nodes[i].parent == replace)
                    return false;
                if (meta[i].link == replace)
                    promote = i;
            }
        if (promote) {
            if (promote == id)
                return true;
            old_target = nodes[replace];
            nodes[replace].parent = nodes[promote].parent;
            copy(nodes[replace].name, nodes[promote].name);
            nodes[promote].kind = EMPTY;
        } else {
            kind = nodes[replace].kind;
            nodes[replace].kind = EMPTY;
        }
    }
    struct node saved = nodes[id];
    if (valid(parent, name)) {
        nodes[id].parent = parent;
        copy(nodes[id].name, name);
        bool good = true;
        for (int k = 1; k < SLOTS && good; k++)
            if (nodes[k].kind == DIR) {
                int d = 0;
                for (int j = k; j; j = nodes[j].parent)
                    if (++d > 31) {
                        good = false;
                        break;
                    }
            }
        if (good && commit()) {
            if (replace >= FIRST && !promote)
                files[replace] = slots[replace];
            return true;
        }
    }
    nodes[id] = saved;
    if (promote) {
        nodes[replace] = old_target;
        nodes[promote].kind = TEXT;
    }
    if (kind)
        nodes[replace].kind = kind;
    return false;
}
bool rename_node(int id, const char *name) {
    return move_node(id, nodes[id].parent, name, -1);
}

// One screenshot slot, separate from both file banks. Commit header last.
enum { SHOT = 216 * 2048 };
_Static_assert(DATA + SLOTS * 2 * (SIZE / 512) <= SHOT &&
                   SHOT + 1 + 1920 * 1080 / 128 <= 224 * 2048,
               "screenshot layout");
bool shot_io(void *pixels, int *w, int *h, bool write) {
    uint32_t hdr[128] = {0};
    if (!mounted || failed)
        return false;
    if (!write) {
        if (!transfer(SHOT, hdr, 1, false) || hdr[0] != 0x3153424f)
            return false;
        if (!hdr[1] || !hdr[2] || hdr[1] > 1920 || hdr[2] > 1080)
            return false;
        int n = hdr[1] * hdr[2];
        if (!transfer(SHOT + 1, pixels, (n + 127) / 128, false) || check(pixels, n * 4) != hdr[3])
            return false;
        *w = hdr[1];
        *h = hdr[2];
        return true;
    }
    int n = *w * *h;
    hdr[0] = 0x3153424f;
    hdr[1] = *w;
    hdr[2] = *h;
    hdr[3] = check(pixels, n * 4);
    return transfer(SHOT + 1, pixels, (n + 127) / 128, true) && flush() &&
           transfer(SHOT, hdr, 1, true) && flush();
}

// Read-only consistency check for the catalogue and its active file banks.
// A live volume checks RAM. Installed volumes additionally read the IDE blocks.
int check_volume(void) {
    if (failed)
        return -5;
    if (mounted) {
        if (!transfer(META + (generation % 2) * STRIDE, block.raw, STRIDE, false))
            return -5;
        if (block.v.magic != 0x3246424f || block.v.seq != generation ||
            block.v.checksum != check(block.raw + 4, sizeof block.v - 4))
            return -5;
    }
    int total = 0;
    for (int i = 0; i < SLOTS; i++)
        if (nodes[i].kind && !ramfile[i]) {
            struct node *f = nodes + i;
            if (f->len >= TEMP_SIZE || (unsigned)f->parent >= SLOTS || nodes[f->parent].kind != DIR)
                return -5;
            if (i && lookup(f->parent, f->name) != i)
                return -5;
            if (f->kind >= TEXT) {
                if (check(files[i], f->len) != f->checksum)
                    return -5;
                if (mounted && (!transfer(sector(i), staging, f->len / 512 + 1, false) ||
                                check(staging, f->len) != f->checksum))
                    return -5;
            }
            total++;
        }
    return total;
}
