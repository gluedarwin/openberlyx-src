/* OB user-mode launcher. Local and online requests use the same pinned distinfo. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
int main(int argc, char **argv) {
    if (argc == 3 && !strcmp(argv[1], "--open-lua")) {
        if (syscall(0x4f63, argv[2]) < 0) {
            perror("fixpkg: cannot open installed Lua app");
            return 1;
        }
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "--download")) {
        static unsigned char data[2097151];
        long size = syscall(0x4f52, argv[2], data, sizeof data);
        if (size < 0) {
            perror("NetBSD distfile");
            return 1;
        }
        int fd = open(argv[3], O_WRONLY | O_EXCL | O_CREAT, 0600);
        if (fd < 0) {
            perror("distfile");
            return 1;
        }
        for (long offset = 0; offset < size;) {
            ssize_t n = write(fd, data + offset, size - offset);
            if (n < 0 && errno == EINTR)
                continue;
            if (n <= 0) {
                if (!n)
                    errno = EIO;
                perror("distfile");
                close(fd);
                unlink(argv[3]);
                return 1;
            }
            offset += n;
        }
        if (close(fd)) {
            perror("distfile");
            return 1;
        }
        return 0;
    }
    if (argc > 64)
        return 2;
    char *args[70] = {"/bin/python3", "-I", "-S", "/usr/lib/fix.py"};
    for (int i = 1; i < argc; i++)
        args[i + 3] = argv[i];
    execv(args[0], args);
    perror("fix: python3");
    return 1;
}
