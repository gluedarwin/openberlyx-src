// IEEE 802.11i station, RSN-PSK/CCMP only. Primitives from BearSSL.
// This is the managed client side. Frame encryption is handled by the radio.
#ifndef OB_STATION_H
#define OB_STATION_H
#include "bearssl.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
typedef uint8_t Octet;
typedef struct {
    Octet ap[6], local[6], pmk[32], anonce[32], snonce[32], ptk[48], counter[8], last_mic[16];
    int phase;
} Station;
static void wipe(void *buf, unsigned n) {
    volatile Octet *p = buf;
    while (n--)
        *p++ = 0;
}
static bool equal_mic(const Octet *a, const Octet *b, int n) {
    unsigned diff = 0;
    for (int i = 0; i < n; i++)
        diff |= a[i] ^ b[i];
    return diff == 0;
}
static void mac_sha1(const br_hmac_key_context *key, const void *p, unsigned n, Octet *out) {
    br_hmac_context c;
    br_hmac_init(&c, key, 20);
    br_hmac_update(&c, p, n);
    br_hmac_out(&c, out);
    wipe(&c, sizeof c);
}
static void password_key(Station *s, const char *ssid, const char *pass) {
    br_hmac_key_context key;
    br_hmac_key_init(&key, &br_sha1_vtable, pass, strlen(pass));
    Octet b[36] = {0}, u[20], t[20];
    int n = strlen(ssid);
    memcpy(b, ssid, n);
    for (int i = 0; i < 2; i++) {
        b[n + 3] = i + 1;
        mac_sha1(&key, b, n + 4, u);
        memcpy(t, u, 20);
        for (int j = 1; j < 4096; j++) {
            mac_sha1(&key, u, 20, u);
            for (int k = 0; k < 20; k++)
                t[k] ^= u[k];
        }
        memcpy(s->pmk + 20 * i, t, i ? 12 : 20);
    }
    wipe(t, sizeof t);
    wipe(u, sizeof u);
    wipe(&key, sizeof key);
}
static void ordered(Octet *p, const Octet *a, const Octet *b, int n) {
    bool ab = memcmp(a, b, n) < 0;
    memcpy(p, ab ? a : b, n);
    memcpy(p + n, ab ? b : a, n);
}
static void pairwise(Station *s) {
    Octet b[100] = "Pairwise key expansion", t[20];
    ordered(b + 23, s->local, s->ap, 6);
    ordered(b + 35, s->anonce, s->snonce, 32);
    br_hmac_key_context key;
    br_hmac_key_init(&key, &br_sha1_vtable, s->pmk, 32);
    for (int i = 0; i < 3; i++) {
        b[99] = i;
        mac_sha1(&key, b, 100, t);
        memcpy(s->ptk + 20 * i, t, i == 2 ? 8 : 20);
    }
    wipe(t, sizeof t);
    wipe(&key, sizeof key);
}
// RFC 3394 AES key unwrap of authenticated EAPOL key data.
static bool open_keys(Octet *buf, int n, const Octet *key) {
    if (n < 24 || n % 8 || n > 512)
        return false;
    br_aes_ct_cbcdec_keys aes;
    br_aes_ct_cbcdec_init(&aes, key, 16);
    Octet b[16], iv[16];
    int blocks = n / 8 - 1;
    for (int j = 5; j >= 0; j--)
        for (int i = blocks; i; i--) {
            memcpy(b, buf, 8);
            memcpy(b + 8, buf + i * 8, 8);
            unsigned counter = blocks * j + i;
            b[7] ^= counter;
            b[6] ^= counter >> 8;
            memset(iv, 0, 16);
            br_aes_ct_cbcdec_run(&aes, iv, b, 16);
            memcpy(buf, b, 8);
            memcpy(buf + i * 8, b + 8, 8);
        }
    wipe(&aes, sizeof aes);
    wipe(b, sizeof b);
    wipe(iv, sizeof iv);
    return equal_mic(buf, (const Octet *)"\xa6\xa6\xa6\xa6\xa6\xa6\xa6\xa6", 8);
}
static const Octet station_rsn[] = {48, 20,  1, 0, 0, 15, 172, 4,   1, 0, 0,
                                    15, 172, 4, 1, 0, 0,  15,  172, 2, 0, 0};
