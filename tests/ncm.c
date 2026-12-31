#include "drivers/ncm.h"
#include <assert.h>
int main(void) {
    struct ncm_packets q;
    uint8_t p[136] = {'N', 'C', 'M', 'H', 12, 0, 0,   0, 136, 0, 12,  0, 'N', 'C',
                      'M', '0', 96,  0,   0,  0, 108, 0, 14,  0, 122, 0, 14};
    uint8_t out[1514];
    p[108] = 1;
    p[122] = 2;
    assert(ncm_parse(&q, p, sizeof p));
    assert(ncm_take(&q, p, out) == 14 && out[0] == 1);
    assert(ncm_take(&q, p, out) == 14 && out[0] == 2);
    assert(!ncm_take(&q, p, out));
    for (int i = 0; i < 136; i++)
        assert(!ncm_parse(&q, p, i));
    p[24] = 123;
    assert(!ncm_parse(&q, p, sizeof p) && !q.count);
    p[24] = 122;
    p[20] = 100;
    assert(!ncm_parse(&q, p, sizeof p));

    uint8_t desc[28] = {28, 0, 1, 0,  0, 64, 0, 0, 4, 0, 0, 0, 4, 0,
                        0,  0, 0, 64, 0, 0,  4, 0, 0, 0, 4, 0, 8, 0};
    struct ncm_tx tx;
    assert(ncm_params(&tx, desc, 28));
    uint8_t frame[1514] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 8, 0};
    uint8_t ntb[2048];
    unsigned n = ncm_build(&tx, ntb, sizeof ntb, frame, sizeof frame);
    assert(n == 1544 && ncm_parse(&q, ntb, n));
    assert(ncm_take(&q, ntb, out) == 1514 && !memcmp(frame, out, 1514));
    desc[20] = 0;
    assert(!ncm_params(&tx, desc, 28));
    // Linux CDC NCM may put the pointer table after its Ethernet payload.
    uint8_t tail[48] = {'N', 'C', 'M', 'H', 12, 0, 0, 0, 48, 0, 32};
    memcpy(tail + 32, "NCM0", 4);
    tail[36] = 16;
    tail[40] = 14;
    tail[42] = 14;
    assert(ncm_parse(&q, tail, 48));
    tail[42] = 24;
    assert(!ncm_parse(&q, tail, 48));
}
