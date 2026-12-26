// Software scanout. One shared backdrop, one independent foreground, and
// per-head damage. The second adapter never requires a second RAM framebuffer.
#include "desktop/apps.h"
#include "desktop/compositor.h"
#include "transfer.inc"

unsigned scene_rasters, scene_reuses, scene_culls, blur_hits, blur_misses;
static struct Layer {
    Rect bounds;
    int w, h;
} top;
typedef struct {
    Color *base;
    volatile uint16_t *regs;
    int stride, front, oldx, oldy;
    uint8_t shift[3], bits[3];
    bool flip, normal, pq, queued, in_motion, continuous;
    Rect pending[2], cursor[2];
    Pace pace;
    unsigned frames, render, fast[128], samples, peak;
} Head;
static Head heads[2];
static int outputs;
unsigned vram_kib(void) {
    unsigned kib = 0;
    for (int i = 0; i < outputs; i++) {
        if (!heads[i].regs || !heads[i].regs[10])
            return 0;
        kib += heads[i].regs[10] * 64;
    }
    return kib;
}
unsigned scanout_kib(void) {
    unsigned bytes = 0;
    for (int i = 0; i < outputs; i++)
        bytes += heads[i].stride * desktop_height() * 4 * (1 + heads[i].flip);
    return bytes / 1024;
}
static uint64_t begin;
static bool retrace, interactive;
static uint64_t input_at;
static unsigned last_drag_us;
static Rect content_damage;
void pointer_sample(void) {
    input_at = microseconds();
}
void display_content_damage(Rect r) {
    content_damage = r;
}
void display_idle(void) {
    // A pause with no requested presentation is not a missed animation frame.
    for (int i = 0; i < outputs; i++)
        if (!heads[i].queued)
            heads[i].continuous = false;
}
static uint64_t last_edge;
static unsigned long pixels;
static int hint;
static Rect hint_rect;
static uint64_t hint_start;
static Color hint_color;
static Rect full(void) {
    return (Rect){0, 0, width, height};
}
static Rect expanded(Rect r) {
    return (Rect){r.x - 12, r.y - 8, r.w + 24, r.h + 24};
}
static unsigned channel(unsigned a, unsigned b, unsigned opacity) {
    return srgb8[(linear12[a] * (255 - opacity) + linear12[b] * opacity + 127) / 255];
}
Color blend_linear(Color a, Color b, unsigned alpha) {
    if (!alpha)
        return a;
    if (alpha >= 255)
        return b;
    return channel((a >> 16) & 255, (b >> 16) & 255, alpha) << 16 |
           channel((a >> 8) & 255, (b >> 8) & 255, alpha) << 8 | channel(a & 255, b & 255, alpha);
}
// Map the compositor's sRGB working surface to the firmware channel layout.
// PQ output requires an already configured 10-bit BT.2020/PQ scanout.
void encode_pq(unsigned c[3]) {
    unsigned r = linear12[c[0]], g = linear12[c[1]], b = linear12[c[2]];
    c[0] = pq10[(2570 * r + 1349 * g + 177 * b + 2048) >> 12];
    c[1] = pq10[(283 * r + 3766 * g + 47 * b + 2048) >> 12];
    c[2] = pq10[(67 * r + 361 * g + 3668 * b + 2048) >> 12];
}
static Color encode(const Head *h, Color value) {
    if (h->normal)
        return value;
    unsigned c[] = {value >> 16 & 255, value >> 8 & 255, value & 255};
    if (h->pq) {
        encode_pq(c);
    } else
        for (int k = 0; k < 3; k++)
            c[k] = (c[k] * ((1u << h->bits[k]) - 1) + 127) / 255;
    return (c[0] << h->shift[0]) | (c[1] << h->shift[1]) | (c[2] << h->shift[2]);
}
static unsigned refresh(volatile uint8_t *edid) {
    if (!edid || edid[0] || edid[1] != 255)
        return 60000;
    uint8_t sum = 0;
    for (int i = 0; i < 128; i++)
        sum += edid[i];
    if (sum)
        return 60000;
    volatile uint8_t *d = edid + 54;
    unsigned x = d[2] + d[3] + ((d[4] >> 4) + (d[4] & 15)) * 256;
    unsigned y = d[5] + d[6] + ((d[7] >> 4) + (d[7] & 15)) * 256;
    if (!x || !y || !(d[0] | d[1]))
        return 60000;
    unsigned mhz = (d[0] + 256 * d[1]) * 10000000ULL / (x * y);
    if (mhz < 24000 || mhz > 240000)
        return 60000;
    return mhz > 59800 && mhz < 60200 ? 60000 : mhz;
}
static void init_head(Head *h, Color *fb, int pitch, volatile uint8_t *mmio) {
    *h = (Head){.base = fb, .stride = pitch, .normal = true, .pending = {full(), full()}};
    pace_init(&h->pace, refresh(mmio), 0, 0);
    if (mmio) {
        h->regs = (volatile uint16_t *)(mmio + 0x500);
        h->flip = h->regs[10] * 65536ULL >= (uint64_t)pitch * height * 8;
        if (h->flip)
            h->regs[9] = 0;
    }
}
static bool edge_probe(void) {
    // Some virtual adapters toggle bit 3 on *every read*. Never busy-wait
    // for such a synthetic signal or for a missing VGA status port.
    int changes = 0, prev = inb(0x3da) & 8;
    for (int i = 0; i < 16; i++) {
        int bit = inb(0x3da) & 8;
        changes += bit != prev;
        prev = bit;
    }
    if (changes > 2)
        return false;
    uint64_t deadline = microseconds() + 52000, first = 0;
    do {
        int bit = inb(0x3da) & 8;
        if (bit && !prev) {
            uint64_t now = microseconds();
            if (first) {
                uint64_t period = now - first;
                if (period < 4100 || period > 42000)
                    return false;
                heads[0].pace.period = period;
                heads[0].pace.minimum = heads[0].pace.maximum = period;
                heads[0].pace.next = now + period;
                last_edge = now;
                return true;
            }
            first = now;
        }
        prev = bit;
    } while (microseconds() < deadline);
    return false;
}
void display_start(Color *fb, int pitch, bool firmware) {
    volatile uint8_t *mmio = NULL;
    int primary = -1;
    for (int slot = 0; slot < 32; slot++) {
        if (pci(slot, 0) != 0x11111234)
            continue;
        unsigned bar = pci(slot, 16) & ~15u, ctrl = pci(slot, 24) & ~15u;
        if (bar == (uintptr_t)fb) {
            primary = slot;
            if (ctrl && !firmware)
                mmio = (void *)(uintptr_t)ctrl;
            break;
        }
    }
    init_head(heads, fb, pitch, mmio);
    outputs = 1;
    if (firmware) {
        extern const unsigned char fb_info[];
        const unsigned char *fields = fb_info + 22;
        Head *h = heads;
        bool ten = true, valid = true;
        uint32_t mask = 0;
        for (int k = 0; k < 3; k++) {
            int s = fields[k * 2], bits = fields[k * 2 + 1];
            if (bits < 5 || bits > 10 || s + bits > 32) {
                valid = false;
                break;
            }
            unsigned m = ((1u << bits) - 1) << s;
            if (m & mask) {
                valid = false;
                break;
            }
            mask |= m;
            h->shift[k] = s;
            h->bits[k] = bits;
            ten &= bits == 10;
        }
        if (valid) {
            h->normal = h->shift[0] == 16 && h->shift[1] == 8 && !h->shift[2] && mask == 0xffffff;
            char transfer[16] = {0};
            h->pq =
                ten && fw("opt/ob/output", transfer, sizeof transfer) && eq(transfer, "bt2020-pq");
        }
    }
    // A display owner can supply its already-enabled adaptive range in
    // milliHertz. Fixed-rate VGA by itself makes no VRR capability claim.
    char range[32] = {0};
    int length = fw("opt/ob/adaptive", range, sizeof range);
    for (int i = 1; i < length - 1; i++)
        if (range[i] == ',') {
            range[i] = 0;
            unsigned lo = number(range), hi = number(range + i + 1);
            if (lo >= 20000 && hi > lo && hi <= 240000)
                pace_init(&heads->pace, hi, lo, hi);
            break;
        }
    retrace =
        !firmware && primary >= 0 && heads->pace.maximum == heads->pace.minimum && edge_probe();
    for (int slot = 0; slot < 32 && primary >= 0; slot++) {
        if (slot == primary || pci(slot, 0) != 0x11111234)
            continue;
        uintptr_t bar = pci(slot, 16) & ~15u, ctrl = pci(slot, 24) & ~15u;
        if (!bar || !ctrl || bar == (uintptr_t)fb)
            continue;
        enable_pci(slot);
        volatile uint16_t *regs = (void *)(ctrl + 0x500);
        if ((regs[0] & 0xfff0) != 0xb0c0 || regs[10] * 65536ULL < (unsigned)width * height * 4)
            continue;
        // Secondary VGA has no legacy port decode. Unblank the attribute
        // controller via BAR2's indexed VGA compatibility window.
        volatile uint8_t *io = (void *)(ctrl + 0x400);
        (void)io[0x1a];
        io[0] = 0x20;
        regs[4] = 0;
        regs[1] = width;
        regs[2] = height;
        regs[3] = 32;
        regs[6] = width;
        regs[4] = 0x41;
        (void)io[0x1a];
        io[0] = 0x20;
        logline(fmt("VGA mirror %d x %d depth %d mode %d", regs[1], regs[2], regs[3], regs[4]));
        init_head(heads + 1, (Color *)bar, width, (void *)ctrl);
        outputs = 2;
        break;
    }
    top = (struct Layer){0};
    hint = 0;
    logline(fmt("Scanout %d outputs, %d us, flip %d, retrace %d", outputs,
                (int)heads[0].pace.period, heads[0].flip, retrace));
}
bool effects_low(void) {
    return heads[0].pace.cheap;
}
unsigned frame_sleep(bool active) {
    unsigned delay = active ? 1000 : 5000;
    for (int i = 0; i < outputs; i++)
        if (heads[i].queued) {
            uint64_t now = microseconds(), due = heads[i].pace.next;
            unsigned remaining = due > now ? MIN(5000ULL, due - now) : 0;
            delay = MIN(delay, MAX(150u, remaining));
        }
    return delay;
}
bool frame_due(bool active) {
    if (heads->queued)
        return false;
    interactive = active;
    uint64_t now = microseconds();
    Pace *p = &heads[0].pace;
    uint64_t target = pace_target(p, now, active);
    return now + p->cost + (active ? 2000 : 1000) >= target;
}
static void damage(Rect r) {
    r = rect_clip(r, full());
    for (int i = 0; i < outputs; i++) {
        Head *h = &heads[i];
        h->pending[0] = rect_union(h->pending[0], r);
        if (h->flip)
            h->pending[1] = rect_union(h->pending[1], r);
    }
}
void display_clear_layer(void) {
    content_damage = (Rect){0};
    top = (struct Layer){0};
    hint = 0;
}
void display_update(Rect r, int sw, int sh) {
    if (content_damage.w && top.bounds.x == r.x && top.bounds.y == r.y && top.bounds.w == r.w &&
        top.bounds.h == r.h && sw == r.w && sh == r.h) {
        content_damage.x += r.x;
        content_damage.y += r.y;
        damage(rect_clip(content_damage, r));
        content_damage = (Rect){0};
        return;
    }
    content_damage = (Rect){0};
    if (top.bounds.w)
        damage(expanded(top.bounds));
    top = (struct Layer){r, sw, sh};
    damage(expanded(r));
}
void display_hint(Rect r) {
    if (hint)
        damage(hint_rect);
    if (!hint || hint_rect.x != r.x || hint_rect.w != r.w)
        hint_start = ticks;
    int progress = (desktop_flags & REDUCE_MOTION)
                       ? 255
                       : MIN(255ULL, (ticks - hint_start) * 255 / timing[FEEDBACK].duration_ms);
    hint_color = blend_linear(0x5483cf, 0xa8c7fa, progress);
    hint = r.w > 0;
    hint_rect = r;
    if (hint)
        damage(r);
}
// Eight pixels per iteration with no vector-register save/restore in kernel mode.
// Long REP byte copies are especially expensive on software-emulated CPUs.
typedef uint64_t word __attribute__((may_alias, aligned(1)));
void pixel_copy(Color *dst, const Color *src, int n) {
    while (n >= 8) {
        word *d = (word *)dst;
        const word *s = (const word *)src;
        word a = s[0], b = s[1], c = s[2], e = s[3];
        d[0] = a;
        d[1] = b;
        d[2] = c;
        d[3] = e;
        dst += 8;
        src += 8;
        n -= 8;
    }
    while (n-- > 0)
        *dst++ = *src++;
}
static inline void copy_span(Head *h, Color *d, const Color *s, int n) {
    if (n <= 0)
        return;
    if (h->normal)
        pixel_copy(d, s, n);
    else
        for (int i = 0; i < n; i++)
            d[i] = encode(h, s[i]);
}
static void row(Head *h, Color *dst, int y, int l, int r) {
    Rect a = top.bounds;
    Color *back = screen + width * y;
    int start = MAX(l, a.x), stop = MIN(r, a.x + a.w), j = y - a.y;
    if (!a.w || start >= stop || j < 0 || j >= a.h) {
        copy_span(h, dst + l, back + l, r - l);
    } else {
        int dy = MAX(0, 17 - MIN(j, a.h - 1 - j)), edge = 0;
        while ((17 - edge) * (17 - edge) + dy * dy > 289)
            edge++;
        start = MAX(start, a.x + edge);
        stop = MIN(stop, a.x + a.w - edge);
        if (stop <= start)
            copy_span(h, dst + l, back + l, r - l);
        else {
            copy_span(h, dst + l, back + l, start - l);
            copy_span(h, dst + stop, back + stop, r - stop);
            Color *s = canvas + (j * top.h / a.h) * top.w;
            if (a.w == top.w)
                copy_span(h, dst + start, s + start - a.x, stop - start);
            else {
                unsigned dx = (top.w << 16) / a.w, u = (start - a.x) * dx;
                for (int i = start; i < stop; i++, u += dx)
                    dst[i] = encode(h, s[u >> 16]);
            }
        }
    }
    // The shadow is only a narrow perimeter. Do not blend through an opaque window.
    if (a.w && j >= -8 && j < a.h + 16 && !(desktop_flags & CONTRAST)) {
        int dy = MAX(0, MAX(4 - j, j - a.h + 5));
        int end = MIN(r, a.x + a.w + 12);
        for (int i = MAX(l, a.x - 12); i < end;) {
            if (j >= 0 && j < a.h && i >= a.x && i < a.x + a.w) {
                i = a.x + a.w;
                continue;
            }
            int dx = MAX(0, MAX(a.x - i, i - a.x - a.w + 1));
            int d = MAX(dx, dy);
            if (d < 12)
                dst[i] =
                    encode(h, blend_linear(back[i], 0x040914, (12 - d) * (effects_low() ? 5 : 9)));
            i++;
        }
    }
    if (hint && y >= hint_rect.y && y < hint_rect.y + hint_rect.h) {
        int x = hint_rect.x, t = x + hint_rect.w;
        bool edge = y < hint_rect.y + 3 || y >= hint_rect.y + hint_rect.h - 3;
        for (int i = MAX(l, x); i < MIN(r, t); i++) {
            if (!edge && i >= x + 3 && i < t - 3) {
                i = t - 4;
                continue;
            }
            dst[i] = encode(h, hint_color);
        }
    }
}
static const char *const arrow[] = {
    "X",           "XX",           "XOX",           "XOOX",           "XOOOX",
    "XOOOOX",      "XOOOOOX",      "XOOOOOOX",      "XOOOOOOOX",      "XOOOOOOOOX",
    "XOOOOOOOOOX", "XOOOOOOOOOOX", "XOOOOOOOOOOOX", "XOOOOOOOXXXXXX", "XOOOXOOX",
    "XOOX XOOX",   "XOX  XOOX",    "XX    XOOX",    "X     XOOX",     "       XOOX",
    "       XOOX", "        XX"};
