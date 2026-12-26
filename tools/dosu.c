// Trusted console entry point. No credentials or configuration come from argv or env.
#define _GNU_SOURCE
#include <shadow.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

static int authenticate(void) {
    struct spwd *entry = getspnam("root");
    if (!entry || !entry->sp_pwdp)
        return 0;
    const char *hash = entry->sp_pwdp;
    if (!strcmp(hash, "*setup*")) {
        puts("First use. Set the root password, then repeat your command.");
        fflush(stdout);
        execl("/bin/busybox", "busybox", "passwd", "-a", "sha512", "root", (char *)NULL);
        return 0;
    }
    if (!*hash || *hash == '!' || *hash == '*')
        return 0;
    struct termios orig;
    if (tcgetattr(0, &orig))
        return 0;
    struct termios hidden = orig;
    hidden.c_lflag &= ~ECHO;
    if (tcsetattr(0, TCSANOW, &hidden))
        return 0;
    char secret[260] = {0};
    puts("Root password:");
    fflush(stdout);
    int ok = fgets(secret, sizeof secret, stdin) && strchr(secret, '\n');
    if (tcsetattr(0, TCSANOW, &orig))
        ok = 0;
    secret[strcspn(secret, "\r\n")] = 0;
    const char *result = ok && *secret ? crypt(secret, hash) : NULL;
    volatile char *wipe = secret;
    for (size_t i = 0; i < sizeof secret; i++)
        wipe[i] = 0;
    if (!result || strlen(result) != strlen(hash))
        return 0;
    unsigned diff = 0;
    for (size_t i = 0; hash[i]; i++)
        diff |= result[i] ^ hash[i];
    return !diff;
}
int main(int argc, char **argv) {
    int shell = argc > 1 && !strcmp(argv[1], "--su");
    if (argc < 2 || (argc == 2 && !strcmp(argv[1], "--"))) {
        puts("Usage: dosu [--] command [args...]");
        return 2;
    }
    if (getuid() || !isatty(0)) {
        puts("Run dosu or su at the desktop Terminal prompt.");
        return 1;
    }
    clearenv();
    setenv("HOME", "/root", 1);
    setenv("USER", "root", 1);
    setenv("LOGNAME", "root", 1);
    setenv("TERM", "dumb", 1);
    setenv("PATH", "/bin:/usr/bin", 1);
    if (!authenticate()) {
        puts("Authentication failed");
        return 1;
    }
    if (shell) {
        argv[1] = "su";
        execv("/bin/su", argv + 1);
    } else {
        int start = 1 + !strcmp(argv[1], "--");
        execvp(argv[start], argv + start);
    }
    perror("dosu");
    return 127;
}
