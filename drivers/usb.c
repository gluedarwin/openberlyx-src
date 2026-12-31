// OHCI host controller. Single CPU, identity-mapped, coherent DMA below 4 GiB.
// Root ports only. A single control or bulk transaction is outstanding at once.
#include "desktop/apps.h"
#include <string.h>
typedef uint32_t u32;
typedef uint8_t u8;
typedef struct {
    volatile u32 flags, tail, head, next;
} Ed;
typedef struct {
    volatile u32 flags, buf, next, end;
} Td;
typedef struct {
    u8 addr, slow, mps, configuration, kind, iface, in, out, packet, tx, rx;
    uint16_t vid, pid;
    u8 mac_string, data_if, alternate, caps;
} Device;
static volatile u32 *hc;
static volatile u32 hcca[64] __attribute__((aligned(256)));
static Ed command __attribute__((aligned(16)));
static Td transfer[2] __attribute__((aligned(16)));
static u8 bounce[4096] __attribute__((aligned(4096)));
static Device devices[8], *disk;
static struct hid {
    Ed ed;
    Td td[2];
    Device *dev;
    u8 data[8], last[8];
    int slot;
} __attribute__((aligned(16))) hid[8];
static int inputs_count;
static u32 sectors;
#define DMA(p) ((u32)(uintptr_t)(p))
static void barrier(void) {
    asm volatile("mfence" ::: "memory");
}
static void delay(int ms) {
    clock_poll();
    uint64_t t = ticks + ms;
    do
        clock_poll();
    while (ticks < t);
}
static void start(Td *td, Td *dummy, int dir, int toggle, u8 *data, int n) {
    td->flags = 0xf0000000u | (toggle << 24) | (7 << 21) | (dir << 19) | (1 << 18);
    td->buf = n ? DMA(data) : 0;
    td->end = n ? DMA(data + n - 1) : 0;
    td->next = DMA(dummy);
    barrier();
}
static int transact(Device *d, int ep, int dir, int toggle, void *buf, int n, int packet) {
    if (n < 0 || n > 4096)
        return -1;
    int list = ep ? 5 : 4, head = ep ? 10 : 8, bit = ep ? 4 : 2;
    if (dir != 2 && n)
        memcpy(bounce, buf, n);
    command = (Ed){d->addr | (ep << 7) | (d->slow << 13) | (packet << 16), DMA(transfer + 1),
                   DMA(transfer), 0};
    start(transfer, transfer + 1, dir, 2 + toggle, bounce, n);
    hc[head] = DMA(&command);
    hc[head + 1] = 0;
    hc[1] |= 1 << list;
    hc[2] = bit;
    clock_poll();
    uint64_t end = ticks + 600;
    while ((command.head & ~15u) == DMA(transfer) && !(command.head & 1) && ticks < end)
        clock_poll();
    hc[1] &= ~(1u << list);
    barrier();
    if (transfer[0].flags >> 28 || (command.head & 1))
        return -1;
    int got = transfer[0].buf ? (int)(transfer[0].buf - DMA(bounce)) : n;
    if (got < 0 || got > n)
        return -1;
    if (dir == 2 && got)
        memcpy(buf, bounce, got);
    return got;
}
static int request(Device *d, int type, int req, int value, int index, void *buf, int n) {
    uint16_t setup[] = {type | (req << 8), value, index, n};
    if (transact(d, 0, 0, 0, setup, 8, d->mps) != 8)
        return -1;
    int got = n ? transact(d, 0, type & 128 ? 2 : 1, 1, buf, n, d->mps) : 0;
    if (got < 0 || transact(d, 0, type & 128 ? 1 : 2, 1, NULL, 0, d->mps) < 0)
        return -1;
    return got;
}
static int bulk(Device *d, bool in, void *buf, int n) {
    u8 *toggle = in ? &d->rx : &d->tx;
    int got = transact(d, in ? d->in : d->out, in ? 2 : 1, *toggle, buf, n, d->packet);
    if (got < 0)
        return -1;
    *toggle ^= ((got + d->packet - 1) / d->packet) & 1;
    return got;
}
#include "usbnet.h"
static int scsi(int op, u32 lba, int count, void *buf, int n) {
    static u32 tag;
    u8 cmd[31] = {0x55, 0x53, 0x42, 0x43}, reply[13];
    tag++;
    memcpy(cmd + 4, &tag, 4);
    memcpy(cmd + 8, &n, 4);
    cmd[12] = op == 0x2a ? 0 : 128;
    cmd[14] = op == 3 || op == 0x12 ? 6 : 10;
    cmd[15] = op;
    for (int i = 0; i < 4; i++)
        cmd[17 + i] = lba >> (24 - 8 * i);
    if (cmd[14] == 6)
        cmd[19] = n;
    cmd[22] = count >> 8;
    cmd[23] = count;
    if (bulk(disk, false, cmd, 31) != 31)
        return -1;
    int got = n ? bulk(disk, cmd[12] != 0, buf, n) : 0;
    if (got < 0 || bulk(disk, true, reply, 13) != 13 || memcmp(reply, "USBS", 4) ||
        memcmp(reply + 4, cmd + 4, 4) || reply[12] || got != n)
        return -1;
    return 0;
}
u32 usb_sectors(void) {
    return sectors;
}
int usb_blocks(u32 lba, int n, void *data, bool write) {
    if (!disk || n < 1 || n > 8 || lba >= sectors || (unsigned)n > sectors - lba)
        return -1;
    return scsi(write ? 0x2a : 0x28, lba, n, data, n * 512);
}
int usb_sync(void) {
    return sectors ? scsi(0x35, 0, 0, NULL, 0) : 0;
}
static void storage(Device *d) {
    if (disk)
        return;
    disk = d;
    u8 result[36] = {0};
    if (!scsi(0x12, 0, 0, result, sizeof result)) {
        for (int i = 0; i < 3; i++) {
            scsi(3, 0, 0, result, 18);
            if (!scsi(0x25, 0, 0, result, 8) && !memcmp(result + 4, "\0\0\2\0", 4)) {
                u32 cap;
                memcpy(&cap, result, 4);
                sectors = __builtin_bswap32(cap) + 1;
                logline(fmt("USB storage %d sectors", sectors));
                return;
            }
        }
    }
    logline("USB storage unavailable");
    disk = NULL;
}
static void input_device(Device *d) {
    // QEMU's mouse uses a four-byte report including wheel movement.
    // Unknown HID mice stay on the standard three-byte boot protocol.
    bool wheel_report = d->kind == 2 && d->vid == 0x0627 && d->pid == 1;
    request(d, 0x21, 11, wheel_report, d->iface, NULL, 0);
    request(d, 0x21, 10, 0, d->iface, NULL, 0);
    struct hid *h = hid + inputs_count++;
    h->dev = d;
    start(h->td, h->td + 1, 2, 0, h->data, d->packet);
    h->ed = (Ed){d->addr | (d->in << 7) | (d->slow << 13) | (d->packet << 16), DMA(h->td + 1),
                 DMA(h->td), 0};
    if (inputs_count > 1)
        hid[inputs_count - 2].ed.next = DMA(&h->ed);
}
static void enumerate(int port, bool network_only) {
    Device *d = devices + port;
    hc[21 + port] = 16;
    delay(55);
    if (!(hc[21 + port] & 2))
        return;
    d->slow = !!(hc[21 + port] & 512);
    d->mps = 8;
    u8 desc[4096];
    if (request(d, 128, 6, 256, 0, desc, 8) != 8)
        return;
    d->mps = desc[7];
    if (!d->mps || d->mps > 64)
        return;
    if (request(d, 0, 5, port + 1, 0, NULL, 0))
        return;
    d->addr = port + 1;
    delay(4);
    if (request(d, 128, 6, 256, 0, desc, 18) != 18)
        return;
    memcpy(&d->vid, desc + 8, 2);
    memcpy(&d->pid, desc + 10, 2);
    int configs = MIN(8, desc[17]);
    for (int index = 0; index < configs; index++) {
        if (request(d, 128, 6, 512 + index, 0, desc, 9) != 9)
            continue;
        int length = desc[2] + 256 * desc[3];
        if (length >= 9 && length <= 4096 &&
            request(d, 128, 6, 512 + index, 0, desc, length) == length &&
            tether_config(d, desc, length))
            return;
    }
    if (network_only)
        return;
    if (request(d, 128, 6, 512, 0, desc, 9) != 9)
        return;
    int n = desc[2] + 256 * desc[3];
    if (n < 9 || n > 4096 || request(d, 128, 6, 512, 0, desc, n) != n)
        return;
    d->configuration = desc[5];
    for (int i = 0; i + 2 <= n;) {
        u8 *a = desc + i;
        if (a[0] < 2 || i + a[0] > n)
            return;
        if (a[1] == 4 && a[0] >= 9) {
            logline(fmt("Interface %d/%d/%d", a[5], a[6], a[7]));
            if (d->kind)
                break;
            d->iface = a[2];
            if (a[5] == 3 && a[6] == 1 && (a[7] == 1 || a[7] == 2))
                d->kind = a[7];
            if (a[5] == 8 && a[6] == 6 && a[7] == 80)
                d->kind = 8;
        }
        if (a[1] == 5 && a[0] >= 7 && d->kind && (a[3] & 3) == (d->kind == 8 ? 2 : 3)) {
            if (a[2] & 128) {
                d->in = a[2] & 15;
                d->packet = a[4];
            } else
                d->out = a[2] & 15;
        }
        i += a[0];
    }
    logline(fmt("USB port %d protocol %d packet %d", port + 1, d->kind, d->packet));
    if (!d->in || !d->packet || d->packet > 64 || request(d, 0, 9, d->configuration, 0, NULL, 0))
        return;
    if (d->kind == 8 && d->out)
        storage(d);
    else if (d->kind == 1 || d->kind == 2) {
        d->packet = MIN(8, d->packet);
        input_device(d);
    }
}
static int root_ports;
static unsigned root_present;
static void periodic(void) {
    receive_ed.next = inputs_count ? DMA(&hid[0].ed) : 0;
    for (int i = 0; i < 32; i++)
        hcca[i] = uplink ? DMA(&receive_ed) : receive_ed.next;
    barrier();
    if (inputs_count || uplink)
        hc[1] |= 4;
}
void usb_init(void) {
    for (int i = 0; i < 32; i++)
        if ((pci(i, 8) >> 8) == 0x0c0310) {
            hc = (void *)(uintptr_t)(pci(i, 16) & ~15u);
            enable_pci(i);
            break;
        }
    if (!hc)
        return;
    logline("OHCI controller");
    hc[5] = ~0u;
    hc[1] = 0;
    delay(20);
    hc[2] = 1;
    delay(5);
    hc[13] = 0x27782edf;
    hc[16] = 10799;
    hc[17] = 0x628;
    hc[6] = DMA(hcca);
    hc[1] = 128;
    hc[20] = 65536;
    delay(25);
    root_ports = MIN(8u, hc[18] & 255u);
    for (int i = 0; i < root_ports; i++) {
        if (hc[21 + i] & 1) {
            root_present |= 1u << i;
            enumerate(i, false);
        }
        hc[21 + i] = 1u << 16;
    }
    periodic();
}
static void hotplug(void) {
    static uint64_t poll_at;
    if (ticks < poll_at)
        return;
    poll_at = ticks + 350;
    for (int i = 0; i < root_ports; i++) {
        u32 port = hc[21 + i], mask = 1u << i;
        if (!(port & 0x10000) && !!(port & 1) == !!(root_present & mask))
            continue;
        hc[21 + i] = 0x10000;
        if (port & 1)
            root_present |= mask;
        else
            root_present &= ~mask;
        Device *d = devices + i;
        // Existing HID and disk descriptors are owned by their own queues.
        if (d == disk || d->kind == 1 || d->kind == 2)
            continue;
        bool was = d == uplink;
        if (was) {
            hc[1] &= ~4u;
            delay(3);
            radio_reset();
            uplink = NULL;
            packets.count = used = 0;
            periodic();
        }
        memset(d, 0, sizeof *d);
        if ((port & 1) && !uplink) {
            delay(60);
            enumerate(i, true);
            if (d == uplink)
                periodic();
        }
        if (was || d == uplink)
            network_usb_changed();
    }
}
static const u8 keys[128] = {
    [4] = 30, 48, 46,         32,  18,  33,  34,        35,  23,  36,  37,       38, 50, 49, 24, 25,
    16,       19, 31,         20,  22,  47,  17,        45,  21,  44,  [30] = 2, 3,  4,  5,  6,  7,
    8,        9,  10,         11,  28,  1,   14,        15,  57,  12,  13,       26, 27, 43, 43, 39,
    40,       41, 51,         52,  53,  58,  [58] = 59, 60,  61,  62,  63,       64, 65, 66, 67, 68,
    87,       88, [73] = 110, 102, 104, 111, 107,       109, 106, 105, 108,      103};