static void pointer_draw(Head *h, Color *d, bool erase) {
    if (erase)
        for (int j = h->oldy; j < MIN(height, h->oldy + LEN(arrow)); j++)
            row(h, d + j * h->stride, j, h->oldx, MIN(width, h->oldx + 16));
    h->oldx = mx;
    h->oldy = my;
    for (int j = 0; j < LEN(arrow) && my + j < height; j++)
        for (int i = 0; arrow[j][i] && mx + i < width; i++)
            if (arrow[j][i] != ' ')
                d[(my + j) * h->stride + mx + i] = encode(h, arrow[j][i] == 'X' ? WHITE : 0x07121e);
}
void display_cursor(void) {
    for (int i = 0; i < outputs; i++) {
        Head *h = heads + i;
        if (h->queued || (h->oldx == mx && h->oldy == my))
            continue;
        pointer_draw(h, h->base + h->front * h->stride * height, true);
        h->cursor[h->front] = rect_clip((Rect){mx, my, 16, 22}, full());
    }
}
static void sync_edge(Head *h) {
    if (!retrace || h != heads)
        return;
    uint64_t now = microseconds(), period = h->pace.period;
    uint64_t expected = last_edge + ((now - last_edge + period - 1) / period) * period;
    if (expected > now + 2000)
        return;
    uint64_t until = expected + 350;
    bool low = false;
    do {
        int high = inb(0x3da) & 8;
        if (!high)
            low = true;
        if (high && low) {
            last_edge = microseconds();
            h->pace.next = last_edge;
            break;
        }
    } while (microseconds() < until);
}
// At most one frame can wait for presentation. Sample the latest cursor
// immediately before switching the visible page, never queue extra frames.
static void commit(Head *h) {
    int page = h->front ^ h->flip;
    Color *d = h->base + page * h->stride * height;
    pointer_draw(h, d, !h->flip);
    if (h->flip) {
        sync_edge(h);
        asm volatile("sfence" ::: "memory");
        h->regs[9] = page * height;
        h->front = page;
        h->cursor[page] = rect_clip((Rect){mx, my, 16, 22}, full());
    }
    h->queued = false;
    h->frames++;
    if (h == heads)
        frames++;
    uint64_t now = microseconds();
    if (h == heads && input_at) {
        last_drag_us = MIN(now - input_at, 1000000ULL);
        input_at = 0;
    }
    if (h->in_motion && h->continuous && h->pace.last)
        h->fast[h->samples++ % LEN(h->fast)] = now - h->pace.last;
    h->continuous = h->in_motion;
    pace_finish(&h->pace, now, h->render);
}
static void paint(Head *h) {
    int page = h->front ^ h->flip;
    Rect r = h->pending[page];
    if (!r.w)
        return;
    Color *d = h->base + page * h->stride * height;
    // Erase this page's own cursor. A distant pointer should never expand
    // a changed line of text to a screen-sized damage rectangle.
    if (h->flip) {
        Rect c = h->cursor[page];
        for (int i = c.y; i < c.y + c.h; i++)
            row(h, d + i * h->stride, i, c.x, c.x + c.w);
    }
    for (int y = r.y; y < r.y + r.h; y++) {
        if (!(y & 63))
            input_buffer();
        row(h, d + y * h->stride, y, r.x, r.x + r.w);
    }
    h->pending[page] = (Rect){0};
    pixels += r.w * r.h;
    uint64_t now = microseconds();
    h->render = MIN(now - begin, 1000000ULL);
    h->in_motion = interactive;
    if (h->render > h->peak)
        h->peak = h->render;
    if (h->flip && h->pace.next > now && (!retrace || h != heads))
        h->queued = true;
    else
        commit(h);
}
static bool mirror_dirty;
void display_poll(void) {
    uint64_t now = microseconds();
    for (int i = 0; i < outputs; i++) {
        Head *h = heads + i;
        if (h->queued && now >= h->pace.next)
            commit(h);
    }
    if (outputs < 2 || !mirror_dirty || heads[1].queued)
        return;
    Head *h = heads + 1;
    now = microseconds();
    if (now + h->pace.cost + 1000 >= pace_target(&h->pace, now, false)) {
        begin = now;
        paint(h);
        mirror_dirty = false;
    }
}
void display_begin(void) {
    // Synchronous callers (installer, capture, HTTPS progress) can request a
    // repaint outside the normal idle loop.
    if (heads->queued)
        commit(heads);
    begin = microseconds();
}
void display_submit(Rect r) {
    if (r.w)
        damage(r);
    if (!heads[0].flip)
        sync_edge(heads);
    paint(heads);
    mirror_dirty = outputs > 1;
    display_poll();
}
void display_stats(void (*emit)(const char *)) {
    emit(fmt("Timing %d..%d us  retrace %d  HDR %d", (int)heads->pace.minimum,
             (int)heads->pace.maximum, retrace, heads->pq));
    emit(fmt("Displays %d  frames %d  raster %d  reused %d  culled %d", outputs, frames,
             scene_rasters, scene_reuses, scene_culls));
    for (int i = 0; i < outputs; i++) {
        Head *h = heads + i;
        emit(fmt("Output %d  %d us  cost %d us  late %d  flips %d", i + 1, (int)h->pace.period,
                 h->pace.cost, h->pace.misses, h->flip ? h->frames : 0));
    }
    extern int widget_peak(void);
    Head *h = heads;
    unsigned sorted[128];
    int n = MIN(128u, h->samples);
    for (int i = 0; i < n; i++) {
        int j = i;
        while (j && sorted[j - 1] > h->fast[i]) {
            sorted[j] = sorted[j - 1];
            j--;
        }
        sorted[j] = h->fast[i];
    }
    emit(fmt("Render %d us  motion p99 %d us (%d samples)  UI peak %d KiB", h->render,
             n ? sorted[(99 * n - 1) / 100] : 0, n, widget_peak()));
    emit(fmt("Last drag sample to submit %d us", last_drag_us));
    emit(fmt("Blur hits %d  passes %d  low effects %d  scanout %d kpx", blur_hits, blur_misses,
             effects_low(), (int)(pixels / 1000)));
}
