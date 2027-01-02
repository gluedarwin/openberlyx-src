/* Native volume v3. Alternating metadata and per-file blocks make each
 * mutation independent. The last flushed catalogue is kept until commit. */
#include "kernel/native.h"
#include "web.h"
#include <string.h>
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
static char slots[SLOTS][SIZE], fallback[2][BASE_POOL];
static char *large[2] = {fallback[0], fallback[1]};
unsigned FILE_POOL = BASE_POOL, temp_pool = BASE_POOL;
uint64_t extra_base, extra_end, user_extra;
unsigned extra_mib;
static unsigned char busy[0x80000000ULL / SIZE];
unsigned file_capacity(int id) {
    return id >= 0 && id < SLOTS && ramfile[id] ? temp_pool : FILE_POOL;
}
// Pick a whole firmware RAM extent, avoiding the PCI hole and boot payloads.
// Rust occupies the low expansion region. Loaded models pin their region.
static void size_pools(void) {
    extern void *model_region(uint64_t, uint64_t);
    char rust[4] = {0}, model[4] = {0};
    bool sdk = fw("opt/ob/rust", rust, sizeof rust) == 1 && *rust == '1';
    fw("opt/ob/model", model, sizeof model);
    unsigned best = 0;
    for (int high = 0; high < 2; high++) {
        if (high ? *model >= '3' : sdk || *model == '2')
            continue;
        uint64_t base = high ? 0x100000000ULL : 0x60000000ULL;
        unsigned l = 0, r = high ? 12288 : 1280;
        while (l < r) {
            unsigned mid = (l + r + 1) / 2;
            if (model_region(base, (uint64_t)mid * BANK_BYTES))
                l = mid;
            else
                r = mid - 1;
        }
        if (l > best) {
            best = l;
            extra_base = base;
        }
    }
    if (best < 66) {
        extra_base = 0;
        return;
    }
    // Keep signed byte offsets representable for legacy desktop clients.
    unsigned banks = MIN(1023u, sdk && best < 768 ? best / 2 : best / 4);
    if (banks < 33)
        banks = best / 2;
    FILE_POOL = temp_pool = banks * BANK_BYTES;
    large[0] = (char *)extra_base;
    large[1] = large[0] + FILE_POOL;
    user_extra = extra_base + 2ULL * FILE_POOL;
    extra_end = extra_base + (uint64_t)best * BANK_BYTES;
    extra_mib = (extra_end - user_extra) >> 20;
    logline(fmt("RAM file pools %d MiB each", FILE_POOL >> 20));
}
static uint8_t staging[SIZE];
char *files[SLOTS];
void reset_file_slot(int id) {
    files[id] = slots[id];
    memset(slots[id], 0, SIZE);
}
// The low bit selects a disk copy. The other bits store a one-based
// 32 KiB offset into the pool. Temporary files have their own pool.
static unsigned units(size_t n) {
    return n < SIZE ? 0 : n / SIZE + 1; // include the trailing zero
}
unsigned file_free_units(int id) {
    if (id < 0 || id >= SLOTS)
        id = ROOT;
    unsigned free = file_capacity(id) / SIZE;
    for (int i = FIRST; i < SLOTS; i++)
        if (nodes[i].kind && ramfile[i] == ramfile[id])
            free -= units(nodes[i].len);
    return free;
}
static int extent(int id, size_t len) {
    unsigned capacity = file_capacity(id) / SIZE;
    unsigned need = units(len);
    if (!need)
        return -1;
    if (nodes[id].len >= SIZE && units(nodes[id].len) >= need)
        return (nodes[id].bank >> 1) - 1;
    memset(busy, 0, capacity);
    for (int i = FIRST; i < SLOTS; i++)
        if (i != id && nodes[i].kind && nodes[i].len >= SIZE && ramfile[i] == ramfile[id])
            memset(busy + (nodes[i].bank >> 1) - 1, 1, units(nodes[i].len));
    int prev = (int)(nodes[id].bank >> 1) - 1;
    if (prev >= 0 && prev + need <= capacity) {
        unsigned n = 0;
        while (n < need && !busy[prev+n])
            n++;
        if (n == need)
            return prev;
    }
    unsigned run = 0;
    for (unsigned i = 0; i < capacity; i++) {
        run = busy[i] ? 0 : run + 1;
        if (run == need)
            return i + 1 - (int)need;
    }
    return -1;
}
static char *backing(int id) {
    if (nodes[id].len < SIZE)
        return slots[id];
    return large[ramfile[id] ? 1 : 0] + ((nodes[id].bank >> 1) - 1) * SIZE;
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
    BASE_END = 512 * 1024 * 1024 / 512,
    BULK = 224 * 2048,
    GROUP = 16
};
_Static_assert(DATA + SLOTS * 2 * (SIZE / 512) <= 224 * 2048, "volume overlaps EFI partition");
_Static_assert(BULK + 2 * (BASE_POOL / 512) <= 352 * 2048, "large files overlap ESP");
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
static uint32_t extend_check(uint32_t sum, const void *p, size_t n) {
    const uint8_t *b = p;
    uint32_t a = sum & 65535, c = sum >> 16;
    while (n--) {
        a = (a + *b++) % 65521;
        c = (c + a) % 65521;
    }
    return (c << 16) | a;
}

