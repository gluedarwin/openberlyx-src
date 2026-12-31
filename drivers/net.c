#include <string.h>
/* One RTL8139 or USB NIC and a single-threaded, polled lwIP network stack. */
#include "connman_state.h"
#include "wlan.h"
#include "kernel/native.h"
#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "lwip/etharp.h"
#include "lwip/ethip6.h"
#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/timeouts.h"
#include "netif/ethernet.h"

static uint16_t io, wired;
static bool attached;
// RTL8139 RCR.RBLEN=10b, no wrap: leave spill space after the ring.
enum { RX_LEN = 32768, RX_CFG = (1 << 12) | (1 << 7) | 10 };
static uint8_t pool[RX_LEN + 2048] __attribute__((aligned(256)));
static uint8_t packets[4][1536] __attribute__((aligned(256)));
static unsigned pos, seq;
static struct netif nic;
static char a[24], g[24], ns[24];
const char *net_state, *address = a, *router = g, *dns = ns;
bool connected;
unsigned rx, tx;
static enum connman_service_state service;
static uint64_t lease_deadline, retry_at;
static char mask[24];
const char *network_mask(void) {
    return *mask ? mask : "-";
}
const char *network_service(void) {
    const char *label = state2string(service);
    return label ? label : "unavailable";
}
static void transition(enum connman_service_state state, const char *reason) {
    service = state;
    connected = is_connected_state(state);
    net_state = reason;
    if (!connected)
        a[0] = g[0] = ns[0] = mask[0] = 0;
    dirty = true;
}
static void configuring(void) {
    lease_deadline = ticks + 30000;
    transition(CONNMAN_SERVICE_STATE_CONFIGURATION, "Requesting DHCP lease");
}
static void failure(void) {
    retry_at = ticks + 15000;
    transition(CONNMAN_SERVICE_STATE_FAILURE, "DHCP failed • retrying in 15 seconds");
}
uint32_t sys_now(void) {
    return ticks;
}
bool hardware_random(uint32_t *out) {
    unsigned a, b, c, d;
    asm volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1));
    if (!(c & (1u << 30)))
        return false;
    for (int i = 0; i < 10; i++) {
        unsigned char ok;
        unsigned v;
        asm volatile("rdrand %0; setc %1" : "=r"(v), "=qm"(ok)::"cc");
        if (ok) {
            *out = v;
            return true;
        }
    }
    return false;
}
uint32_t ob_rand(void) {
    uint32_t n;
    if (!hardware_random(&n))
        asm volatile("rdtsc" : "=a"(n)::"rdx");
    return n;
}
void ob_diag(const char *s, ...) {
    logline(s);
}
void ob_assert(const char *s) {
    logline(s);
    for (;;)
        asm volatile("hlt");
}
static err_t transmit(struct netif *iface, struct pbuf *p) {
    (void)iface;
    if (p->tot_len > 1536)
        return ERR_IF;
    if (!io) {
        pbuf_copy_partial(p, packets[0], p->tot_len, 0);
        if (!usb_send_frame(packets[0], p->tot_len))
            return ERR_IF;
        tx++;
        return ERR_OK;
    }
    unsigned i = seq % 4;
    if (!(inl(io + 0x10 + i * 4) & (1 << 13)))
        return ERR_MEM;
    seq++;
    memset(packets[i], 0, 60);
    pbuf_copy_partial(p, packets[i], p->tot_len, 0);
    outl(io + 0x20 + i * 4, (uintptr_t)packets[i]);
    outl(io + 0x10 + i * 4, MAX(p->tot_len, 60));
    tx++;
    return ERR_OK;
}
static err_t configure(struct netif *n) {
    n->name[0] = 'o';
    n->name[1] = 'b';
    n->mtu = 1500;
    n->hwaddr_len = 6;
    if (!io)
        usb_network(n->hwaddr);
    else
        for (int i = 0; i < 6; i++)
            n->hwaddr[i] = inb(io + i);
    n->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
    n->output = etharp_output;
    n->output_ip6 = ethip6_output;
    n->linkoutput = transmit;
    return ERR_OK;
}
void connect_network(void) {
    if (!io && !usb_network(NULL)) {
        transition(CONNMAN_SERVICE_STATE_UNKNOWN, "No supported network adapter");
        return;
    }
    if (wlan_present() && prefs.offline)
        wlan_leave();
    if (connected && !prefs.offline && dhcp_renew(&nic) == ERR_OK) {
        logline("DHCP renewal requested");
        return;
    }
    transition(CONNMAN_SERVICE_STATE_DISCONNECT, "Disconnecting");
    dhcp_release_and_stop(&nic);
    netif_set_down(&nic);
    netif_set_link_down(&nic);
    netif_set_addr(&nic, ip_2_ip4(IP4_ADDR_ANY), ip_2_ip4(IP4_ADDR_ANY), ip_2_ip4(IP4_ADDR_ANY));
    dns_setserver(0, IP_ADDR_ANY);
    if (prefs.offline) {
        if (io)
            outb(io + 0x37, 0);
        transition(CONNMAN_SERVICE_STATE_IDLE, "Disconnected");
        return;
    }
    if (!io && !usb_link_ready()) {
        transition(CONNMAN_SERVICE_STATE_IDLE, "Enable Personal Hotspot");
        return;
    }
    if (wlan_present() && !wlan_up()) {
        transition(CONNMAN_SERVICE_STATE_ASSOCIATION, "Choose a Wi-Fi network");
        return;
    }
    transition(CONNMAN_SERVICE_STATE_ASSOCIATION, "Starting Ethernet");
    if (io) {
        pos = seq = 0;
        outb(io + 0x37, 0x10);
        for (int n = 0; n < 100000 && (inb(io + 0x37) & 0x10); n++)
            asm volatile("pause");
        outl(io + 0x30, (uintptr_t)pool);
        outw(io + 0x3c, 0);
        outb(io + 0x37, 12);
        outl(io + 0x44, RX_CFG);
    }
    netif_set_link_up(&nic);
    netif_set_up(&nic);
    if (dhcp_start(&nic) == ERR_OK)
        configuring();
    else
        failure();
}
void network_init(void) {
    lwip_init();
    int slot = find_pci(0x813910ec);
    if (slot >= 0) {
        enable_pci(slot);
        wired = io = pci(slot, 16) & ~3;
        outb(io + 0x52, 0);
    }
    network_usb_changed();
}
void network_usb_changed(void) {
    if (attached) {
        if (io)
            outb(io + 0x37, 0);
        dhcp_stop(&nic);
        dhcp_cleanup(&nic);
        netif_set_down(&nic);
        netif_remove(&nic);
        attached = false;
    }
    transition(CONNMAN_SERVICE_STATE_IDLE, "Updating network interface");
    io = usb_network(NULL) ? 0 : wired;
    if (io || usb_network(NULL)) {
        memset(&nic, 0, sizeof nic);
        netif_add(&nic, ip_2_ip4(IP4_ADDR_ANY), ip_2_ip4(IP4_ADDR_ANY), ip_2_ip4(IP4_ADDR_ANY),
                  NULL, configure, ethernet_input);
        netif_create_ip6_linklocal_address(&nic, 1);
        nic.ip6_autoconfig_enabled = 1;
        netif_set_default(&nic);
        attached = true;
    }
    connect_network();
}
void network_poll(void) {
    static ip4_addr_t last_ip, last_gateway, last_mask;
    static ip_addr_t last_dns;
    sys_check_timeouts();
    netif_poll_all();
    if ((!io && !usb_network(NULL)) || prefs.offline)
        return;
    if (wlan_present())
        wlan_poll();
    if (!io) {
        static unsigned char frame[1536];
        int len = usb_receive_frame(frame);
        if (len && wlan_present() && wlan_rx(frame, len))
            return;
        if (len) {
            struct pbuf *p = pbuf_alloc(PBUF_RAW, len, PBUF_POOL);
            rx++;
            extern void link_receive(const unsigned char *, int);
            link_receive(frame, len);
            if (p && (pbuf_take(p, frame, len) != ERR_OK || nic.input(p, &nic) != ERR_OK))
                pbuf_free(p);
        }
    }
    static uint64_t stalled;
    for (int i = 0; io && i < 64 && !(inb(io + 0x37) & 1); i++) {
        asm volatile("" ::: "memory");
        int len = pool[pos + 2] + pool[pos + 3] * 256;
        // 0xfff0 marks an unfinished DMA. Poll again before declaring a
        // stall, then rearm RX so one invalid header cannot wedge the NIC.
        if (len == 0xfff0 || len < 18 || len > 1536) {
            if (!stalled)
                stalled = ticks + 100;
            if (ticks < stalled)
                break;
            outb(io + 0x37, 4);
            pos = 0;
            outl(io + 0x30, (uintptr_t)pool);
            outb(io + 0x37, 12);
            outl(io + 0x44, RX_CFG);
            outw(io + 0x38, 0xfff0);
            outw(io + 0x3e, 0xffff);
            logline("Rearmed RTL8139 receive ring");
            stalled = 0;
            break;
        }
        stalled = 0;
        if (pool[pos] & 1) {
            struct pbuf *p = pbuf_alloc(PBUF_RAW, len - 4, PBUF_POOL);
            rx++;
            extern void link_receive(const unsigned char *, int);
            link_receive(pool + pos + 4, len - 4);
            if (p &&
                (pbuf_take(p, pool + pos + 4, len - 4) != ERR_OK || nic.input(p, &nic) != ERR_OK))
                pbuf_free(p);
        }
        pos = (pos + len + 7) & (RX_LEN - 4);
        outw(io + 0x38, pos - 16);
        outw(io + 0x3e, 0xffff);
    }
    if (dhcp_supplied_address(&nic)) {
        if (!connected || !ip4_addr_cmp(&last_ip, netif_ip4_addr(&nic)) ||
            !ip_addr_cmp(&last_dns, dns_getserver(0)) ||
            !ip4_addr_cmp(&last_gateway, netif_ip4_gw(&nic)) ||
            !ip4_addr_cmp(&last_mask, netif_ip4_netmask(&nic))) {
            last_ip = *netif_ip4_addr(&nic);
            last_gateway = *netif_ip4_gw(&nic);
            last_mask = *netif_ip4_netmask(&nic);
            last_dns = *dns_getserver(0);
            ip4addr_ntoa_r(&last_ip, a, sizeof a);
            ip4addr_ntoa_r(&last_gateway, g, sizeof g);
            ip4addr_ntoa_r(&last_mask, mask, sizeof mask);
            ipaddr_ntoa_r(&last_dns, ns, sizeof ns);
            transition(CONNMAN_SERVICE_STATE_READY, "Connected via DHCP");
            logline(fmt("DHCP %s DNS %s", a, ns));
        }
    } else if (connected)
        configuring();
    else if (service == CONNMAN_SERVICE_STATE_CONFIGURATION && ticks >= lease_deadline)
        failure();
    else if (service == CONNMAN_SERVICE_STATE_FAILURE && ticks >= retry_at)
        connect_network();
}

