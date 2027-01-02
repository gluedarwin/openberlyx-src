#include "abi.h"
#include "desktop/apps.h"
#include "internal.h"
// Console IDs remain stable when the shell closes or rearranges tabs.
int cli_session;
#define cli processes[cli_session]
static Image local;
static struct {
    char lines[8][256];
    int first, count;
} *queues;
void allocate_command(void) {
    queues = boot_array(CLI_COUNT, sizeof *queues);
}
#define queued queues[cli_session].lines
#define head queues[cli_session].first
#define pending queues[cli_session].count
static void input(void) {
    if (!pending)
        return;
    for (int i = 0; i < PROCESSES; i++) {
        Task *t = processes + i;
        if (t->console != cli_session || t->state != TASK_INPUT)
            continue;
        copy(t->input, queued[head]);
        add(t->input, "\n");
        t->ninput = strlen(t->input);
        head = (head + 1) % LEN(queued);
        pending--;
        t->state = TASK_RETRY;
        break;
    }
}
int cli_active(void) {
    return cli.state != TASK_EXIT;
}
static int split(char *s, char **v) {
    int count = 0;
    while (*s) {
        while (*s == ' ')
            s++;
        if (!*s)
            break;
        if (count == 48)
            return -1;
        char *out = s, quote = 0;
        v[count++] = out;
        while (*s && (quote || *s != ' ')) {
            if (*s == quote)
                quote = 0;
            else if (!quote && (*s == '"' || *s == 39))
                quote = *s;
            else {
                if (*s == 92 && s[1] && quote != 39)
                    s++;
                *out++ = *s;
            }
            s++;
        }
        if (quote)
            return -1;
        if (*s)
            s++;
        *out = 0;
    }
    return count;
}
static void finish(void) {
    if (!cli.pid || cli.state != TASK_EXIT)
        return;
    tty_reset();
    video_done();
    if (cli.nline)
        out_text(&cli);
    if (cli.status)
        cli.print(fmt("berlyx-utils exit %d", cli.status));
    logline(fmt("ELF exit %d, peak %d KiB", cli.status, cli.peak * 4));
    for (int i = CLI_COUNT; i < PROCESSES; i++) {
        Task *t = processes + i;
        if (!t->pid || t->console != cli_session)
            continue;
        if ((t->daemon ||
             (!cli.status && t->domain.sid != cli.domain.sid && t->state != TASK_ZOMBIE)) &&
            t->state != TASK_EXIT) {
            t->daemon = true;
            t->console = SERVICE;
            t->print = logline;
            if (t->ppid == cli.pid)
                t->ppid = 1;
        } else
            release_task(t);
    }
    release_task(&cli);
    extern void namespace_gc(void);
    namespace_gc();
    dirty = true;
}
void abi_poll(void) {
    int selected = cli_session;
    for (int i = 0; i < CLI_COUNT; i++) {
        cli_session = i;
        if (cli_active())
            input();
    }
    cli_session = selected;
    processes_poll();
    for (int i = 0; i < CLI_COUNT; i++) {
        cli_session = i;
        finish();
    }
    cli_session = selected;
}
void cli_key(int act, const char *s) {
    if (act == ESC) {
        cli.status = 130;
        cli.state = TASK_EXIT;
        finish();
        return;
    }
    if (pending == LEN(queued)) {
        notice("Input queue full");
        return;
    }
    copy(queued[(head + pending) % LEN(queued)], s);
    pending++;
    input();
}
static void launch(char **v, int n, void (*print)(const char *)) {
    if (cli_active()) {
        print("A command is already running");
        return;
    }
    const Image *img = image_get(v[0]);
    if (!img)
        img = image_get(fmt("/bin/%s", v[0]));
    if (!img) {
        int id = lookup(cwd, v[0]);
        if (!strncmp(v[0], "/Home/.fix/", 11)) {
            int dir = lookup(HOME, ".fix");
            if (dir >= 0 && nodes[dir].kind == DIR && desktop_access(dir, 1))
                id = lookup(dir, v[0] + 11);
        }
        if (id >= FIRST && nodes[id].kind == TEXT && desktop_access(id, 5)) {
            local.data = (byte *)files[id];
            local.size = nodes[id].len;
            copy(local.path, v[0]);
            img = &local;
        }
    }
    if (!img) {
        print("ELF file not found. Type berlyx-utils to list loaded files.");
        return;
    }
    // Match exec_task's script convention for direct Terminal launches.
    // Limit this path to the immutable shell and never enter dosu through it.
    char *script[52];
    if (img == &local && local.size >= 10 && !memcmp(local.data, "#!/bin/sh\n", 10)) {
        if (n > 50) {
            print("Too many script arguments");
            return;
        }
        script[0] = "/bin/sh";
        for (int i = 0; i < n; i++)
            script[i + 1] = v[i];
        v = script;
        n++;
        img = image_get("/bin/sh");
    }
    tty_reset();
    video_done();
    head = pending = 0;
    int rc = spawn(&cli, img, v, n, cwd, print);
    if (rc) {
        release_task(&cli);
        print(rc == -2 ? "ELF interpreter missing" : fmt("ELF load error %d", rc));
        return;
    }
    logline(fmt("Console %d PID %d %s", cli_session, cli.pid, v[0]));
    run_task(&cli, 40);
    finish();
}
bool luma_running(void) {
    return processes[CLI_COUNT - 1].state != TASK_EXIT;
}
void luma_cancel(void) {
    int saved = cli_session;
    cli_session = CLI_COUNT - 1;
    if (cli_active())
        cli_key(ESC, "");
    cli_session = saved;
}
void luma_launch(char *line) {
    int saved = cli_session;
    cli_session = CLI_COUNT - 1;
    char *v[] = {"/bin/sh", "-c", line};
    launch(v, 3, luma_line);
    cli_session = saved;
}