static uint32_t check(const void *p, size_t n) {
    return extend_check(1, p, n);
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
static unsigned disk_end = BASE_END;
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
    unsigned sectors = id[60] | ((unsigned)id[61] << 16);
    if (!eq(serial, "OPENBERLYX-VM") || !eq(model, "QEMU HARDDISK") ||
        sectors < BASE_END || (sectors - BASE_END) % 8192 || sectors >= (1u << 28) || (id[47] & 255) < GROUP)
        return false;
    // QEMU IDE supports 16-sector PIO blocks. Fail closed if refused.
    outb(0x1f2, GROUP);
    outb(0x1f7, 0xc6);
    if (!wait_ide(false))
        return false;
    disk_end = sectors;
    return true;
}
// Retain the physical interleaving of the old 2 MiB banks, even for
// files spanning several pairs. Never touch the active bank during a write.
static int sector(int i, unsigned offset) {
    unsigned bank = nodes[i].bank;
    if (nodes[i].len < SIZE)
        return DATA + (i * 2 + bank) * (SIZE / 512) + offset / 512;
    unsigned pos = ((bank >> 1) - 1) * SIZE + offset;
    // Keep the original boot, screenshot and EFI ranges intact.
    unsigned base = BULK;
    if (pos >= BASE_POOL) {
        base = BASE_END;
        pos -= BASE_POOL;
    }
    return base + (2 * (pos / BANK_BYTES) + (bank & 1)) * (BANK_BYTES / 512)
                + (pos % BANK_BYTES) / 512;
}
static bool file_io(int i, bool write, bool verify) {
    unsigned end = (nodes[i].len + 512) & ~511U;
    for (unsigned off = 0; off < end; off += SIZE) {
        unsigned bytes = MIN(SIZE, end - off);
        char *src = files[i] + off;
        if (!transfer(sector(i, off), verify ? (void *)staging : (void *)src, bytes / 512, write))
            return false;
        if (verify && memcmp(staging, src, MIN(bytes, nodes[i].len + 1 - off)))
            return false;
    }
    return true;
}
static bool store_meta(void) {
    struct volume *v = &block.v;
    v->seq = generation + 1;
    v->magic = 0x3346424f;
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
    bool legacy = old || v->magic == 0x3246424f;
    size_t bytes = old ? offsetof(struct volume, attrs) : sizeof(*v);
    if ((!legacy && v->magic != 0x3346424f) || v->seq <= generation ||
        v->checksum != check(block.raw + 4, bytes - 4))
        return false;
    struct settings s = v->settings;
    if ((unsigned)s.layout > 1 || (unsigned)s.dark > 1 || (unsigned)s.farsi > 1 ||
        (unsigned)s.clock12 > 1 || (unsigned)s.offline > 1)
        return false;
    if ((unsigned)s.mode >= 4 || (unsigned)s.accent >= 4 || (unsigned)s.sources > 2 ||
        s.offset > 3155760000LL || s.offset < -3155760000LL)
        return false;
    unsigned capacity = FILE_POOL / SIZE;
    memset(busy, 0, capacity);
    for (int i = 0; i < SLOTS; i++) {
        struct node *f = &v->list[i];
        if (i < FIRST && f->kind != DIR)
            return false;
        if (!f->kind)
            continue;
        if ((unsigned)f->kind > PACKAGE || f->len >= FILE_POOL || f->name[NAMELEN - 1])
            return false;
        unsigned index = f->bank >> 1;
        if (f->len >= SIZE) {
            if (legacy) {
                if (!index || index > BASE_POOL / BANK_BYTES || f->len >= BANK_BYTES)
                    return false;
                index = (index - 1) * (BANK_BYTES / SIZE) + 1;
                f->bank = (index << 1) | (f->bank & 1);
            }
            unsigned count = units(f->len);
            if (f->kind != TEXT || !index || index > capacity || count > capacity - index + 1)
                return false;
            for (unsigned j = index-1; j < index-1+count; j++) {
                if (busy[j])
                    return false;
                busy[j] = true;
            }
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
            if (!file_io(i, false, false) ||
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
    size_pools();
    for (int i = 0; i < SLOTS; i++)
        files[i] = slots[i];
    memcpy(original_data, data_start, image_end - data_start);
    defaults();
    fs_error = "Invalid operation";
    disk_status = "Live session • No dedicated VM disk";
    if (!identify())
        return;
    uint64_t disk_pool = BASE_POOL + (uint64_t)(disk_end - BASE_END) * 256;
    if (disk_pool > FILE_POOL) {
        disk_status = "Insufficient RAM for this disk • Writes disabled";
        return;
    }
    FILE_POOL = disk_pool;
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
    unsigned expected = disk_end;
    if (!can_install || mounted || !identify() || disk_end != expected)
        return false;
    can_install = false;
    disk_status = "Cannot verify disk • Install cancelled";
    // Check the whole target range before the first write.
    for (unsigned i = 0; i < disk_end; i += STRIDE) {
        if (!transfer(i, block.raw, MIN((unsigned)STRIDE, disk_end - i), false)) {
            logline(fmt("Install cancelled: cannot read sector %d", i));
            return false;
        }
        for (unsigned j = 0; j < MIN((unsigned)STRIDE, disk_end - i) * 512; j++)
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
            !file_io(i, true, false))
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
bool change_bytes(int id, size_t offset, const char *contents, size_t count, size_t len) {
    if (id < FIRST || id >= SLOTS || offset > len || count > len - offset)
        return false;
    fs_error = "File exceeds volume limit";
    if (len >= file_capacity(id) || (len >= SIZE && nodes[id].kind != TEXT))
        return false;
    struct node old = nodes[id];
    struct metadata saved = meta[id];
    if (frozen || (meta[id].flags & 16)) {
        fs_error = "Read-only file";
        return false;
    }
    int slot = len >= SIZE ? extent(id, len) : -1;
    if (len >= SIZE && slot < 0) {
        fs_error = "Large file pool full";
        return false;
    }
    meta[id].mtime = meta[id].ctime = ob_time();
    nodes[id].bank = ((nodes[id].bank ^ 1) & 1) | ((slot + 1) << 1);
    nodes[id].len = len;
    char *before = files[id], *dst = backing(id);
    // Linkers rewrite many tiny ranges in a pre-sized object. Apply the
    // difference of the two Adler sums instead of rescanning the entire file.
    bool patch = !ramfile[id] && old.len == len && count && count < len / 2;
    uint32_t adjusted = 0;
    if (patch) {
        int64_t a = old.checksum & 65535, b = old.checksum >> 16;
        for (size_t k = 0; k < count; k++) {
            int delta = (uint8_t)contents[k] - (uint8_t)before[offset + k];
            a += delta;
            b += delta * (int64_t)(len - offset - k);
        }
        adjusted = ((a % 65521 + 65521) % 65521) |
                   ((uint32_t)((b % 65521 + 65521) % 65521) << 16);
    }
    if (dst != before && (offset || count != len))
        memmove(dst, before, MIN(old.len, len));
    if (offset > old.len)
        memset(dst + old.len, 0, offset - old.len);
    if (count)
        memmove(dst + offset, contents, count);
    if (len > old.len && offset + count < len) {
        size_t begin = MAX(old.len, offset + count);
        memset(dst + begin, 0, len - begin);
    }
    memset(dst + len, 0, 512 - (len % 512));
    files[id] = dst;
    nodes[id].checksum = ramfile[id] ? 0 : patch ? adjusted :
        offset == old.len && old.len ? extend_check(old.checksum, dst + offset, len - offset)
                                     : check(dst, len);
    if (mounted && !ramfile[id] && (failed || !file_io(id, true, false) || !flush() || !commit())) {
        nodes[id] = old;
        meta[id] = saved;
        files[id] = before;
        // The previous catalogue's bank is still intact.
        if (old.len && !file_io(id, false, false))
            logline("File recovery read failed");
        failed = true;
        fs_error = "Disk error. Restart required";
        return false;
    }
    return true;
}
static bool put(int id, const char *contents, size_t len) {
    return change_bytes(id, 0, contents, len, len);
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
        if ((block.v.magic != 0x3246424f && block.v.magic != 0x3346424f) || block.v.seq != generation ||
            block.v.checksum != check(block.raw + 4, sizeof block.v - 4))
            return -5;
    }
    int total = 0;
    for (int i = 0; i < SLOTS; i++)
        if (nodes[i].kind && !ramfile[i]) {
            struct node *f = nodes + i;
            if (f->len >= FILE_POOL || (unsigned)f->parent >= SLOTS || nodes[f->parent].kind != DIR)
                return -5;
            if (i && lookup(f->parent, f->name) != i)
                return -5;
            if (f->kind >= TEXT) {
                if (check(files[i], f->len) != f->checksum)
                    return -5;
                if (mounted && !file_io(i, false, true))
                    return -5;
            }
            total++;
        }
    return total;
}
