#include "internal.h"
#include <string.h>
// Address spaces share a page allocator, never a user mapping. The OB
// identity map is active during all C code, including copyin and copyout.
#define NX (1ULL << 63)
#define PHYS 0x000ffffffffff000ULL
#define LIMIT 0x80000000ULL
// Developer boots use a checked firmware extent outside the compiler image.
static int pool_pages = USER_MIB * 256;
static byte low[USER_MIB * 256][PAGE] __attribute__((aligned(PAGE)));
static byte (*arena)[PAGE] = low;
static byte initial_used[768 * 256], *used = initial_used;
void expand_app_memory(void) {
    if (extra_mib <= (unsigned)pool_pages / 256 + 2)
        return;
    // Keep one ownership byte per physical page in the extent itself.
    unsigned pages = extra_mib * 256;
    unsigned reserved = (pages + PAGE - 1) / PAGE;
    used = (byte *)user_extra;
    memset(used, 0, pages);
    arena = (void *)(user_extra + (U)reserved * PAGE);
    pool_pages = pages - reserved;
}
unsigned user_total_kib(void) { return pool_pages * 4; }
bool rust_memory(void) {
    extern void *model_region(U, U);
    void *pool = model_region(0x88000000ULL, sizeof initial_used * PAGE);
    if (!pool || task)
        return false;
    arena = pool;
    pool_pages = LEN(initial_used);
    return true;
}
// Boot tables take whole pages from the same verified arena as applications.
// They are permanently reserved and never appear in a user page table.
void *boot_array(size_t count, size_t width) {
    static unsigned first;
    size_t pages = (count * width + PAGE - 1) / PAGE;
    if (pages > pool_pages - first) {
        logline("Insufficient memory for process tables");
        for (;;) asm volatile("cli; hlt");
    }
    void *result = arena[first];
    memset(used + first, 1, pages);
    memset(result, 0, pages * PAGE);
    first += pages;
    return result;
}
static unsigned cursor;
int swap_used;
extern byte ramdisk[512][PAGE];
extern bool swap_active;
static byte occupied[512];
#define SWAPPED 512ULL
// Nonpresent entries retain U/S, R/W and NX. Bits 12..20 identify the
// backing slot. Page zero belongs to the mkswap header.
static int page_out(U *pte) {
    if (!swap_active || !pte || !(*pte & 1))
        return -22;
    int slot = 1;
    while (slot < 512 && occupied[slot])
        slot++;
    if (slot == 512)
        return -12;
    occupied[slot] = 1;
    swap_used++;
    U phys = *pte & PHYS;
    memcpy(ramdisk[slot], (void *)phys, PAGE);
    used[(phys - (U)arena) / PAGE] = 0;
    *pte = (*pte & (NX | 6)) | SWAPPED | ((U)slot << 12);
    return 0;
}
static int reserve(void) {
    for (int k = 0; k < pool_pages; k++) {
        if (!used[cursor]) {
            used[cursor] = 1;
            return cursor;
        }
        cursor = (cursor + 1) % pool_pages;
    }
    if (!swap_active || swap_used >= 511)
        return -1;
    // Prefer a page belonging to a sleeping terminal process.
    for (int i = 0; i < PROCESSES; i++) {
        Task *owner = processes + i;
        if (!owner->pid || owner == task || owner->state == TASK_RUN || !owner->ntables)
            continue;
        for (int j = 0; j < 1024; j++) {
            U pd = owner->table[2 + j / 512][j % 512];
            if (!pd || (pd & 128))
                continue;
            U *table = (U *)(pd & PHYS);
            for (int k = 0; k < 512; k++)
                if ((table[k] & 7) == 7) {
                    int index = ((table[k] & PHYS) - (U)arena) / PAGE;
                    if (page_out(&table[k]))
                        return -1;
                    used[index] = 1;
                    return index;
                }
        }
    }
    return -1;
}
static int restore_page(U *p) {
    if (!(*p & SWAPPED))
        return 0;
    int frame = reserve();
    if (frame < 0)
        return -12;
    int slot = (*p & PHYS) >> 12;
    memcpy(arena[frame], ramdisk[slot], PAGE);
    memset(ramdisk[slot], 0, PAGE);
    *p = (U)arena[frame] | (*p & (NX | 6)) | 1;
    occupied[slot] = 0;
    swap_used--;
    return 0;
}
Task *task;
extern byte gate_top[];
extern U exchange[];
static U *entry(U addr, bool make) {
    if (addr < 0x200000 || addr >= LIMIT)
        return NULL;
    U *tab = task->table[0];
    for (int shift = 39; shift > 12; shift -= 9) {
        U *e = &tab[(addr >> shift) & 511];
        if (!*e) {
            if (!make || shift != 21)
                return NULL;
            int frame = reserve();
            if (frame < 0)
                return NULL;
            memset(arena[frame], 0, PAGE);
            *e = (U)arena[frame] | 7;
        }
        if (*e & 128)
            return NULL;
        tab = (U *)(*e & PHYS);
    }
    return tab + ((addr >> 12) & 511);
}
static U bits(int perm) {
    return 1 | (perm ? 4 : 0) | ((perm & 2) ? 2 : 0) | ((perm & 4) ? 0 : NX);
}
static bool valid(U a, U n) {
    return !(a & 4095) && a >= 0x200000 && a < LIMIT && n && n <= (U)pool_pages * PAGE && n <= LIMIT - a;
}
static void free_page(U *p) {
    if (!p || !*p)
        return;
    if (*p & SWAPPED) {
        int slot = (*p & PHYS) >> 12;
        memset(ramdisk[slot], 0, PAGE);
        occupied[slot] = 0;
        swap_used--;
    } else
        used[((*p & PHYS) - (U)arena) / PAGE] = 0;
    *p = 0;
    task->pages--;
}
int unmap(U addr, U n) {
    if (!valid(addr, n))
        return -22;
    for (U i = 0; i < n; i += PAGE)
        free_page(entry(addr + i, false));
    if (addr >= 0x20000000 && addr < task->hint)
        task->hint = addr;
    return 0;
}
int protect(U addr, U n, int perm) {
    if (!valid(addr, n))
        return -22;
    for (U i = 0; i < n; i += PAGE) {
        U *p = entry(addr + i, false);
        if (!p || !*p)
            return -12;
        if (restore_page(p))
            return -12;
        *p = (*p & PHYS) | bits(perm);
    }
    return 0;
}
int page_alloc(U addr, U n, int perm) {
    if (!valid(addr, n))
        return -12;
    for (U i = 0; i < n; i += PAGE) {
        U *p = entry(addr + i, true);
        if (!p || *p) {
            if (i)
                unmap(addr, i);
            return -12;
        }
        int frame = reserve();
        if (frame < 0) {
            if (i)
                unmap(addr, i);
            return -12;
        }
        memset(arena[frame], 0, PAGE);
        *p = (U)arena[frame] | bits(perm);
        task->pages++;
        task->peak = MAX(task->peak, task->pages);
    }
    return 0;
}
static int transfer(U a, void *buf, U n, bool write, bool loader) {
    byte *p = buf;
    while (n) {
        U *e = entry(a, false);
        if (!e || !*e || (!loader && (!(*e & 4) || (write && !(*e & 2)))))
            return -14;
        if (restore_page(e))
            return -14;
        byte *at = (byte *)(*e & PHYS) + (a & 4095);
        U z = MIN(n, PAGE - (a & 4095));
        if (write)
            memcpy(at, p, z);
        else
            memcpy(p, at, z);
        n -= z;
        a += z;
        p += z;
    }
    return 0;
}
int to_user(U a, const void *p, U n) {
    return transfer(a, (void *)p, n, true, false);
}
int from_user(void *p, U a, U n) {
    return transfer(a, p, n, false, false);
}
int user_string(char *dst, U addr, int cap) {
    for (int i = 0; i < cap; i++) {
        if (from_user(dst + i, addr + i, 1))
            return -14;
        if (!dst[i])
            return 0;
    }
    return -36;
}
static bool available_at(U a, U n) {
    if (!valid(a, n))
        return false;
    for (U i = 0; i < n; i += PAGE) {
        U *p = entry(a + i, false);
        if (p && *p)
            return false;
    }
    return true;
}
long berlyx_utils_map(U addr, U n, int prot, int flags, int fd, U off) {
    if (!n || n > (U)pool_pages * PAGE || off % PAGE)
        return -22;
    const byte *src = NULL;
    U size = 0;
    if (!(flags & 32)) {
        if (fd < 0 || fd >= FD_COUNT || !task->fd[fd])
            return -9;
        File *f = task->fd[fd];
        if (f->image) {
            src = f->image->data;
            size = f->image->size;
        } else if (f->node >= 0 && nodes[f->node].kind == TEXT) {
            src = (byte *)files[f->node];
            size = nodes[f->node].len;
        } else
            return -19;
        if ((flags & 1) && (prot & 2))
            return -95;
    }
    n = (n + 4095) & ~4095ULL;
    if (flags & 16) {
        if (unmap(addr, n))
            return -22;
    } else if (!available_at(addr, n)) {
        if (flags & 0x100000)
            return -17;
        addr = task->hint;
        while (!available_at(addr, n)) {
            if (addr >= 0x74000000)
                return -12;
            addr += PAGE;
        }
        task->hint = addr + n;
    }
    if (page_alloc(addr, n, prot))
        return -12;
    if (src && off < size)
        transfer(addr, (void *)(src + off), MIN(n, size - off), true, true);
    return addr;
}
// musl realloc uses MREMAP_MAYMOVE for large anonymous allocations.
long resize_mapping(U addr, U old, U size, U flags) {
    if (!valid(addr, old) || !size || size > (U)pool_pages * PAGE || (flags & ~1ULL))
        return -22;
    old = (old + 4095) & ~4095ULL;
    size = (size + 4095) & ~4095ULL;
    U attrs = 0;
    for (U i = 0; i < old; i += PAGE) {
        U *p = entry(addr + i, false);
        if (!p || !*p || !(*p & 4))
            return -14;
        if (i && ((*p & (NX | 6)) != attrs))
            return -22;
        attrs = *p & (NX | 6);
    }
    if (size <= old) {
        if (size < old)
            unmap(addr + size, old - size);
        return addr;
    }
    int prot = 1 | (attrs & 2) | ((attrs & NX) ? 0 : 4);
    if (available_at(addr + old, size - old) && !page_alloc(addr + old, size - old, prot))
        return addr;
    if (!(flags & 1))
        return -12;
    long dst = berlyx_utils_map(0, size, prot, 34, -1, 0);
    if (dst < 0)
        return dst;
    for (U i = 0; i < old; i += PAGE) {
        U *src = entry(addr + i, false), *target = entry(dst + i, false);
        free_page(target);
        *target = *src;
        *src = 0;
    }
    if (addr >= 0x20000000 && addr < task->hint)
        task->hint = addr;
    return dst;
}
void release_task(Task *t) {
    Task *old = task;
    task = t;
    close_all(t);
    if (t->ntables)
        for (int j = 0; j < 2; j++) {
            U pd = t->table[1][j];
            if (!pd)
                continue;
            U *dirs = (U *)(pd & PHYS);
            for (int k = 0; k < 512; k++)
                if (dirs[k] && !(dirs[k] & 128)) {
                    U *pt = (U *)(dirs[k] & PHYS);
                    for (int l = 0; l < 512; l++)
                        free_page(pt + l);
                    used[((U)pt - (U)arena) / PAGE] = 0;
                }
        }
    memset(t, 0, sizeof *t);
    task = old;
}
void vm_init(void) {
    task->ntables = 4;
    task->table[0][0] = (U)task->table[1] | 7;
    task->table[1][0] = (U)task->table[2] | 7;
    task->table[1][1] = (U)task->table[3] | 7;
    task->table[2][0] = 0x83;
    extern byte gateway_begin[], gateway_end[];
    for (U p = (U)gateway_begin & ~0x1fffffULL; p < (U)gateway_end; p += 0x200000)
        task->table[2][p >> 21] = p | 0x83;
    task->hint = 0x20000000;
}
// Each child receives private frames. Only open file descriptions are shared.
int fork_memory(Task *src, Task *dst) {
    task = dst;
    vm_init();
    for (int j = 0; j < 2; j++)
        for (int k = 0; k < 512; k++) {
            U pd = src->table[j + 2][k];
            if (!pd || (pd & 128))
                continue;
            U *pt = (U *)(pd & PHYS);
            for (int l = 0; l < 512; l++)
                if (pt[l]) {
                    U va = ((U)j << 30) | ((U)k << 21) | (l << 12);
                    if (page_alloc(va, PAGE, 3)) {
                        task = src;
                        release_task(dst);
                        return -12;
                    }
                    U *pte = entry(va, false);
                    if (pt[l] & SWAPPED) {
                        memcpy((void *)(*pte & PHYS), ramdisk[(pt[l] & PHYS) >> 12], PAGE);
                        *pte = (*pte & PHYS) | (pt[l] & (NX | 6)) | 1;
                    } else {
                        memcpy((void *)(*pte & PHYS), (void *)(pt[l] & PHYS), PAGE);
                        *pte = (*pte & PHYS) | (pt[l] & ~PHYS);
                    }
                }
        }
    task = src;
    return 0;
}
// Install an already validated exec image and rebase its private table links.
void move_task(Task *dest, Task *src) {
    release_task(dest);
    memcpy(dest, src, sizeof *src);
    U delta = (U)dest - (U)src;
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 512; j++) {
            U *p = &dest->table[i][j];
            if (*p && !(*p & 128))
                *p += delta;
        }
    memset(src, 0, sizeof *src);
    task = dest;
}

