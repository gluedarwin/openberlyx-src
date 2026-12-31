#include "kernel/native.h"
#include <stdarg.h>

void *memcpy(void *to, const void *from, size_t n) {
    void *d = to;
    asm volatile("rep movsb" : "+D"(d), "+S"(from), "+c"(n)::"memory");
    return to;
}
void *memset(void *to, int value, size_t n) {
    void *d = to;
    asm volatile("rep stosb" : "+D"(d), "+c"(n) : "a"(value) : "memory");
    return to;
}
void strcopy(char *dst, const char *s, size_t n) {
    if (!n)
        return;
    size_t i = 0;
    while (i + 1 < n && s[i]) {
        dst[i] = s[i];
        i++;
    }
    while (i && ((unsigned char)s[i] & 0xc0) == 0x80)
        i--;
    dst[i] = 0;
}
void backspace(char *s) {
    size_t i = strlen(s);
    if (!i)
        return;
    do
        i--;
    while (i && ((unsigned char)s[i] & 0xc0) == 0x80);
    s[i] = 0;
}
int number(const char *s) {
    int n = 0;
    while (*s >= '0' && *s <= '9' && n < 100000000)
        n = n * 10 + *s++ - '0';
    return n;
}
// Short-lived output only. Each slot survives the next 31 format calls.
const char *fmt(const char *format, ...) {
    static char slots[32][512];
    static unsigned ix;
    char *dst = slots[ix++ % 32];
    int n = 0;
    va_list ap;
    va_start(ap, format);
    while (*format && n < 510) {
        if (*format != '%') {
            dst[n++] = *format++;
            continue;
        }
        format++;
        int pad = 0;
        if (*format == '0') {
            format++;
            pad = *format++ - '0';
        }
        if (*format == 's') {
            const char *s = va_arg(ap, const char *);
            while (*s && n < 510)
                dst[n++] = *s++;
        } else if (*format == 'd') {
            int v = va_arg(ap, int);
            unsigned u = v;
            if (v < 0) {
                dst[n++] = '-';
                u = 0 - u;
            }
            char digits[12];
            int m = 0;
            do {
                digits[m++] = '0' + u % 10;
                u /= 10;
            } while (u);
            while (m < pad && m < 11)
                digits[m++] = '0';
            while (m && n < 510)
                dst[n++] = digits[--m];
        } else
            dst[n++] = '%';
        if (*format)
            format++;
    }
    va_end(ap);
    dst[n] = 0;
    return dst;
}
void logline(const char *s) {
    extern void kernel_log(const char *);
    kernel_log(s);
    extern void serial_line(const char *);
    serial_line(s);
}
void serial_line(const char *s) {
    do {
        for (int i = 0; i < 10000; i++)
            if (inb(0x3fd) & 32) {
                outb(0x3f8, *s ? *s : '\n');
                break;
            }
    } while (*s++);
}

uint32_t pci(int slot, int reg) {
    outl(0xcf8, 0x80000000u | (slot << 11) | (reg & 252));
    return inl(0xcfc);
}
int find_pci(uint32_t id) {
    for (int i = 0; i < 32; i++)
        if (pci(i, 0) == id)
            return i;
    return -1;
}
void enable_pci(int slot) {
    uint16_t cmd = pci(slot, 4);
    outw(0xcfc, cmd | 7);
}
void shutdown(bool reboot) {
    if (reboot)
        outb(0x64, 0xfe);
    else {
        outw(0x604, 0x2000);
        outw(0xb004, 0x2000);
    }
}

