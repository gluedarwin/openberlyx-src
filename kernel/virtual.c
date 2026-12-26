#include "kernel/native.h"
#include <cpuid.h>

// Bootstrap CPU only. Never program firmware lock bits or start a guest.
static uint32_t region[1024] __attribute__((aligned(4096)));
static const char *status = "Unavailable";
const char *virtualization(void) {
    return status;
}
extern int virt_insn(unsigned op, unsigned index, uint64_t *data);
static bool read_reg(unsigned id, uint64_t *v) {
    return virt_insn(0, id, v) == 0;
}
static bool write_reg(unsigned id, uint64_t v) {
    return virt_insn(1, id, &v) == 0;
}

static const char *intel(void) {
    uint64_t feature, basic, must0, may0, must4, may4, cr0, cr4;
    if (!read_reg(0x3a, &feature) || (feature & 5) != 5)
        return "VT-x unavailable in firmware";
    if (!read_reg(0x480, &basic) || (basic >> 50 & 15) != 6 || (basic >> 32 & 8191) > 4096 ||
        !read_reg(0x486, &must0) || !read_reg(0x487, &may0) || !read_reg(0x488, &must4) ||
        !read_reg(0x489, &may4))
        return "VT-x controls unavailable";
    asm volatile("mov %%cr0,%0; mov %%cr4,%1" : "=r"(cr0), "=r"(cr4));
    uint64_t enabled = cr4 | (1u << 13);
    if ((cr4 & (1u << 13)) || (cr0 & must0) != must0 || (cr0 & ~may0) ||
        (enabled & must4) != must4 || (enabled & ~may4))
        return "VT-x controls incompatible";
    region[0] = basic & 0x7fffffff;
    uint64_t address = (uintptr_t)region;
    if (virt_insn(2, 0, &enabled))
        return "VT-x blocked";
    if (!virt_insn(3, 0, &address))
        return "Intel VT-x active";
    virt_insn(2, 0, &cr4);
    return "VT-x initialization failed";
}

static const char *amd(void) {
    uint64_t vmcr, efer, old, check;
    unsigned a, b, c, d;
    if (!__get_cpuid(0x8000000a, &a, &b, &c, &d) || !b || !read_reg(0xc0010114, &vmcr) ||
        (vmcr & 16))
        return "AMD-V unavailable in firmware";
    if (!read_reg(0xc0000080, &efer) || (efer & 4096) || !read_reg(0xc0010117, &old))
        return "AMD-V controls unavailable";
    uint64_t addr = (uintptr_t)region;
    if (!write_reg(0xc0000080, efer | 4096))
        return "AMD-V blocked";
    if (read_reg(0xc0000080, &check) && (check & 4096) && write_reg(0xc0010117, addr) &&
        read_reg(0xc0010117, &check) && check == addr)
        return "AMD-V active";
    write_reg(0xc0010117, old);
    write_reg(0xc0000080, efer);
    return "AMD-V initialization failed";
}

void virt_probe(void) {
    unsigned a, b, c, d;
    if (__get_cpuid(0, &a, &b, &c, &d)) {
        if (b == 0x756e6547 && c == 0x6c65746e && d == 0x49656e69 &&
            __get_cpuid(1, &a, &b, &c, &d) && (c & (1 << 5)))
            status = intel();
        else if (b == 0x68747541 && c == 0x444d4163 && d == 0x69746e65 &&
                 __get_cpuid(0x80000001, &a, &b, &c, &d) && (c & 4))
            status = amd();
    }
    logline(fmt("Virtualization: %s", status));
}
