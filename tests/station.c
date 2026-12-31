// Synthetic station/AP exchange. No external network or captured traffic.
#include <assert.h>
#include <stdio.h>
#include "drivers/station.h"
static unsigned installations;
static bool provision(unsigned flags, const Octet *key, const Octet *rsc) {
    if (!installations) {
        assert(flags == 0xc0000000u && !rsc);
    } else {
        assert(flags == 0x20000001u && rsc);
        for (int i = 0; i < 16; i++)
            assert(key[i] == 0xab);
    }
    installations++;
    return true;
}
static void hex(Octet *dest, const char *s) {
    unsigned b;
    while (*s) {
        assert(sscanf(s, "%02x", &b) == 1);
        *dest++ = b;
        s += 2;
    }
}
int main(void) {
    Station s = {0};
    Octet pmk[32], msg[178] = {0}, reply[144], expected[64];
    password_key(&s, "IEEE", "password");
    hex(pmk, "f42c6fc52df0ebef9ebb4b90b38a5f902e83fe1b135a70e23aed762e9710a12e");
    assert(!memcmp(s.pmk, pmk, 32));
    s.ap[0] = 2;
    s.local[0] = 4;
    for (int i = 0; i < 32; i++)
        s.snonce[i] = i + 32;
    msg[0] = 4;
    msg[6] = 2;
    msg[12] = 0x88;
    msg[13] = 0x8e;
    Octet *p = msg + 14;
    p[0] = 2;
    p[1] = 3;
    p[3] = 95;
    p[4] = 2;
    p[6] = 0x8a;
    p[8] = 16;
    p[16] = 1;
    for (int i = 0; i < 32; i++)
        p[17 + i] = i;
    assert(station_key(&s, msg, 113, reply, provision) == 135);
    hex(expected, "0f19baa7d5a2b8cd2905879db9f501e057167179195a1cd8c21aa1ecc81bae66d75b111b87af9150"
                  "0d8dbaa5d02a6492");
    assert(!memcmp(expected, s.ptk, 48));
    assert(reply[19] == 1 && reply[20] == 10 && !memcmp(reply + 31, s.snonce, 32));
    hex(expected, "8f564d2bb2f41b2ab33e485059c8d6b5");
    assert(!memcmp(reply + 95, expected, 16));
    p[3] = 151;
    p[5] = 0x13;
    p[6] = 0xca;
    p[16] = 2;
    p[98] = 56;
    hex(p + 99, "4cbb668d966df48b4cc189c6234f94aca774843957db0f602f9a6838b4b2c29fa3f95a171c094d760e"
                "b8ff67588e314b5c13aee03e5db1b7");
    sign_key(&s, p, 155);
    p[81] ^= 1;
    assert(!station_key(&s, msg, 169, reply, provision) && !installations);
    p[81] ^= 1;
    assert(station_key(&s, msg, 169, reply, provision) == 113 && installations == 2 &&
           s.phase == 2);
    assert(station_key(&s, msg, 169, reply, provision) == 113 && installations == 2);
    puts("PASS RSN association, authenticated key install and retransmission");
}