unsigned user_free_kib(void) {
    unsigned pages = 0;
    for (int i = 0; i < pool_pages; i++)
        pages += !used[i];
    return pages * 4;
}
// Expose virtual runs and permissions only. Physical addresses stay private.
static void hexaddr(char *s, unsigned value) {
    for (int i = 7; i >= 0; i--) {
        s[i] = "0123456789abcdef"[value & 15];
        value >>= 4;
    }
    s[8] = 0;
}
unsigned describe_maps(Task *t, char *out, unsigned capacity) {
    unsigned used_bytes = 0, base = 0, end = 0;
    U flags = 0;
    for (int j = 0; j < 1024; j++) {
        U pd = t->table[2 + j / 512][j % 512];
        if (!pd || (pd & 128))
            continue;
        U *pt = (U *)(pd & PHYS);
        for (unsigned l = 0; l < 512; l++) {
            if (!pt[l])
                continue;
            unsigned va = ((unsigned)j << 21) | (l << 12);
            U next = pt[l] & (NX | 6);
            if (end && (next != flags || end != va)) {
                char a[9], b[9];
                hexaddr(a, base);
                hexaddr(b, end);
                const char *line =
                    fmt("%s-%s %s%s%sp 00000000 00:00 0\n", a, b, flags & 4 ? "r" : "-",
                        flags & 2 ? "w" : "-", flags & NX ? "-" : "x");
                if (used_bytes + strlen(line) + 1 >= capacity)
                    return used_bytes;
                strcpy(out + used_bytes, line);
                used_bytes += strlen(line);
                end = 0;
            }
            if (!end)
                base = va;
            flags = next;
            end = va + 4096;
        }
    }
    if (end) {
        char a[9], b[9];
        hexaddr(a, base);
        hexaddr(b, end);
        strcopy(out + used_bytes,
                fmt("%s-%s %s%s%sp 00000000 00:00 0\n", a, b, flags & 4 ? "r" : "-",
                    flags & 2 ? "w" : "-", flags & NX ? "-" : "x"),
                capacity - used_bytes);
        used_bytes += strlen(out + used_bytes);
    }
    return used_bytes;
}

