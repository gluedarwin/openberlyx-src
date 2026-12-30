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
}
