// The allocator and all DMA use low memory. Use only complete firmware
// RAM extents for model data. Never map the PCI hole as model memory.
#include "kernel/native.h"
struct __attribute__((packed)) Range {
    uint64_t base, len;
    uint32_t type;
};
extern struct Range ram_map[128];
extern uint32_t ram_size;
static uint64_t pd[24][512] __attribute__((aligned(4096)));
static bool available_ram(uint64_t base, uint64_t end) {
    bool ok = false;
    if (!ram_size || ram_size > sizeof ram_map || ram_size % 20)
        return false;
    for (unsigned i = 0; i < ram_size / 20; i++) {
        struct Range r = ram_map[i];
        uint64_t b = r.base + r.len;
        if (b < r.base)
            return false;
        if (r.type == 1 && r.base <= base && b >= end)
            ok = true;
        if (r.type != 1 && r.base < end && b > base)
            return false;
    }
    return ok;
}
void *model_region(uint64_t addr, uint64_t size) {
    uint64_t end = (addr + size + 0x1fffff) & ~0x1fffffULL;
    if ((addr & 0x1fffff) || addr < 0x40000000 || end <= addr || end > (28ULL << 30) ||
        !available_ram(addr, end))
        return NULL;
    if (end > (4ULL << 30)) {
        if (addr < (4ULL << 30))
            return NULL;
        uintptr_t cr3;
        asm volatile("mov %%cr3,%0" : "=r"(cr3));
        uint64_t *root = (uint64_t *)(cr3 & ~4095ULL);
        uint64_t *table = (uint64_t *)(root[0] & ~4095ULL);
        for (uint64_t p = addr; p < end; p += 0x200000) {
            int i = (p >> 30) - 4;
            pd[i][(p >> 21) & 511] = p | 0x83;
            table[4 + i] = (uintptr_t)pd[i] | 3;
        }
        asm volatile("mov %0,%%cr3" ::"r"(cr3) : "memory");
    }
    return (void *)(uintptr_t)addr;
}

// Firmware can place 64-bit PCI BARs above both RAM and the 512 GiB
// identity range. Reserve one supervisor-only virtual window at 128 GiB.
// Map only the requested pages, uncached, and reuse them on driver reset.
static uint64_t mmio_pd[512] __attribute__((aligned(4096)));
static uint64_t mmio_pt[512] __attribute__((aligned(4096)));
static unsigned mapped;
uintptr_t device_window(uint64_t addr, unsigned size) {
    if (!size || size > 65536 || addr >= (1ULL << 52) - size)
        return 0;
    if (addr + size <= (1ULL << 32))
        return addr;
    uint64_t start = addr & ~4095ULL, limit = (addr + size + 4095) & ~4095ULL;
    if (!ram_size || ram_size > sizeof ram_map || ram_size % 20)
        return 0;
    for (unsigned i = 0; i < ram_size / 20; i++) {
        struct Range r = ram_map[i];
        if (r.type == 1 && r.base < limit && r.base + r.len > start)
            return 0;
    }
    unsigned pages = (limit - start) >> 12, index;
    for (index = 0; index < mapped; index++) {
        unsigned j = 0;
        while (j < pages && index + j < mapped &&
               (mmio_pt[index + j] & ~4095ULL) == start + 4096 * j)
            j++;
        if (j == pages)
            break;
    }
    if (index == mapped) {
        if (mapped + pages > 512)
            return 0;
        uintptr_t cr3;
        asm volatile("mov %%cr3,%0" : "=r"(cr3));
        uint64_t *root = (uint64_t *)(cr3 & ~4095ULL);
        uint64_t *table = (uint64_t *)(root[0] & ~4095ULL);
        for (unsigned j = 0; j < pages; j++)
            mmio_pt[mapped++] = (start + 4096 * j) | 0x1b;
        mmio_pd[0] = (uintptr_t)mmio_pt | 3;
        table[128] = (uintptr_t)mmio_pd | 3;
        asm volatile("mov %0,%%cr3" ::"r"(cr3) : "memory");
    }
    return (128ULL << 30) + 4096 * index + (addr - start);
}

uint32_t high_ram_mb(void) {
    if (!ram_size || ram_size > sizeof ram_map || ram_size % 20)
        return 0;
    uint64_t bytes = 0;
    for (unsigned i = 0; i < ram_size / 20; i++) {
        struct Range r = ram_map[i];
        uint64_t end = r.base + r.len;
        if (r.type == 1 && end > r.base && end > (4ULL << 30))
            bytes += end - MAX(r.base, 4ULL << 30);
    }
    return MIN(bytes >> 20, 1048576ULL);
}
