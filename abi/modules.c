#include "internal.h"
#include <elf.h>
extern const byte module_full[], module_end[];
extern int dev;
static int (*driver)(byte *, int, int);
static int device = -1;
static unsigned size(void) {
    return module_end - module_full;
}
static unsigned refs(void) {
    unsigned count = 0;
    if (device < 0)
        return 0;
    for (int i = 0; i < PROCESSES; i++)
        for (int j = 0; j < FD_COUNT; j++) {
            File *f = processes[i].fd[j];
            if (f && f->node == device)
                count++;
        }
    return count;
}
void install_modules(void) {
    int lib = new_ram(ROOT, "lib", 0040755, 0);
    int base = new_ram(lib, "modules", 0040755, 0);
    int dir = new_ram(base, "5.15.0-ob", 0040755, 0);
    int file = new_ram(dir, "full.ko", 0100444, 0);
    if (file < 0 || size() >= SIZE)
        return;
    write_bytes(file, (const char *)module_full, size());
    file = new_ram(dir, "modules.dep", 0100644, 0);
    if (file >= 0)
        write_file(file, "full.ko:\n");
}
const char *module_status(void) {
    return driver ? fmt("full %d %d - Live 0x00000000\n", size(), refs()) : "";
}
// Use only the kernel's immutable built-in allowlist. Neither a user buffer
// nor a mutable volume is ever a kernel instruction source.
static int register_module(const byte *image, U len) {
    if (len != size() || memcmp(image, module_full, len))
        return -8;
    if (driver)
        return -17;
    const Elf64_Ehdr *eh = (const void *)module_full;
    if (eh->e_machine != EM_X86_64 || eh->e_type != ET_REL ||
        eh->e_shentsize != sizeof(Elf64_Shdr) || eh->e_shstrndx >= eh->e_shnum ||
        eh->e_shoff > len || eh->e_shnum * sizeof(Elf64_Shdr) > len - eh->e_shoff)
        return -8;
    const Elf64_Shdr *sections = (const void *)(module_full + eh->e_shoff);
    const Elf64_Shdr *names = sections + eh->e_shstrndx;
    if (names->sh_offset > len || names->sh_size > len - names->sh_offset)
        return -8;
    for (int i = 0; i < eh->e_shnum; i++) {
        const Elf64_Shdr *s = sections + i;
        if (!(s->sh_flags & SHF_EXECINSTR) || s->sh_name + sizeof(".obdriver") > names->sh_size)
            continue;
        if (memcmp(module_full + names->sh_offset + s->sh_name, ".obdriver", sizeof(".obdriver")))
            continue;
        if (!s->sh_size || s->sh_offset > len || s->sh_size > len - s->sh_offset)
            return -8;
        device = new_ram(dev, "full", 0020666, 0x107);
        if (device < 0)
            return -28;
        driver = (void *)(module_full + s->sh_offset);
        logline("Loaded OB module full");
        return 0;
    }
    return -8;
}
long module_call(Frame *r) {
    if (task->domain.uid || task->domain.no_privs)
        return -1;
    U a = r->di;
    if (r->ax == 176) {
        char name[64];
        if (user_string(name, a, sizeof name))
            return -14;
        if (!driver || !eq(name, "full"))
            return -2;
        if (refs())
            return -16;
        driver = NULL;
        nodes[device].kind = 0;
        device = -1;
        logline("Unloaded OB module full");
        return 0;
    }
    if (r->ax == 313) {
        if (a >= FD_COUNT || !task->fd[a])
            return -9;
        if (r->dx)
            return -22;
        int n = task->fd[a]->node;
        if (n < FIRST || nodes[n].kind != TEXT)
            return -8;
        return register_module((const byte *)files[n], nodes[n].len);
    }
    static byte input[SIZE];
    if (r->si >= SIZE)
        return -8;
    if (from_user(input, a, r->si))
        return -14;
    return register_module(input, r->si);
}
int module_io(U addr, U n, bool write) {
    if (!driver)
        return -19;
    byte buffer[4096];
    int count = driver(buffer, MIN(n, sizeof buffer), write);
    if (count < 0)
        return count;
    return !write && to_user(addr, buffer, count) ? -14 : count;
}
