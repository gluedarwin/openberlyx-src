#ifndef OB_NCM
#define OB_NCM
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
struct ncm_packets {
    unsigned next, count;
    uint16_t offset[21], size[21];
};
static unsigned ncm16(const uint8_t *p) {
    return p[0] + 256u * p[1];
}
// iPhone RX has a single NDP16 with at most 21 datagrams and a final
// null entry. Reject the whole block before exposing any partial frames.
static bool ncm_parse(struct ncm_packets *q, const uint8_t *p, unsigned n) {
    q->next = q->count = 0;
    if (n < 28 || n > 65536 || memcmp(p, "NCMH", 4) || ncm16(p + 4) != 12)
        return false;
    unsigned len = ncm16(p + 8), ndp = ncm16(p + 10);
    if (len && len != n)
        return false;
    if (ndp != 12 || memcmp(p + ndp, "NCM0", 4) || ncm16(p + ndp + 6))
        return false;
    unsigned table = ncm16(p + ndp + 4);
    if (table < 16 || table > 96 || table % 4 || table > n - ndp)
        return false;
    unsigned end = ndp + table;
    for (unsigned j = 0; j < 22 && ndp + 12 + j * 4 <= end; j++) {
        unsigned pos = ncm16(p + ndp + 8 + j * 4), size = ncm16(p + ndp + 10 + j * 4);
        if (!pos && !size) {
            q->count = j;
            return j > 0;
        }
        if (j >= 21 || pos < end || pos > n || size < 14 || size > 1514 || size > n - pos)
            return false;
        q->offset[j] = pos;
        q->size[j] = size;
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
#endif