bool page_fault(U address) {
    U *pte = entry(address, false);
    if (pte && (*pte & SWAPPED))
        return restore_page(pte) == 0;
    // Expand only on user, non-present data faults near the active stack.
    // Never replace existing mappings or grow through the lower guard.
    U base = address & ~(U)(PAGE - 1);
    U floor = STACK_TOP - MIN((U)STACK_MAX, task->domain.limit[3][0]);
    if ((task->regs.error & 21) != 4 || base < floor || base >= task->stack_low ||
        task->regs.sp > address + 128 || task->regs.sp < floor ||
        !available_at(base, task->stack_low - base) ||
        page_alloc(base, task->stack_low - base, 3))
        return false;
    task->stack_low = base;
    return true;
}
int advise(U addr, U n, U advice) {
    if (!valid(addr, n))
        return -22;
    if (advice == 21 && !swap_active)
        return -19;
    if (advice != 21 && advice != 4)
        return advice <= 3 || advice == 8 || advice == 14 || advice == 15 ? 0 : -22;
    for (U i = 0; i < n; i += PAGE) {
        U *pte = entry(addr + i, false);
        if (!pte || !*pte)
            return -12;
        if (advice == 21) {
            if (!(*pte & SWAPPED) && page_out(pte))
                return -12;
        } else {
            if (restore_page(pte))
                return -12;
            memset((void *)(*pte & PHYS), 0, PAGE);
        }
    }
    return 0;
}
