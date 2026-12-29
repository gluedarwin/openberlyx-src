// Full-speed OHCI tethering. One packet per periodic slot keeps IN NAKs
// from blocking the desktop, control endpoint or synchronous storage I/O.
enum { RNDIS = 9, IPHETH = 10 };
static Device *uplink;
static u8 usb_mac[6], segment[64] __attribute__((aligned(64)));
static Ed receive_ed __attribute__((aligned(16)));
static Td receive_td[2] __attribute__((aligned(16)));
static int receive_slot;
static bool rndis_command(Device *d, u32 *msg, u32 *reply, int min) {
    static u32 serial;
    msg[2] = ++serial;
    if (request(d, 0x21, 0, 0, d->iface, msg, msg[1]) != (int)msg[1])
        return false;
    for (int attempt = 0; attempt < 12; attempt++) {
        delay(5);
        int n = request(d, 0xa1, 1, 0, d->iface, reply, 1024);
        if (n < 16 || reply[0] != (msg[0] | 0x80000000u) || reply[2] != serial)
            continue;
        return reply[1] >= (unsigned)min && reply[1] <= (unsigned)n && !reply[3];
    }
    return false;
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
    } else {
        if (request(d, 0xc0, 0, 0, d->iface, reply, 64) < 6)
            return false;
        memcpy(usb_mac, reply, 6);
        if (request(d, 1, 11, 1, d->iface, NULL, 0))
            return false;
    }
    if (usb_mac[0] & 1)
        return false;
    uplink = d;
    start(receive_td, receive_td + 1, 2, 0, segment, d->packet);
    receive_ed =
        (Ed){d->addr | (d->in << 7) | (d->packet << 16), DMA(receive_td + 1), DMA(receive_td), 0};
    logline(d->kind == RNDIS ? "USB RNDIS ready" : "USB iPhone legacy Ethernet ready");
    return true;
}
static bool tether_config(Device *d, u8 *desc, int n) {
    if (uplink || d->slow)
        return false;
    int type = 0, iface = 0, ep_in = 0, ep_out = 0, mps = 0;
    bool data = false;
    for (int i = 9; i + 2 <= n; i += desc[i]) {
        u8 *a = desc + i;
        if (a[0] < 2 || i + a[0] > n)
            return false;
        if (a[1] == 4 && a[0] >= 9) {
            if (ep_in && ep_out)
                break;
            data = false;
            if ((a[5] == 2 && a[6] == 2 && a[7] == 255) ||
                (a[5] == 224 && a[6] == 1 && a[7] == 3)) {
                type = RNDIS;
                iface = a[2];
            } else if (type == RNDIS && a[5] == 10 && a[3] == 0)
                data = true;
            else if (d->vid == 0x05ac && a[5] == 255 && a[6] == 253 && a[7] == 1 && a[3] == 1) {
                type = IPHETH;
                iface = a[2];
                data = true;
            }
        }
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
    if (request(d, 0, 9, desc[5], 0, NULL, 0) || !tether_start(d))
        logline("USB tether setup failed");
    return true;
}
const char *usb_network(u8 *mac) {
    if (!uplink)
        return NULL;
    if (mac)
        memcpy(mac, usb_mac, 6);
    return uplink->kind == RNDIS ? "USB RNDIS" : "iPhone USB";
}
bool usb_send_frame(const u8 *frame, int len) {
    if (!uplink || len < 14 || len > 1514)
        return false;
    u32 data[400] = {0};
    int prefix = uplink->kind == RNDIS ? 44 : 0;
    data[0] = 1;
    data[1] = len + prefix;
    data[2] = 36;
    data[3] = len;
    memcpy((u8 *)data + prefix, frame, len);
    int size = len + prefix;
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
    static u32 words[512];
    static unsigned used;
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
    unsigned offset = 2, len = used - 2;
    if (uplink->kind == RNDIS) {
        if (used >= 44 && words[0] == 1 && words[1] >= 44 && words[1] <= sizeof words) {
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
    memcpy(out, (u8 *)words + offset, len);
    return len;
}
