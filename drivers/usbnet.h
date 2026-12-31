// Full-speed OHCI tethering. One packet per periodic slot keeps IN NAKs
// from blocking the desktop, control endpoint or synchronous storage I/O.
enum { RNDIS = 9, IPHETH = 10, ECM = 11, IPHONE_NCM = 12, NCM = 13 };
#include "ncm.h"
static Device *uplink;
static struct ncm_tx tx_ncm;
static unsigned used;
static struct ncm_packets packets;
static bool apple_seen;
static uint64_t next_carrier;
static bool apple_up;

static u8 usb_mac[6], segment[64] __attribute__((aligned(64)));
static Ed receive_ed __attribute__((aligned(16)));
static Td receive_td[2] __attribute__((aligned(16)));
static int receive_slot;
static bool rndis_io(Device *d, u32 *msg, u32 *reply, int min, int cap) {
    static u32 serial;
    msg[2] = ++serial;
    if (request(d, 0x21, 0, 0, d->iface, msg, msg[1]) != (int)msg[1])
        return false;
    for (int attempt = 0; attempt < 12; attempt++) {
        delay(5);
        int n = request(d, 0xa1, 1, 0, d->iface, reply, cap);
        if (n < 16 || reply[0] != (msg[0] | 0x80000000u) || reply[2] != serial)
            continue;
        return reply[1] >= (unsigned)min && reply[1] <= (unsigned)n && !reply[3];
    }
    return false;
}
static bool rndis_command(Device *d, u32 *msg, u32 *reply, int min) {
    return rndis_io(d, msg, reply, min, 1024);
}
#include "radio.h"
// USB CDC Ethernet devices carry their MAC as a UTF-16LE string.
static bool start_ecm(Device *d) {
    u8 string[26], languages[64];
    if (!d->mac_string || request(d, 128, 6, 0x300, 0, languages, sizeof languages) < 4)
        return false;
    int lang = languages[2] + 256 * languages[3];
    if (request(d, 128, 6, 0x300 | d->mac_string, lang, string, 26) != 26 || string[1] != 3)
        return false;
    for (int i = 0; i < 12; i++) {
        u8 c = string[2 + i * 2];
        int n = c >= '0' && c <= '9'                 ? c - '0'
                : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10
                                                     : -1;
        if (n < 0 || string[3 + i * 2])
            return false;
        if (i & 1)
            usb_mac[i / 2] |= n;
        else
            usb_mac[i / 2] = n << 4;
    }
    if (d->alternate && request(d, 1, 11, d->alternate, d->data_if, NULL, 0))
        return false;
    if (d->kind == NCM && !(d->caps & 1))
        return true;
    return !request(d, 0x21, 0x43, 0x0c, d->iface, NULL, 0);
}
static bool start_ncm(Device *d) {
    uint8_t cfg[28];
    int n = request(d, 0xa1, 0x80, 0, d->iface, cfg, 28);
    if (!ncm_params(&tx_ncm, cfg, n))
        return false;
    uint32_t max = MIN(16384u, ncm32(cfg + 4));
    if ((cfg[2] & 2) && request(d, 0x21, 0x84, 0, d->iface, NULL, 0))
        return false;
    if ((d->caps & 16) && request(d, 0x21, 0x8a, 0, d->iface, NULL, 0))
        return false;
    if (request(d, 0x21, 0x86, 0, d->iface, &max, 4) != 4)
        return false;
    return start_ecm(d);
}
static bool tether_start(Device *d) {
    u32 reply[256];
    if (d->kind == RNDIS) {
        u32 init[] = {2, 24, 0, 1, 0, 2048};
        u32 mac[] = {4, 28, 0, 0x01010102, 0, 0, 0};
        u32 filter[] = {5, 32, 0, 0x0001010e, 4, 20, 0, 0x0d};
        if (!rndis_command(d, init, reply, 52) || !rndis_command(d, mac, reply, 30))
            return false;
        if (reply[4] != 6 || reply[5] < 16 || reply[5] > reply[1] - 14)
            return false;
        memcpy(usb_mac, (u8 *)reply + 8 + reply[5], 6);
        if (!rndis_command(d, filter, reply, 16))
            return false;
    } else if (d->kind == NCM) {
        if (!start_ncm(d))
            return false;
    } else if (d->kind == ECM) {
        if (!start_ecm(d))
            return false;
    } else {
        if (request(d, 0xc0, 0, 0, d->iface, reply, 64) < 6)
            return false;
        memcpy(usb_mac, reply, 6);
        apple_seen = apple_up = false;
        next_carrier = 0;
        // Apple accepts Ethernet on TX in either mode. Newer models
        // optionally aggregate RX frames into NTH16/NDP16 blocks.
        if (!request(d, 0x41, 4, 0, 2, NULL, 0))
            d->kind = IPHONE_NCM;
        if (request(d, 1, 11, 1, d->iface, NULL, 0))
            return false;
    }
    if (usb_mac[0] & 1)
        return false;
    uplink = d;
    radio_reset();
    radio = d->kind == RNDIS && known_radio(d);
    if (radio)
        logline("USB RNDIS Wi-Fi radio detected");
    receive_slot = used = packets.count = packets.next = 0;
    start(receive_td, receive_td + 1, 2, 0, segment, d->packet);
    receive_ed =
        (Ed){d->addr | (d->in << 7) | (d->packet << 16), DMA(receive_td + 1), DMA(receive_td), 0};
    logline(d->kind == RNDIS        ? "USB RNDIS ready"
            : d->kind == NCM        ? "USB CDC NCM ready"
            : d->kind == ECM        ? "USB CDC Ethernet ready"
            : d->kind == IPHONE_NCM ? "USB iPhone NCM ready"
                                    : "USB iPhone legacy Ethernet ready");
    return true;
}
static bool tether_config(Device *d, u8 *desc, int n) {
    if (uplink || d->slow)
        return false;
    int type = 0, iface = 0, ep_in = 0, ep_out = 0, mps = 0, slave = -1;
    bool data = false;
    for (int i = 9; i + 2 <= n; i += desc[i]) {
        u8 *a = desc + i;
        if (a[0] < 2 || i + a[0] > n)
            return false;
        if (a[1] == 4 && a[0] >= 9) {
            if (ep_in && ep_out)
                break;
            data = false;
            ep_in = ep_out = 0;
            if ((a[5] == 2 && a[6] == 2 && a[7] == 255) ||
                (a[5] == 224 && a[6] == 1 && a[7] == 3)) {
                type = RNDIS;
                iface = a[2];
            } else if (a[5] == 2 && (a[6] == 6 || a[6] == 13) && !a[7]) {
                type = a[6] == 13 ? NCM : ECM;
                iface = a[2];
                d->mac_string = 0;
            } else if ((type == ECM || type == NCM || type == RNDIS) && a[5] == 10 && a[4] >= 2 &&
                       (slave < 0 || slave == a[2])) {
                data = true;
                d->data_if = a[2];
                d->alternate = a[3];
            } else if (d->vid == 0x05ac && a[5] == 255 && a[6] == 253 && a[7] == 1 && a[3] == 1) {
                type = IPHETH;
                iface = a[2];
                data = true;
            }
        }
        if (type && a[1] == 0x24 && a[0] >= 5 && a[2] == 6 && a[3] == iface)
            slave = a[4];
        if (type == NCM && a[1] == 0x24 && a[0] >= 6 && a[2] == 0x1a)
            d->caps = a[5];
        if ((type == ECM || type == NCM) && a[1] == 0x24 && a[0] >= 13 && a[2] == 15)
            d->mac_string = a[3];
        if (data && a[1] == 5 && a[0] >= 7 && (a[3] & 3) == 2) {
            if (a[5] || a[4] != 64)
                return false;
            mps = a[4];
            if (a[2] & 128)
                ep_in = a[2] & 15;
            else
                ep_out = a[2] & 15;
        }
    }
    if (!type || !ep_in || !ep_out)
        return false;
    d->kind = type;
    d->iface = iface;
    d->in = ep_in;
    d->out = ep_out;
    d->packet = mps;
    if (request(d, 0, 9, desc[5], 0, NULL, 0) ||
        (type == RNDIS && d->alternate && request(d, 1, 11, d->alternate, d->data_if, NULL, 0)) ||
        !tether_start(d)) {
        logline("USB tether setup failed");
        d->kind = d->in = d->out = d->mac_string = d->caps = d->alternate = 0;
        return false;
    }
    return true;
}
const char *usb_network(u8 *mac) {
    if (!uplink)
        return NULL;
    if (mac)
        memcpy(mac, usb_mac, 6);
    if (radio)
        return "Wi-Fi";
    return uplink->kind == RNDIS        ? "USB RNDIS"
           : uplink->kind == NCM        ? "USB CDC NCM"
           : uplink->kind == ECM        ? "USB Ethernet"
           : uplink->kind == IPHONE_NCM ? "iPhone USB NCM"
                                        : "iPhone USB";
}
bool usb_send_frame(const u8 *frame, int len) {
    if (!uplink || len < 14 || len > 1514)
        return false;
    u32 data[512] = {0};
    int prefix = uplink->kind == RNDIS ? 44 : 0;
    data[0] = 1;
    data[1] = len + prefix;
    data[2] = 36;
    data[3] = len;
    memcpy((u8 *)data + prefix, frame, len);
    int size = len + prefix;
    if (uplink->kind == NCM) {
        size = ncm_build(&tx_ncm, (uint8_t *)data, sizeof data, frame, len);
        if (!size)
            return false;
    }
    if (bulk(uplink, false, data, size) != size)
        return false;
    if (size % 64 == 0) {
        if (bulk(uplink, false, data, 0) != 0)
            return false;
        uplink->tx ^= 1;
    }
    return true;
}