static bool rsn_supported(const Octet *p, int n) {
    if (n < 18 || memcmp(p, station_rsn + 2, 6))
        return false;
    p += 6;
    n -= 6;
    for (int suite = 0; suite < 2; suite++) {
        if (n < 2)
            return false;
        int count = p[0] + p[1] * 256;
        p += 2;
        n -= 2;
        if (!count || count > n / 4)
            return false;
        bool ok = false;
        for (int i = 0; i < count; i++, p += 4, n -= 4)
            if (!memcmp(p, station_rsn + (suite ? 16 : 10), 4))
                ok = true;
        if (!ok)
            return false;
    }
    return !n || (n >= 2 && !(p[0] & 64));
}
static void sign_key(Station *s, Octet *p, int n) {
    Octet b[20];
    br_hmac_key_context key;
    br_hmac_key_init(&key, &br_sha1_vtable, s->ptk, 16);
    memset(p + 81, 0, 16);
    mac_sha1(&key, p, n, b);
    memcpy(p + 81, b, 16);
    wipe(b, sizeof b);
    wipe(&key, sizeof key);
}
typedef bool (*KeyInstall)(unsigned, const Octet *, const Octet *);
static int response_key(Station *s, Octet *out, int info) {
    bool second = info == 0x10a;
    int n = 99 + (second ? sizeof station_rsn : 0);
    memcpy(out, s->ap, 6);
    memcpy(out + 6, s->local, 6);
    out[12] = 0x88;
    out[13] = 0x8e;
    Octet *p = out + 14;
    memset(p, 0, n);
    p[0] = 2;
    p[1] = 3;
    p[3] = n - 4;
    p[4] = 2;
    p[5] = info >> 8;
    p[6] = info;
    memcpy(p + 9, s->counter, 8);
    if (second) {
        memcpy(p + 17, s->snonce, 32);
        p[98] = sizeof station_rsn;
        memcpy(p + 99, station_rsn, sizeof station_rsn);
    }
    sign_key(s, p, n);
    return n + 14;
}
// Return a reply length, 0 for discarded frames, -1 for device failure.
// Only a fresh authenticated counter can install receive/transmit keys.
static int station_key(Station *s, const Octet *frame, int len, Octet *reply, KeyInstall install) {
    if (len < 113 || memcmp(frame + 6, s->ap, 6) || memcmp(frame, s->local, 6) ||
        frame[12] != 0x88 || frame[13] != 0x8e)
        return 0;
    const Octet *p = frame + 14;
    int n = p[2] * 256 + p[3] + 4;
    if (p[1] != 3 || p[4] != 2 || n < 99 || n > len - 14 || n > 611 ||
        p[97] * 256 + p[98] != n - 99)
        return 0;
    int flags = p[5] * 256 + p[6], diff = memcmp(p + 9, s->counter, 8);
    if (flags == 0x008a && s->phase < 2 && p[7] == 0 && p[8] == 16) {
        if (s->phase && (!equal_mic(s->anonce, p + 17, 32) || diff))
            return 0;
        if (!s->phase) {
            memcpy(s->anonce, p + 17, 32);
            memcpy(s->counter, p + 9, 8);
            pairwise(s);
            s->phase = 1;
        }
        return response_key(s, reply, 0x10a);
    }
    bool group = flags == 0x1382;
    if (!s->phase || diff < 0 || (group && s->phase < 2) ||
        (!group && (flags != 0x13ca || memcmp(p + 17, s->anonce, 32))))
        return 0;
    Octet copybuf[611];
    memcpy(copybuf, p, n);
    sign_key(s, copybuf, n);
    if (!equal_mic(copybuf + 81, p + 81, 16))
        return 0;
    if (!diff) {
        if (s->phase != 2 || !equal_mic(s->last_mic, p + 81, 16))
            return 0;
        return response_key(s, reply, group ? 0x302 : 0x30a);
    }
    if (!group && s->phase == 2)
        return 0;
    int result = 0;
    if (!open_keys(copybuf + 99, n - 99, s->ptk + 16))
        goto done_keys;
    const Octet *gtk = NULL;
    bool rsn = false;
    for (int pos = 107; pos + 2 <= n;) {
        int id = copybuf[pos], sz = copybuf[pos + 1];
        pos += 2;
        if (id == 221 && !sz)
            break;
        if (sz > n - pos)
            goto done_keys;
        if (id == 48)
            rsn = rsn_supported(copybuf + pos, sz);
        if (id == 221 && sz == 22 && !memcmp(copybuf + pos, "\x00\x0f\xac\x01", 4))
            gtk = copybuf + pos + 4;
        pos += sz;
    }
    if (!gtk || (!group && !rsn))
        goto done_keys;
    if ((!group && !install(0xc0000000u, s->ptk + 32, NULL)) ||
        !install(0x20000000u | (gtk[0] & 3), gtk + 2, p + 65)) {
        result = -1;
        goto done_keys;
    }
    memcpy(s->counter, p + 9, 8);
    memcpy(s->last_mic, p + 81, 16);
    s->phase = 2;
    result = response_key(s, reply, group ? 0x302 : 0x30a);
done_keys:
    wipe(copybuf, sizeof copybuf);
    return result;
}
#endif
