#include "internal.h"
#include "web.h"
extern byte ui_elf[], ui_end[], bb_elf[], bb_end[], ld_elf[], ld_end[];
extern byte obtools_elf[], obtools_end[];
static char resolv[80];
static const byte hosts[] = "127.0.0.1 localhost openberlyx\n";
Image images[MAX_IMAGES];
int nimages;
// Hash immutable files. Header lookups dominate large C++ translations.
static int buckets[4096], chain[MAX_IMAGES];
static unsigned bucket(const char *path) {
    unsigned h = 5381;
    while (*path)
        h = h * 33 + (byte)*path++;
    return h % LEN(buckets);
}
static byte imports[5 * 1024 * 1024 + 1];
static void attach(const char *path, const byte *start, const byte *end) {
    if (nimages == MAX_IMAGES)
        return;
    for (int k = buckets[bucket(path)]; k; k = chain[k - 1])
        if (eq(images[k - 1].path, path))
            return;
    Image *i = &images[nimages++];
    copy(i->path, path);
    i->data = start;
    i->size = end - start;
    unsigned key = bucket(path);
    chain[nimages - 1] = buckets[key];
    buckets[key] = nimages;
}
static bool canonical(const char *src, char *out) {
    int n = 0;
    while (*src) {
        while (*src == '/')
            src++;
        const char *start = src;
        while (*src && *src != '/')
            src++;
        int len = src - start;
        if (!len || (len == 1 && *start == '.'))
            continue;
        if (len == 2 && start[0] == '.' && start[1] == '.') {
            while (n && out[--n] != '/') {
            }
            continue;
        }
        if (n + len + 1 >= PATH_MAX_OB)
            return false;
        out[n++] = '/';
        memcpy(out + n, start, len);
        n += len;
    }
    out[n] = 0;
    return true;
}
const Image *image_get(const char *s) {
    char norm[PATH_MAX_OB];
    if (*s == '/') {
        if (!canonical(s, norm))
            return NULL;
        s = norm;
    }
    if (!strncmp(s, "/usr/bin/", 9))
        s += 4;
    if (eq(s, "/etc/resolv.conf")) {
        copy(resolv, fmt("nameserver %s\n", dns));
        images[5].size = strlen((char *)resolv);
    }
    for (int k = buckets[bucket(s)]; k; k = chain[k - 1])
        if (eq(images[k - 1].path, s))
            return &images[k - 1];
    static const char utilities[] =
#include "obtools.inc"
        ;
    if (!strncmp(s, "/bin/", 5))
        for (const char *p = utilities; *p; p += strlen(p) + 1)
            if (eq(p, s + 5))
                return &images[4];
    static const char aliases[] =
#include "applets.inc"
        ;
    if (!strncmp(s, "/bin/", 5))
        for (const char *p = aliases; *p; p += strlen(p) + 1)
            if (eq(p, s + 5))
                return &images[0];
    return NULL;
}
#include "gcc.h"
#include "sdk.h"
extern byte gcc_z[], gcc_end[], gcc_prefix[];
static bool expand(void *, U, const byte *, U);
static byte compiler[GCC_BYTES];
// Decode the raw LZ4 block emitted by tools/gcc.py, checking both bounds.
static bool compiler_image(void) {
    const byte *p = gcc_z, *end = gcc_end;
    if (!expand(compiler, GCC_PREFIX, gcc_prefix, gcc_z - gcc_prefix))
        return false;
    byte *dst = compiler + GCC_PREFIX, *limit = compiler + sizeof compiler;
    while (p < end) {
        unsigned token = *p++;
        for (int match = 0; match < 2; match++) {
            unsigned offset = 0;
            if (match) {
                if (end - p < 2)
                    return false;
                offset = p[0] + 256 * p[1];
                if (!offset || offset > dst - (compiler + GCC_PREFIX))
                    return false;
                p += 2;
            }
            U len = match ? token & 15 : token >> 4;
            if (len == 15) {
                unsigned part;
                do {
                    if (p == end)
                        return false;
                    len += part = *p++;
                } while (part == 255);
            }
            if (match)
                len += 4;
            if (len > (U)(limit - dst))
                return false;
            if (!match) {
                if (len > (U)(end - p))
                    return false;
                memcpy(dst, p, len);
                dst += len;
                p += len;
                if (p == end)
                    return dst == limit;
            } else {
                byte *back = dst - offset;
                asm volatile("rep movsb" : "+D"(dst), "+S"(back), "+c"(len)::"memory");
            }
        }
    }
    return false;
}
#include "vendor/sdk/puff.h"
extern byte sdk_z[], sdk_end[], wall_z[], wall_end[];
static byte sdk[SDK_BYTES];
uint32_t wallpaper[1920 * 1080];
static bool expand(void *dst, U len, const byte *src, U compressed) {
    U cap = len;
    return puff(dst, &cap, src, &compressed) == 0 && cap == len;
}
static void unpack(const byte *p, int size) {
    if (size >= 4 && !memcmp(p, "\177ELF", 4))
        attach("/bin/program", p, p + size);
    else
        while (size >= 8) {
            uint32_t len, n;
            memcpy(&len, p, 4);
            memcpy(&n, p + 4, 4);
            if (len < 2 || len > PATH_MAX_OB || 8 + len > (unsigned)size ||
                n > (unsigned)size - 8 - len || p[8] != '/' || p[7 + len])
                break;
            attach((const char *)p + 8, p + 8 + len, p + 8 + len + n);
            size -= 8 + len + n;
            p += 8 + len + n;
        }
}

