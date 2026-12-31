#include "kernel/work.h"
/* Single transaction client, lwIP raw API + BearSSL. No libc sockets. */
#include "bearssl.h"
#include "desktop/apps.h"
#include "lwip/dns.h"
#include "lwip/tcp.h"
#include "web.h"
#include <string.h>

static br_ssl_client_context client;
static br_x509_minimal_context verify;
static unsigned char tlsbuf[BR_SSL_BUFSIZE_BIDI];
static br_sslio_context tls;
static br_x509_trust_anchor anchors[220];
static br_x509_decoder_context decoders[220];
static unsigned char names[220][768];
static int roots;
extern const uint8_t ca_roots[];
static char proxy[96];
static unsigned proxy_port;
char web_status[192];
unsigned char web_body[8388609];
int64_t web_size, web_total;
static Work download;
static char address_buffer[1025];
static unsigned char *destination;
static int64_t capacity;
static bool subresource, finished, success, cancelled;
void web_cancel(void) {
    cancelled = true;
}
static void (*callback)(bool);
static uint64_t quantum;
static void checkpoint(void) {
    clock_poll();
    if (web_busy && ticks >= quantum)
        work_yield(&download);
}
bool web_busy;
static struct tcp_pcb *socket_pcb;
static unsigned char ring[65536];
static unsigned head, tail;
static bool opened, ended;
static uint64_t until;
static ip_addr_t remote;
static int resolving;
static unsigned generation;

