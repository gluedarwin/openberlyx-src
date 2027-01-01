#define OB_EXEC_VECTOR_LIMIT 128
#ifndef OB_TASK_H
#define OB_TASK_H
#include "kernel/native.h"
#include <string.h>
typedef uint64_t U;
typedef unsigned char byte;
typedef struct {
    U r15, r14, r13, r12, r11, r10, r9, r8, bp, di, si, dx, cx, bx, ax, vector, error, ip, cs,
        flags, sp, ss;
} Frame;
enum {
    STACK_TOP = 0x7fff0000,
    STACK_MAX = 8 * 1024 * 1024,
    PAGE = 4096,
    PT_COUNT = 4, // only the roots, allocate leaf tables on demand
    PROCESSES = 12,
    CLI_COUNT = 5, // four terminal consoles and Luma
    SERVICE = CLI_COUNT,
    FD_COUNT = 64,
    MAX_IMAGES = 5120,
    USER_MIB = 208,
    RUST_SDK_BYTES = 570507668,
    OFFICE_SOURCE_BYTES = 30492754,
    PATH_MAX_OB = 384
};
typedef struct {
    char path[PATH_MAX_OB];
    const byte *data;
    U size;
} Image;
typedef struct {
    int node, flags, refs, channel, lock, fifo;
    U pos;
    const Image *image;
} File;
enum {
    TASK_EXIT,
    TASK_RUN,
    TASK_INPUT,
    TASK_UI,
    TASK_SLEEP,
    TASK_RETRY,
    TASK_ZOMBIE,
    TASK_VFORK,
    TASK_WEB,
    TASK_FUTEX,
    TASK_DONE
};
typedef struct {
    unsigned uid, gid, groups[32];
    int ngroups, pgid, sid, nice, policy, priority, ioprio, root, uts, mnt;
    bool no_privs;
    U limit[16][2];
    U alarm, interval;
    char name[16], cmdline[256];
    int cmdlen;
    U started, user_cycles;
} Domain;
// The address space, descriptors, dispositions and process credentials stay
// in Task. Only per-thread registers and blocking state change on dispatch.
enum { THREADS = 24 };
typedef struct {
    Frame regs;
    byte fp[512] __attribute__((aligned(16)));
    U fs, gs, mask, child_tid, robust, wake, deadline, prior_mask, alt[3], futex;
    int state, tid, rendezvous;
    bool suspended;
} Thread;
typedef struct Task {
    U table[PT_COUNT][512] __attribute__((aligned(4096)));
    int ntables;
    Thread threads[THREADS];
    int active_thread, workers;
    U futex;
    U signals[64][4], mask, umask, pending, alt[3];
    U fs, gs, brk, brk_base, hint, wake, stack_low;
    Frame regs;
    byte fp[512] __attribute__((aligned(16)));
    U cloexec, robust, child_tid, deadline, prior_mask;
    bool suspended, daemon;
    int rendezvous;
    int ppid, sig, vparent, vthread, console;
    Domain domain;
    U bytes_in, bytes_out;
    File *fd[FD_COUNT];
    int dir, state, status, pid, peak, pages;
    char executable[PATH_MAX_OB], line[256], input[512];
    int nline, ninput;
    void (*print)(const char *);
} Task;
U cpu_cycles(void), centiseconds(U), idle_time(void);
extern U all_user_cycles;
int tty_control(U, U);
bool tty_write(byte);
bool console_input(const Task *t);
unsigned user_free_kib(void), user_total_kib(void);
bool rust_memory(void);
long fetch_user(const char *, U, U, bool);
extern Task *task, processes[PROCESSES];
extern int cli_session;
extern unsigned tty_uid[], tty_gid[];
void socket_drop(File *f);
int socket_create(U, U, U);
int socket_pair(U, U, U, int *);
int socket_ready(File *f);
long socket_io(File *, U, U, bool, int, U, U);
long socket_call(File *, Frame *);
int fork_memory(Task *parent, Task *child);
void move_task(Task *dest, Task *src);
long process_call(Frame *r);
long thread_futex(Frame *r, U realtime);
int thread_id(void);
void thread_exit(int status);
int notify_task(Task *t, int n);
void deliver_signal(int fault, U addr);
long signal_call(Frame *r);
void processes_poll(void);
void close_all(Task *t);
int spawn_env(Task *t, const Image *img, char **args, int argc, int dir, void (*out)(const char *),
              const char **env, int nenv, const Task *parent);
extern Image images[MAX_IMAGES];
extern int nimages;
const Image *image_get(const char *);
int from_user(void *dst, U addr, U n);
int to_user(U addr, const void *src, U n);
int user_string(char *dst, U addr, int cap);
int page_alloc(U addr, U n, int perm);
bool page_fault(U);
int advise(U, U, U);
int protect(U addr, U n, int perm);
int unmap(U addr, U n);
long berlyx_utils_map(U addr, U n, int prot, int flags, int fd, U off);
void release_task(Task *t);
int spawn(Task *t, const Image *img, char **args, int argc, int dir, void (*out)(const char *));
void run_task(Task *t, int limit);
long berlyx_utils_call(Frame *r);
void out_text(Task *t);
void abi_files(void);
void images_init(void);
void gui_start(const char *path);
long gui_exchange(Frame *r);
void cli_key(int act, const char *text);
int cli_active(void);
void start_init(void);
Task *find_pid(int);
extern char hostnames[PROCESSES + 1][65];
void system_init(void);
void install_modules(void);
const char *module_status(void);
int module_io(U, U, bool);
long module_call(Frame *);
void domain_init(Task *, char **, int);
long system_call(Frame *);
int permitted(int id, int bits);
void update_proc(void);
void refresh_node(int);
int dynamic_write(int, U, U);
int namespace_root(int);
int namespace_parent(int);
int virtual_link(const char *, char *, int);
long mount_call(Frame *);
int resolve_name(int, const char *, int *, char *, bool);
long log_call(int, U, int);
void kernel_log(const char *);
int device_control(File *, U, U);
int device_io(File *, U, U, bool, U *);
int usb_scan(void);
U device_size(int);
int new_ram(int, const char *, unsigned, int);
int new_socket(int, int);
int socket_accept(File *, U, U, U);
extern bool ramfile[SLOTS];
extern char system_log[8192];
extern unsigned log_used;
unsigned describe_maps(Task *, char *, unsigned);
#endif
