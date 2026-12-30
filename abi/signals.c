#include "internal.h"
#include <stddef.h>
// berlyx-utils x86-64 rt_sigframe through the 8-byte kernel signal mask.
// Segment selectors and privileged flag bits are always set by OB.
typedef struct {
    U flags, link, stack[3];
    U r8, r9, r10, r11, r12, r13, r14, r15, di, si, bp, bx, dx, ax, cx, sp, ip, eflags;
    U segments, error, trap, old, cr2, fp, reserved[8], mask;
} Context;
typedef struct {
    U restorer;
    Context uc;
    int info[32];
} SignalFrame;
_Static_assert(sizeof(Context) == 304, "x86_64 ucontext");
static U bit(int n) {
    return 1ULL << (n - 1);
}
static U allowed(U mask) {
    return mask & ~(bit(9) | bit(19));
}
static bool on_stack(U sp) {
    return task->alt[2] && sp >= task->alt[0] && sp - task->alt[0] < task->alt[2];
}
static void terminate(Task *t, int sig) {
    t->sig = sig;
    t->status = 128 + sig;
    t->state = TASK_EXIT;
}
int notify_task(Task *t, int n) {
    if (n < 0 || n > 64)
        return -22;
    if (!n)
        return 0;
    if (t->pid == 1 && (t->mask & bit(n))) {
        t->pending |= bit(n);
        return 0;
    }
    if (t->pid == 1 && t->signals[n - 1][0] < 2)
        return 0;
    if (n == 9) {
        terminate(t, n);
        return 0;
    }
    if (n == 19)
        return -38;
    U handler = t->signals[n - 1][0];
    if (handler == 1 || (!handler && (n == 17 || n == 18 || n == 23 || n == 28)))
        return 0;
    t->pending |= bit(n);
    if (!(t->mask & bit(n)) && (t->state == TASK_SLEEP || t->state == TASK_INPUT ||
                                t->state == TASK_RETRY || t->state == TASK_FUTEX)) {
        t->state = TASK_RUN;
        t->regs.ax = -4;
        t->deadline = 0;
    }
    return 0;
}
void deliver_signal(int fault, U addr) {
    Task *t = task;
    Frame *r = &t->regs;
    U set = t->pending & ~t->mask;
    if (!set && !fault)
        return;
    int n = fault ? fault : __builtin_ctzll(set) + 1;
    t->pending &= ~bit(n);
    U *a = t->signals[n - 1], flags = a[1];
    if (!fault && a[0] == 1)
        return;
    if (a[0] < 2 || a[0] >= 0x80000000 || !a[2] || (fault && (t->mask & bit(n)))) {
        terminate(t, n);
        return;
    }
    U sp = r->sp;
    if ((flags & 0x8000000) && !on_stack(sp) && t->alt[2])
        sp = t->alt[0] + t->alt[2];
    U fp = (sp - 128 - 512) & ~63ULL;
    U pos = ((fp - sizeof(SignalFrame)) & ~15ULL) - 8;
    SignalFrame sf = {.restorer = a[2]};
    Context *c = &sf.uc;
    memcpy(c->stack, t->alt, sizeof t->alt);
    c->stack[1] = t->alt[2] ? on_stack(r->sp) : 2;
    c->r8 = r->r8;
    c->r9 = r->r9;
    c->r10 = r->r10;
    c->r11 = r->r11;
    c->r12 = r->r12;
    c->r13 = r->r13;
    c->r14 = r->r14;
    c->r15 = r->r15;
    c->di = r->di;
    c->si = r->si;
    c->bp = r->bp;
    c->bx = r->bx;
    c->dx = r->dx;
    c->ax = r->ax;
    c->cx = r->cx;
    c->sp = r->sp;
    c->ip = r->ip;
    c->eflags = r->flags;
    c->segments = 0x1b000000000023ULL;
    c->error = r->error;
    c->trap = fault ? r->vector : 0;
    c->cr2 = addr;
    c->fp = fp;
    c->mask = c->old = t->suspended ? t->prior_mask : t->mask;
    t->suspended = false;
    sf.info[0] = n;
    if (fault) {
        sf.info[2] = (r->error & 1) ? 2 : 1;
        memcpy(sf.info + 4, &addr, 8);
    } else {
        sf.info[4] = t->pid;
        sf.info[5] = 1000;
    }
    if (to_user(fp, t->fp, 512) || to_user(pos, &sf, sizeof sf)) {
        terminate(t, 11);
        return;
    }
    t->mask = allowed(t->mask | a[3] | ((flags & 0x40000000) ? 0 : bit(n)));
    r->ip = a[0];
    r->sp = pos;
    r->di = n;
    r->si = pos + offsetof(SignalFrame, info);
    r->dx = pos + 8;
    r->ax = 0;
    r->flags = 0x202;
    if (flags & 0x80000000)
        a[0] = 0;
}
static long restore(Frame *r) {
    Context c;
    byte fp[512];
    if (from_user(&c, r->sp, sizeof c) || c.ip >= 0x80000000 || c.sp >= 0x80000000)
        goto invalid;
    if (c.fp) {
        if (from_user(fp, c.fp, 512))
            goto invalid;
        uint32_t mxcsr;
        memcpy(&mxcsr, fp + 24, 4);
        if (mxcsr & ~0xffbfU)
            goto invalid;
        memcpy(task->fp, fp, 512);
    }
    task->mask = allowed(c.mask);
    *r = (Frame){.r8 = c.r8,
                 .r9 = c.r9,
                 .r10 = c.r10,
                 .r11 = c.r11,
                 .r12 = c.r12,
                 .r13 = c.r13,
                 .r14 = c.r14,
                 .r15 = c.r15,
                 .di = c.di,
                 .si = c.si,
                 .bp = c.bp,
                 .bx = c.bx,
                 .dx = c.dx,
                 .cx = c.cx,
                 .sp = c.sp,
                 .ip = c.ip,
                 .flags = (c.eflags & 0xcd5) | 0x202,
                 .cs = 0x23,
                 .ss = 0x1b};
    return c.ax;
invalid:
    terminate(task, 11);
    return -14;
}
long signal_call(Frame *r) {
    U a = r->di, b = r->si, c = r->dx, d = r->r10;
    if (r->ax == 130 || r->ax == 34) {
        if (!task->suspended) {
            U mask = task->mask;
            if (r->ax == 130 && (b != 8 || from_user(&mask, a, 8)))
                return -14;
            task->suspended = true;
            task->prior_mask = task->mask;
            task->mask = allowed(mask);
        }
        if (!(task->pending & ~task->mask))
            task->state = TASK_RETRY;
        return -4;
    }
    if (r->ax == 128) {
        U set;
        if (d != 8 || from_user(&set, a, 8))
            return -22;
        U signals = set & task->pending;
        if (signals) {
            int sig = __builtin_ctzll(signals) + 1;
            int info[32] = {sig};
            if (b && to_user(b, info, sizeof info))
                return -14;
            task->pending &= ~bit(sig);
            task->deadline = 0;
            return sig;
        }
        if (c) {
            U ts[2];
            if (from_user(ts, c, 16))
                return -14;
            if (ts[1] >= 1000000000 || ts[0] > 0xffffffff)
                return -22;
            if (!task->deadline)
                task->deadline = ticks + ts[0] * 1000 + (ts[1] + 999999) / 1000000;
            if (ticks >= task->deadline) {
                task->deadline = 0;
                return -11;
            }
        }
        task->state = TASK_RETRY;
        return -11;
    }
    if (r->ax == 15)
        return restore(r);
    if (r->ax == 127) {
        U m = task->pending & task->mask;
        return b == 8 ? to_user(a, &m, 8) : -22;
    }
    if (r->ax == 131) {
        U alt[3];
        memcpy(alt, task->alt, sizeof alt);
        bool running = on_stack(r->sp);
        alt[1] = alt[2] ? running : 2;
        if (b && to_user(b, alt, sizeof alt))
            return -14;
        if (!a)
            return 0;
        if (running)
            return -1;
        if (from_user(alt, a, sizeof alt))
            return -14;
        if ((int)alt[1] == 2)
            memset(alt, 0, sizeof alt);
        else if ((int)alt[1] || alt[0] >= 0x80000000 || alt[2] > 0x80000000 - alt[0])
            return -22;
        else if (alt[2] < 2048)
            return -12;
        memcpy(task->alt, alt, sizeof alt);
        return 0;
    }
    if (d != 8)
        return -22;
    if (r->ax == 13) {
        if (a < 1 || a > 64 || a == 9 || a == 19)
            return -22;
        U new[4];
        if (b && from_user(new, b, 32))
            return -14;
        if (c && to_user(c, task->signals[a - 1], 32))
            return -14;
        if (b)
            memcpy(task->signals[a - 1], new, 32);
        return 0;
    }
    U mask;
    if (b && from_user(&mask, b, 8))
        return -14;
    if (c && to_user(c, &task->mask, 8))
        return -14;
    if (b) {
        if (a > 2)
            return -22;
        task->mask = allowed(a == 0 ? task->mask | mask : a == 1 ? task->mask & ~mask : mask);
    }
    return 0;
}