static void dn(void *user, const void *data, size_t n) {
    br_x500_name *d = user;
    if (d->len + n <= 768) {
        memcpy(d->data + d->len, data, n);
        d->len += n;
    }
}
static void add_root(const uint8_t *data, size_t n) {
    if (roots >= LEN(anchors))
        return;
    br_x509_trust_anchor *a = &anchors[roots];
    a->dn = (br_x500_name){names[roots], 0};
    br_x509_decoder_context *d = decoders + roots;
    br_x509_decoder_init(d, dn, &a->dn);
    br_x509_decoder_push(d, data, n);
    br_x509_pkey *key = br_x509_decoder_get_pkey(d);
    if (key && br_x509_decoder_isCA(d)) {
        a->flags = BR_X509_TA_CA;
        a->pkey = *key;
        roots++;
    }
}
// QEMU fw_cfg permits a private deployment to opt in to its own CONNECT
// proxy and CA at boot. Neither is stored on the guest disk.
static unsigned fw_word(void) {
    unsigned n = 0;
    for (int i = 0; i < 4; i++)
        n = n * 256 + inb(0x511);
    return n;
}
int fw(const char *name, void *buf, int max) {
    outw(0x510, 0x19);
    unsigned count = fw_word();
    for (unsigned i = 0; i < count && i < 512; i++) {
        unsigned size = fw_word(), sel = fw_word() >> 16;
        char filename[57] = {0};
        for (int j = 0; j < 56; j++)
            filename[j] = inb(0x511);
        if (eq(name, filename) && size < (unsigned)max) {
            outw(0x510, sel);
            for (unsigned j = 0; j < size; j++)
                ((char *)buf)[j] = inb(0x511);
            return size;
        }
    }
    return 0;
}
void web_init(void) {
    const uint8_t *p = ca_roots;
    while (p[0] || p[1]) {
        int n = p[0] + 256 * p[1];
        add_root(p + 2, n);
        p += n + 2;
    }
    uint8_t extra[8192];
    int n = fw("opt/ob/ca", extra, sizeof(extra));
    if (n) {
        logline("Additional CA supplied by VM host");
        add_root(extra, n);
    }
    if (fw("opt/ob/proxy", proxy, sizeof(proxy))) {
        char *colon = strchr(proxy, ':');
        if (colon) {
            *colon = 0;
            proxy_port = number(colon + 1);
        }
        if (!proxy_port || proxy_port > 65535)
            proxy[0] = 0;
    }
    logline(fmt("HTTPS roots %d %s", roots, *proxy ? "CONNECT" : "direct"));
}
static bool fail(const char *s) {
    copy(web_status, s);
    return false;
}
static bool pump(void) {
    checkpoint();
    if (cancelled || ticks >= until || !connected)
        return false;
    network_poll();
    if (head == tail && !ended)
        asm volatile("pause");
    return true;
}
static void resolved(const char *name, const ip_addr_t *ip, void *arg) {
    (void)name;
    if ((uintptr_t)arg != generation)
        return;
    if (ip)
        remote = *ip;
    resolving = ip ? 0 : -1;
}
static err_t ready(void *arg, struct tcp_pcb *pcb, err_t error) {
    (void)arg;
    (void)pcb;
    opened = error == ERR_OK;
    return ERR_OK;
}
static void broken(void *arg, err_t err) {
    (void)arg;
    (void)err;
    socket_pcb = NULL;
    ended = true;
}
static err_t incoming(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err) {
    (void)arg;
    (void)pcb;
    (void)err;
    if (!p) {
        ended = true;
        return ERR_OK;
    }
    if (tail - head + p->tot_len > sizeof(ring))
        return ERR_MEM;
    for (struct pbuf *b = p; b; b = b->next) {
        unsigned i = tail % sizeof(ring), n = MIN(b->len, sizeof(ring) - i);
        memcpy(ring + i, b->payload, n);
        memcpy(ring, (uint8_t *)b->payload + n, b->len - n);
        tail += b->len;
    }
    pbuf_free(p);
    return ERR_OK;
}
static int pull(void *arg, unsigned char *buf, size_t len) {
    (void)arg;
    while (head == tail)
        if (ended || !pump())
            return -1;
    unsigned i = head % sizeof(ring), n = MIN(len, MIN(tail - head, sizeof(ring) - i));
    memcpy(buf, ring + i, n);
    head += n;
    if (socket_pcb)
        tcp_recved(socket_pcb, n);
    return n;
}
static int push(void *arg, const unsigned char *buf, size_t len) {
    (void)arg;
    while (socket_pcb && !ended) {
        size_t n = MIN(len, tcp_sndbuf(socket_pcb));
        if (n && tcp_write(socket_pcb, buf, n, TCP_WRITE_FLAG_COPY) == ERR_OK) {
            tcp_output(socket_pcb);
            return n;
        }
        if (!pump())
            break;
    }
    return -1;
}
static bool lookup_host(const char *target) {
    resolving = 1;
    generation++;
    err_t e = dns_gethostbyname(target, &remote, resolved, (void *)(uintptr_t)generation);
    if (e == ERR_INPROGRESS) {
        while (resolving == 1 && pump()) {
        }
        if (resolving)
            return fail("DNS lookup failed");
    } else if (e != ERR_OK)
        return fail("Resolver unavailable");
    logline(fmt("DNS %s %s", target, ipaddr_ntoa(&remote)));
    return true;
}
const char *dns_lookup(const char *host) {
    if (web_busy)
        return "HTTPS transfer in progress";
    if (!connected)
        return "No DHCP lease";
    if (!*host || strlen(host) >= 128)
        return "Expected a hostname";
    until = ticks + 12000;
    bool ok = lookup_host(host);
    generation++;
    return ok ? ipaddr_ntoa(&remote) : web_status;
}
static bool dial(const char *host) {
    if (!lookup_host(*proxy ? proxy : host))
        return false;
    head = tail = 0;
    opened = ended = false;
    socket_pcb = tcp_new();
    if (!socket_pcb)
        return fail("TCP out of memory");
    tcp_recv(socket_pcb, incoming);
    tcp_err(socket_pcb, broken);
    if (tcp_connect(socket_pcb, &remote, *proxy ? proxy_port : 443, ready) != ERR_OK)
        return fail("No route");
    while (!opened && !ended && pump()) {
    }
    if (!opened)
        return fail("TCP connect failed");
    if (*proxy) {
        const char *cmd = fmt("CONNECT %s:443 HTTP/1.1\r\nHost: %s:443\r\n\r\n", host, host);
        if (push(NULL, (void *)cmd, strlen(cmd)) != (int)strlen(cmd))
            return fail("Proxy failed");
        char hdr[4096] = {0};
        int n = 0;
        while (n < 4095) {
            if (pull(NULL, (void *)(hdr + n), 1) < 0)
                break;
            n++;
            if (n >= 4 && eq(hdr + n - 4, "\r\n\r\n"))
                break;
        }
        if (n < 12 || strncmp(hdr + 9, "200", 3))
            return fail("Proxy refused CONNECT");
    }
    uint32_t seed[12];
    for (int i = 0; i < 12; i++)
        if (!hardware_random(&seed[i]))
            return fail("TLS requires RDRAND. Use -cpu max");
    br_ssl_client_init_full(&client, &verify, anchors, roots);
    br_ssl_engine_set_versions(&client.eng, BR_TLS12, BR_TLS12);
    br_ssl_engine_set_buffer(&client.eng, tlsbuf, sizeof(tlsbuf), 1);
    br_ssl_engine_inject_entropy(&client.eng, seed, sizeof(seed));
    uint64_t t = rtc_seconds();
    br_x509_minimal_set_time(&verify, 730485 + t / 86400, t % 86400);
    if (!br_ssl_client_reset(&client, host, 0))
        return fail("TLS initialization failed");
    br_sslio_init(&tls, &client.eng, pull, NULL, push, NULL);
    return true;
}
static int line(char *s, int max) {
    for (int i = 0; i < max - 1; i++) {
        if (br_sslio_read(&tls, s + i, 1) != 1)
            return -1;
        if (s[i] == '\n') {
            if (i && s[i - 1] == '\r')
                i--;
            s[i] = 0;
            return i;
        }
    }
    return -1;
}
static int hex(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    c |= 32;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}
char web_location[8193];
static char target[8193];
static bool get(const char *host, const char *path) {
    if (!dial(host))
        return false;
    char request[8704];
    copy(request, "GET ");
    add(request, path);
    add(request, " HTTP/1.1\r\nHost: ");
    add(request, host);
    add(request,
        "\r\nUser-Agent: OpenBerlyx/1\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n");
    if (br_sslio_write_all(&tls, request, strlen(request)) || br_sslio_flush(&tls))
        return fail(fmt("TLS failed, BearSSL %d", br_ssl_engine_last_error(&client.eng)));
    char s[9000];
    if (line(s, sizeof(s)) < 12)
        return fail("Incomplete HTTP response");
    logline(s);
    bool redirect = !strncmp(s + 9, "301", 3) || !strncmp(s + 9, "302", 3) ||
                    !strncmp(s + 9, "303", 3) || !strncmp(s + 9, "307", 3) ||
                    !strncmp(s + 9, "308", 3);
    if (!redirect && strncmp(s + 9, "200", 3))
        return fail(s);
    int64_t length = -1;
    bool chunk = false;
    for (int i = 0; i < 150; i++) {
        int n = line(s, sizeof(s));
        if (n < 0 || i == 149)
            return fail("Bad HTTP headers");
        if (!n)
            break;
        for (int j = 0; j < n && s[j] != ':'; j++)
            if (s[j] >= 'A' && s[j] <= 'Z')
                s[j] += 32;
        if (redirect && !strncmp(s, "location:", 9)) {
            char *v = s + 9;
            while (*v == ' ' || *v == '\t')
                v++;
            if (!strncmp(v, "https://", 8))
                v += 8;
            else if (!strncmp(v, "//", 2))
                v += 2;
            else if (*v == '/')
                copy(target, host);
            else {
                if (strchr(v, ':'))
                    return fail("Redirect requires HTTPS");
                copy(target, host);
                add(target, path);
                int i = strlen(target);
                while (i && target[i - 1] != '/')
                    i--;
                target[i] = 0;
            }
            if (!*v || strlen(target) + strlen(v) >= sizeof target) {
                target[0] = 0;
                return fail("Bad redirect");
            }
            add(target, v);
            return false;
        }
        for (int j = 0; j < n; j++)
            if (s[j] >= 'A' && s[j] <= 'Z')
                s[j] += 32;
        if (!strncmp(s, "content-length:", 15)) {
            char *p = s + 15;
            while (*p == ' ')
                p++;
            if (*p < '0' || *p > '9')
                return fail("Invalid length");
            length = 0;
            for (; *p >= '0' && *p <= '9'; p++) {
                if (length > 3200000000LL)
                    return fail("Response too large");
                length = length * 10 + *p - '0';
            }
        }
        if (!strncmp(s, "transfer-encoding:", 18) && strstr(s, "chunked"))
            chunk = true;
    }
    if (redirect)
        return fail("Missing redirect location");
    if (length < 0 && !chunk)
        return fail("Unknown response length");
    web_total = chunk ? 0 : length;
    copy(web_status, fmt("Downloading from %s", host));
    do {
        if (chunk) {
            if (line(s, sizeof(s)) <= 0 || hex(*s) < 0)
                return fail("Bad HTTP chunk");
            length = 0;
            for (char *p = s; hex(*p) >= 0; p++) {
                if (length > 0x7ffffff)
                    return fail("Too large");
                length = length * 16 + hex(*p);
            }
            if (!length)
                break;
        }
        if (length > capacity - web_size)
            return fail("Download exceeds available space");
        while (length) {
            if (cancelled)
                return fail("Cancelled");
            int take = MIN(length, 16384);
            if (br_sslio_read_all(&tls, destination + web_size, take))
                return fail("Interrupted download");
            web_size += take;
            length -= take;
            until = ticks + 60000;
            checkpoint();
        }
        if (chunk && line(s, sizeof(s)) != 0)
            return fail("Bad chunk ending");
    } while (chunk);
    if (destination == web_body)
        web_body[web_size] = 0;
    copy(web_status, web_size>2147483647 ? fmt("HTTPS 200 • %d MB from %s", (int)(web_size/1000000),host) : fmt("HTTPS 200 • %d bytes from %s", (int)web_size, host));
    return true;
}
static bool once(const char *url) {
    web_size = 0;
    if (prefs.offline)
        return fail("Network disabled in Settings");
    if (!strncmp(url, "https://", 8))
        url += 8;
    if (!*url || strlen(url) >= sizeof web_location)
        return fail("Invalid HTTPS URL");
    for (const char *p = url; *p; p++)
        if (*p <= 32 || *p == 127)
            return fail("Invalid HTTPS URL");
    const char *path = strchr(url, '/');
    int n = path ? (size_t)(path - url) : strlen(url);
    char host[128];
    if (n < 1 || n >= 128)
        return fail("Invalid host");
    strcopy(host, url, n + 1);
    if (strchr(host, ':') || strchr(host, '@'))
        return fail("Only HTTPS port 443 is supported");
    copy(web_status, fmt("Connecting to %s…", host));
    logline(web_status);
    dirty = true;
    until = ticks + 60000;
    logline("Transport: OB lwIP + BearSSL");
    bool ok = connected ? get(host, path ? path : "/") : fail("No DHCP lease");
    if (socket_pcb) {
        tcp_recv(socket_pcb, NULL);
        tcp_err(socket_pcb, NULL);
        tcp_abort(socket_pcb);
        socket_pcb = NULL;
    }
    generation++;
    logline(web_status);
    dirty = true;
    return ok;
}

