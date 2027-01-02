#include "report.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <iconv.h>
#include <poll.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
int codec(const char *, int, char **);
int zipfiles(int, char **);
static const char *cmd;
#define is(name) (!strcmp(cmd, name))
static int describe(const char *path) {
    struct stat st;
    if (stat(path, &st)) {
        perror(path);
        return 1;
    }
    if (S_ISDIR(st.st_mode)) {
        printf("%s: directory\n", path);
        return 0;
    }
    unsigned char b[4096];
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        return 1;
    }
    size_t n = fread(b, 1, sizeof b, f);
    fclose(f);
    const char *t = !n                                   ? "empty"
                    : n >= 4 && !memcmp(b, "\177ELF", 4) ? "ELF executable or shared object"
                    : n >= 4 && !memcmp(b, "PK\3\4", 4)  ? "Zip archive"
                    : n >= 4 && !memcmp(b, "\x28\xb5\x2f\xfd", 4) ? "Zstandard compressed data"
                    : n >= 6 && !memcmp(b,
                                        "\xfd"
                                        "7zXZ\0",
                                        6)
                        ? "XZ compressed data"
                    : n >= 3 && !memcmp(b, "BZh", 3)      ? "bzip2 compressed data"
                    : n >= 2 && !memcmp(b, "\037\213", 2) ? "gzip compressed data"
                    : n >= 4 && !memcmp(b, "\x89PNG", 4)  ? "PNG image"
                    : memchr(b, 0, n)                     ? "binary data"
                                                          : "text";
    printf("%s: %s\n", path, t);
    return 0;
}
static int join(int argc, char **argv) {
    if (argc != 3) {
        fputs("usage: join first second\n", stderr);
        return 2;
    }
    FILE *a = fopen(argv[1], "r"), *b = fopen(argv[2], "r");
    if (!a || !b) {
        perror(cmd);
        return 1;
    }
    char *s = NULL, *t = NULL;
    size_t n = 0, m = 0;
    while (getline(&s, &n, a) > 0) {
        char *x = s, *key = strsep(&x, " \t\r\n");
        if (!x)
            x = "";
        x[strcspn(x, "\r\n")] = 0;
        rewind(b);
        while (getline(&t, &m, b) > 0) {
            char *y = t, *k = strsep(&y, " \t\r\n");
            if (strcmp(key, k))
                continue;
            if (!y)
                y = "";
            y[strcspn(y, "\r\n")] = 0;
            printf("%s%s%s%s%s\n", key, *x ? " " : "", x, *y ? " " : "", y);
        }
    }
    free(s);
    free(t);
    fclose(a);
    fclose(b);
    return 0;
}
static int convert(int argc, char **argv) {
    const char *from = "UTF-8", *to = "UTF-8";
    FILE *f = stdin;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-f") && i + 1 < argc)
            from = argv[++i];
        else if (!strcmp(argv[i], "-t") && i + 1 < argc)
            to = argv[++i];
        else if (!(f = fopen(argv[i], "rb"))) {
            perror(argv[i]);
            return 1;
        }
    }
    iconv_t cd = iconv_open(to, from);
    if (cd == (iconv_t)-1) {
        perror(cmd);
        return 1;
    }
    static char input[32768], output[131072];
    char *s = input, *d = output;
    size_t n = fread(s, 1, sizeof input, f), left = sizeof output;
    if (n == sizeof input || iconv(cd, &s, &n, &d, &left) == (size_t)-1) {
        perror(cmd);
        return 1;
    }
    iconv_close(cd);
    return fwrite(output, 1, d - output, stdout) != (size_t)(d - output);
}
static int sntp(const char *host) {
    struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(123)};
    if (!host || inet_pton(AF_INET, host, &addr.sin_addr) != 1) {
        fputs("usage: sntp IPv4-address\n", stderr);
        return 2;
    }
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    unsigned char buf[48] = {0x23};
    if (fd < 0 || connect(fd, (struct sockaddr *)&addr, sizeof addr) ||
        send(fd, buf, 48, 0) != 48) {
        perror(cmd);
        return 1;
    }
    struct pollfd p = {fd, POLLIN, 0};
    if (poll(&p, 1, 4000) <= 0 || recv(fd, buf, 48, 0) < 48 || (buf[0] & 7) != 4 || !buf[1] ||
        buf[1] > 15) {
        fputs("No valid time reply\n", stderr);
        return 1;
    }
    uint32_t seconds;
    memcpy(&seconds, buf + 40, 4);
    time_t t = (uint32_t)(ntohl(seconds) - 2208988800u);
    printf("%s", ctime(&t));
    return 0;
}
static int limits(int argc, char **argv) {
    const char *keys[] = {"cpu", "fsize", "data",   "stack",   "core",
                          "rss", "nproc", "nofile", "memlock", "as"};
    for (unsigned i = 0; i < sizeof keys / sizeof *keys; i++) {
        if (argc > 1 && (strncmp(argv[1], "--", 2) || strcmp(argv[1] + 2, keys[i])))
            continue;
        struct rlimit v;
        if (getrlimit(i, &v))
            return 1;
        if (v.rlim_cur == RLIM_INFINITY)
            printf("%-10s unlimited\n", keys[i]);
        else
            printf("%-10s %llu\n", keys[i], (unsigned long long)v.rlim_cur);
        if (argc > 1)
            return 0;
    }
    return argc > 1 ? 2 : 0;
}
static int config(const char *k) {
    if (!k)
        return 2;
    if (!strcmp(k, "PAGESIZE") || !strcmp(k, "PAGE_SIZE"))
        puts("4096");
    else if (!strcmp(k, "CLK_TCK"))
        puts("100");
    else if (!strcmp(k, "OPEN_MAX"))
        puts("64");
    else if (!strcmp(k, "NAME_MAX"))
        puts("63");
    else if (!strcmp(k, "PATH_MAX"))
        puts("383");
    else if (!strcmp(k, "LONG_BIT"))
        puts("64");
    else if (!strcmp(k, "_NPROCESSORS_ONLN") || !strcmp(k, "_NPROCESSORS_CONF"))
        puts("1");
    else {
        fputs("unknown configuration name\n", stderr);
        return 1;
    }
    return 0;
}
int main(int argc, char **argv) {
    cmd = strrchr(argv[0], '/');
    cmd = cmd ? cmd + 1 : argv[0];
    if(is("bixie")) return syscall(0x4f62)<0;
    if (is("findmnt") || is("lsblk")) {
        int mounts = is("findmnt");
        FILE *in = fopen(mounts ? "/proc/mounts" : "/proc/partitions", "r");
        if (!in)
            return 1;
        char buf[600], name[384], point[384], type[64], opts[128];
        unsigned size;
        puts(mounts ? "TARGET  SOURCE  FSTYPE    OPTIONS" : "NAME       SIZE    TYPE");
        int found = 0;
        while (fgets(buf, sizeof buf, in)) {
            if (mounts) {
                if (sscanf(buf, "%383s%383s%63s%127s", name, point, type, opts) != 4)
                    continue;
                if (argc > 1 && strcmp(argv[1], point) && strcmp(argv[1], name))
                    continue;
                printf("%-8s %-10s %-10s %s\n", point, name, type, opts);
            } else {
                if (sscanf(buf, "%*d%*d%u%383s", &size, name) != 2)
                    continue;
                printf("%-10s %uK     %s\n", name, size,
                       strstr(name, "loop")                                           ? "loop"
                       : (strstr(name, "p") || (!strncmp(name, "sda", 3) && name[3])) ? "part"
                                                                                      : "disk");
            }
            found++;
        }
        fclose(in);
        return !found;
    }
    if (is("switch_root")) {
        // Scope the handoff to a private OB mount namespace. Never remove the
        // physical boot volume or another session's root.
        if (argc < 3 || argv[1][0] != '/' || argv[2][0] != '/')
            return 2;
        if (geteuid() != 0 || syscall(272, 0x20000UL) || chroot(argv[1]) || chdir("/")) {
            perror("switch_root");
            return 1;
        }
        execv(argv[2], argv + 2);
        perror(argv[2]);
        return 1;
    }
    if (is("fsck")) {
        for (int i = 1; i < argc; i++)
            if (strcmp(argv[i], "/") && strcmp(argv[i], "-n") && strcmp(argv[i], "-f") &&
                strcmp(argv[i], "/dev/ide0")) {
                fputs("fsck [-n] / checks the active BerlyxFS volume\n", stderr);
                return 2;
            }
        int n = syscall(OB_CONTROL, OB_CHECK, 0, 0);
        if (n < 0) {
            perror("BerlyxFS");
            return 4;
        }
        printf("BerlyxFS clean, %d entries verified\n", n);
        return 0;
    }
    if (is("logread")) {
        FILE *in = fopen("/var/log/messages", "r");
        if (in) {
            char s[256];
            while (fgets(s, sizeof s, in))
                fputs(s, stdout);
            fclose(in);
            return 0;
        }
        char buf[8192];
        long n = syscall(103, 3, buf, sizeof buf);
        return n < 0 || write(1, buf, n) != n;
    }
    if (is("fuser")) {
        int found = 0;
        for (int i = 1; i < argc; i++) {
            int fd = open(argv[i], O_RDONLY | O_NONBLOCK);
            if (fd < 0) {
                perror(argv[i]);
                continue;
            }
            int list[512];
            int n = syscall(OB_CONTROL, OB_USERS, fd, list);
            close(fd);
            for (int j = 0; j < n; j++) {
                printf("%d ", list[j]);
                found++;
            }
        }
        if (found)
            putchar('\n');
        return !found;
    }
    if (is("ifup") || is("ifdown") || is("udhcpc") || (is("ifconfig") && argc == 3)) {
        int up = !is("ifdown");
        if (is("ifconfig")) {
            if (strcmp(argv[1], "eth0") || (strcmp(argv[2], "up") && strcmp(argv[2], "down")))
                return 2;
            up = !strcmp(argv[2], "up");
        } else
            for (int i = 1; i < argc; i++) {
                if (!strcmp(argv[i], "eth0") || !strcmp(argv[i], "-a"))
                    continue;
                if (is("udhcpc") && (!strcmp(argv[i], "-q") || !strcmp(argv[i], "-n") ||
                                     !strcmp(argv[i], "-f") || !strcmp(argv[i], "-i")))
                    continue;
                return 2;
            }
        if (syscall(OB_CONTROL, OB_LINK, up, 0)) {
            perror(cmd);
            return 1;
        }
        if (!up) {
            puts("eth0 down");
            return 0;
        }
        Report info;
        for (int i = 0; i < 120; i++) {
            usleep(100000);
            if (syscall(OB_REPORT, &info, sizeof info))
                return 1;
            if (!strncmp(info.status, "Connected", 9)) {
                printf("eth0 lease %s via %s\n", info.address, info.router);
                return 0;
            }
        }
        fputs("DHCP lease timed out\n", stderr);
        return 1;
    }
    if (is("file")) {
        int r = argc < 2 ? 2 : 0;
        for (int i = 1; i < argc; i++)
            r |= describe(argv[i]);
        return r;
    }
    if (is("getconf"))
        return config(argv[1]);
    if (is("prlimit"))
        return limits(argc, argv);
    if (is("sntp"))
        return sntp(argv[1]);
    if (is("iconv"))
        return convert(argc, argv);
    if (is("join"))
        return join(argc, argv);
    if (is("zip"))
        return zipfiles(argc, argv);
    if (is("xz") || is("zstd") || is("unzstd") || is("zstdcat"))
        return codec(cmd, argc, argv);
    if (is("uuidgen")) {
        unsigned char v[16];
        if (getrandom(v, sizeof v, 0) != 16)
            return 1;
        v[6] = (v[6] & 15) | 64;
        v[8] = (v[8] & 63) | 128;
        for (int j = 0; j < 16; j++)
            printf("%s%02x", j == 4 || j == 6 || j == 8 || j == 10 ? "-" : "", v[j]);
        putchar('\n');
        return 0;
    }
    Report info;
    if (syscall(OB_REPORT, &info, sizeof info)) {
        perror(cmd);
        return 1;
    }
    const char *dev = info.storage == 2 ? "ide0" : "ram";
    if (is("who") || is("logname")) {
        struct stat st;
        if (stat("/dev/tty", &st))
            return 1;
        struct passwd *owner = getpwuid(st.st_uid);
        if (!owner)
            return 1;
        if (is("who"))
            printf("%-10s console\n", owner->pw_name);
        else
            puts(owner->pw_name);
    } else if (is("lsof")) {
        OpenFile f;
        long cursor = 0;
        puts("PID   FD  NAME");
        while ((cursor = syscall(OB_CONTROL, OB_FILE, cursor, &f)) > 0)
            printf("%3d  %3d  %s\n", f.pid, f.fd, f.name);
        return cursor < 0;
    } else if (is("vmstat"))
        printf("user-free-KiB  disk-writes   rx   tx   uptime-ms\n%13u %12u %4u %4u %11llu\n",
               info.available, info.diskWrites, info.rx, info.tx, (unsigned long long)info.uptime);
    else if (is("free"))
        printf("Physical memory %u KiB\nUser pool 16384 KiB, free %u KiB\n", info.mem,
               info.available);
    else if (is("df"))
        printf("Volume     KiB    Used   Available   Mounted on\n%-6s  %6u  %6u  %10u   /\n", dev,
               info.capacity * 32, (info.capacity - info.slots) * 32, info.slots * 32);
    else if (is("lspci")) {
        for (int i = 0; i < 32; i++)
            if (info.pci[i] != 0xffffffffU)
                printf("00:%02x.0   %04x:%04x\n", i, info.pci[i] & 65535, info.pci[i] >> 16);
    } else if (is("route") || (is("ip") && argc > 1 && !strcmp(argv[1], "route")))
        printf("default via %s dev eth0\n", info.router);
    else if (is("ip") || is("ifconfig") || is("netstat")) {
        if (argc > 1 && strcmp(argv[1], "a") && strcmp(argv[1], "addr") &&
            strcmp(argv[1], "link") && strcmp(argv[1], "address") && strcmp(argv[1], "eth0") &&
            strcmp(argv[1], "-i") && strcmp(argv[1], "-a")) {
            fputs("query only, use net up or net down for link control\n", stderr);
            return 2;
        }
        printf("eth0  RTL8139  %s\n  inet %s   DNS %s\n  RX %u packets   TX %u packets\n",
               info.status, info.address, info.dns, info.rx, info.tx);
    } else if (is("ps") || is("iotop")) {
        puts(is("iotop") ? "PID    READ   WRITTEN   COMMAND" : "PID   PPID    KiB  FDs  COMMAND");
        for (int i = 0; i < 512; i++) {
            ProcessInfo *p = &info.procs[i];
            if (!p->pid)
                continue;
            if (is("iotop"))
                printf("%3d %7llu %9llu   %s\n", p->pid, (unsigned long long)p->in,
                       (unsigned long long)p->out, p->name);
            else
                printf("%3d %6d %6d %4d  %s\n", p->pid, p->ppid, p->kib, p->fds, p->name);
        }
    } else
        return 127;
    return 0;
}
