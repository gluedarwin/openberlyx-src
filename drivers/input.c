#include "abi/abi.h"
#include "desktop/apps.h"
#include "desktop/compositor.h"

// Modern PCI virtio-input. Queue 0 only, writable event buffers. Consume
// complete reports so a contact never clicks at the previous cursor location.
#define R8(p, n) (*(volatile uint8_t *)((p) + (n)))
#define R16(p, n) (*(volatile uint16_t *)((p) + (n)))
#define R32(p, n) (*(volatile uint32_t *)((p) + (n)))
enum { Q = 64 };
struct event {
    uint16_t type, code;
    int32_t value;
};
struct tablet {
    struct {
        uint64_t addr;
        uint32_t len;
        uint16_t flags, next;
    } desc[Q];
    struct {
        uint16_t flags, idx, ring[Q], extra;
    } avail;
    volatile struct {
        uint16_t flags, idx;
        struct {
            uint32_t id, len;
        } ring[Q];
        uint16_t extra;
    } used;
    volatile struct event events[Q];
    uintptr_t notify;
    uint16_t seen;
    int x, y, slot, maxx, maxy;
    bool down, moved, button, touch;
} __attribute__((aligned(4096)));
static struct tablet devices[2];
int touch_devices;
static void barrier(void) {
    asm volatile("mfence" ::: "memory");
}
static int axis(uintptr_t cfg, int code) {
    R8(cfg, 0) = 0x12;
    R8(cfg, 1) = code;
    if (R8(cfg, 2) < 8)
        return 0;
    int v = R32(cfg, 12);
    return v > 0 && v < 1000000 ? v : 0;
}
static void tablet_init(int slot) {
    uintptr_t common = 0, notify = 0, cfg = 0;
    uint32_t step = 0, notify_size = 0;
    enable_pci(slot);
    int next = pci(slot, 0x34) & 252;
    for (int k = 0; k < 48 && next >= 0x40; k++) {
        int off = next;
        uint32_t cap = pci(slot, off);
        next = (cap >> 8) & 252;
        if ((cap & 255) != 9)
            continue;
        unsigned bar = pci(slot, off + 4) & 255;
        if (bar > 5)
            continue;
        uint32_t low = pci(slot, 16 + bar * 4);
        if ((low & 1) || ((low & 4) && bar == 5))
            continue;
        uint64_t base = low & ~15u;
        if (low & 4)
            base |= (uint64_t)pci(slot, 20 + bar * 4) << 32;
        unsigned kind = cap >> 24, size = pci(slot, off + 12);
        if (!base || kind == 3 || kind > 4 || !kind || size < (kind == 1 ? 56u : kind == 4 ? 16u : 2u))
            continue;
        uint64_t address = base + pci(slot, off + 8);
        if (address < base)
            continue;
        uintptr_t a = device_window(address, size);
        if (!a)
            continue;
        if ((cap >> 24) == 1)
            common = a;
        if ((cap >> 24) == 2) {
            notify = a;
            notify_size = size;
            step = pci(slot, off + 16);
        }
        if ((cap >> 24) == 4)
            cfg = a;
    }
    if (!common || !notify || !cfg)
        return;
    struct tablet *d = &devices[touch_devices];
    d->maxx = axis(cfg, 0);
    d->maxy = axis(cfg, 1);
    if (!d->maxx) {
        d->touch = true;
        d->maxx = axis(cfg, 0x35);
        d->maxy = axis(cfg, 0x36);
    }
    if (!d->maxx || !d->maxy)
        return;
    R8(common, 20) = 0;
    for (int i = 0; i < 10000 && R8(common, 20); i++)
        asm volatile("pause");
    R8(common, 20) = 3;
    R32(common, 8) = 0;
    R32(common, 12) = 0;
    R32(common, 8) = 1;
    R32(common, 12) = 1; // VERSION_1
    R8(common, 20) = 11;
    if (!(R8(common, 20) & 8))
        return;
    R16(common, 22) = 0;
    if (R16(common, 24) < Q)
        return;
    R16(common, 24) = Q;
    R32(common, 32) = (uintptr_t)d->desc;
    R32(common, 36) = 0;
    R32(common, 40) = (uintptr_t)&d->avail;
    R32(common, 44) = 0;
    R32(common, 48) = (uintptr_t)&d->used;
    R32(common, 52) = 0;
    uint64_t delta = (uint64_t)step * R16(common, 30);
    if (delta + 2 > notify_size) return;
    d->notify = notify + delta;
    for (int i = 0; i < Q; i++) {
        d->desc[i].addr = (uintptr_t)&d->events[i];
        d->desc[i].len = 8;
        d->desc[i].flags = 2;
        d->avail.ring[i] = i;
    }
    d->avail.flags = 1;
    d->avail.idx = Q;
    barrier();
    R16(common, 28) = 1;
    R8(common, 20) = 15;
    R16(d->notify, 0) = 0;
    touch_devices++;
    logline(fmt("Virtio input %d x %d", d->maxx, d->maxy));
}
// Defer a tap in a scrollable viewport until the contact ends. A vertical
// gesture then never follows a link or moves an insertion point by accident.
static void contact(int x, int y, bool down) {
    static int owner, x0, y0, prev, speed;
    static uint64_t stamp;
    static bool pan;
    if (!owner && down && !pressed && !overlay && !modal && !setup && !peer) {
        int win = 0;
        widget_at(x, y, &win, false);
        if (win == app && (win == WEB || win == EDITOR || win == TERMINAL) && y >= wy + 130 &&
            y < wy + wh - 55) {
            owner = win;
            x0 = x;
            prev = y0 = y;
            stamp = ticks;
            pan = false;
            speed = 0;
            scroll_stop();
            return;
        }
    }
    if (!owner) {
        pointer(x, y, down);
        return;
    }
    if (owner != app || overlay || modal) {
        owner = 0;
        return;
    }
    if (down) {
        if (!pan && (y > y0 + 6 || y < y0 - 6))
            pan = true;
        if (!pan)
            return;
        int dy = prev - y, ms = CLAMP((int)(ticks - stamp), 1, 120);
        if (!dy)
            return;
        speed = (speed * 2 + CLAMP(dy * 1000 / ms, -3000, 3000)) / 3;
        scroll_update(owner, dy);
        prev = y;
        stamp = ticks;
        return;
    }
    if (pan)
        scroll_release(ticks - stamp < 90 ? speed : 0);
    else {
        pointer(x0, y0, true);
        pointer(x0, y0, false);
    }
    owner = 0;
}
static void poll_tablet(struct tablet *d) {
    bool work = false;
    for (int i = 0; i < Q && d->seen != d->used.idx; i++) {
        barrier();
        unsigned id = d->used.ring[d->seen++ % Q].id;
        if (id >= Q)
            continue;
        struct event e = d->events[id];
        if (e.type == 2 && e.code == 8 && e.value)
            wheel(e.value > 0 ? -1 : 1);
        if (e.type == 3) {
            if (e.code == 0x2f) {
                d->touch = true;
                d->slot = e.value;
            }
            if (e.code == 0 || (e.code == 0x35 && !d->slot)) {
                d->x = CLAMP(e.value, 0, d->maxx);
                d->moved = true;
            }
            if (e.code == 1 || (e.code == 0x36 && !d->slot)) {
                d->y = CLAMP(e.value, 0, d->maxy);
                d->moved = true;
            }
            if (e.code == 0x39 && !d->slot) {
                d->down = e.value >= 0;
                d->button = true;
            }
        }
        if (e.type == 1 && (e.code == 0x110 || e.code == 0x14a)) {
            d->down = e.value != 0;
            d->button = true;
        }
        // QEMU may route BTN_LEFT and ABS_X/Y to different devices.
        if (!e.type && !e.code && (d->moved || d->button)) {
            int x = d->moved ? d->x * width / d->maxx : mx,
                y = d->moved ? d->y * height / d->maxy : my;
            if (d->touch)
                contact(x, y, d->down);
            else
                pointer(x, y, d->button ? d->down : pressed);
            d->moved = d->button = false;
        }
        d->avail.ring[d->avail.idx % Q] = id;
        barrier();
        d->avail.idx++;
        work = true;
    }
    if (work) {
        barrier();
        R16(d->notify, 0) = 0;
    }
}
static void mouse_cmd(uint8_t v) {
    keyboard_send_command(0xd4);
    for (int i = 0; i < 10000 && (inb(0x64) & 2); i++)
        asm volatile("pause");
    outb(0x60, v);
    for (int i = 0; i < 50000; i++)
        if (inb(0x64) & 1) {
            inb(0x60);
            break;
        }
}
static unsigned packet_size = 3;
void input_init(void) {
    keyboard_send_command(0xa8);
    mouse_cmd(0xf6);
    // IntelliMouse wheel negotiation. Classic devices stay in 3-byte mode.
    const uint8_t rates[] = {200, 100, 80};
    for (int i = 0; i < 3; i++) {
        mouse_cmd(0xf3);
        mouse_cmd(rates[i]);
    }
    mouse_cmd(0xf2);
    for (int i = 0; i < 50000; i++)
        if ((inb(0x64) & 33) == 33) {
            uint8_t id = inb(0x60);
            if (id == 3 || id == 4)
                packet_size = 4;
            break;
        }
    mouse_cmd(0xf4);
    for (int i = 0; i < 32 && touch_devices < 2; i++)
        if (pci(i, 0) == 0x10521af4)
            tablet_init(i);
}
static bool power_chord;
static uint64_t power_start;
// PS/2 Set 1 to the evdev codes.
static const uint8_t extended_code[128] = {
    [28] = 96,  [29] = 97,  [53] = 98,  [55] = 99,  [56] = 100, [71] = 102,
    [72] = 103, [73] = 104, [75] = 105, [77] = 106, [79] = 107, [80] = 108,
    [81] = 109, [82] = 110, [83] = 111, [91] = 125, [92] = 126, [93] = 127};
