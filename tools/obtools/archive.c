#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <lzma.h>
#include <zstd.h>

#define CAP 32768
static unsigned char in[CAP], out[CAP + 4096];
static size_t readfile(const char *name) {
    FILE *f = name ? fopen(name, "rb") : stdin;
    if (!f) {
        perror(name);
        exit(1);
    }
    size_t n = fread(in, 1, CAP, f);
    if (ferror(f) || n == CAP) {
        fputs("input exceeds the 32767-byte volume limit\n", stderr);
        exit(1);
    }
    if (name)
        fclose(f);
    return n;
}
int codec(const char *cmd, int argc, char **argv) {
    int xz = !strcmp(cmd, "xz"), decode = !xz && strcmp(cmd, "zstd"),
        stream = !strcmp(cmd, "zstdcat");
    const char *name = NULL, *dst = NULL, *suffix = xz ? ".xz" : ".zst";
    char path[512];
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-o") && i + 1 < argc)
            dst = argv[++i];
        else if (!strcmp(argv[i], "-d") || !strcmp(argv[i], "--decompress"))
            decode = 1;
        else if (!strcmp(argv[i], "-c") || !strcmp(argv[i], "--stdout"))
            stream = 1;
        else if (!strcmp(argv[i], "-dc") || !strcmp(argv[i], "-cd"))
            decode = stream = 1;
        else if (!strcmp(argv[i], "-k") || !strcmp(argv[i], "-q") || !strcmp(argv[i], "-"))
            continue;
        else if (argv[i][0] == '-' || name) {
            fprintf(stderr, "usage: %s [-dc] [-o output] [file]\n", cmd);
            return 2;
        } else
            name = argv[i];
    }
    size_t n = readfile(name), m = 0;
    if (xz) {
        size_t used = 0;
        uint64_t mem = 10u << 20;
        lzma_ret e =
            decode ? lzma_stream_buffer_decode(&mem, 0, NULL, in, &used, n, out, &m, sizeof out)
                   : lzma_easy_buffer_encode(0, LZMA_CHECK_CRC64, NULL, in, n, out, &m, sizeof out);
        if (e != LZMA_OK) {
            fprintf(stderr, "xz error %d\n", e);
            return 1;
        }
    } else {
        m = decode ? ZSTD_decompress(out, sizeof out, in, n)
                   : ZSTD_compress(out, sizeof out, in, n, 1);
        if (ZSTD_isError(m)) {
            fprintf(stderr, "%s\n", ZSTD_getErrorName(m));
            return 1;
        }
    }
    if (!dst && name && !stream) {
        int len = strlen(name), ext = strlen(suffix);
        if (decode && len > ext && !strcmp(name + len - ext, suffix))
            snprintf(path, sizeof path, "%.*s", len - ext, name);
        else
            snprintf(path, sizeof path, "%s%s", name, decode ? ".out" : suffix);
        dst = path;
    }
    if (dst && m >= CAP) {
        fputs("output too large\n", stderr);
        return 1;
    }
    FILE *f = dst ? fopen(dst, "wbx") : stdout;
    if (!f) {
        perror(dst);
        return 1;
    }
    int ok = fwrite(out, 1, m, f) == m;
    if (dst) {
        if (fclose(f))
            ok = 0;
        if (!ok)
            unlink(dst);
    }
    return !ok;
}
// ZIP method 0 with a central directory and per-entry CRC-32.
static uint32_t crc32(size_t n) {
    uint32_t v = ~0u;
    for (size_t i = 0; i < n; i++) {
        v ^= in[i];
        for (int j = 0; j < 8; j++)
            v = (v >> 1) ^ ((0u - (v & 1)) & 0xedb88320u);
    }
    return ~v;
}
static size_t pos;
static void emit(unsigned n, int bytes) {
    for (int i = 0; i < bytes; i++) {
        if (pos >= CAP - 1) {
            fputs("zip exceeds volume limit\n", stderr);
            exit(1);
        }
        out[pos++] = n & 255;
        n >>= 8;
    }
}
static void put(const unsigned char *p, size_t n) {
    while (n--)
        emit(*p++, 1);
}
int zipfiles(int argc, char **argv) {
    if (argc < 3 || argc > 48 || argv[1][0] == '-') {
        fputs("usage: zip archive.zip file ...\n", stderr);
        return 2;
    }
    unsigned offsets[48], crcs[48], sizes[48], dir = 0;
    for (int pass = 0; pass < 2; pass++) {
        if (pass)
            dir = pos;
        for (int i = 2; i < argc; i++) {
            const char *name = strrchr(argv[i], '/');
            name = name ? name + 1 : argv[i];
            size_t len = strlen(name);
            if (!len || !strcmp(name, ".") || !strcmp(name, ".."))
                return 2;
            if (!pass) {
                offsets[i] = pos;
                sizes[i] = readfile(argv[i]);
                crcs[i] = crc32(sizes[i]);
            }
            emit(pass ? 0x02014b50 : 0x04034b50, 4);
            if (pass)
                emit(20, 2);
            emit(20, 2);
            emit(2048, 2);
            emit(0, 2);
            emit(0, 2);
            emit(33, 2);
            emit(crcs[i], 4);
            emit(sizes[i], 4);
            emit(sizes[i], 4);
            emit(len, 2);
            emit(0, 2);
            if (pass) {
                emit(0, 2);
                emit(0, 2);
                emit(0, 2);
                emit(0, 4);
                emit(offsets[i], 4);
            }
            put((const unsigned char *)name, len);
            if (!pass)
                put(in, sizes[i]);
        }
    }
    unsigned length = pos - dir;
    emit(0x06054b50, 4);
    emit(0, 4);
    emit(argc - 2, 2);
    emit(argc - 2, 2);
    emit(length, 4);
    emit(dir, 4);
    emit(0, 2);
    FILE *f = fopen(argv[1], "wbx");
    if (!f) {
        perror(argv[1]);
        return 1;
    }
    int ok = fwrite(out, 1, pos, f) == pos;
    if (fclose(f))
        ok = 0;
    if (!ok)
        unlink(argv[1]);
    return !ok;
}
