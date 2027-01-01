// berlyx-utils IPv4 and IPv6 sockets over the OB lwIP interface. All callbacks run
// from network_poll on the same core as process scheduling.
#include "internal.h"
#include "lwip/raw.h"
#include "lwip/tcp.h"
#include "lwip/udp.h"
typedef struct {
    uint16_t family, port;
    uint32_t addr;
    uint32_t v6[4], zone;
} Address;
typedef struct {
    struct tcp_pcb *tcp;
    struct udp_pcb *udp;
    struct raw_pcb *raw;
    bool used, opening, established, fin, listening;
    int family, parent, hop, unix_id, peer_id, pair, kind;
    bool bound, control, dual;
    int packet_type;
    byte ll_address[20];
    unsigned send_size, recv_size;
    unsigned filter[8];
    U timeout;
    int error;
    Address remote, local, sender;
    struct pbuf *packet;
    unsigned head, size;
    byte ring[16384];
} Socket;
static Socket sockets[8];
static Address encode(const ip_addr_t *ip, u16_t port) {
    Address a = {.family = IP_IS_V6(ip) ? 10 : 2, .port = lwip_htons(port)};
    if (a.family == 2)
        a.addr = ip4_addr_get_u32(ip_2_ip4(ip));
    else
        memcpy(a.v6, ip_2_ip6(ip)->addr, 16);
    return a;
}
static ip_addr_t decode(const Address *a) {
    ip_addr_t ip = {0};
    if (a->family == 2)
        ip_2_ip4(&ip)->addr = a->addr;
    else {
        IP_SET_TYPE_VAL(ip, IPADDR_TYPE_V6);
        memcpy(ip_2_ip6(&ip)->addr, a->v6, 16);
    }
    return ip;
}
static err_t tcp_ready(void *arg, struct tcp_pcb *pcb, err_t e) {
    Socket *s = arg;
    s->established = e == ERR_OK;
    s->local = encode(&pcb->local_ip, pcb->local_port);
    return ERR_OK;
}
static void tcp_lost(void *arg, err_t e) {
    Socket *s = arg;
    s->tcp = NULL;
    s->fin = true;
    s->error = e == ERR_RST ? 104 : 110;
}
static err_t received(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err) {
    (void)pcb;
    (void)err;
    Socket *s = arg;
    if (!p) {
        s->fin = true;
        return ERR_OK;
    }
    if (s->size + p->tot_len > sizeof s->ring)
        return ERR_MEM;
    unsigned pos = (s->head + s->size) % sizeof s->ring;
    unsigned n = MIN(p->tot_len, sizeof s->ring - pos);
    pbuf_copy_partial(p, s->ring + pos, n, 0);
    if (p->tot_len > n)
        pbuf_copy_partial(p, s->ring, p->tot_len - n, n);
    s->size += p->tot_len;
    pbuf_free(p);
    return ERR_OK;
}
static void datagram(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr,
                     u16_t port) {
    (void)pcb;
    Socket *s = arg;
    if (s->packet) {
        pbuf_free(p);
        return;
    }
    s->packet = p;
    s->sender = encode(addr, port);
}
static u8_t raw_input(void *arg, struct raw_pcb *pcb, struct pbuf *p, const ip_addr_t *from) {
    (void)pcb;
    Socket *s = arg;
    int off = s->family == 10 ? 40 : 0;
    if (s->packet || p->tot_len < off + 8)
        return 0;
    if (off) {
        byte type = pbuf_get_at(p, off);
        if (s->filter[type / 32] & (1u << (type % 32)))
            return 0;
        s->hop = pbuf_get_at(p, 7);
    } else if (pbuf_get_at(p, 20) == 8)
        return 0;
    struct pbuf *q = pbuf_alloc(PBUF_RAW, p->tot_len - off, PBUF_RAM);
    if (!q)
        return 0;
    pbuf_copy_partial(p, q->payload, q->len, off);
    s->sender = encode(from, 0);
    s->packet = q;
    return 0;
}
static err_t accepted(void *arg, struct tcp_pcb *pcb, err_t e) {
    Socket *listener = arg;
    if (!listener || e != ERR_OK || !pcb)
        return ERR_MEM;
    for (int i = 0; i < LEN(sockets); i++)
        if (!sockets[i].used) {
            Socket *s = sockets + i;
            s->used = true;
            s->family = listener->family;
            s->parent = 1 + (listener - sockets);
            s->tcp = pcb;
            s->remote = encode(&pcb->remote_ip, pcb->remote_port);
            tcp_arg(pcb, s);
            tcp_recv(pcb, received);
            tcp_err(pcb, tcp_lost);
            return tcp_ready(s, pcb, e);
        }
    return ERR_MEM;
}
void socket_drop(File *f) {
    Socket *s = sockets + f->channel;
    if (s->pair) {
        Socket *other = sockets + s->pair - 1;
        other->pair = 0;
        other->fin = true;
    }
    if (s->raw)
        raw_remove(s->raw);
    if (s->bound && s->unix_id > 0 && ramfile[s->unix_id])
        nodes[s->unix_id].kind = 0;
    if (s->listening) {
        for (int i = 0; i < LEN(sockets); i++)
            if (sockets[i].parent == 1 + f->channel)
                socket_drop(&(File){.channel = i});
        tcp_arg(s->tcp, NULL);
        tcp_accept(s->tcp, NULL);
        tcp_close(s->tcp);
    } else if (s->tcp) {
        tcp_arg(s->tcp, NULL);
        tcp_recv(s->tcp, NULL);
        tcp_err(s->tcp, NULL);
        if (!s->established || tcp_close(s->tcp) != ERR_OK)
            tcp_abort(s->tcp);
    }
    if (s->packet)
        pbuf_free(s->packet);
    if (s->udp)
        udp_remove(s->udp);
    memset(s, 0, sizeof *s);
}
int socket_create(U family, U mode, U protocol) {
    if ((family == 1 && (mode & 15) == 2 && !protocol) ||
        (family == 2 && (mode & 15) == 3 && protocol == 255) ||
        (family == 17 && (mode & 15) == 2 &&
         (protocol == 0 || protocol == 8 || protocol == 0x0608 || protocol == 0x608))) {
        for (int i = 0; i < LEN(sockets); i++)
            if (!sockets[i].used) {
                sockets[i] = (Socket){.used = true,
                                      .family = family,
                                      .control = family == 2,
                                      .packet_type = protocol};
                return i;
            }
        return -23;
    }
    if (family != 2 && family != 10)
        return -97;
    if (mode & ~0x8080fULL)
        return -22;
    int type = mode & 15;
    if (type == 3 ? protocol != (family == 10 ? 58u : 1u)
                  : ((type != 1 && type != 2) || (protocol && protocol != (type == 1 ? 6u : 17u))))
        return -93;
    for (int i = 0; i < LEN(sockets); i++) {
        Socket *s = sockets + i;
        if (s->used)
            continue;
        u8_t iptype = family == 10 ? IPADDR_TYPE_V6 : IPADDR_TYPE_V4;
        s->family = family;
        if (type == 3) {
            s->raw = raw_new_ip_type(iptype, protocol);
            if (!s->raw)
                return -105;
            raw_recv(s->raw, raw_input, s);
            if (family == 10) {
                s->raw->chksum_offset = 2;
                s->raw->chksum_reqd = 1;
            }
        } else if (type == 1) {
            s->tcp = tcp_new_ip_type(iptype);
            if (!s->tcp)
                return -105;
            tcp_arg(s->tcp, s);
            tcp_recv(s->tcp, received);
            tcp_err(s->tcp, tcp_lost);
        } else {
            s->udp = udp_new_ip_type(iptype);
            if (!s->udp)
                return -105;
            udp_recv(s->udp, datagram, s);
        }
        s->used = true;
        s->local.family = family;
        return i;
    }
    return -23;
}
// Rust's process launcher needs an AF_UNIX error channel closed on exec.
int socket_pair(U family, U type, U protocol, int *out) {
    int kind = type & 15;
    if (family != 1 || protocol || (kind != 1 && kind != 5) || type & ~0x8080fULL)
        return -95;
    int n = 0;
    for (int i = 0; i < LEN(sockets) && n < 2; i++)
        if (!sockets[i].used)
            out[n++] = i;
    if (n < 2)
        return -23;
    for (int k = 0; k < 2; k++)
        sockets[out[k]] = (Socket){.family=1, .used=true, .established=true,
                                   .kind=kind, .pair=out[1-k]+1};
    return 0;
}
int socket_ready(File *f) {
    Socket *s = sockets + f->channel;
    int flags = 0;
    if (s->listening) {
        for (int i = 0; i < LEN(sockets); i++)
            if (sockets[i].parent == 1 + f->channel)
                return 1;
        return 0;
    }
    if (s->error)
        flags |= 8;
    if (s->fin)
        flags |= 17;
    if (s->packet || s->size)
        flags |= 1;
    if (s->kind)
        return flags | (s->pair && sockets[s->pair-1].size + 2 < sizeof s->ring ? 4 : 0);
    if (s->family == 1 || s->family == 17 || s->raw || s->udp ||
        (s->established && s->tcp && tcp_sndbuf(s->tcp)))
        flags |= 4;
    return flags;
}
static int defer(File *f, int flags) {
    if (!(f->flags & 2048) && !(flags & 64)) {
        Socket *s = sockets + f->channel;
        if (s->timeout) {
            if (!task->deadline)
                task->deadline = ticks + s->timeout;
            if (ticks >= task->deadline) {
                task->deadline = 0;
                return -11;
            }
        }
        task->state = TASK_RETRY;
    }
    return -11;
}
static int put_address(U addr, U lenptr, Address *v) {
    uint32_t cap, n = v->family == 10 ? 28 : 16;
    if (from_user(&cap, lenptr, 4) || to_user(addr, v, MIN(cap, n)) || to_user(lenptr, &n, 4))
        return -14;
    return 0;
}
static int get_address(U addr, U len, Address *v) {
    memset(v, 0, sizeof *v);
    if (len < 16)
        return -22;
    if (from_user(v, addr, MIN(len, sizeof *v)))
        return -14;
    if (v->family != 2 && !(v->family == 10 && len >= 28))
        return -97;

    return 0;
}
static int unix_path(Socket *s, U ptr, U len, bool bind) {
    struct {
        uint16_t family;
        char path[109];
    } data = {0};
    if (len < 3 || len > 110 || from_user(&data, ptr, len))
        return -22;
    if (data.family != 1 || data.path[0] != '/')
        return -22;
    if (!eq(data.path, "/dev/log"))
        return -95;
    extern int dev;
    if (bind) {
        if (task->domain.uid)
            return -1;
        if (lookup(dev, "log") >= 0)
            return -98;
        int n = new_ram(dev, "log", 0140666, 0);
        if (n < 0)
            return -28;
        s->bound = true;
        s->unix_id = n;
    } else
        s->peer_id = 1;
    return 0;
}
static int unix_send(Socket *s, U data, U n, U addr, U len) {
    if (addr) {
        int rc = unix_path(s, addr, len, false);
        if (rc)
            return rc;
    }
    if (!s->peer_id)
        return -89;
    if (n > 2048)
        return -90;
    char line[2049];
    if (from_user(line, data, n))
        return -14;
    line[n] = 0;
    kernel_log(line);
    for (int i = 0; i < LEN(sockets); i++) {
        Socket *t = sockets + i;
        if (!t->used || !t->bound || t->family != 1)
            continue;
        if (t->size + 2 + n > sizeof t->ring)
            return -11;
        uint16_t count = n;
        memcpy(t->ring + t->size, &count, 2);
        memcpy(t->ring + t->size + 2, line, n);
        t->size += n + 2;
        return n;
    }
    return n;
}
extern int link_send(const byte *, const byte *, int);
void link_receive(const byte *frame, int n) {
    if (n < 42 || n > 1514)
        return;
    unsigned type = frame[12] | frame[13] << 8;
    if (type == 8 && (frame[23] != 17 || (frame[37] != 67 && frame[37] != 68)))
        return;
    if (type != 8 && type != 0x608)
        return;
    for (int i = 0; i < LEN(sockets); i++) {
        Socket *s = sockets + i;
        if (!s->used || s->family != 17 || s->packet_type != (int)type || s->size)
            continue;
        memcpy(s->ring, frame + 14, n - 14);
        s->size = n - 14;
        byte a[20] = {17, 0, frame[12], frame[13], 1, 0, 0, 0, 1, 0, 0, 6};
        memcpy(a + 12, frame + 6, 6);
        memcpy(s->ll_address, a, 20);
    }
}
static long link_io(File *f, U data, U n, bool write, int flags, U addr, U len) {
    Socket *s = sockets + f->channel;
    if (write) {
        byte a[20], p[1500];
        if (n < 28 || n > sizeof p || len < 20 || from_user(a, addr, 20) || from_user(p, data, n))
            return -22;
        if (a[0] != 17 || a[2] != 8 || a[4] != 1)
            return -22;
        if (a[3] == 6) {
            if (n != 28 || p[6] || p[7] != 1)
                return -1;
        } else if (a[3] || task->domain.uid || n < 28 || p[9] != 17 || p[20] || p[22] ||
                   !((p[21] == 67 && p[23] == 68) || (p[21] == 68 && p[23] == 67)))
            return -1;
        return link_send(a, p, n);
    }
    if (!s->size)
        return defer(f, flags);
    unsigned cap, needed = 20;
    if (addr && (from_user(&cap, len, 4) || to_user(addr, s->ll_address, MIN(cap, 20u)) ||
                 to_user(len, &needed, 4)))
        return -14;
    n = MIN(n, s->size);
    if (to_user(data, s->ring, n))
        return -14;
    if (!(flags & 2))
        s->size = 0;
    return n;
}
long socket_io(File *f, U data, U n, bool write, int flags, U addr, U len) {
    Socket *s = sockets + f->channel;

    if (s->error)
        return -s->error;
    if (!n)
        return 0;
    if (s->kind) {
        if (write && !s->pair)
            return -32;
        Socket *q = write ? sockets + s->pair - 1 : s;
        unsigned hdr = s->kind == 5 ? 2 : 0;
        if (write) {
            unsigned room = sizeof q->ring - q->size;
            if (hdr && n > sizeof q->ring - hdr)
                return -90;
            if (!room || (hdr && n + hdr > room))
                return defer(f, flags);
            n = MIN(n, room);
            if (from_user(q->ring + q->size + hdr, data, n))
                return -14;
            if (hdr)
                memcpy(q->ring + q->size, &n, hdr);
            q->size += n + hdr;
        } else {
            if (!q->size)
                return s->fin ? 0 : defer(f, flags);
            uint16_t bytes = q->size;
            if (hdr)
                memcpy(&bytes, q->ring, hdr);
            n = MIN(n, bytes);
            if (to_user(data, q->ring + hdr, n))
                return -14;
            if (!(flags & 2)) {
                unsigned consumed = hdr ? hdr + bytes : n;
                q->size -= consumed;
                memmove(q->ring, q->ring + consumed, q->size);
            }
        }
        return n;
    }
    if (s->family == 1) {
        if (write)
            return unix_send(s, data, n, addr, len);
        if (s->size < 2)
            return defer(f, flags);
        uint16_t count;
        memcpy(&count, s->ring, 2);
        n = MIN(n, count);
        if (to_user(data, s->ring + 2, n))
            return -14;
        if (!(flags & 2)) {
            s->size -= count + 2;
            memmove(s->ring, s->ring + count + 2, s->size);
        }
        return n;
    }
    if (s->family == 17)
        return link_io(f, data, n, write, flags, addr, len);
    if (s->udp || s->raw) {
        if (write) {
            if (n > 1472 || (s->send_size && n > s->send_size))
                return -90;
            Address dest = s->remote;
            if (addr) {
                int rc = get_address(addr, len, &dest);
                if (rc)
                    return rc;
            }
            if (dest.family != s->family && !(s->dual && dest.family == 2))
                return -97;
            if (s->raw && n < 8)
                return -22;
            if (!dest.port && !s->raw)
                return -89;
            struct pbuf *p = pbuf_alloc(PBUF_TRANSPORT, n, PBUF_RAM);
            if (!p)
                return -105;
            ip_addr_t ip = decode(&dest);
            int rc = from_user(p->payload, data, n);
            if (!rc && (s->raw ? raw_sendto(s->raw, p, &ip)
                               : udp_sendto(s->udp, p, &ip, lwip_ntohs(dest.port))) != ERR_OK)
                rc = -101;
            pbuf_free(p);
            if (s->udp)
                s->local.port = lwip_htons(s->udp->local_port);
            return rc ? rc : (long)n;
        }
        if (!s->packet)
            return defer(f, flags);
        task->deadline = 0;
        n = MIN(n, s->packet->tot_len);
        if (s->recv_size)
            n = MIN(n, s->recv_size);
        if (n > sizeof s->ring)
            return -90;
        pbuf_copy_partial(s->packet, s->ring, n, 0);
        if (to_user(data, s->ring, n) || (addr && put_address(addr, len, &s->sender)))
            return -14;
        if (!(flags & 2)) {
            pbuf_free(s->packet);
            s->packet = NULL;
        }
        return n;
    }
    if (!s->established)
        return -107;
    if (write) {
        if (!s->tcp)
            return -32;
        byte buf[4096];
        n = MIN(n, MIN(tcp_sndbuf(s->tcp), sizeof buf));
        if (!n)
            return defer(f, flags);
        if (from_user(buf, data, n))
            return -14;
        err_t e = tcp_write(s->tcp, buf, n, TCP_WRITE_FLAG_COPY);
        if (e == ERR_MEM)
            return defer(f, flags);
        if (e != ERR_OK)
            return -32;
        tcp_output(s->tcp);
        return n;
    }
    if (!s->size)
        return s->fin ? 0 : defer(f, flags);
    task->deadline = 0;
    n = MIN(n, s->size);
    unsigned a = MIN(n, sizeof s->ring - s->head);
    if (to_user(data, s->ring + s->head, a) || to_user(data + a, s->ring, n - a) ||
        (addr && put_address(addr, len, &s->remote)))
        return -14;
    if (!(flags & 2)) {
        s->head = (s->head + n) % sizeof s->ring;
        s->size -= n;
        if (s->tcp)
            tcp_recved(s->tcp, n);
    }
    return n;
}
int socket_accept(File *f, U address, U len, U flags) {
    if (!sockets[f->channel].listening || flags & ~0x80800ULL)
        return -22;
    for (int j = 0; j < LEN(sockets); j++)
        if (sockets[j].parent == f->channel + 1) {
            Socket *s = sockets + j;
            if (address && put_address(address, len, &s->remote))
                return -14;
            int fd = new_socket(j, flags);
            if (fd >= 0)
                s->parent = 0;
            return fd;
        }
    return defer(f, 0);
}
static long message(File *f, Frame *r) {
    struct {
        U name, namelen, vec, nvec, control, control_len, flags;
    } msg;
    if (from_user(&msg, r->si, sizeof msg))
        return -14;
    U pair[2];
    if (msg.nvec != 1 || from_user(pair, msg.vec, 16))
        return -22;
    long n = socket_io(f, pair[0], pair[1], r->ax == 46, r->dx, msg.name,
                       r->ax == 46 ? (unsigned)msg.namelen : r->si + 8);
    if (n >= 0 && r->ax == 47) {
        Socket *s = sockets + f->channel;
        U len = 0, flags = 0;
        if (s->raw && s->family == 10 && msg.control && msg.control_len >= 24) {
            struct {
                U len;
                int level, type, hop, pad;
            } hdr = {20, 41, 52, s->hop, 0};
            if (to_user(msg.control, &hdr, 24))
                return -14;
            len = 24;
        }
        if (to_user(r->si + 40, &len, 8) || to_user(r->si + 48, &flags, 4))
            return -14;
    }
    return n;
}
long socket_call(File *f, Frame *r) {
    Socket *s = sockets + f->channel;
    U b = r->si, c = r->dx, d = r->r10;
    if (r->ax == 46 || r->ax == 47)
        return message(f, r);
    if (r->ax == 50) {
        if (!s->tcp || s->established)
            return -22;
        if (s->listening)
            return 0;
        struct tcp_pcb *p = tcp_listen_with_backlog(s->tcp, CLAMP(b, 1, 7));
        if (!p)
            return -12;
        s->tcp = p;
        s->listening = true;
        tcp_arg(p, s);
        tcp_accept(p, accepted);
        return 0;
    }
    if (r->ax == 44 || r->ax == 45)
        return socket_io(f, b, c, r->ax == 44, d, r->r8, r->r9);
    if (s->family == 1)
        return r->ax == 42 || r->ax == 49 ? unix_path(s, b, c, r->ax == 49) : -95;
    if (s->family == 17) {
        extern int link_info(unsigned char *);
        if (r->ax == 49) {
            byte a[20];
            if (c < 20 || from_user(a, b, 20))
                return -14;
            if (a[4] != 1 || a[2] != 8 || (a[3] != 0 && a[3] != 6))
                return -19;
            s->packet_type = a[2] | a[3] << 8;
            return 0;
        }
        if (r->ax == 51) {
            byte a[20] = {17, 0, 8, (byte)(s->packet_type >> 8), 1, 0, 0, 0, 1, 0, 0, 6};
            if (link_info(a + 12))
                return -19;
            unsigned n = 20, cap;
            return from_user(&cap, c, 4) || to_user(b, a, MIN(cap, n)) || to_user(c, &n, 4) ? -14
                                                                                            : 0;
        }
        return -95;
    }
    if (s->control)
        return -95;
    if (r->ax == 51 && s->family == 2 && !s->local.addr && s->remote.addr) {
        ip4_addr_t ip;
        if ((s->remote.addr & 255) == 127)
            s->local.addr = 0x100007f;
        else if (ip4addr_aton(address, &ip))
            s->local.addr = ip.addr;
    }
    if (r->ax == 51 || r->ax == 52)
        return put_address(b, c, r->ax == 51 ? &s->local : &s->remote);
    if (r->ax == 55) {
        if (b != 1 || (c != 3 && c != 4))
            return -92;
        int value = c == 4 ? s->error : s->udp ? 2 : 1;
        uint32_t len, n = 4;
        if (from_user(&len, r->r8, 4) || to_user(d, &value, MIN(n, len)) || to_user(r->r8, &n, 4))
            return -14;
        if (c == 4)
            s->error = 0;
        return 0;
    }
    if (r->ax == 54) {
        if (b == 1 && c == 5 && s->udp)
            return 0;
        if (b == 1 && (c == 7 || c == 8)) {
            int size;
            if (r->r8 < 4 || from_user(&size, d, 4) || size < 1)
                return -22;
            *(c == 7 ? &s->send_size : &s->recv_size) = MIN((unsigned)size, 16384u);
            return 0;
        }
        if (b == 1 && c == 25) {
            char iface[17] = {0};
            if (from_user(iface, d, MIN(r->r8, 16)))
                return -14;
            return eq(iface, "eth0") ? 0 : -19;
        }
        if (b == 1 && (c == 2 || c == 6 || c == 9)) {
            int v;
            if (r->r8 < 4 || from_user(&v, d, 4))
                return -14;
            int opt = c == 2 ? SOF_REUSEADDR : c == 6 ? SOF_BROADCAST : SOF_KEEPALIVE;
            struct ip_pcb *ip = (struct ip_pcb *)(s->raw   ? (void *)s->raw
                                                  : s->tcp ? (void *)s->tcp
                                                           : (void *)s->udp);
            if (!ip)
                return -107;
            if (v)
                ip_set_option(ip, opt);
            else
                ip_reset_option(ip, opt);
            return 0;
        }
        if (b == 1 && c == 20) {
            U tv[2];
            if (r->r8 < 16 || from_user(tv, d, 16))
                return -14;
            if (tv[1] >= 1000000 || tv[0] > 0xffffffff)
                return -22;
            s->timeout = tv[0] * 1000 + (tv[1] + 999) / 1000;
            return 0;
        }
        if (b == 58 && c == 1 && s->raw && s->family == 10)
            return r->r8 < 32 ? -22 : from_user(s->filter, d, 32);
        if (b == 255 && c == 7 && s->raw && s->family == 10) {
            int off;
            if (from_user(&off, d, 4))
                return -14;
            return off == 2 ? 0 : -22;
        }
        if (b == 41 && c == 52 && s->raw)
            return 0;
        if (b == 0 && c == 2) {
            int ttl;
            if (from_user(&ttl, d, 4))
                return -14;
            if (ttl < 1 || ttl > 255)
                return -22;
            if (s->raw)
                s->raw->ttl = ttl;
            else if (s->udp)
                s->udp->ttl = ttl;
            else
                return -95;
            return 0;
        }
        if (b != 6 || c != 1 || !s->tcp || s->listening)
            return -92;
        int val;
        if (r->r8 < 4 || from_user(&val, d, 4))
            return -14;
        if (val)
            tcp_nagle_disable(s->tcp);
        else
            tcp_nagle_enable(s->tcp);
        return 0;
    }
    if (r->ax == 48) {
        if (!s->tcp || !s->established)
            return -107;
        if (b > 2)
            return -22;
        if (b == 2) {
            tcp_arg(s->tcp, NULL);
            tcp_recv(s->tcp, NULL);
            tcp_err(s->tcp, NULL);
            if (tcp_close(s->tcp) != ERR_OK)
                tcp_abort(s->tcp);
            s->tcp = NULL;
            s->fin = true;
            return 0;
        }
        return tcp_shutdown(s->tcp, b != 1, b != 0) == ERR_OK ? 0 : -5;
    }

    if (s->error)
        return -s->error;
    Address a;
    int rc = get_address(b, c, &a);
    if (rc)
        return rc;
    if (a.family != s->family || s->listening)
        return -97;
    ip_addr_t ip = decode(&a);
    if (s->raw) {
        if (r->ax == 49)
            return raw_bind(s->raw, &ip) == ERR_OK ? 0 : -98;
        s->remote = a;
        return raw_connect(s->raw, &ip) == ERR_OK ? 0 : -101;
    }
    u16_t port = lwip_ntohs(a.port);
    if (r->ax == 49) {
        if (!s->tcp && !s->udp)
            return -107;
        if (s->udp && s->family == 10 && ip_addr_isany(&ip)) {
            IP_SET_TYPE_VAL(ip, IPADDR_TYPE_ANY);
            IP_SET_TYPE_VAL(s->udp->local_ip, IPADDR_TYPE_ANY);
            IP_SET_TYPE_VAL(s->udp->remote_ip, IPADDR_TYPE_ANY);
            s->dual = true;
        }
        if ((s->udp ? udp_bind(s->udp, &ip, port) : tcp_bind(s->tcp, &ip, port)) != ERR_OK)
            return -98;
        s->local = a;
        s->local.port = lwip_htons(s->udp ? s->udp->local_port : s->tcp->local_port);
        return 0;
    }
    if (s->udp) {
        if (udp_connect(s->udp, &ip, port) != ERR_OK)
            return -101;
        s->remote = a;
        s->local.port = lwip_htons(s->udp->local_port);
        return 0;
    }
    if (!s->tcp)
        return -107;
    if (s->established)
        return 0;
    if (!s->opening) {
        s->remote = a;
        if (tcp_connect(s->tcp, &ip, port, tcp_ready) != ERR_OK)
            return -101;
        s->opening = true;
        if (f->flags & 2048)
            return -115;
    } else if (f->flags & 2048)
        return -114;
    return defer(f, 0);
}

int net_ioctl(U cmd, U arg) {
    byte req[40] = {0};
    if (from_user(req, arg, 40))
        return -14;
    req[15] = 0;
    if (!eq((char *)req, "eth0"))
        return -19;
    memset(req + 16, 0, 24);
    extern int link_info(unsigned char *);
    switch (cmd) {
    case 0x8933:
        req[16] = 1;
        break;
    case 0x8927:
        req[16] = 1;
        if (link_info(req + 18))
            return -19;
        break;
    case 0x8913:
        req[16] = connected ? 0x43 : 2;
        break;
    case 0x8915: {
        if (!connected)
            return -99;
        req[16] = 2;
        ip4_addr_t ip;
        if (!ip4addr_aton(address, &ip))
            return -99;
        memcpy(req + 20, &ip, 4);
        break;
    }
    default:
        return -25;
    }
    return to_user(arg, req, sizeof req);
}
