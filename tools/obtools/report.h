#ifndef OB_REPORT_H
#define OB_REPORT_H
#include <stdint.h>
enum { OB_REPORT = 0x4f50, OB_CONTROL = 0x4f51 };
enum { OB_CHECK, OB_LINK, OB_USERS, OB_FILE };
typedef struct {
    int pid, fd;
    char name[384];
} OpenFile;
typedef struct {
    int pid, state, ppid, kib, fds;
    uint64_t in, out;
    char name[64];
} ProcessInfo;
typedef struct {
    uint32_t mem, available, slots, capacity, storage, diskWrites, pci[32], rx, tx;
    uint64_t uptime;
    char address[32], router[32], dns[32], status[48];
    ProcessInfo procs[512];
} Report;
#endif
