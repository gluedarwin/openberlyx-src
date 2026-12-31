// USB RNDIS 802.11 full-MAC station. Query radio OIDs only on supported
// adapters so a tethered phone is never mistaken for a wireless adapter.
#include "wlan.h"
#include "station.h"
extern bool hardware_random(u32 *);
static struct AccessPoint {
    char name[33];
    int rssi, security;
    u8 bssid[6];
} networks[20], target_ap;
static Station station;
static int found;
static uint64_t scan_end, join_end, check_link;
static bool online, radio;
static const char *radio_state = "Scan for networks";
static bool known_radio(Device *d) {
    static const u32 devices[] = {0x13b10014, 0x13b10026, 0x0b051717, 0x0a5cd11b,
                                  0x16900715, 0x050d011b, 0x1799011b, 0x0baf011b,
                                  0x13b1000e, 0x0baf0111, 0x041100bc, 0x0411004b};
    for (unsigned i = 0; i < sizeof devices / sizeof devices[0]; i++)
        if (devices[i] == ((u32)d->vid << 16 | d->pid))
            return true;
    return false;
}
bool wlan_present(void) {
    return uplink && radio;
}
bool wlan_up(void) {
    return wlan_present() && online;
}
const char *wlan_status(void) {
    return radio_state;
}
int wlan_count(void) {
    return found;
}
const char *wlan_name(int i) {
    return i >= 0 && i < found ? networks[i].name : "";
}
int wlan_signal(int i) {
    return i >= 0 && i < found ? networks[i].rssi : 0;
}
int wlan_security(int i) {
    return i >= 0 && i < found ? networks[i].security : -1;
}
static int query_oid(u32 oid, void *data, unsigned cap) {
    u32 msg[] = {4, 28, 0, oid, 0, 0, 0}, reply[1024];
    if (!wlan_present() || !rndis_io(uplink, msg, reply, 24, sizeof reply))
        return -1;
    if (reply[5] < 16 || reply[5] > reply[1] - 8 || reply[4] > reply[1] - 8 - reply[5] ||
        reply[4] > cap)
        return -1;
    memcpy(data, (u8 *)reply + 8 + reply[5], reply[4]);
    return reply[4];
}
static bool set_oid(u32 oid, const void *data, unsigned n) {
    u32 msg[32] = {5, 28 + n, 0, oid, n, 20, 0}, reply[256];
    if (!wlan_present() || n > 100)
        return false;
    memcpy(msg + 7, data, n);
    bool ok = rndis_command(uplink, msg, reply, 16);
    wipe(msg, sizeof msg);
    return ok;
}
static bool set_option(u32 oid, u32 value) {
    return set_oid(oid, &value, 4);
}
static bool add_key(unsigned flags, const Octet *key, const Octet *rsc) {
    u32 req[12] = {48, flags, 16};
    memcpy(req + 3, station.ap, 6);
    if (rsc)
        memcpy(req + 6, rsc, 8);
    memcpy(req + 8, key, 16);
    bool ok = set_oid(0x0d01011d, req, sizeof req);
    wipe(req, sizeof req);
    return ok;
}
static void radio_reset(void) {
    found = scan_end = join_end = check_link = 0;
    radio = online = false;
    wipe(&station, sizeof station);
    radio_state = "Scan for networks";
}
static void parse_scan(const u8 *p, int n) {
    found = 0;
    if (n < 4)
        return;
    u32 count = ncm32(p);
    p += 4;
    n -= 4;
    for (u32 i = 0; i < count && found < 20 && n >= 116; i++) {
        unsigned len = ncm32(p), chars = ncm32(p + 12), ies = ncm32(p + 112);
        if (len < 116 || len > (unsigned)n)
            return;
        if (chars && chars <= 32 && ies <= len - 116 && !(p[4] & 1) && ncm32(p + 92) == 1) {
            struct AccessPoint ap = {0};
            memcpy(ap.name, p + 16, chars);
            memcpy(ap.bssid, p + 4, 6);
            ap.security = ncm32(p + 48) ? -1 : 0;
            ap.rssi = (int)ncm32(p + 52);
            for (unsigned j = 128; j + 2 <= 116 + ies;) {
                unsigned sz = p[j + 1];
                if (j + 2 + sz > 116 + ies)
                    break;
                if (p[j] == 48)
                    ap.security = rsn_supported(p + j + 2, sz) ? 1 : -1;
                j += 2 + sz;
            }
            if (strlen(ap.name) == chars)
                networks[found++] = ap;
        }
        n -= len;
        p += len;
    }
}
void wlan_scan(void) {
    if (!wlan_present() || join_end || scan_end)
        return;
    if (set_option(0x0d01011a, 1)) {
        scan_end = ticks + 3000;
        radio_state = "Scanning…";
    } else
        radio_state = "Scan request refused";
    dirty = true;
}
void wlan_leave(void) {
    if (!wlan_present())
        return;
    online = false;
    join_end = scan_end = 0;
    set_option(0x0d010115, 0);
    wipe(&station, sizeof station);
    radio_state = "Disconnected";
}
static void disconnect_radio(const char *why) {
    wlan_leave();
    radio_state = why;
    connect_network();
}
void wlan_join(int i, const char *pass) {
    if (!wlan_present() || scan_end || i < 0 || i >= found)
        return;
    target_ap = networks[i];
    if (target_ap.security < 0) {
        radio_state = "Unsupported security";
        return;
    }
    if (target_ap.security && (strlen(pass) < 8 || strlen(pass) > 63)) {
        radio_state = "Use 8 to 63 characters";
        return;
    }
    wlan_leave();
    prefs.offline = false;
    connect_network();
    memcpy(station.local, usb_mac, 6);
    memcpy(station.ap, target_ap.bssid, 6);
    int secure = target_ap.security;
    if (secure) {
        for (int j = 0; j < 32; j += 4) {
            u32 nonce;
            if (!hardware_random(&nonce)) {
                disconnect_radio("Secure randomness unavailable");
                return;
            }
            memcpy(station.snonce + j, &nonce, 4);
        }
        password_key(&station, target_ap.name, pass);
    }
    u32 ssid[9] = {strlen(target_ap.name)};
    memcpy(ssid + 1, target_ap.name, ssid[0]);
    if (!set_option(0x0d010108, 1) || !set_option(0x0d010118, secure ? 7 : 0) ||
        !set_option(0x0d010119, secure ? 1 : 0) || !set_option(0x0d01011b, secure ? 6 : 1) ||
        !set_oid(0x0d010101, target_ap.bssid, 6) || !set_oid(0x0d010102, ssid, sizeof ssid)) {
        disconnect_radio("Radio rejected association");
        return;
    }
    radio_state = "Associating…";
    join_end = ticks + 22000;
    check_link = ticks + 500;
}
static void radio_ready(void) {
    online = true;
    join_end = 0;
    check_link = ticks + 3500;
    radio_state = "Associated";
    connect_network();
}
void wlan_poll(void) {
    if (!wlan_present())
        return;
    if (scan_end && ticks >= scan_end) {
        u8 list[4096];
        scan_end = 0;
        int n = query_oid(0x0d010217, list, sizeof list);
        parse_scan(list, n);
        radio_state = n < 0   ? "Radio scan failed"
                      : found ? "Select a network"
                              : "No networks found";
        dirty = true;
    }
    if (join_end && ticks >= join_end) {
        disconnect_radio("Association timed out");
        return;
    }
    if ((online || join_end) && ticks >= check_link) {
        u8 bssid[6];
        bool linked = query_oid(0x0d010101, bssid, 6) == 6 && !memcmp(bssid, station.ap, 6);
        check_link = ticks + (online ? 4000 : 1000);
        if (linked && !online && !target_ap.security)
            radio_ready();
        else if (!linked && online)
            disconnect_radio("Signal lost");
    }
}
bool wlan_rx(const u8 *p, int n) {
    if (n < 14)
        return true;
    if (p[12] != 0x88 || p[13] != 0x8e)
        return !online;
    if (!(join_end || online) || !target_ap.security)
        return true;
    u8 reply[144];
    int size = station_key(&station, p, n, reply, add_key);
    if (size < 0 || (size > 0 && !usb_send_frame(reply, size)))
        disconnect_radio("Key setup failed");
    else if (size > 0 && station.phase == 2 && !online)
        radio_ready();
    return true;
}