static uint8_t cmos(int index) {
    outb(0x70, index);
    return inb(0x71);
}
static int rtc(int index) {
    int v = cmos(index);
    return cmos(11) & 4 ? v : (v >> 4) * 10 + (v & 15);
}
static uint64_t cycles(void) {
    uint32_t l, h;
    asm volatile("rdtsc" : "=a"(l), "=d"(h));
    return ((uint64_t)h << 32) | l;
}
static uint64_t start, rate;
uint64_t ticks;
uint32_t ram_mb;
static int64_t epoch;
static int days(int y, int m) {
    static const int d[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return d[m - 1] + (m == 2 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
}
static int64_t stamp(struct date t) {
    int n = 0;
    for (int y = 2000; y < t.year; y++)
        n += days(y, 2) + 337;
    for (int m = 1; m < t.month; m++)
        n += days(t.year, m);
    return (n + t.day - 1) * 86400LL + t.hour * 3600 + t.minute * 60 + t.second;
}
void clock_init(void) {
    ram_mb = high_ram_mb() + 16 + ((cmos(0x35) << 8) | cmos(0x34)) / 16;
    // Calibrate the timestamp counter against PIT channel 2 over 20 ms.
    uint8_t old = inb(0x61);
    outb(0x61, old & ~3);
    outb(0x43, 0xb0);
    outb(0x42, 23864 & 255);
    outb(0x42, 23864 >> 8);
    uint64_t begin = cycles();
    outb(0x61, (old & ~2) | 1);
    for (int i = 0; i < 2000000 && !(inb(0x61) & 32); i++)
        asm volatile("pause");
    rate = (cycles() - begin) / 20;
    if (!rate)
        rate = 1000000;
    outb(0x61, old);
    while (cmos(0xa) & 0x80)
        asm volatile("pause");
    struct date d = {2000 + rtc(9), CLAMP(rtc(8), 1, 12), rtc(7), rtc(4), rtc(2), rtc(0)};
    epoch = stamp(d);
    start = cycles();
}
uint64_t microseconds(void) {
    uint64_t t = cycles() - start;
    return t / rate * 1000 + (t % rate) * 1000 / rate;
}
void clock_poll(void) {
    ticks = (cycles() - start) / rate;
}
struct date now(void) {
    int64_t s = epoch + ticks / 1000 + prefs.offset;
    s = CLAMP(s, 0LL, 3155759999LL);
    struct date d = {2000, 1, 1, s / 3600 % 24, s / 60 % 60, s % 60};
    int n = s / 86400;
    while (n >= days(d.year, 2) + 337) {
        n -= days(d.year, 2) + 337;
        d.year++;
    }
    while (n >= days(d.year, d.month)) {
        n -= days(d.year, d.month);
        d.month++;
    }
    d.day = n + 1;
    return d;
}
void change_time(int index, int step) {
    struct date d = now();
    if (index == 0)
        d.year = CLAMP(d.year + step, 2000, 2099);
    if (index == 1)
        d.month = (d.month - 1 + step + 12) % 12 + 1;
    int last = days(d.year, d.month);
    d.day = MIN(d.day, last);
    if (index == 2)
        d.day = (d.day - 1 + step + last) % last + 1;
    if (index == 3)
        d.hour = (d.hour + step + 24) % 24;
    if (index == 4)
        d.minute = (d.minute + step + 60) % 60;
    prefs.offset = stamp(d) - epoch - (int64_t)(ticks / 1000);
}
const char *date_str(void) {
    struct date d = now();
    return fmt("%d-%02d-%02d", d.year, d.month, d.day);
}
const char *time_str(bool seconds) {
    struct date d = now();
    int h = prefs.clock12 ? (d.hour + 11) % 12 + 1 : d.hour;
    return fmt("%02d:%02d%s%s", h, d.minute, seconds ? fmt(":%02d", d.second) : "",
               prefs.clock12 ? (d.hour >= 12 ? " PM" : " AM") : "");
}

// Remap both legacy PICs. Poll input after wakeup without spinning a core.
extern void tick_irq(void);
static struct gate {
    uint16_t lo, cs;
    uint8_t ist, flags;
    uint16_t mid;
    uint32_t hi, reserved;
} __attribute__((packed)) idt[256] __attribute__((aligned(16)));
void idle_init(void) {
    uintptr_t a = (uintptr_t)tick_irq;
    idt[32] = (struct gate){a, 8, 0, 0x8e, a >> 16, a >> 32, 0};
    struct {
        uint16_t size;
        uintptr_t address;
    } __attribute__((packed)) idtr = {sizeof(idt) - 1, (uintptr_t)idt};
    asm volatile("lidt %0" ::"m"(idtr) : "memory");
    extern void virt_gp(void), virt_ud(void), virt_probe(void);
    a = (uintptr_t)virt_gp;
    idt[13] = (struct gate){a, 8, 0, 0x8e, a >> 16, a >> 32, 0};
    a = (uintptr_t)virt_ud;
    idt[6] = (struct gate){a, 8, 0, 0x8e, a >> 16, a >> 32, 0};
    asm volatile("" ::: "memory");
    virt_probe();
    idt[6] = idt[13] = (struct gate){0};
    outb(0x20, 0x11);
    outb(0xa0, 0x11);
    outb(0x21, 32);
    outb(0xa1, 40);
    outb(0x21, 4);
    outb(0xa1, 2);
    outb(0x21, 1);
    outb(0xa1, 1);
    outb(0x21, 254);
    outb(0xa1, 255);
    outb(0x43, 0x34);
    outb(0x40, 5966 & 255);
    outb(0x40, 5966 >> 8);
}
// One millisecond wakeups during direct manipulation, 5 ms when idle.
// Shorten the last sleep to meet a pending page flip without spinning.
void desktop_timer(unsigned us) {
    static unsigned interval = 0;
    if (interval == us)
        return;
    interval = us;
    unsigned divider = (us * 1193 + 500) / 1000;
    outb(0x43, 0x34);
    outb(0x40, divider & 255);
    outb(0x40, divider >> 8);
}
static uint64_t idle_cycles;
uint64_t cpu_cycles(void) {
    return cycles();
}
uint64_t centiseconds(uint64_t elapsed) {
    return elapsed / (rate * 10);
}
uint64_t idle_time(void) {
    return centiseconds(idle_cycles);
}
int load_samples[60];
void idle(void) {
    static uint64_t sleeping, sample;
    uint64_t before = cycles();
    if (!sample)
        sample = before;
    asm volatile("sti; hlt; cli" ::: "memory");
    uint64_t after = cycles();
    idle_cycles += after - before;
    sleeping += after - before;
    if (after - sample >= rate * 1000) {
        for (int i = 1; i < 60; i++)
            load_samples[i - 1] = load_samples[i];
        load_samples[59] = 100 - (sleeping * 100 / (after - sample));
        sleeping = 0;
        sample = after;
    }
}

uint64_t rtc_seconds(void) {
    return epoch + ticks / 1000;
}
char *strcpy(char *dst, const char *src) {
    return memcpy(dst, src, strlen(src) + 1);
}
// lwIP parses the numeric suffix of a network interface name.
long strtol(const char *s, char **end, int base) {
    const char *start = s;
    while (*s == ' ' || *s == '\t' || *s == '\n')
        s++;
    int neg = *s == '-';
    if (*s == '+' || *s == '-')
        s++;
    if ((!base || base == 16) && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16;
        s += 2;
    }
    if (!base)
        base = *s == '0' ? 8 : 10;
    const char *digits = s;
    unsigned long n = 0, limit = (~0UL >> 1) + neg;
    while (*s) {
        int x = *s >= '0' && *s <= '9'                 ? *s - '0'
                : (*s | 32) >= 'a' && (*s | 32) <= 'z' ? (*s | 32) - 'a' + 10
                                                       : 99;
        if (x >= base)
            break;
        n = n > (limit - x) / base ? limit : n * base + x;
        s++;
    }
    if (end)
        *end = (char *)(s == digits ? start : s);
    return neg ? (long)(0UL - n) : (long)n;
}