static bool page_resource(const char *url) {
    // A subresource never follows a redirect to a different origin.
    target[0] = 0;
    return once(url);
}
static bool https_get(const char *url) {
    if (!strncmp(url, "https://", 8))
        url += 8;
    if (strlen(url) >= sizeof web_location)
        return fail("Address too long");
    copy(web_location, url);
    for (int i = 0; i < 6; i++) {
        char *fragment = strchr(web_location, '#');
        if (fragment)
            *fragment = 0;
        target[0] = 0;
        if (once(web_location))
            return true;
        if (!target[0])
            return false;
        copy(web_location, target);
    }
    return fail("Too many redirects");
}

static void transfer_main(void) {
    success = subresource ? page_resource(address_buffer) : https_get(address_buffer);
    finished = true;
    work_yield(&download);
    __builtin_unreachable();
}
bool web_start(const char *url, bool same_origin, unsigned char *dst, int64_t limit,
               void (*done)(bool)) {
    if (web_busy || !url || strlen(url) >= sizeof address_buffer || (dst && limit <= 0))
        return false;
    copy(address_buffer, url);
    subresource = same_origin;
    destination = dst ? dst : web_body;
    capacity = dst ? limit : (int)sizeof(web_body) - 1;
    callback = done;
    web_busy = dirty = true;
    cancelled = finished = false;
    web_size = web_total = 0;
    copy(web_status, "Starting HTTPS download");
    work_start(&download, transfer_main);
    return true;
}
void web_poll(void) {
    if (!web_busy)
        return;
    static uint64_t refresh;
    quantum = ticks + 2;
    work_resume(&download);
    if (ticks >= refresh) {
        refresh = ticks + 250;
        if (overlay == NOTIFICATIONS || overlay == BIXIE)
            dirty = true;
    }
    if (finished) {
        web_busy = false;
        dirty = true;
        callback(success);
    }
}
