#ifndef OB_WORK_H
#define OB_WORK_H
#include "kernel/native.h"
typedef struct {
    uintptr_t *caller, *worker;
    uintptr_t stack[16384] __attribute__((aligned(16)));
} Work;
extern void switch_stack(uintptr_t **old, uintptr_t *next);
static inline void work_start(Work *w, void (*entry)(void)) {
    w->worker = w->stack + LEN(w->stack) - 8;
    for (int i = 0; i < 6; i++)
        w->worker[i] = 0;
    w->worker[6] = (uintptr_t)entry;
    w->worker[7] = 0;
}
static inline void work_resume(Work *w) {
    switch_stack(&w->caller, w->worker);
}
static inline void work_yield(Work *w) {
    switch_stack(&w->worker, w->caller);
}
#endif
