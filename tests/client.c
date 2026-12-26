#include <arpa/inet.h>
#include <poll.h>
#include <stdio.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

static int echo(int type, int port) {
    int fd = socket(AF_INET, type, 0);
    if (fd < 0)
        return 1;
    struct sockaddr_in server = {.sin_family = AF_INET, .sin_port = htons(port)};
    inet_pton(AF_INET, "10.0.2.2", &server.sin_addr);
    if (connect(fd, (struct sockaddr *)&server, sizeof server))
        return 2;
    const char msg[] = "OB test";
    if (send(fd, msg, sizeof msg, 0) != sizeof msg)
        return 3;
    struct pollfd p = {fd, POLLIN, 0};
    if (poll(&p, 1, 4000) != 1)
        return 4;
    char data[20];
    if (recv(fd, data, sizeof data, 0) != sizeof msg || memcmp(msg, data, sizeof msg))
        return 5;
    close(fd);
    return 0;
}
static volatile sig_atomic_t caught;
static void handle(int sig) {
    caught = sig;
}
int main(int argc, char **argv) {
    FILE *names = fopen("/commands", "r");
    if (!names)
        return 80;
    int seen = 0;
    char name[80], bin[100];
    while (fscanf(names, "%79s", name) == 1) {
        if (!strcmp(name, "ulimit"))
            continue;
        snprintf(bin, sizeof bin, "/bin/%s", name);
        if (access(bin, X_OK)) {
            puts(bin);
            return 81;
        }
        ++seen;
    }
    fclose(names);
    if (seen != 234)
        return 82;
    puts("234 executable names OK");
    if (argc < 2)
        return 1;
    if (!strcmp(argv[1], "fault")) {
        *(volatile int *)0x110000 = 42;
        return 20;
    }
    if (!strcmp(argv[1], "spin"))
        for (;;) {
        }
    if (signal(SIGUSR1, handle) == SIG_ERR || raise(SIGUSR1) || caught != SIGUSR1)
        return 31;
    puts("signal OK");
    char *page = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (page == MAP_FAILED)
        return 2;
    strcpy(page, "parent");
    pid_t pid = fork();
    if (pid < 0)
        return 3;
    if (!pid) {
        strcpy(page, "child");
        execl("/bin/busybox", "busybox", "echo", "child exec OK", NULL);
        _exit(42);
    }
    int status;
    if (waitpid(pid, &status, 0) != pid || status || strcmp(page, "parent"))
        return 4;
    if (munmap(page, 4096))
        return 5;
    FILE *fp = fopen("probe", "wb");
    if (!fp)
        return 6;
    char bytes[] = {'O', 0, 'B'}, buf[3];
    fwrite(bytes, 1, 3, fp);
    fclose(fp);
    fp = fopen("probe", "rb");
    if (!fp || fread(buf, 1, 3, fp) != 3 || memcmp(bytes, buf, 3))
        return 7;
    fclose(fp);
    puts("static ELF, memory, fork, exec, wait, binary file OK");
    if (argc == 3) {
        int rc = echo(SOCK_STREAM, atoi(argv[1]));
        if (rc)
            return 10 + rc;
        puts("TCP OK");
        rc = echo(SOCK_DGRAM, atoi(argv[2]));
        if (rc)
            return 20 + rc;
        puts("UDP OK");
    }
    return 0;
}
