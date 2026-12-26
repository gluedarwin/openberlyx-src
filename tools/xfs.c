// Narrow XFS v5 transfer support for clean, offline, trusted images.
// We never allocate blocks, change metadata, or replay a log. Same-size
// replacement changes only an existing, unshared, written data extent.
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
typedef unsigned char byte;
static uint16_t b16(const byte *p) {
    return (p[0] << 8) | p[1];
}
static uint32_t b32(const byte *p) {
    return (uint32_t)b16(p) << 16 | b16(p + 2);
}
static uint64_t b64(const byte *p) {
    return (uint64_t)b32(p) << 32 | b32(p + 4);
}
static int verified(const byte *b, int pos) {
    uint32_t crc = ~0u, expected;
    memcpy(&expected, b + pos, 4);
    for (int i = 0; i < 512; i++) {
        if (i < pos || i >= pos + 4)
            crc ^= b[i];
        for (int j = 0; j < 8; j++)
            crc = (crc >> 1) ^ ((crc & 1) ? 0x82f63b78u : 0);
    }
    return ~crc == expected;
}
static byte sb[512];
static int64_t physical(uint64_t fsb, uint32_t count) {
    uint64_t ag = fsb >> sb[124], sub = fsb & ((1ULL << sb[124]) - 1);
    uint32_t length = b32(sb + 84);
    if (ag >= b32(sb + 88) || sub < 4 || sub >= length || !count || count > length - sub)
        return -1;
    uint64_t p = ag * length + sub;
    return p >= b64(sb + 8) || count > b64(sb + 8) - p ? -1 : (int64_t)p;
}
static int inode(int fd, uint64_t ino, byte *buf) {
    int64_t p = physical(ino >> 3, 1);
    if (p < 0 || lseek(fd, p * 4096 + (ino % 8) * 512, SEEK_SET) < 0 || read(fd, buf, 512) != 512)
        return 0;
    return verified(buf, 100) && b16(buf) == 0x494e && buf[4] == 3 && b64(buf + 152) == ino &&
           !memcmp(buf + 160, sb + 32, 16) && b32(buf + 16) > 0;
}
static int data(int fd, int64_t p, size_t size, const char *local, int replace) {
    static byte buf[32768];
    if (lseek(fd, p * 4096, SEEK_SET) < 0)
        return 1;
    int src = replace ? open(local, O_RDONLY) : fd;
    if (src < 0)
        return 1;
    ssize_t n = 0;
    while ((size_t)n < size) {
        ssize_t got = read(src, buf + n, size - n);
        if (got <= 0)
            break;
        n += got;
    }
    if (replace) {
        byte extra;
        int ok = n == (ssize_t)size && read(src, &extra, 1) == 0;
        close(src);
        if (!ok) {
            puts("XFS replacement must have exactly the original length");
            return 1;
        }
        size_t done = 0;
        while (done < size) {
            ssize_t sent = write(fd, buf + done, size - done);
            if (sent <= 0)
                return 1;
            done += sent;
        }
        return fsync(fd);
    }
    if (n != (ssize_t)size)
        return 1;
    int out = open(local, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (out < 0)
        return 1;
    int err = write(out, buf, size) != n;
    err |= close(out);
    if (err)
        unlink(local);
    return err;
}
int xfs(int fd, uint64_t sectors, const char *op, const char *path, const char *local) {
    int ls = !strcmp(op, "ls"), replace = !strcmp(op, "replace");
    if ((ls && strcmp(path, "/")) || (!ls && !replace && strcmp(op, "get")))
        return 1;
    if (lseek(fd, 0, SEEK_SET) != 0 || read(fd, sb, 512) != 512 || memcmp(sb, "XFSB", 4) ||
        !verified(sb, 224) || b32(sb + 4) != 4096 || b64(sb + 8) > sectors / 8 || b64(sb + 16) ||
        !b64(sb + 48) || !b32(sb + 96) || (b16(sb + 100) & 15) != 5 || b16(sb + 102) != 512 ||
        b16(sb + 104) != 512 || sb[124] > 31 || sb[126] || (b32(sb + 212) & ~11u) ||
        (b32(sb + 216) & ~43u) || !(b32(sb + 216) & 1) || b32(sb + 220))
        return 1;
    byte dir[512], file[512];
    uint64_t root = b64(sb + 56), target = 0;
    if (!inode(fd, root, dir) || (b16(dir + 2) & 0xf000) != 0x4000 || dir[5] != 1)
        return 1;
    uint64_t len = b64(dir + 56);
    if (len < 6 || len > 336 || (dir[82] && len > 8u * dir[82]))
        return 1;
    const byte *start = dir + 176, *end = start + len;
    int width = start[1] ? 8 : 4;
    if (len < 2u + width)
        return 1;
    const byte *entry = start + 2 + width;
    for (int i = 0; i < start[0]; i++) {
        if (end - entry < 4 + width || !entry[0] || end - entry < 4 + width + entry[0])
            return 1;
        int n = entry[0];
        const byte *name = entry + 3, *num = name + n + 1;
        if (memchr(name, '/', n) || memchr(name, 0, n))
            return 1;
        if (ls)
            printf("%.*s\n", n, name);
        else if (name[n] == 1 && strlen(path + 1) == (size_t)n && !memcmp(name, path + 1, n))
            target = width == 8 ? b64(num) : b32(num);
        entry = num + width;
    }
    if (entry != end)
        return 1;
    if (ls)
        return 0;
    if (!target || !inode(fd, target, file) || (b16(file + 2) & 0xf000) != 0x8000 || file[5] != 2 ||
        b16(file + 90) & 0x19 || b64(file + 120) & 1 || b32(file + 16) != 1 ||
        (file[82] && file[82] < 2))
        return 1;
    uint64_t extents = (b64(file + 120) & 16) ? b64(file + 24) : b32(file + 76);
    uint64_t size = b64(file + 56), hi = b64(file + 176), lo = b64(file + 184);
    uint32_t count = lo & 0x1fffff;
    if (extents != 1 || !size || size > 32768 || size > (uint64_t)count * 4096 || hi >> 9)
        return 1;
    int64_t p = physical((hi << 43) | (lo >> 21), count),
            log = physical(b64(sb + 48), b32(sb + 96));
    int64_t r = physical(root >> 3, 1), t = physical(target >> 3, 1);
    if (p < 0 || log < 0 || (p <= r && r < p + count) || (p <= t && t < p + count) ||
        (p < log + b32(sb + 96) && log < p + count))
        return 1;
    return data(fd, p, size, local, replace);
}