static bool has(u8 *report, u8 k) {
    for (int i = 2; i < 8; i++)
        if (report[i] == k)
            return true;
    return false;
}
static void keyboard(u8 *old, u8 *data) {
    static const u8 mod[] = {29, 42, 56, 125, 97, 54, 100, 126};
    for (int i = 2; i < 8; i++)
        if (old[i] < 128 && keys[old[i]] && !has(data, old[i]))
            desktop_keycode(keys[old[i]], false);
    for (int i = 0; i < 8; i++)
        if ((old[0] ^ data[0]) & (1 << i))
            desktop_keycode(mod[i], !!(data[0] & (1 << i)));
    for (int i = 2; i < 8; i++)
        if (data[i] < 128 && keys[data[i]] && !has(old, data[i]))
            desktop_keycode(keys[data[i]], true);
}
void usb_poll(void) {
    if (!hc)
        return;
    hotplug();
    apple_poll();
    for (int i = 0; i < inputs_count; i++) {
        struct hid *h = hid + i;
        Td *td = h->td + h->slot;
        if ((h->ed.head & ~15u) == DMA(td))
            continue;
        barrier();
        u8 data[8];
        memcpy(data, h->data, 8);
        bool ok = !(td->flags >> 28);
        int n = td->buf ? (int)(td->buf - DMA(h->data)) : h->dev->packet;
        h->slot ^= 1;
        start(h->td + h->slot, td, 2, 0, h->data, h->dev->packet);
        h->ed.head &= ~1u;
        h->ed.tail = DMA(td);
        if (!ok)
            continue;
        if (h->dev->kind == 1 && n == 8)
            keyboard(h->last, data);
        if (h->dev->kind == 2 && n >= 3) {
            pointer(mx + (int8_t)data[1], my + (int8_t)data[2], data[0] & 1);
            if (n >= 4 && data[3])
                wheel(-(int8_t)data[3]);
        }
        memcpy(h->last, data, 8);
    }
}
void usb_nodes(int dir) {
    extern int new_ram(int, const char *, unsigned, int);
    const char *digits = "0123456789abcdef";
    extern int dev;
    int group = new_ram(dev, "usb", 0040555, 0);
    for (int i = 0; i < 8; i++) {
        Device *d = devices + i;
        if (!d->vid)
            continue;
        int n = new_ram(group, fmt("1-%d", i + 1), 0040555, 0);
        int link = new_ram(dir, fmt("1-%d", i + 1), 0120777, 0);
        if (link >= 0)
            write_file(link, fmt("/dev/usb/1-%d", i + 1));
        int file = new_ram(n, "uevent", 0100444, 0);
        char id[] = "0000/0000/0";
        for (int k = 0; k < 4; k++) {
            id[3 - k] = digits[(d->vid >> (k * 4)) & 15];
            id[8 - k] = digits[(d->pid >> (k * 4)) & 15];
        }
        if (file >= 0)
            write_file(file, fmt("PRODUCT=%s\nBUSNUM=001\nDEVNUM=%03d\n", id, i + 1));
    }
}