bool abi_direct(const char *cmd, char *args, void (*print)(const char *)) {
    char path[PATH_MAX_OB], line[512];
    bool explicit_bin = *cmd == '/';
    if (!strncmp(cmd, "/usr/bin/", 9))
        cmd += 9;
    else if (!strncmp(cmd, "/bin/", 5))
        cmd += 5;
    if (eq(cmd, "su") || eq(cmd, "dosu")) {
        char *v[51] = {"/bin/dosu", "--su"};
        int offset = eq(cmd, "su") ? 2 : 1;
        int n = split(args, v + offset);
        if (n < 0)
            print("Check quotes or argument count");
        else
            launch(v, offset + n, print);
        return true;
    }
    copy(path, fmt("/bin/%s", cmd));
    if (!explicit_bin && strlen(cmd) < NAMELEN - 1 && !strchr(cmd, '/') && !eq(cmd, "ulimit") && !eq(cmd, "fix")) {
        int dir = lookup(HOME, ".fix");
        if (dir >= 0 && nodes[dir].kind == DIR && desktop_access(dir, 1) &&
            lookup(dir, cmd) >= FIRST && lookup(dir, fmt(".%s", cmd)) >= FIRST)
            copy(path, fmt("/Home/.fix/%s", cmd));
    }
    if (!image_get(path) && !eq(cmd, "ulimit")) {
        int dir = lookup(HOME, ".fix");
        if (dir < 0 || nodes[dir].kind != DIR || !desktop_access(dir, 1) ||
            lookup(dir, cmd) < FIRST || strchr(cmd, '/'))
            return false;
        copy(path, fmt("/Home/.fix/%s", cmd));
    }
    bool shell = eq(cmd, "ulimit") || eq(cmd, "[[");
    for (char *c = args; *c; c++)
        if (*c == '|' || *c == '>' || *c == '<' || *c == '*' || *c == '$' || *c == '&' || *c == ';')
            shell = true;
    if (shell) {
        copy(line, fmt("%s %s", cmd, args));
        char *v[] = {"/bin/sh", "-c", line};
        launch(v, 3, print);
    } else {
        char *v[50] = {path};
        int n = split(args, v + 1);
        if (n < 0)
            print("Check quotes or argument count");
        else
            launch(v, n + 1, print);
    }
    return true;
}
void abi_command(const char *cmd, char *args, void (*print)(const char *)) {
    char *v[50];
    int n = 0;
    if (eq(cmd, "busybox"))
        v[n++] = "/bin/busybox";
    int extra = split(args, v + n);
    if (extra < 0) {
        print("Check quotes or argument count");
        return;
    }
    n += extra;
    if (eq(cmd, "gui")) {
        gui_start(n ? v[0] : NULL);
        return;
    }
    if (!n) {
        for (int i = 0; i < nimages; i++)
            if (!strncmp(images[i].path, "/bin/", 5))
                print(images[i].path);
        return;
    }
    launch(v, n, print);
}
void start_init(void) {
    Task *init = processes + PROCESSES - 1;
    char *args[] = {"/bin/init"};
    int rc = spawn(init, image_get(args[0]), args, 1, ROOT, logline);
    if (rc) {
        release_task(init);
        logline("Cannot launch init");
        return;
    }
    init->console = SERVICE;
    init->pid = 1;
    init->domain.sid = init->domain.pgid = 1;
    init->ppid = 0;
    init->domain.uid = init->domain.gid = init->domain.groups[0] = 0;
    init->daemon = true;
    logline("BusyBox init PID 1");
}