int usb_receive_frame(u8 *out) {
    static u32 words[16384];

    if (packets.next < packets.count)
        return ncm_take(&packets, (u8 *)words, out);

    Td *td = receive_td + receive_slot;
    if (!uplink || (receive_ed.head & ~15u) == DMA(td))
        return 0;
    barrier();
    int n = td->buf ? (int)(td->buf - DMA(segment)) : 64;
    bool error = td->flags >> 28 || n < 0 || n > 64 || used + n > sizeof words;
    if (!error) {
        memcpy((u8 *)words + used, segment, n);
        used += n;
    }
    receive_slot ^= 1;
    start(receive_td + receive_slot, td, 2, 0, segment, 64);
    receive_ed.head &= ~1u;
    receive_ed.tail = DMA(td);
    if (error) {
        used = 0;
        return 0;
    }
    unsigned offset = uplink->kind == ECM ? 0 : 2, len = used - offset;
    if (uplink->kind == IPHONE_NCM || uplink->kind == NCM) {
        if (n == 64 && used < sizeof words && (used < 12 || ncm16((u8 *)words + 8) != used))
            return 0;
        unsigned total = used;
        used = 0;
        if (!ncm_parse(&packets, (u8 *)words, total))
            return 0;
        if (uplink->kind == IPHONE_NCM)
            if (!apple_seen)
                apple_seen = apple_up = true;
        return ncm_take(&packets, (u8 *)words, out);
    }
    if (uplink->kind == RNDIS) {
        if (used >= 44 && words[0] == 1 && words[1] >= 44 && words[1] <= 2048) {
            if (used < words[1] && n == 64)
                return 0;
            if (used < words[1] || words[2] < 36 || words[2] > words[1] - 8) {
                used = 0;
                return 0;
            }
            offset = 8 + words[2];
            len = words[3];
            if (len > words[1] - offset) {
                used = 0;
                return 0;
            }
        } else {
            used = 0;
            return 0;
        }
    } else if (n == 64)
        return 0;
    used = 0;
    if (len < 14 || len > 1514)
        return 0;
    if (uplink->kind == IPHETH)
        if (!apple_seen)
            apple_seen = apple_up = true;
    memcpy(out, (u8 *)words + offset, len);
    return len;
}

bool usb_link_ready(void) {
    return !uplink || (uplink->kind != IPHETH && uplink->kind != IPHONE_NCM) || !apple_seen ||
           apple_up;
}
static void apple_poll(void) {
    if (!uplink || !(uplink->kind == IPHETH || uplink->kind == IPHONE_NCM) || !apple_seen ||
        ticks < next_carrier)
        return;
    next_carrier = ticks + 4000;
    u8 status[64];
    int n = request(uplink, 0xc0, 0x45, 0, 2, status, sizeof status);
    if (n <= 0)
        return;
    bool up = status[n > 1 ? 1 : 0] == 4;
    if (up != apple_up) {
        apple_up = up;
        logline(up ? "iPhone Personal Hotspot active" : "iPhone Personal Hotspot inactive");
        network_usb_changed();
    }
}
