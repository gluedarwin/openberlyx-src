#include "activity.h"
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <termios.h>
#include <unistd.h>

static int sort = 'c', reverse, selected = -1;
static uint64_t started;
static int compare(const void *a, const void *b) {
    const Job *x = a, *y = b;
    uint64_t u = sort == 'm'   ? (unsigned)x->kib
                 : sort == 'p' ? (unsigned)x->pid
                 : sort == 'i' ? x->read + x->written
                 : sort == 't' ? x->cpu_cs
                               : (unsigned)x->cpu;
    uint64_t v = sort == 'm'   ? (unsigned)y->kib
                 : sort == 'p' ? (unsigned)y->pid
                 : sort == 'i' ? y->read + y->written
                 : sort == 't' ? y->cpu_cs
                               : (unsigned)y->cpu;
    return (reverse ? -1 : 1) * (u != v ? (u < v ? 1 : -1) : x->pid - y->pid);
}
static void mib(unsigned n) {
    printf("%u.%u", n / 1024, (n % 1024) * 10 / 1024);
}
int main(int argc, char **argv) {
    int opt, batch = 0, limit = -1, delay = 1, filter = 0;
    while ((opt = getopt(argc, argv, "bn:d:p:s:h")) != -1) {
        if (opt == 'b')
            batch = 1;
        else if (opt == 'n' && atoi(optarg) > 0)
            limit = atoi(optarg);
        else if (opt == 'd' && atoi(optarg) > 0 && atoi(optarg) <= 3600)
            delay = atoi(optarg);
        else if (opt == 'p' && atoi(optarg) > 0)
            filter = atoi(optarg);
        else if (opt == 's' && *optarg && strchr("cmpit", *optarg))
            sort = *optarg;
        else {
            puts("obtop [-b] [-n samples] [-d seconds] [-p PID] [-s c|m|p|i|t]");
            return opt != 'h';
        }
    }
    struct termios orig, raw;
    struct winsize dims = {.ws_row = 20};
    if (!batch && tcgetattr(0, &orig) == 0) {
        raw = orig;
        raw.c_lflag &= ~(ECHO | ICANON);
        if (tcsetattr(0, TCSANOW, &raw))
            return 1;
        ioctl(0, TIOCGWINSZ, &dims);
    } else
        batch = 1;
    int confirm = 0, detail = 0, rc = 0;
    const char *msg = "";
    for (;;) {
        Activity s;
        if (syscall(OB_SNAPSHOT, &s, sizeof s) < 0) {
            rc = 1;
            break;
        }
        if (!batch)
            printf("\033[2J\033[H");
        unsigned running = 0;
        for (unsigned i = 0; i < s.count; i++)
            running += !strcmp(s.jobs[i].state, "Running");
        printf("obtop  up %llus  %u tasks, %u running   CPU %u%%   VRAM ",
               (unsigned long long)s.uptime / 1000, s.count, running, s.cpu);
        mib(s.video);
        if (s.vram >= s.video && s.vram)
            printf("/%u MiB %u%%\n", s.vram / 1024, s.video * 100 / s.vram);
        else
            puts(" MiB scanout");
        printf("RAM ");
        mib(s.used);
        printf("/%u MiB %u%%     Storage ", s.total / 1024, 100 * s.used / (s.total ? s.total : 1));
        mib(s.allocated);
        printf("/");
        mib(s.capacity);
        printf(" MiB %u%%    sort %c\n", s.capacity ? s.allocated * 100 / s.capacity : 0, sort);
        qsort(s.jobs, s.count, sizeof(Job), compare);
        int pos = -1, n = 0;
        for (unsigned i = 0; i < s.count; i++) {
            Job job = s.jobs[i];
            if (filter && job.pid != filter)
                continue;
            if (job.pid == selected && started == job.start)
                pos = n;
            s.jobs[n++] = job;
        }
        if (pos < 0) {
            pos = 0;
            confirm = 0;
        }
        int rows = batch ? n : (dims.ws_row > 8 ? dims.ws_row - 7 : 1);
        printf("     PID   UID  NI  STATE     CPU%%    KiB  TIME(s)  %s\n",
               detail ? "READ B    WRITE B   FD" : "COMMAND");
        int start = pos >= rows ? pos - rows + 1 : 0;
        for (int i = start; i < n && i < start + rows; i++) {
            Job *j = s.jobs + i;
            printf("%c%7d %5d %3d  %-9s %3d %7d %7llu  ", i == pos && !batch ? '>' : ' ', j->pid,
                   j->uid, j->nice, j->state, j->cpu, j->kib, (unsigned long long)j->cpu_cs / 100);
            if (detail)
                printf("%8llu %9llu %3d\n", (unsigned long long)j->read,
                       (unsigned long long)j->written, j->fds);
            else
                printf("%.23s\n", j->name);
        }
        if (!batch) {
            printf("\n%s\n",
                   confirm ? "Force terminate selected process?  y confirms, any other key cancels"
                   : *msg  ? msg
                           : "Up/down select   c CPU   m RAM   i I/O   t time   p PID   r reverse");
            printf("k kill   [ ] nice   v I/O view   +/- interval (%ds)   q quit", delay);
        }
        fflush(stdout);
        if (limit > 0 && !--limit)
            break;
        if (batch) {
            sleep(delay);
            continue;
        }
        Job *j = s.jobs + pos;
        selected = n ? j->pid : -1;
        started = n ? j->start : 0;
        struct pollfd fd = {0, POLLIN, 0};
        if (poll(&fd, 1, delay * 1000) <= 0)
            continue;
        char keys[16];
        int len = read(0, keys, sizeof keys);
        if (len <= 0)
            break;
        int k = keys[len - 1];
        if (k == 'q' || k == 27)
            break;
        msg = "";
        if (confirm) {
            if (k == 'y' && n)
                msg = syscall(OB_END_TASK, selected, started) ? "Cannot end task"
                                                              : "Process terminated";
            confirm = 0;
        } else if (k == 'k' && n) {
            if (j->killable && selected != getpid())
                confirm = 1;
            else
                msg = "Protected task";
        } else if (k == 'v')
            detail = !detail;
        else if (k == 'r')
            reverse = !reverse;
        else if (k == '+' && delay < 3600)
            delay++;
        else if (k == '-' && delay > 1)
            delay--;
        else if (k && strchr("cmpit", k))
            sort = k;
        else if ((k == '[' || k == ']') && n)
            msg = setpriority(PRIO_PROCESS, selected, j->nice + (k == ']' ? 1 : -1))
                      ? "Priority change denied"
                      : "Priority updated";
        else if ((k == 'A' && pos > 0) || (k == 'B' && pos + 1 < n)) {
            j = s.jobs + pos + (k == 'A' ? -1 : 1);
            selected = j->pid;
            started = j->start;
        }
    }
    if (!batch)
        tcsetattr(0, TCSANOW, &orig);
    return rc;
}
