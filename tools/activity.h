#ifndef OB_ACTIVITY_H
#define OB_ACTIVITY_H
#include <stdint.h>
enum { OB_SNAPSHOT = 0x4f53, OB_END_TASK, OB_ROWS = 512 };
typedef struct {
    int pid, parent, uid, nice, background, killable, kib, cpu, fds, window;
    uint64_t start, cpu_cs, read, written;
    char name[44], state[12];
} Job;
typedef struct {
    uint64_t uptime;
    unsigned cpu, total, used, capacity, allocated, payload, video, vram, rx, tx, count;
    Job jobs[OB_ROWS];
} Activity;
#ifdef OB_KERNEL
void snapshot(Activity *, unsigned);
int stop_job(int, uint64_t, unsigned);
void sample_jobs(void);
unsigned scanout_kib(void);
unsigned vram_kib(void);
#endif
#endif
