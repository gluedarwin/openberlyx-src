// SPDX-License-Identifier: GPL-3.0-or-later
// Application-specific entry point for the two OpenBerlyx launch contexts.
// The build supplies the exact layout of one static, non-relocating musl app.
// No interpreters, relocations, search paths or arbitrary executables here.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/auxv.h>
#include <sys/random.h>
#include <time.h>
#include <unistd.h>

#ifndef ROOT
#define ROOT "/Home/.fix/"
#endif
struct region {
    uintptr_t start, size;
    int perm;
};
struct part {
    const char *leaf;
    uintptr_t dest;
    size_t size, packed;
};
#include "layout.h"
#define COUNT(a) (sizeof(a) / sizeof(*(a)))
typedef size_t (*decode_fn)(void *, size_t, const void *, size_t);

static void fail(const char *message) {
    fprintf(stderr, "BerlyxOffice: %s (%s)\n", message, strerror(errno));
    _exit(1);
}

static unsigned long now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000UL + ts.tv_nsec / 1000000;
}

// The compositor allows a finite amount of work per input event. During a
// long cold start on an emulated processor, request a continuation from the scheduler.
static int display[12];
static void progress(int percent) {
    struct {
        int kind, x, y, w, h, color, style;
        char text[120];
    } d[] = {{1, 0, 0, 2000, 1600, 0x152839, 0, ""},
             {2, 36, 36, 460, 44, 0xffffff, 3, "BerlyxOffice"},
             {1, 36, 102, 300, 6, 0x456070, 3, ""},
             {1, 36, 102, percent * 3, 6, 0x62d6be, 3, ""},
             {2, 36, 124, 520, 30, 0xe4edf2, 0, "Loading application…"}};
    if (syscall(0x4f42, d, COUNT(d), display, 71L, 0L) < 0)
        fail("display channel");
}

// Preserve the OS startup contract, including the calling user's identity.
// The musl runtime initializes its own TLS and never returns to this module.
static _Noreturn void enter(int argc, char **argv) {
    static uintptr_t stack[640] __attribute__((aligned(16)));
    static unsigned char random_bytes[16];
    if (getrandom(random_bytes, sizeof random_bytes, 0) != sizeof random_bytes)
        fail("random source");
    if (argc < 1 || argc > 128)
        fail("argument count");
    size_t n = 0;
    stack[n++] = argc;
    for (int i = 0; i < argc; i++)
        stack[n++] = (uintptr_t)argv[i];
    stack[n++] = 0;
    for (int i = 0; environ[i]; i++) {
        if (n >= COUNT(stack) - 48)
            fail("environment too large");
        stack[n++] = (uintptr_t)environ[i];
    }
    stack[n++] = 0;
    uintptr_t aux[] = {AT_PHDR,   BO_PHDR,
                       AT_PHENT,  56,
                       AT_PHNUM,  BO_PHNUM,
                       AT_PAGESZ, 4096,
                       AT_BASE,   0,
                       AT_ENTRY,  BO_ENTRY,
                       AT_UID,    getuid(),
                       AT_EUID,   geteuid(),
                       AT_GID,    getgid(),
                       AT_EGID,   getegid(),
                       AT_CLKTCK, 100,
                       AT_SECURE, getauxval(AT_SECURE),
                       AT_RANDOM, (uintptr_t)random_bytes,
                       AT_EXECFN, (uintptr_t)argv[0],
                       AT_NULL,   0};
    memcpy(stack + n, aux, sizeof aux);
    // Keep the current thread's growable stack. Place the short initial
    // vector below our live frame; all strings are still valid above it.
    uintptr_t *sp = __builtin_alloca(sizeof stack + 16);
    sp = (uintptr_t *)(((uintptr_t)sp + 15) & ~15UL);
    memcpy(sp, stack, sizeof stack);
    __asm__ volatile("mov %0, %%rsp; xor %%edx, %%edx; jmp *%1"
                     :
                     : "r"(sp), "r"((uintptr_t)BO_ENTRY)
                     : "rdx", "memory");
    __builtin_unreachable();
}

static _Noreturn void launch(int argc, char **argv, int window) {
    unsigned long then = now_ms();
    void *lib = dlopen("/usr/lib/libzstd.so.1", RTLD_NOW);
    if (!lib)
        lib = dlopen("libzstd.so.1", RTLD_NOW);
    if (!lib)
        fail("libzstd.so.1 is required");
    decode_fn decode = (decode_fn)dlsym(lib, "ZSTD_decompress");
    if (!decode)
        fail("ZSTD_decompress");
    for (size_t i = 0; i < COUNT(regions); i++) {
        const struct region *r = &regions[i];
        // Hint only. Never replace an existing mapping.
        for (size_t off = 0; off < r->size;) {
            size_t n = r->size - off;
            if (n > 1048576)
                n = 1048576;
            void *addr = (void *)(r->start + off);
            void *at = mmap(addr, n, PROT_READ | PROT_WRITE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
            if (at != addr)
                fail("application memory unavailable");
            off += n;
            if (window && now_ms() - then > 104) {
                progress(0);
                then = now_ms();
            }
        }
    }
    unsigned char *buf = malloc(2097152);
    if (!buf)
        fail("workspace");
    for (size_t i = 0; i < COUNT(parts); i++) {
        const struct part *p = &parts[i];
        int fd = open(p->leaf, O_RDONLY | O_CLOEXEC);
        if (fd < 0)
            fail(p->leaf);
        size_t n = 0;
        while (n < p->packed) {
            ssize_t got = read(fd, buf + n, p->packed - n);
            if (got <= 0)
                fail("incomplete package");
            n += got;
        }
        close(fd);
        size_t used = 0, written = 0;
        while (used < n) {
            uint32_t packed;
            if (n - used < 4 || written >= p->size)
                fail("bad frame header");
            memcpy(&packed, buf + used, 4);
            used += 4;
            if (!packed || packed > n - used)
                fail("bad frame length");
            size_t size = p->size - written;
            if (size > 262144)
                size = 262144;
            if (decode((void *)(p->dest + written), size, buf + used, packed) != size)
                fail("damaged package");
            used += packed;
            written += size;
            if (window && now_ms() - then > 104) {
                progress((100 * i + 100 * written / p->size) / COUNT(parts));
                then = now_ms();
            }
        }
        if (written != p->size)
            fail("missing frame");
    }
    free(buf);
    for (size_t i = 0; i < COUNT(regions); i++) {
        const struct region *r = &regions[i];
        if (mprotect((void *)r->start, r->size, r->perm))
            fail("segment permissions");
    }
    if (window && now_ms() - then > 40)
        progress(100);
    if (window) {
        char config[64];
        snprintf(config, sizeof config, "%d,%d,%d", display[1], display[2], display[6]);
        if (setenv("BO_DISPLAY", config, 1))
            fail("window size");
    }
    enter(argc, argv);
}

#ifdef GUI
// C module entry point accepted by LuaJIT package.loadlib. The Lua state
// remains owned by obgui. This app uses the same channel as gui/host.c.
int luaopen_berlyxoffice(void *state) {
    (void)state;
    progress(0);
    char *args[] = {ROOT "berlyxoffice", "--ob-window", NULL};
    launch(2, args, 1);
}
#else
int main(int argc, char **argv) { launch(argc, argv, 0); }
#endif
