#include "abi.h"
#include "internal.h"
extern Frame exchange;
extern U trap_addresses[], gate_top[];
extern void sys_entry(void), abi_step(U, void *);
extern void *gate_fp;
typedef struct {
    uint16_t size;
    U address;
} __attribute__((packed)) Desc;
extern Desc guest_idt;
#define GATE __attribute__((section(".paging"), aligned(16)))
static U gdt[7] GATE, idt[66] GATE;
static byte tss[104] GATE;
static U rdmsr(unsigned id) {
    uint32_t lo, hi;
    asm volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(id));
    return lo | ((U)hi << 32);
}
static void wrmsr(unsigned id, U v) {
    asm volatile("wrmsr" ::"c"(id), "a"((unsigned)v), "d"((unsigned)(v >> 32)) : "memory");
}
void abi_init(void) {
    memset(tss, 0, sizeof tss);
    U base = (U)tss, top = (U)gate_top;
    memcpy(tss + 4, &top, 8);
    tss[102] = sizeof tss;
    gdt[0] = 0;
    gdt[1] = 0x00af9b000000ffffULL;
    gdt[2] = 0x00cf93000000ffffULL;
    gdt[3] = 0x00cff3000000ffffULL;
    gdt[4] = 0x00affb000000ffffULL;
    gdt[5] = 103 | ((base & 0xffffff) << 16) | (0x89ULL << 40) | ((base >> 24 & 255) << 56);
    gdt[6] = base >> 32;
    Desc gd = {sizeof gdt - 1, (U)gdt};
    asm volatile("lgdt %0; ltr %w1" ::"m"(gd), "r"(40) : "memory");
    for (int i = 0; i < 33; i++) {
        U a = trap_addresses[i];
        idt[2 * i] = (a & 65535) | (8 << 16) | (0x8eULL << 40) | ((a >> 16 & 65535) << 48);
        idt[2 * i + 1] = a >> 32;
    }
    guest_idt = (Desc){sizeof idt - 1, (U)idt};
    wrmsr(0xc0000081, ((U)8 << 32) | ((U)16 << 48));
    wrmsr(0xc0000082, (U)sys_entry);
    wrmsr(0xc0000084, 0x47700);
    wrmsr(0xc0000080, rdmsr(0xc0000080) | 0x801);
    images_init();
    extern void expand_app_memory(void);
    expand_app_memory();
    extern void allocate_process(void);
    allocate_process();
    extern void allocate_system(void);
    allocate_system();
    extern void allocate_mounts(void);
    allocate_mounts();
    extern void allocate_proc(void);
    allocate_proc();
    extern void allocate_files(void);
    allocate_files();
    extern void allocate_activity(void);
    allocate_activity();
    extern void allocate_command(void);
    allocate_command();
    extern void allocate_tty(void);
    allocate_tty();
    extern void allocate_sessions(void);
    allocate_sessions();

    system_init();
    install_modules();
    start_init();
    logline("OB berlyx-utils ABI ready");
}
U all_user_cycles;
static void step(Task *t) {
    exchange = t->regs;
    gate_fp = t->fp;
    wrmsr(0xc0000100, t->fs);
    wrmsr(0xc0000101, t->gs);
    U before = cpu_cycles();
    abi_step((U)t->table, t->fp);
    U elapsed = cpu_cycles() - before;
    t->domain.user_cycles += elapsed;
    all_user_cycles += elapsed;
    t->fs = rdmsr(0xc0000100);
    t->gs = rdmsr(0xc0000101);
    wrmsr(0xc0000100, 0);
    wrmsr(0xc0000101, 0);
    t->regs = exchange;
}
void run_task(Task *t, int limit) {
    task = t;
    clock_poll();
    U end = ticks + limit;
    for (int calls = 0; t->state == TASK_RUN; calls++) {
        if (t->pending)
            deliver_signal(0, 0);
        if (t->state != TASK_RUN)
            break;
        if (t->regs.sp >= 0x80000000 || t->regs.ip >= 0x80000000) {
            t->status = 139;
            t->sig = 11;
            t->state = TASK_EXIT;
            break;
        }
        step(t);
        Frame *r = &t->regs;
        if (r->vector == 32) {
            outb(0x20, 0x20);
            input_buffer();
        } else if (r->vector == 256) {
            long rc = berlyx_utils_call(r);
            if (rc == -38)
                logline(fmt("berlyx-utils syscall %d unavailable", (int)r->ax));
            if (t->state != TASK_INPUT && t->state != TASK_RETRY)
                r->ax = rc;
        } else {

            U addr = r->ip;
            if (r->vector == 14)
                asm volatile("mov %%cr2,%0" : "=r"(addr));
            if (r->vector == 14 && page_fault(addr))
                continue;
            logline(fmt("ELF fault %d at %d error %d", (int)r->vector, (int)r->ip, (int)r->error));
            deliver_signal(r->vector == 6 ? 4 : r->vector == 0 ? 8 : r->vector == 3 ? 5 : 11, addr);
            if (t->state == TASK_EXIT)
                break;
        }
        if (r->vector == 32 || !(calls % 32)) {
            clock_poll();
            if (ticks >= end)
                break;
        }
    }
}
