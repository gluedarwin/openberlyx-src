#ifndef OB_NATIVE_H
#define OB_NATIVE_H
#include "drivers/keyboard.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LEN(a) (int)(sizeof(a) / sizeof((a)[0]))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define CLAMP(v, a, b) MIN(MAX(v, a), b)
#define eq(a, b) (!strcmp((a), (b)))
#define copy(a, s) strcopy(a, s, sizeof(a))
#define add(a, s) strcopy(a + strlen(a), s, sizeof(a) - strlen(a))
#define tr(en, fa) (prefs.farsi ? (fa) : (en))
#define IO(s, t)                                                                                   \
    static inline t in##s(uint16_t p) {                                                            \
        t v;                                                                                       \
        asm volatile("in" #s " %1,%0" : "=a"(v) : "Nd"(p));                                        \
        return v;                                                                                  \
    }                                                                                              \
    static inline void out##s(uint16_t p, t v) {                                                   \
        asm volatile("out" #s " %0,%1" ::"a"(v), "Nd"(p) : "memory");                              \
    }
IO(b, uint8_t)
IO(w, uint16_t)
IO(l, uint32_t)
size_t strlen(const char *);
int strcmp(const char *, const char *);
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
void strcopy(char *, const char *, size_t);
const char *fmt(const char *, ...);
void logline(const char *);
void serial_line(const char *);
void backspace(char *);
int number(const char *);
uint32_t pci(int slot, int reg);
int find_pci(uint32_t id);
void enable_pci(int slot);
extern uint64_t ticks;
int fw(const char *, void *, int);
extern uint32_t ram_mb;
void *boot_array(size_t count, size_t width);
extern int terminal_capacity;
void desktop_timer(unsigned us);
void idle_init(void);
const char *virtualization(void);
void idle(void);
extern int load_samples[60];
void clock_init(void);
void clock_poll(void);
struct date {
    int year, month, day, hour, minute, second;
};
struct date now(void);
void change_time(int index, int increment);
const char *time_str(bool seconds);
const char *date_str(void);

enum { ROOT, HOME, DOCS, DOWNLOADS, PORTS, FIRST };
enum { EMPTY, DIR, TEXT, PACKAGE };
enum { SLOTS = 1024, SIZE = 32768, NAMELEN = 64 };
struct node {
    int parent, kind;
    char name[NAMELEN];
    uint32_t len, bank, checksum;
};
struct metadata {
    uint32_t mode, uid, gid, atime, mtime, ctime, rdev, flags;
    int link;
};
extern struct metadata meta[SLOTS];
bool desktop_access(int id, unsigned bits);
bool desktop_remove(int id);
extern int bin_dir, usr_bin_dir;
bool binary_dir(int id);
const char *binary_name(int index);
int binary_size(int index);
int binary_count(void);
uint32_t ob_time(void);
uint64_t microseconds(void);
int system_child(int, const char *, int, const char *, unsigned);
bool move_node(int, int, const char *, int);
bool write_bytes(int, const char *, size_t);
bool volume_sync(void);
extern bool frozen;
extern bool ramfile[SLOTS];
struct settings {
    int mode, farsi, layout, sources, accent, dark, clock12, offline;
    int64_t offset;
};
extern struct settings prefs;
extern uint32_t desktop_flags;
extern struct node nodes[SLOTS];
enum { BANK_BYTES = 2 * 1024 * 1024, BASE_POOL = 32 * BANK_BYTES };
extern unsigned FILE_POOL, temp_pool;
extern uint64_t extra_base, extra_end, user_extra;
extern unsigned extra_mib;
unsigned file_capacity(int id);
unsigned file_free_units(int id);
bool change_bytes(int id, size_t offset, const char *data, size_t count, size_t length);
extern char *files[SLOTS];
void reset_file_slot(int id);
extern bool mounted, can_install;
extern const char *disk_status;
extern int writes;
void storage_init(void);
bool install_system(void);
bool save_settings(void);
int available(void);
int lookup(int parent, const char *name);
int create(int parent, const char *name, int kind, const char *contents);
bool erase(int id);
bool rename_node(int id, const char *name);
bool write_file(int id, const char *contents);
const char *path(int id);
extern const char *fs_error;

extern int mx, my, width, height;
extern bool dirty, pressed;
extern unsigned frames, inputs;
void input_init(void);
void audio_init(void);
bool audio_ready(void);
int audio_write(const void *, int, int);
void audio_tone(int);
uintptr_t device_window(uint64_t addr, unsigned size);
uint32_t high_ram_mb(void);
bool usb_link_ready(void);
const char *usb_network(uint8_t *);
bool usb_send_frame(const uint8_t *,int);
int usb_receive_frame(uint8_t *);
void usb_init(void);
void usb_poll(void);
void usb_nodes(int);
uint32_t usb_sectors(void);
int usb_blocks(uint32_t, int, void *, bool);
int usb_sync(void);
void input_poll(void);
void input_buffer(void);
void reclaim_tablets(void);
void pointer(int x, int y, bool down);
enum {
    ENTER = 13,
    BACK = 8,
    ESC = 27,
    LEFT = 256,
    RIGHT,
    UP,
    DOWN,
    DEL,
    SAVE,
    PAGE_UP,
    PAGE_DOWN,
    F1 = 300
};
void key(int action, const char *text);
void network_init(void);
void network_usb_changed(void);
void network_poll(void);
void connect_network(void);
const char *network_service(void);
const char *network_mask(void);
const char *network_mac(void);
extern const char *net_state, *address, *router, *dns;
extern unsigned rx, tx;
extern bool connected;
extern int touch_devices;
void video_init(void);
void mode(int n);
extern const int resolutions[4][2];

enum app {
    DESK,
    FILES,
    TERMINAL,
    EDITOR,
    STORE,
    SETTINGS,
    NETWORK,
    MONITOR,
    FETCH,
    INSTALLER,
    PORT,
    POWER,
    WEB,
    CAPTURE,
    SCRIPT,
    TASKS,
    PALETTE,
    WORDS,
    OFFICE,
    LUMA,
    LAST_GUI = LUMA
};
void open_app(int app);
void edit_file(int id);
void detach_file(int id);
void notice(const char *msg);
void layout(int fa);
void shutdown(bool reboot);
int text_input(char *s, int *at, int size, int action, const char *text);
void shell_input(int action, const char *text);
void shell_draw(int x, int y, int w, int h);
extern int cwd;
struct port {
    const char *name, *title, *desc, *program;
    int color;
};
extern const struct port catalog[7];
int installed(int i);
bool package(int i, bool remove);
void run_port(int i);
void port_focus(int i);
void port_key(int action, const char *text);
void port_draw(int x, int y, int w, int h);
#endif