void images_init(void) {
    attach("/bin/busybox", bb_elf, bb_end);
    attach("/bin/obgui", ui_elf, ui_end);
    attach("/lib/ld-musl-x86_64.so.1", ld_elf, ld_end);
    attach("/lib/libc.so", ld_elf, ld_end);
    attach("/bin/obtools", obtools_elf, obtools_end);
    attach("/etc/resolv.conf", (byte *)resolv, (byte *)resolv);
    attach("/etc/hosts", hosts, hosts + sizeof(hosts) - 1);
    extern const byte drive_elf[], drive_end[];
    attach("/bin/drive", drive_elf, drive_end);
    extern byte dosu_elf[], dosu_end[];
    attach("/bin/dosu", dosu_elf, dosu_end);
    extern byte voice_elf[], voice_end[];
    attach("/bin/obvoice", voice_elf, voice_end);
    extern const byte git_src[], git_end[], http_src[], http_end[];
    attach("/bin/git", git_src, git_end);
    attach("/bin/git-upload-pack", git_src, git_end);
    attach("/bin/git-remote-https", http_src, http_end);
    attach("/bin/git-remote-http", http_src, http_end);
    if (!expand(wallpaper, sizeof wallpaper, wall_z, wall_end - wall_z) ||
        !expand(sdk, sizeof sdk, sdk_z, sdk_end - sdk_z)) {
        logline("Damaged SDK image");
        return;
    }
    unpack(sdk, sizeof sdk);
    if (!compiler_image()) {
        logline("Damaged GCC image");
        return;
    }
    unpack(compiler, sizeof compiler);
    for (int i = 0; i < LEN(gcc_aliases); i++) {
        const Image *target = image_get(gcc_aliases[i][1]);
        if (target)
            attach(gcc_aliases[i][0], target->data, target->data + target->size);
    }
    attach("/usr/lib/libc.so", ld_elf, ld_end);
    attach("/lib/libc.musl-x86_64.so.1", ld_elf, ld_end);
    const Image *lib = image_get("/usr/lib/libpython3.12.so.1.0");
    if (lib)
        attach("/lib/libpython3.12.so.1.0", lib->data, lib->data + lib->size);
    // The optional read-only developer image is supplied at boot, like the OS.
    char rust[4] = {0};
    if (fw("opt/ob/rust", rust, sizeof rust) == 1 && rust[0] == '1') {
        extern void *model_region(U, U);
        const byte *sdk_files = model_region(0x60000000, RUST_SDK_BYTES);
        if (sdk_files && !memcmp(sdk_files + 8, "/bin/cargo", 11) && rust_memory()) {
            unpack(sdk_files, RUST_SDK_BYTES);
            logline("Rust SDK attached");
            char source[4] = {0};
            if (fw("opt/ob/office", source, sizeof source) == 1 && source[0] == '1') {
                const byte *src = model_region(0x83000000, OFFICE_SOURCE_BYTES);
                if (src) {
                    int start = nimages;
                    unpack(src, OFFICE_SOURCE_BYTES);
                    logline(fmt("BerlyxOffice source files: %d", nimages - start));
                }
            }
        } else
            logline("Rust SDK needs 4 GiB RAM and the matching compiler pack");
    }
    logline(fmt("SDK attached: %d files", nimages));
    int size = fw("opt/ob/elf", imports, sizeof imports);
    const byte *p = imports;
    unpack(p, size);
}
typedef struct {
    byte ident[16];
    uint16_t type, machine;
    uint32_t version;
    U entry, ph, sh;
    uint32_t flags;
    uint16_t ehsize, entsize, count;
} Header;
typedef struct {
    uint32_t type, flags;
    U off, addr, phys, filesz, memsz, align;
} Segment;
typedef struct {
    U entry, phdr, count, end, base;
    const char *interp;
} Loaded;
static int load(const Image *img, U base, Loaded *l) {
    // User-installed packages can store one bounded raw DEFLATE stream.
    static byte packed[4 * 1024 * 1024];
    Image unpacked;
    if (img->size > 8 && !memcmp(img->data, "OBZ1", 4)) {
        uint32_t len;
        memcpy(&len, img->data + 4, 4);
        if (len > sizeof packed || !expand(packed, len, img->data + 8, img->size - 8))
            return -8;
        unpacked = *img;
        unpacked.data = packed;
        unpacked.size = len;
        img = &unpacked;
    }
    Header h;
    if (img->size < 64)
        return -8;
    memcpy(&h, img->data, sizeof h);
    if (memcmp(h.ident, "\177ELF\2\1\1", 7) || h.machine != 62 || (h.type != 2 && h.type != 3) ||
        h.entsize != sizeof(Segment) || !h.count || h.count > 256 || h.ph > img->size ||
        h.count * h.entsize > img->size - h.ph)
        return -8;
    if (h.type == 2)
        base = 0;
    *l = (Loaded){.base = base, .entry = base + h.entry, .count = h.count};
    bool executable = false;
    for (unsigned i = 0; i < h.count; i++) {
        Segment p;
        memcpy(&p, img->data + h.ph + i * h.entsize, sizeof p);
        if (p.off > img->size || p.filesz > img->size - p.off)
            return -8;
        if (p.type == 3) {
            if (!p.filesz || p.filesz >= PATH_MAX_OB || img->data[p.off + p.filesz - 1])
                return -8;
            l->interp = (const char *)img->data + p.off;
        }
        if (p.type != 1 || !p.memsz)
            continue;
        if (p.filesz > p.memsz || p.addr >= 0x80000000 || p.memsz > 0x80000000 - p.addr ||
            ((p.addr - p.off) & 4095))
            return -8;
        U lo = base + (p.addr & ~4095ULL), hi = (base + p.addr + p.memsz + 4095) & ~4095ULL;
        U pad = p.addr & 4095;
        if (page_alloc(lo, hi - lo, 3))
            return -12;
        if (to_user(lo, img->data + p.off - pad, p.filesz + pad))
            return -14;
        if (protect(lo, hi - lo, ((p.flags & 1) << 2) | (p.flags & 2) | ((p.flags & 4) >> 2)))
            return -8;
        if (h.ph >= p.off && h.ph - p.off < p.filesz)
            l->phdr = base + p.addr + h.ph - p.off;
        if (h.entry >= p.addr && h.entry - p.addr < p.memsz && (p.flags & 1))
            executable = true;
        l->end = MAX(l->end, hi);
    }
    return executable ? 0 : -8;
}
extern void vm_init(void);
int spawn(Task *t, const Image *img, char **args, int argc, int dir, void (*out)(const char *)) {
    const char *env[] = {
        "PATH=/bin:/usr/bin:/Home/.fix",
        "HOME=/Home",
        "PYTHONHOME=/usr",
        "PYTHONDONTWRITEBYTECODE=1",
        "GIT_TERMINAL_PROMPT=0",
        "GIT_SSL_CAINFO=/etc/ssl/certs/ca-certificates.crt",
        "CC=gcc",
        "RUSTC=/bin/rustc",
        "CARGO_HOME=/Home/.cargo",
        "CARGO_BUILD_JOBS=1",
        "RUST_MIN_STACK=2097152",
        "CXX=g++",
        "C_INCLUDE_PATH=/usr/lib/gcc/x86_64-alpine-linux-musl/15.2.0/include",
        "CPLUS_INCLUDE_PATH=/usr/include/c++/15.2.0:/usr/include/c++/15.2.0/"
        "x86_64-alpine-linux-musl:/usr/include/c++/15.2.0/backward:/usr/lib/gcc/"
        "x86_64-alpine-linux-musl/15.2.0/include",
        "TMPDIR=/tmp",
        "COMPILER_PATH=/usr/libexec/gcc/x86_64-alpine-linux-musl/15.2.0:/bin",
        "LIBRARY_PATH=/usr/lib/gcc/x86_64-alpine-linux-musl/15.2.0:/usr/lib:/lib",
        "LANG=C",
        "TERM=linux",
        "TERMINFO=/etc/terminfo",
        "LINES=20",
        "COLUMNS=80",
        "USER=ob",
        "LD_LIBRARY_PATH=/lib:/usr/lib:/lib/x86_64-linux-gnu:/usr/lib/x86_64-linux-gnu"};
    return spawn_env(t, img, args, argc, dir, out, env, LEN(env), NULL);
}
int spawn_env(Task *t, const Image *img, char **args, int argc, int dir, void (*out)(const char *),
              const char **env, int nenv, const Task *parent) {
    release_task(t);
    task = t;
    vm_init();
    t->print = out;
    t->dir = dir;
    t->ppid = 1;
    t->umask = 022;
    t->console = SERVICE;
    for (int i = 0; i < CLI_COUNT; i++)
        if (t == processes + i)
            t->console = i;
    t->pid = !out ? 101 : t->console ? 101 + t->console : 100;
    domain_init(t, args, argc);
    // Only the embedded password verifier can start privileged on the console.
    if (!parent && argc &&
        ((t->console < CLI_COUNT && img == image_get("/bin/dosu")) ||
         (t == processes + PROCESSES - 1 && img == &images[0] && eq(args[0], "/bin/init"))))
        t->domain.uid = t->domain.gid = t->domain.groups[0] = 0;
    if (parent && parent != t && parent->pid && t != processes && out) {
        t->domain.uid = parent->domain.uid;
        t->domain.gid = parent->domain.gid;
    }
    copy(t->executable, img->path);
    if (argc > 0 && args[0][0] == '/' && image_get(args[0]) == img)
        copy(t->executable, args[0]);
    Loaded bin, ld = {0};
    int rc = load(img, 0x10000000, &bin);
    if (rc)
        return rc;
    if (bin.interp) {
        const Image *interp = image_get(bin.interp);
        if (!interp) {
            logline(fmt("Missing interpreter %s", bin.interp));
            return -2;
        }
        if ((rc = load(interp, 0x60000000, &ld)))
            return rc;
    }
    t->brk = t->brk_base = bin.end;
    U sp = STACK_TOP;
    U stacksize = (img == &images[1] ? 128 : 512) * 1024;
    t->stack_low = sp - stacksize;
    if (page_alloc(t->stack_low, stacksize, 3))
        return -12;
    U stack[2 * OB_EXEC_VECTOR_LIMIT + 48];
    int k = 0;
    stack[k++] = argc;
    if (argc + nenv > 2 * OB_EXEC_VECTOR_LIMIT)
        return -7;
    for (int i = 0; i < argc + nenv + 1; i++) {
        if (i == argc) {
            stack[k++] = 0;
            continue;
        }
        const char *s = i < argc ? args[i] : env[i - argc - 1];
        U n = strlen(s) + 1;
        sp -= n;
        if (to_user(sp, s, n))
            return -7;
        stack[k++] = sp;
    }
    stack[k++] = 0;
    U exec = sp - strlen(t->executable) - 1;
    to_user(exec, t->executable, sp - exec);
    sp = exec - 16;
    uint32_t random[4];
    for (int i = 0; i < 4; i++)
        if (!hardware_random(&random[i]))
            return -5;
    to_user(sp, random, 16);
    U aux[] = {3,  bin.phdr,
               4,  sizeof(Segment),
               5,  bin.count,
               6,  PAGE,
               7,  ld.base,
               8,  0,
               9,  bin.entry,
               11, t->domain.uid,
               12, t->domain.uid,
               13, t->domain.gid,
               14, t->domain.gid,
               17, 100,
               23, 0,
               25, sp,
               31, exec,
               0,  0};
    memcpy(stack + k, aux, sizeof aux);
    k += LEN(aux);
    sp = (sp - k * 8) & ~15ULL;
    if (to_user(sp, stack, k * 8))
        return -7;
    t->regs = (Frame){
        .ip = bin.interp ? ld.entry : bin.entry, .sp = sp, .flags = 0x202, .cs = 0x23, .ss = 0x1b};
    t->fp[0] = 0x7f;
    t->fp[1] = 3;
    t->fp[24] = 0x80;
    t->fp[25] = 0x1f;
    abi_files();
    t->state = TASK_RUN;
    return 0;
}

// Only verified model data is attached. No code from the wheel is loaded.
bool voice_unpack(byte *data, U n, const byte *src, U compressed) {
    if(nimages == MAX_IMAGES || !expand(data, n, src, compressed))return false;
    return true;
}
void voice_mount(const char *path, const byte *data, U len) {attach(path, data, data + len);}