static void scancode(uint8_t c) {
    static bool extended;
    if (c == 224) {
        extended = true;
        return;
    }
    int code = extended ? extended_code[c & 127] : c & 127;
    extended = false;
    if (code)
        desktop_keycode(code, !(c & 128));
}
bool selecting;
static unsigned shift_mask;
static bool held_back, alt;
int luma_modifiers(void) {
    return selecting | (alt << 1);
}
static uint64_t repeat_at;
void desktop_keycode(int code, bool down) {
    static bool control, super, chord;
    bool ext = false;
    uint8_t c = code;
    for (int i = 0; i < 128; i++)
        if (extended_code[i] == code) {
            ext = true;
            c = i;
            break;
        }
    if (!down)
        c |= 128;
    bool win_key = ext && ((c & 127) == 91 || (c & 127) == 92);
    static bool assistant_key;
    if ((c & 127) == 48 && (assistant_key || (down && (super || (control && alt))))) {
        if (down && !assistant_key) {
            chord = true;
            shortcut(48);
        }
        assistant_key = down;
        return;
    }
    if (ext)
        keyboard_handle_scancode(224);
    bool was = keyboard_is_persian();
    keyboard_handle_scancode(c);
    if (was != keyboard_is_persian())
        layout(keyboard_is_persian());
    if ((c & 127) == 29)
        control = !(c & 128);
    int act = 0;
    if (c == 1)
        act = ESC;
    if (c >= 59 && c <= 68)
        act = F1 + c - 59;
    if (c == 87 || c == 88)
        act = F1 + 10 + c - 87;
    if (c == 72)
        act = UP;
    if (c == 80)
        act = DOWN;
    if (c == 75)
        act = LEFT;
    if (c == 77)
        act = RIGHT;
    if (c == 83)
        act = DEL;
    if (control && c == 25)
        act = F1 + 12;
    if (control && c == 31)
        act = SAVE;
    if (c == 73)
        act = PAGE_UP;
    if (c == 81)
        act = PAGE_DOWN;
    if (control && c == 46)
        act = app == TERMINAL ? 3 : ESC;
    char text[8] = {0};
    int n = 0;
    while (keyboard_has_data() && n < 7)
        text[n++] = keyboard_getchar();
    if (text[0] == '\n')
        act = ENTER;
    if (text[0] == '\b')
        act = BACK;
    if ((c & 127) == 42 || (c & 127) == 54) {
        unsigned bit = (c & 127) == 42 ? 1 : 2;
        if (down)
            shift_mask |= bit;
        else
            shift_mask &= ~bit;
        selecting = shift_mask != 0;
    }
    if ((c & 127) == 14) {
        if (!down) {
            held_back = false;
            return;
        }
        if (held_back)
            return;
        held_back = true;
        repeat_at = ticks + 360;
    }
    if (app == EDITOR && !modal && !overlay && down) {
        if (control) {
            switch (c) {
            case 30:
                act = EDIT_ALL;
                break;
            case 44:
                act = selecting ? EDIT_REDO : EDIT_UNDO;
                break;
            case 21:
                act = EDIT_REDO;
                break;
            case 53:
                act = EDIT_COMMENT;
                break;
            case 32:
                act = EDIT_DUPLICATE;
                break;
            case 26:
                act = EDIT_OUTDENT;
                break;
            case 27:
                act = EDIT_INDENT;
                break;
            }
        }
        if (c == 15 && !alt)
            act = selecting ? EDIT_OUTDENT : EDIT_TAB;
        if (c == 71)
            act = EDIT_HOME;
        if (c == 79)
            act = EDIT_END;
    }
    if (win_key) {
        if (down && !super)
            chord = false;
        if (!down && super && !chord)
            shortcut(57);
        super = down;
        return;
    }
    if ((c & 127) == 56)
        alt = down;
    if (super && down)
        chord = true;
    if (alt && c == 15) {
        shortcut(15);
        return;
    }
    if (power_chord && ext && c == (83 | 128)) {
        power_chord = false;
        shortcut(ticks - power_start >= 1500 ? 84 : 83);
        return;
    }
    if (super) {
        if (c == 57 || c == 1)
            shortcut(c);
        if (c == 83 && ext && !power_chord) {
            power_chord = true;
            power_start = ticks;
        }
        return;
    }
    if (down && !overlay && !modal && luma_active()) {
        static const char keys[] = "                qwertyuiop    asdfghjkl     zxcvbnm";
        if (control && c < sizeof keys - 1 && keys[c] != ' ') {
            gui_key(400 + keys[c], "");
            return;
        }
        if (control && (c == 57 || c == 41 || c == 28)) {
            gui_key(400 + (c == 57 ? ' ' : c == 41 ? 96 : 13), "");
            return;
        }
        if (c == 1 || c == 71 || c == 79 || c == 15) {
            gui_key(c == 1 ? 27 : c == 71 ? 264 : c == 79 ? 265 : 9, "");
            return;
        }
    }
    // Raw editors bind control chords themselves (e.g. mg uses C-x C-c).
    if (down && control && c != 20 && app == TERMINAL && !overlay && !modal && tty_raw()) {
        static const char letters[] = "                qwertyuiop    asdfghjkl     zxcvbnm";
        if (c < sizeof letters - 1 && letters[c] != ' ') {
            char chord_text[] = {(char)(letters[c] - 'a' + 1), 0};
            key(0, chord_text);
            return;
        }
    }
    if (control && app == WEB && !overlay && !modal && (c == 38 || c == 19)) {
        browser_action(c == 38 ? 651 : 656);
        dirty = true;
        return;
    }
    if (control && c == 20) {
        shortcut(20);
        return;
    }
    if (act || (!control && n))
        key(act, act ? "" : text);
}
// The i8042 has a short FIFO. Drain it between large drawing operations
// without dispatching UI callbacks while the hit list is being rebuilt.
static struct packet_byte {
    uint8_t status, data;
} pending[512];
static unsigned head, tail;
void input_buffer(void) {
    for (int i = 0; i < 64 && tail - head < LEN(pending); i++) {
        uint8_t s = inb(0x64);
        if (!(s & 1))
            break;
        pending[tail++ % LEN(pending)] = (struct packet_byte){s, inb(0x60)};
    }
}
void input_poll(void) {
    static uint8_t packet[4], pos;
    input_buffer();
    for (int i = 0; i < 64 && head != tail; i++) {
        struct packet_byte next = pending[head++ % LEN(pending)];
        uint8_t b = next.data;
        if (!(next.status & 32)) {
            scancode(b);
            continue;
        }
        if (!pos && !(b & 8))
            continue;
        packet[pos++] = b;
        if (pos == packet_size) {
            pos = 0;
            if (!(packet[0] & 192)) {
                int x = packet[1] - ((packet[0] & 16) ? 256 : 0);
                int y = packet[2] - ((packet[0] & 32) ? 256 : 0);
                pointer(mx + x, my - y, packet[0] & 1);
                if (packet_size == 4) {
                    int delta = (packet[3] & 15);
                    if (delta & 8)
                        delta -= 16;
                    if (delta)
                        wheel(delta);
                }
            }
        }
    }
    // Ignore device-specific typematic repeats. Apply the same rate to USB and PS/2.
    for (int i = 0; held_back && ticks >= repeat_at && i < 6; i++) {
        key(BACK, "");
        repeat_at += alt ? 16 : 40;
    }
    if (held_back && ticks >= repeat_at)
        repeat_at = ticks + (alt ? 16 : 40);
    if (power_chord && ticks - power_start >= 1500) {
        power_chord = false;
        shortcut(84);
    }
    for (int i = 0; i < touch_devices; i++)
        poll_tablet(devices + i);
}

// The secondary kernel enumerates virtio PCI devices during boot. Reclaim
// the tablet queues after its transport driver releases them.
void reclaim_tablets(void) {
    touch_devices = 0;
    pressed = false;
    memset(devices, 0, sizeof(devices));
    for (int i = 0; i < 32 && touch_devices < 2; i++)
        if (pci(i, 0) == 0x10521af4)
            tablet_init(i);
}
