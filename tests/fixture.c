/* Local peers for deterministic, offline tests of the client applets. */
#include <arpa/inet.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static int paging(void) {
    volatile unsigned char *p =
        mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
    if (p == MAP_FAILED)
        return 1;
    for (int i = 0; i < 4096; i++)
        p[i] = i % 251;
    if (madvise((void *)p, 4096, MADV_PAGEOUT))
        return 1;
    for (int i = 0; i < 4096; i++)
        if (p[i] != i % 251)
            return 1;
    return munmap((void *)p, 4096) != 0;
}
int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    if (!strcmp(argv[1], "swap"))
        return paging();
    int dns = !strcmp(argv[1], "dns");
    struct sockaddr_in addr = {.sin_family = AF_INET,
                               .sin_port = htons(dns ? 53 : 4343),
                               .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    int fd = socket(AF_INET, dns ? SOCK_DGRAM : SOCK_STREAM, 0);
    if (fd < 0 || bind(fd, (struct sockaddr *)&addr, sizeof addr))
        return 1;
    unsigned char b[512];
    if (!dns) {
        if (listen(fd, 1))
            return 1;
        int client = accept(fd, NULL, NULL);
        if (client < 0 || read(client, b, sizeof b) < 1)
            return 1;
        const char reply[] = "Domain Name: TEST.LOCAL\r\n";
        return write(client, reply, sizeof reply - 1) != sizeof reply - 1;
    }
    const unsigned char a[] = {0xc0, 12, 0, 1, 0, 1, 0, 0, 0, 10, 0, 4, 192, 0, 2, 7};
    socklen_t len = sizeof addr;
    int n = recvfrom(fd, b, sizeof b - sizeof a, 0, (struct sockaddr *)&addr, &len);
    if (n < 17 || b[5] != 1)
        return 1;
    int pos = 12;
    while (pos < n && b[pos])
        pos += b[pos] + 1;
    pos += 5;
    if (pos > n)
        return 1;
    b[2] = 0x81;
    b[3] = 0x80;
    b[7] = 1;
    b[11] = 0;
    memcpy(b + pos, a, sizeof a);
    return sendto(fd, b, pos + sizeof a, 0, (struct sockaddr *)&addr, len) != pos + sizeof a;
}
