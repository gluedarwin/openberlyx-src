#include "tools/obtools/report.h"
#define OB_KERNEL
#include "tools/activity.h"
extern long read_report(uint64_t, uint64_t);
#include "abi.h"
#include "desktop/draw.h"
#include "gui/channel.h"
#include "gui/web.h"
#include "internal.h"
#include "web.h"
extern long fs_call(Frame *);
extern long random_bytes(U, U);
static U seconds(void) {
    return rtc_seconds() + 946684800ULL + prefs.offset;
}
static long clock_value(U id, U dst, bool micro) {
    if (id > 7)
        return -22;
    clock_poll();
    U t[] = {id == 0 || id == 5 ? seconds() : ticks / 1000,
             (ticks % 1000) * (micro ? 1000 : 1000000)};
    return to_user(dst, t, sizeof t);
}
long berlyx_utils_call(Frame *r) {
    U a = r->di, b = r->si, c = r->dx, d = r->r10, e = r->r8, f = r->r9;
    extern bool page_restricted(void), page_allows(U);
    if (page_restricted() && !page_allows(r->ax) && !(r->ax == 9 && (d & 32)))
        return -1;
    switch (r->ax) {
    case 0x4f4256: { extern long speech_call(Frame *);return speech_call(r); }
    case PAGE_IO: {
        extern long page_call(Frame *);
        return page_call(r);
    }
    case OB_SNAPSHOT: {
        static Activity snap;
        if (b != sizeof snap)
            return -22;
        snapshot(&snap, task->domain.uid);
        return to_user(a, &snap, sizeof snap);
    }
    case OB_END_TASK:
        if (find_pid(task->pid) != task || a == (unsigned)task->pid)
            return -1;
        return stop_job(a, b, task->domain.uid);
    case 0x4f64: {
        extern long video_present(U, U, U, long);
        return video_present(a, b, c, d);
    }
    case 0x4f63: {
        extern long queue_lua(U);
        return queue_lua(a);
    }
    case 0x4f62: {
        extern void bixie_open(void);
        if (find_pid(task->pid) != task || task->daemon)
            return -1;
        bixie_open();
        return 0;
    }
    case 0x4f52: {
        if (task->active_thread)
            return -16;
        char name[128];
        if (user_string(name, a, sizeof name) || !*name)
            return -22;
        if (eq(name, "luma.obfix"))
            return fetch_user(
                "raw.githubusercontent.com/gluedarwin/openberlyx-src/OBports-pkgs/dist/luma.obfix",
                b, c, false);
        int separators = 0;
        const char *leaf = name;
        for (char *p = name; *p; p++) {
            if (*p == '/') {
                if (p == name || !p[1] || p[1] == '.' || p[1] == '/')
                    return -22;
                leaf = p + 1;
                separators++;
                continue;
            }
            if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                  (*p >= '0' && *p <= '9') || *p == '-' || *p == '.' || *p == '_' || *p == '+'))
                return -22;
        }
        if (separators == 1 && !strncmp(name, "berlyxoffice/", 13) &&
            (eq(leaf, "berlyxoffice") || eq(leaf, "office-native.so") || eq(leaf, "office.lua") ||
             (strlen(leaf) == 9 && !strncmp(leaf, "bo-", 3) && leaf[3] >= '0' && leaf[3] <= '9' &&
              leaf[4] >= '0' && leaf[4] <= '9' && eq(leaf + 5, ".zst"))))
            return fetch_user(fmt("raw.githubusercontent.com/gluedarwin/openberlyx-src/"
                                  "OBports-pkgs/dist/berlyxoffice/%s", leaf), b, c, false);
        bool recipe = separators == 2 && (eq(leaf, "Makefile") || eq(leaf, "distinfo"));
        bool patch = separators == 3 && leaf - name >= 9 && !strncmp(leaf - 9, "/patches/", 9) &&
                     !strncmp(leaf, "patch-", 6);
        if (*name == '.' || (separators && !recipe && !patch))
            return -22;
        const char *url = separators ? fmt("raw.githubusercontent.com/NetBSD/pkgsrc/trunk/%s", name)
                                     : fmt("cdn.netbsd.org/pub/pkgsrc/distfiles/%s", name);
        return fetch_user(url, b, c, false);
    }
    case OB_CONTROL: {
        extern long control(U, U, U);
        return control(a, b, c);
    }
    case OB_REPORT:
        return read_report(a, b);
    case 9:
        return berlyx_utils_map(a, b, c, d, e, f);
    case 10:
        return protect(a, b, c);
    case 11:
        return unmap(a, b);
    case 12: {
        if (a < task->brk_base || a > task->brk_base + 16 * 1024 * 1024)
            return task->brk;
        U old = (task->brk + 4095) & ~4095ULL, next = (a + 4095) & ~4095ULL;
        if (old < next && page_alloc(old, next - old, 3))
            return task->brk;
        if (old > next)
            unmap(next, old - next);
        task->brk = a;
        return a;
    }
    case 13:
    case 14:
    case 15:
    case 130:
    case 128:
    case 34:
    case 127:
    case 131:
        return signal_call(r);
    case 24:
        return 0;
    case 25: {
        extern long resize_mapping(U, U, U, U);
        return resize_mapping(a, b, c, d);
    }
    case 28:
        return advise(a, b, c);
    case 35:
    case 230: {
        U ts[2];
        if (from_user(ts, r->ax == 35 ? a : c, sizeof ts))
            return -14;
        if (ts[1] >= 1000000000 || ts[0] > 0xffffffff)
            return -22;
        clock_poll();
        U delay = ts[0] * 1000 + (ts[1] + 999999) / 1000000;
        if (r->ax == 230 && (b & 1)) {
            U base = a ? ticks : seconds() * 1000 + ticks % 1000;
            delay = delay > base ? delay - base : 0;
        }
        task->wake = ticks + delay;
        if (delay)
            task->state = TASK_SLEEP;
        return 0;
    }
    case 39:
        return task->pid;
    case 186:
        return thread_id();
    case 218:
        task->child_tid = a;
        return thread_id();
    case 273:
        if (b != 24)
            return -22;
        task->robust = a;
        return 0;
    case 274: {
        U n = 24;
        if (a && a != (U)task->pid)
            return -3;
        return to_user(b, &task->robust, 8) || to_user(c, &n, 8) ? -14 : 0;
    }
    case 56:
    case 57:
    case 58:
    case 59:
    case 61:
    case 62:
    case 200:
    case 234:
        return process_call(r);
    case 60:
        thread_exit(a & 255);
        return 0;
    case 231:
        task->status = a & 255;
        task->state = TASK_EXIT;
        return 0;
    case 63: {
        char data[6][65] = {"berlyx-utils",   "openberlyx", "5.15.0-ob",
                            "OpenBerlyx ABI", "x86_64",     "local"};
        copy(data[1], hostnames[task->domain.uts]);
        return to_user(a, data, sizeof data);
    }
    case 95: {
        U m = task->umask;
        task->umask = a & 0777;
        return m;
    }
    case 96:
        return a ? clock_value(0, a, true) : 0;

    case 99: {
        U info[14] = {ticks / 1000, 0, 0, 0, user_total_kib() * 1024, user_free_kib() * 1024};
        info[10] = 1;
        ((uint32_t *)info)[26] = 1;
        return to_user(a, info, sizeof info);
    }
    case 110:
        return task->ppid;
    case 158:
        if (a == 0x1002 || a == 0x1001) {
            if (b >= 0x80000000)
                return -1;
            *(a == 0x1002 ? &task->fs : &task->gs) = b;
            return 0;
        }
        if (a == 0x1003 || a == 0x1004)
            return to_user(b, a == 0x1003 ? &task->fs : &task->gs, 8);
        return -22;
    case 201: {
        U sec = seconds();
        return a && to_user(a, &sec, 8) ? -14 : (long)sec;
    }
    case 202:
        return thread_futex(r, (b & 256) ? seconds() : 0);
    case 324:
        // Single-core scheduling. No sibling executes across this barrier.
        if (b || (a && a != 8 && a != 16))
            return -22;
        if (!a)
            return 8 | 16;
        asm volatile("mfence" ::: "memory");
        return 0;
    case 204: {
        U mask = 1;
        if (b < 8)
            return -22;
        return to_user(c, &mask, 8) ? -14 : 8;
    }
    case 228:
        return clock_value(a, b, false);
    case 229: {
        U res[2] = {0, 1000000};
        return b ? to_user(b, res, 16) : 0;
    }

    case 318:
        return random_bytes(a, b);
    case OB_MEASURE: {
        char s[256];
        if (b > 4)
            return -22;
        int rc = user_string(s, a, sizeof s);
        return rc ? rc : string_width(b, s);
    }
    case OB_LUMA_LOG:
        return luma_output(a, b);
    case OB_PRESENT:
        return gui_exchange(r);
    default:
        return system_call(r);
    }
}

// A blocked process owns only a PID and a user-space range. Re-resolve
// both after I/O so exit, signals and PID slot reuse cannot corrupt memory.
static int waiting;
static U out_addr, out_limit;
static bool resource;
static void resume_fetch(bool ok) {
    Task *saved = task, *p = find_pid(waiting);
    if (!p || p->state != TASK_WEB)
        return;
    task = p;
    long rc = -5;
    if (ok) {
        if (resource && (web_size < 1 || web_size > 2097152))
            rc = -1;
        else if ((U)web_size > out_limit)
            rc = -27;
        else
            rc = to_user(out_addr, web_body, web_size) ? -14 : web_size;
    }
    p->regs.ax = rc;
    p->state = TASK_RUN;
    task = saved;
}
long fetch_user(const char *url, U addr, U length, bool page) {
    if (!web_start(url, page, NULL, 0, resume_fetch))
        return -16;
    waiting = task->pid;
    resource = page;
    out_addr = addr;
    out_limit = length;
    task->state = TASK_WEB;
    return 0;
}
