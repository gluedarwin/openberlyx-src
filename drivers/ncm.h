#ifndef OB_NCM
#define OB_NCM
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
struct ncm_packets {
    unsigned next, count;
    uint16_t offset[64], size[64];
};
static unsigned ncm16(const uint8_t *p) {
    return p[0] + 256u * p[1];
}
static unsigned ncm32(const uint8_t *p) {
    return ncm16(p) + (ncm16(p + 2) << 16);
}
static void ncm_store(uint8_t *p, unsigned n) {
    p[0] = n;
    p[1] = n >> 8;
}
static bool ncm_parse(struct ncm_packets *q, const uint8_t *p, unsigned n) {
    q->next = q->count = 0;
    if (n < 28 || n > 65536 || memcmp(p, "NCMH", 4) || ncm16(p + 4) != 12)
        return false;
    unsigned len = ncm16(p + 8), ndp = ncm16(p + 10);
    if ((len && len != n) || ndp < 12 || ndp % 4 || ndp > n - 16)
        return false;
    if (memcmp(p + ndp, "NCM0", 4) || ncm16(p + ndp + 6))
        return false;
    unsigned table = ncm16(p + ndp + 4);
    if (table < 16 || table % 4 || table > n - ndp)
        return false;
    // An NDP may precede or follow its datagrams. Exclude headers,
    // other packets and any missing terminator before releasing packet 0.
    for (unsigned i = 0; i <= 64 && 12 + 4 * i <= table; i++) {
        unsigned off = ncm16(p + ndp + 8 + 4 * i), sz = ncm16(p + ndp + 10 + 4 * i);
        if (!off && !sz) {
            q->count = i;
            return i > 0;
        }
        if (i == 64 || off < 12 || off > n || sz < 14 || sz > 1514 || sz > n - off ||
            (off < ndp + table && off + sz > ndp))
            return false;
        for (unsigned j = 0; j < i; j++)
            if (off < q->offset[j] + q->size[j] && off + sz > q->offset[j])
                return false;
        q->offset[i] = off;
        q->size[i] = sz;
    }
    return false;
}
static int ncm_take(struct ncm_packets *q, const uint8_t *src, uint8_t *out) {
    if (q->next >= q->count)
        return 0;
    unsigned i = q->next++;
    memcpy(out, src + q->offset[i], q->size[i]);
    return q->size[i];
}
struct ncm_tx {
    unsigned divisor, remainder, alignment, limit;
    uint16_t seq;
};
static bool ncm_params(struct ncm_tx *t, const uint8_t *p, int size) {
    if (size < 28 || ncm16(p) < 28 || !(p[2] & 1) || ncm32(p + 4) < 2048)
        return false;
    t->limit = ncm32(p + 16);
    t->divisor = ncm16(p + 20);
    t->remainder = ncm16(p + 22);
    t->alignment = ncm16(p + 24);
    t->seq = 0;
    return t->limit >= 2048 && t->divisor && t->divisor <= 256 &&
           !(t->divisor & (t->divisor - 1)) && t->remainder < t->divisor && t->alignment >= 4 &&
           t->alignment <= 128 && !(t->alignment & (t->alignment - 1));
}
static unsigned ncm_build(struct ncm_tx *t, uint8_t *out, unsigned cap, const uint8_t *frame,
                          unsigned n) {
    if (!t->divisor || !t->alignment || n < 14 || n > 1514)
        return 0;
    unsigned a = t->alignment, ndp = (12 + a - 1) & ~(a - 1), off = ndp + 16;
    off += (t->remainder - off - 14) & (t->divisor - 1);
    if (off + n > cap || off + n > t->limit)
        return 0;
    memset(out, 0, off);
    memcpy(out, "NCMH", 4);
    ncm_store(out + 4, 12);
    ncm_store(out + 6, t->seq++);
    ncm_store(out + 8, off + n);
    ncm_store(out + 10, ndp);
    memcpy(out + ndp, "NCM0", 4);
    ncm_store(out + ndp + 4, 16);
    ncm_store(out + ndp + 8, off);
    ncm_store(out + ndp + 10, n);
    memcpy(out + off, frame, n);
    return off + n;
}
#endif