static const char *mac_text(const unsigned char *a) {
    static char s[18];
    const char *hex = "0123456789abcdef";
    for (int j = 0; j < 6; j++) {
        s[j * 3] = hex[a[j] >> 4];
        s[j * 3 + 1] = hex[a[j] & 15];
        s[j * 3 + 2] = j < 5 ? ':' : 0;
    }
    return s;
}
const char *network_mac(void) {
    return io || usb_network(NULL) ? mac_text(nic.hwaddr) : "-";
}
void arp_list(char *buf, int cap) {
    strcopy(buf, "IP address       HW type     Flags       HW address            Mask     Device\n",
            cap);
    for (int i = 0; i < ARP_TABLE_SIZE; i++) {
        ip4_addr_t *ip;
        struct netif *iface;
        struct eth_addr *mac;
        if (etharp_get_entry(i, &ip, &iface, &mac)) {
            const char *s = fmt("%s 0x1 0x2 %s * eth0\n", ip4addr_ntoa(ip), mac_text(mac->addr));
            int n = strlen(buf);
            strcopy(buf + n, s, cap - n);
        }
    }
}

int link_info(unsigned char *dst) {
    if (!io && !usb_network(NULL))
        return -19;
    memcpy(dst, nic.hwaddr, 6);
    return 0;
}
int link_send(const unsigned char *a, const unsigned char *data, int n) {
    if ((!io && !usb_network(NULL)) || prefs.offline)
        return -101;
    struct pbuf *p = pbuf_alloc(PBUF_RAW, n + 14, PBUF_RAM);
    if (!p)
        return -105;
    unsigned char *b = p->payload;
    memcpy(b, a + 12, 6);
    memcpy(b + 6, nic.hwaddr, 6);
    memcpy(b + 12, a + 2, 2);
    memcpy(b + 14, data, n);
    int rc = transmit(&nic, p);
    pbuf_free(p);
    return rc ? -5 : n;
}
