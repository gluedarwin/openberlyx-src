// Descriptor and request fixtures for the OHCI network driver. Use the real
// enumeration, frame codecs and station controller with only USB I/O replaced.
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
typedef uint8_t u8;
typedef uint32_t u32;
typedef struct {
    u32 flags, tail, head, next;
} Ed;
typedef struct {
    u32 flags, buf, next, end;
} Td;
typedef struct {
    u8 addr, slow, mps, configuration, kind, iface, in, out, packet, tx, rx;
    uint16_t vid, pid;
    u8 mac_string, data_if, alternate, caps;
} Device;
static uint64_t ticks;
static bool dirty;
static struct {
    bool offline;
} prefs;
static int carrier = 4, apple, alt, enabled, changed, sent;
static u8 block[2048];
#define DMA(p) ((u32)(uintptr_t)(p))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define delay(x) ((void)0)
#define barrier() ((void)0)
#define start(...) ((void)0)
#define logline(x) ((void)0)
static void network_usb_changed(void) {
    changed++;
}
static void connect_network(void) {}
bool hardware_random(u32 *v) {
    *v = 1;
    return true;
}
static int request(Device *d, int type, int op, int value, int index, void *buf, int n) {
    (void)d;
    if (type == 0 && op == 9)
        return 0;
    if (type == 1 && op == 11) {
        alt = value;
        return 0;
    }
    if (type == 0xc0 && op == 0 && index == 2) {
        memcpy(buf, "\x02\x0a\x01\x02\x03\x04", 6);
        return 6;
    }
    if (type == 0x41 && op == 4 && index == 2)
        return apple ? 0 : -1;
    if (type == 0xc0 && op == 0x45) {
        ((u8 *)buf)[0] = 0;
        ((u8 *)buf)[1] = carrier;
        return 2;
    }
    if (type == 128 && op == 6) {
        if (value == 0x300) {
            memcpy(buf, "\x04\x03\x09\x04", 4);
            return 4;
        }
        assert(value == 0x304 && n == 26);
        u8 *s = buf;
        s[0] = 26;
        s[1] = 3;
        for (int i = 0; i < 12; i++) {
            s[2 + i * 2] = "020A01020304"[i];
            s[3 + i * 2] = 0;
        }
        return 26;
    }
    if (type == 0xa1 && op == 0x80) {
        u8 cfg[28] = {28, 0, 1, 0,  0, 64, 0, 0, 4, 0, 0, 0, 4, 0,
                      0,  0, 0, 64, 0, 0,  4, 0, 0, 0, 4, 0, 8, 0};
        memcpy(buf, cfg, sizeof cfg);
        return sizeof cfg;
    }
    if (type == 0x21 && op == 0x86) {
        enabled = 1;
        return n;
    }
    if (type == 0x21 && op == 0x43)
        return 0;
    return -1;
}
static int bulk(Device *d, bool in, void *buf, int n) {
    assert(n <= 2048 && !in && d->out == 3);
    if (n)
        memcpy(block, buf, sent = n);
    return n;
}
bool usb_send_frame(const u8 *, int);
#include "drivers/usbnet.h"
int main(void) {
    u8 cdc[] = {9,  2,  0,  0, 2,  1, 0, 128, 0, 9, 4,   0, 0,  1, 2, 13, 0, 0, 5,  36, 6, 0, 1,
                13, 36, 15, 4, 0,  0, 0, 0,   0, 0, 0,   0, 0,  9, 4, 1,  0, 0, 10, 0,  1, 0, 9,
                4,  1,  1,  2, 10, 0, 1, 0,   7, 5, 130, 2, 64, 0, 0, 7,  5, 3, 2,  64, 0, 0};
    u8 phone[] = {9, 2, 0, 0, 1,   4, 0,  128, 0, 9, 4, 2, 1, 2,  255, 253,
                  1, 0, 7, 5, 130, 2, 64, 0,   0, 7, 5, 3, 2, 64, 0,   0};
    u8 frame[100] = {2, 10, 1, 2, 3, 4};
    Device d = {0};
    for (unsigned i = 9; i < sizeof cdc; i++)
        assert(!tether_config(&d, cdc, i));
    assert(tether_config(&d, cdc, sizeof cdc) && d.kind == NCM && enabled && alt == 1);
    assert(usb_send_frame(frame, 100) && ncm_parse(&packets, block, sent));
    assert(!memcmp(frame, block + packets.offset[0], 100));
    uplink = NULL;
    cdc[15] = 6;
    assert(tether_config(&d, cdc, sizeof cdc) && d.kind == ECM);
    assert(usb_send_frame(frame, 100) && sent == 100 && !memcmp(frame, block, 100));
    uplink = NULL;
    assert(!tether_config(&d, phone, sizeof phone));
    d.vid = 0x05ac;
    for (apple = 0; apple <= 1; apple++) {
        assert(tether_config(&d, phone, sizeof phone));
        assert(d.kind == (apple ? IPHONE_NCM : IPHETH));
        assert(usb_send_frame(frame, 100) && sent == 100 && !memcmp(frame, block, 100));
        apple_seen = true;
        ticks += 5000;
        apple_poll();
        assert(apple_up && usb_link_ready());
        carrier = 0;
        ticks += 5000;
        apple_poll();
        assert(!usb_link_ready());
        carrier = 4;
        ticks += 5000;
        apple_poll();
        assert(usb_link_ready());
        uplink = NULL;
    }
    assert(changed == 6);
    d.vid = 0x13b1;
    d.pid = 0x0014;
    assert(known_radio(&d));
    d.vid = 0x05ac;
    assert(!known_radio(&d));
    u8 scan[154] = {1, 0, 0, 0, 150, 0, 0, 0, 2};
    scan[16] = 4;
    memcpy(scan + 20, "Test", 4);
    scan[52] = 1;
    memset(scan + 56, 255, 4);
    scan[56] = 206;
    scan[96] = 1;
    scan[116] = 34;
    memcpy(scan + 132, station_rsn, 22);
    parse_scan(scan, sizeof scan);
    assert(wlan_count() == 1 && wlan_signal(0) == -50 && wlan_security(0) == 1);
    scan[152] = 64;
    parse_scan(scan, sizeof scan);
    assert(wlan_security(0) == -1);
    parse_scan(scan, 153);
    assert(!wlan_count());
    puts("PASS CDC NCM, ECM, iPhone legacy and NCM, RF scan descriptors");
}
