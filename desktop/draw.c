#include "desktop/apps.h"
#include "desktop/compositor.h"
#include "lvgl.h"

int width, height, mx, my;
unsigned frames;
const int resolutions[4][2] = {{1920, 1080}, {1600, 900}, {1360, 768}, {1280, 720}};
extern Color wallpaper[], icons[];
static Color *vram;
Color screen[1920 * 1080], canvas[1920 * 1080];
static Color *buf = screen;

static int stride;
static bool firmware;
extern struct fb_info {
    uint64_t address;
    uint32_t pitch, w, h;
    uint8_t bpp, type;
    uint8_t fields[6];
} __attribute__((packed)) fb_info;
Color bg, ink, muted, side, stroke, accent, tint;
static void bga(int reg, int value) {
    outw(0x1ce, reg);
    outw(0x1cf, value);
}
void mode(int n) {
    if (firmware) {
        notice("Firmware framebuffer has a fixed resolution");
        return;
    }
    prefs.mode = n;
    width = resolutions[n][0];
    height = resolutions[n][1];
    stride = width;
    bga(4, 0);
    bga(1, width);
    bga(2, height);
    bga(3, 32);
    bga(6, width);
    bga(4, 0x41);
    mx = width / 2;
    my = height * 3 / 4;
    display_start(vram, stride, false);
    dirty = true;
    logline(fmt("Video %d x %d", width, height));
}
void video_init(void) {
    int slot = find_pci(0x11111234);
    if (fb_info.address && fb_info.address < 0x100000000ull && fb_info.bpp == 32 &&
        fb_info.type == 1 && fb_info.pitch % 4 == 0 && fb_info.pitch >= fb_info.w * 4 &&
        fb_info.pitch <= 16384 && fb_info.w >= 1280 && fb_info.h >= 720 && fb_info.w <= 1920 &&
        fb_info.h <= 1080 &&
        fb_info.address + (uint64_t)fb_info.pitch * fb_info.h <= 0x100000000ull) {
        firmware = true;
        vram = (Color *)(uintptr_t)fb_info.address;
        stride = fb_info.pitch / 4;
        width = fb_info.w;
        height = fb_info.h;
        mx = width / 2;
        my = height / 2;
        display_start(vram, stride, true);
        logline(fmt("GOP framebuffer %d x %d", width, height));
        return;
    }
    if (slot < 0) {
        logline("Standard VGA required");
        for (;;)
            asm volatile("hlt");
    }
    enable_pci(slot);
    vram = (Color *)(uintptr_t)(pci(slot, 16) & ~15u);
    mode(prefs.mode);
}
static Color mix(Color a, Color b, int amount) {
    int inv = 256 - amount;
    return ((((a & 0xff00ff) * inv + (b & 0xff00ff) * amount) >> 8) & 0xff00ff) |
           ((((a & 0xff00) * inv + (b & 0xff00) * amount) >> 8) & 0xff00);
}
void clear_screen(void) {
    lv_surface(buf, width, height);
    static const Color tones[] = {0x2665dc, 0x7450cd, 0x008477, 0xbf436b};
    accent = tones[prefs.accent];
    bg = prefs.dark ? 0x202124 : 0xffffff;
    side = prefs.dark ? 0x292a2d : 0xf2f5fb;
    ink = prefs.dark ? 0xe8eaed : 0x202c44;
    muted = prefs.dark ? 0xbdc1c6 : 0x586783;
    stroke = prefs.dark ? 0x3c4043 : 0xe1e7f2;
    if (desktop_flags & CONTRAST) {
        bg = prefs.dark ? 0x090a0b : WHITE;
        side = prefs.dark ? 0x1b1c20 : 0xf5f6f7;
        muted = ink = prefs.dark ? WHITE : 0x101010;
        stroke = prefs.dark ? 0x45474b : 0xcdd0d6;
        accent = 0x1754af;
    }
    tint = mix(bg, accent, prefs.dark ? 110 : 32);
    if (width == 1920 && height == 1080)
        pixel_copy(buf, wallpaper, width * height);
    else
        for (int y = 0; y < height; y++)
            for (int x = 0; x < width; x++)
                buf[y * width + x] = wallpaper[(y * 1080 / height) * 1920 + x * 1920 / width];
}
extern void lv_surface(Color *, int, int);
extern void lv_panel(int, int, int, int, int, Color, int);
void glass(int x, int y, int w, int h, int r, Color c, int alpha) {
    lv_surface(buf, width, height);
    if (w * h > 80000)
        input_buffer();
    if (!r && alpha == 255 && w > 0 && h > 0) {
        int l = MAX(x, 0), end = MIN(x + w, width);
        if (l >= end)
            return;
        for (int j = MAX(y, 0); j < MIN(height, y + h); j++) {
            Color *p = buf + j * width + l;
            int n = end - l;
            uint64_t q = (uint64_t)c << 32 | c;
            int pairs = n / 2;
            asm volatile("rep stosq" : "+D"(p), "+c"(pairs) : "a"(q) : "memory");
            if (n & 1)
                *p = c;
        }
    } else if (alpha > 0 && alpha < 255 && !r && w > 0 && h > 0) {
        for (int j = MAX(y, 0); j < MIN(height, y + h); j++)
            for (int i = MAX(0, x); i < MIN(width, x + w); i++) {
                Color *p = buf + j * width + i;
                *p = blend_linear(*p, c, alpha);
            }
    } else
        lv_panel(x, y, w, h, r, c, alpha);
}
void roundbox(int x, int y, int w, int h, int r, Color c) {
    glass(x, y, w, h, r, c, 255);
}
void box(int x, int y, int w, int h, Color c) {
    roundbox(x, y, w, h, 0, c);
}
static void pixel(int x, int y, Color c, int a) {
    if ((unsigned)x < (unsigned)width && (unsigned)y < (unsigned)height && a) {
        Color *p = buf + y * width + x;
        *p = a == 255 ? c : blend_linear(*p, c, a);
    }
}
void web_bitmap(int x, int y, int w, int h, int first, int last, int sw, int sh, const Color *src) {
    for (int j = first; j < last; j++) {
        const Color *row = src + ((j - y) * sh / h) * sw;
        for (int i = 0; i < w; i++) {
            Color c = row[i * sw / w];
            pixel(x + i, j, c & 0xffffff, c >> 24);
        }
    }
}
void icon(int id, int x, int y, int size) {
    const Color *src = icons + id * 6400;
    for (int j = 0; j < size; j++)
        for (int i = 0; i < size; i++) {
            Color v = src[(j * 80 / size) * 80 + i * 80 / size];
            pixel(x + i, y + j, v, v >> 24);
        }
}
struct glyph {
    int offset;
    uint16_t ch;
    int8_t x, y;
    uint8_t w, h, advance;
};
#include "font.h"
static const struct glyph *glyph(int style, int ch) {
    int l = 0, r = LEN(fonts[0]);
    while (l < r) {
        int i = (l + r) / 2;
        if (fonts[style][i].ch == ch)
            return &fonts[style][i];
        if (fonts[style][i].ch > ch)
            r = i;
        else
            l = i + 1;
    }
    return &fonts[style]['?' - 32];
}
static int decode(const char **s) {
    unsigned char v = *(*s)++;
    if (v < 128)
        return v;
    int n = v >= 240 ? 3 : v >= 224 ? 2 : 1;
    int c = v & (63 >> n);
    while (n--) {
        if (((unsigned char)**s & 192) != 128)
            return '?';
        c = (c << 6) | (*(*s)++ & 63);
    }
    return c;
}
static bool mark(int c) {
    return (c >= 0x64b && c <= 0x65f) || c == 0x670;
}
static bool digit(int c) {
    return (c >= 0x6f0 && c <= 0x6f9) || (c >= 0x660 && c <= 0x669) || (c >= '0' && c <= '9');
}
static bool arabic(int c) {
    return (c >= 0x600 && c < 0x700) || c == 0x200c || c == 0x200d || c == 0xfdfc;
}
static int form(int c, int i) {
    if (c == 0x200d || c == 0x640)
        return c;
    return c >= 0x600 && c <= 0x6ff ? shapes[c - 0x600][i] : 0;
}
static const uint8_t *glyph_bits(const lv_font_t *f, uint32_t ch) {
    return masks + glyph((uintptr_t)f->dsc, ch)->offset;
}
static bool glyph_desc(const lv_font_t *f, lv_font_glyph_dsc_t *out, uint32_t ch, uint32_t next) {
    (void)next;
    const struct glyph *g = glyph((uintptr_t)f->dsc, ch);
    out->adv_w = mark(ch) ? 0 : g->advance;
    out->box_w = g->w;
    out->box_h = g->h;
    out->ofs_x = g->x;
    out->ofs_y = -g->h - g->y;
    out->bpp = 8;
    out->is_placeholder = false;
    return true;
}
static lv_font_t faces[5];
static char visual[4097];
static int used;
static int draw_one(int x, int y, int style, Color c, int ch, bool draw) {
    (void)x;
    (void)y;
    (void)c;
    if (ch == 0x200c || ch == 0x200d)
        return 0;
    if (draw && used < 4092) {
        if (ch > 65535)
            ch = '?';
        if (ch < 128)
            visual[used++] = ch;
        else {
            if (ch > 2047) {
                visual[used++] = 224 | (ch >> 12);
                visual[used++] = 128 | ((ch >> 6) & 63);
            } else
                visual[used++] = 192 | (ch >> 6);
            visual[used++] = 128 | (ch & 63);
        }
    }
    return mark(ch) ? 0 : glyph(style, ch)->advance;
}
// Join in logical order, reverse Persian runs only and preserve numeral order.
static int render(int x, int y, int style, Color color, const char *s, bool draw) {
    int start = x, chars[1024], n = 0;
    while (*s && n < LEN(chars))
        chars[n++] = decode(&s);
    for (int i = 0; i < n;) {
        if (!arabic(chars[i])) {
            x += draw_one(x, y, style, color, chars[i++], draw);
            continue;
        }
        int end = i;
        while (end < n && (arabic(chars[end]) || chars[end] == ' ' || digit(chars[end])))
            end++;
        while (end > i && chars[end - 1] == ' ')
            end--;
        for (int j = end - 1; j >= i; j--) {
            if (digit(chars[j])) {
                int b = j;
                while (j > i && digit(chars[j - 1]))
                    j--;
                for (int k = j; k <= b; k++)
                    x += draw_one(x, y, style, color, chars[k], draw);
                continue;
            }
            if (mark(chars[j]))
                continue;
            int p = j - 1, q = j + 1, c = chars[j];
            while (p >= i && mark(chars[p]))
                p--;
            while (q < end && mark(chars[q]))
                q++;
            int state = (p >= i && form(chars[p], 2) && form(c, 1)) ? 1 : 0;
            if (q < end && form(c, 2) && form(chars[q], 1))
                state += 2;
            int presentation = form(c, state);
            int w = draw_one(x, y, style, color, presentation ? presentation : c, draw);
            for (int k = j + 1; k < q; k++)
                draw_one(x + w / 2, y, style, color, chars[k], draw);
            x += w;
        }
        i = end;
    }
    return x - start;
}
int string_width(int style, const char *s) {
    return render(0, 0, style, 0, s, false);
}
static lv_font_t *font_for(int style) {
    lv_font_t *f = faces + style;
    if (!f->get_glyph_dsc)
        *f = (lv_font_t){.get_glyph_dsc = glyph_desc,
                         .get_glyph_bitmap = glyph_bits,
                         .line_height = 38,
                         .base_line = 11,
                         .dsc = (void *)(uintptr_t)style};
    return f;
}
const char *shaped_text(const char *s, int style, lv_font_t **font) {
    used = 0;
    render(0, 0, style, 0, s, true);
    visual[used] = 0;
    *font = font_for(style);
    return visual;
}
int label(int x, int y, int style, Color c, const char *s) {
    extern void ui_text(int, int, int, Color, const char *, const lv_font_t *);
    used = 0;
    int n = render(x, y, style, c, s, true);
    if (!used)
        return 0;
    visual[used] = 0;
    lv_surface(buf, width, height);
    ui_text(x, y - 27, n + 5, c, visual, font_for(style));
    return n;
}
void center(int x, int y, int style, Color c, const char *s) {
    label(x - string_width(style, s) / 2, y, style, c, s);
}
void cut(int x, int y, int w, int style, Color c, const char *s) {
    if (string_width(style, s) <= w) {
        label(x, y, style, c, s);
        return;
    }
    char tmp[256];
    copy(tmp, s);
    while (*tmp && string_width(style, tmp) > w - 18)
        backspace(tmp);
    label(x, y, style, c, fmt("%s…", tmp));
}
void cursor(void) {
    display_cursor();
}
void present(void) {
    display_submit((Rect){0, 0, width, height});
}
static int sw, sh;
int desktop_width(void) {
    return buf == screen ? width : sw;
}
int desktop_height(void) {
    return buf == screen ? height : sh;
}
void start_canvas(int w, int h) {
    sw = width;
    sh = height;
    buf = canvas;
    width = w;
    height = h;
    lv_surface(buf, w, h);
}
void keep_canvas(void) {
    width = sw;
    height = sh;
    buf = screen;
    lv_surface(buf, width, height);
}
void finish_canvas(int x, int y, int w, int h) {
    int cw = width, ch = height;
    keep_canvas();
    Color *p = canvas;
    for (int j = 0; j < h; j++) {
        if (y + j < 0 || y + j >= height)
            continue;
        int b = j * ch / h, dy = MAX(0, 17 - MIN(b, ch - 1 - b)), edge = 0;
        while ((17 - edge) * (17 - edge) + dy * dy > 289)
            edge++;
        int left = MAX(-x, (edge * w + cw - 1) / cw), right = MIN(width - x, w - edge * w / cw);
        if (left >= right)
            continue;
        if (cw == w)
            pixel_copy(screen + (y + j) * width + x + left, p + b * cw + left, right - left);
        else
            for (int i = left; i < right; i++)
                screen[(y + j) * width + x + i] = p[b * cw + i * cw / w];
    }
}
static Color shot[1920 * 1080];
static int shot_w, shot_h;
void capture_screen(void) {
    overlay = 0;
    extern bool composing_capture;
    composing_capture = true;
    redraw();
    composing_capture = false;
    shot_w = width;
    shot_h = height;
    memcpy(shot, screen, width * height * 4);
    bool saved = shot_io(shot, &shot_w, &shot_h, true);
    logline(saved ? "Screenshot saved" : "Screenshot in memory");
    notice(saved ? "Screenshot saved • Open Screenshot to view" : "Screenshot in memory only");
}
void capture_load(void) {
    if (shot_io(shot, &shot_w, &shot_h, false))
        logline("Screenshot restored");
}
void capture_draw(int x, int y, int w, int h) {
    if (!shot_w) {
        center(x + w / 2, y + h / 2, BODY, muted,
               "Use Ctrl + P or Quick settings to take a screenshot");
        return;
    }
    int a = MIN(w - 40, (h - 58) * shot_w / shot_h), b = a * shot_h / shot_w;
    for (int j = 0; j < b; j++)
        for (int i = 0; i < a; i++)
            pixel(x + (w - a) / 2 + i, y + 8 + j, shot[j * shot_h / b * shot_w + i * shot_w / a],
                  255);
    center(x + w / 2, y + h - 15, BOLD, muted, fmt("Last capture    •    %d × %d", shot_w, shot_h));
}
int sound_level = 80;
static uint64_t sound_end;
void tone(void) {
    if (!sound_level)
        return;
    if (audio_ready()) {
        audio_tone(sound_level);
        logline("AC97 tone");
        return;
    }
    unsigned divisor = 1193182 / 660;
    outb(0x43, 0xb6);
    outb(0x42, divisor & 255);
    outb(0x42, divisor >> 8);
    outb(0x61, inb(0x61) | 3);
    sound_end = ticks + 320;
    logline("PC speaker on");
}
void tone_poll(void) {
    static uint64_t step;
    static int pulse;
    if (sound_end && ticks < sound_end && ticks != step) {
        step = ticks;
        pulse += sound_level;
        if (pulse >= 100) {
            pulse -= 100;
            outb(0x61, inb(0x61) | 2);
        } else
            outb(0x61, inb(0x61) & ~2);
    }
    if (sound_end && ticks >= sound_end) {
        outb(0x61, inb(0x61) & 0xfc);
        sound_end = 0;
        logline("PC speaker off");
    }
}
// The shadow only touches the perimeter. A filled translucent rectangle
// underneath the client would waste most of its work on invisible pixels.
void shadow(int x, int y, int w, int h) {
    if (desktop_flags & CONTRAST)
        return;
    int n = effects_low() ? 4 : 12;
    for (int i = 0; i < n; i++) {
        int a = 9 * (n - i);
        glass(x - i - 1, y - i - 1, w + 2 * i + 2, 1, 0, 0x040914, a / 2);
        glass(x - i - 1, y + h + i, w + 2 * i + 2, 1, 0, 0x040914, a);
        glass(x - i - 1, y - i, 1, h + 2 * i, 0, 0x040914, a);
        glass(x + w + i, y - i, 1, h + 2 * i, 0, 0x040914, a);
    }
}
// Separate, bounded backdrop caches for the shelf and popup. A sample-keyed
// tile changes only when a sample used by its filter kernel changes.
enum { TILE = 8, COLS = 244, SAMPLES = COLS * 140 };
typedef struct {
    int x, y, w, h, step;
    Color source[SAMPLES], result[SAMPLES];
} Blur;
static Blur materials[2];
static Color tmp_blur[SAMPLES];
static bool invalid[18][31];
void frost(int x, int y, int w, int h, int radius, Color color, int opacity) {
    if (w < 1 || h < 1 || w > 1920 || h > 1080)
        return;
    if (desktop_flags & (OPAQUE | CONTRAST)) {
        roundbox(x, y, w, h, radius, color);
        return;
    }
    int step = effects_low() ? 16 : 8;
    int cols = (w + step - 1) / step + 1, rows = (h + step - 1) / step + 1;
    Blur *b = &materials[!!radius];
    bool reset = b->x != x || b->y != y || b->w != w || b->h != h || b->step != step;
    b->x = x;
    b->y = y;
    b->w = w;
    b->h = h;
    b->step = step;
    memset(invalid, 0, sizeof invalid);
    bool changed = false;
    for (int j = 0; j < rows; j++)
        for (int i = 0; i < cols; i++) {
            int k = j * COLS + i;
            Color v =
                buf[CLAMP(y + j * step, 0, height - 1) * width + CLAMP(x + i * step, 0, width - 1)];
            if (!reset && b->source[k] == v)
                continue;
            b->source[k] = v;
            changed = true;
            for (int t = MAX(j - 2, 0) / TILE; t <= (j + 2) / TILE; t++)
                for (int s = MAX(i - 2, 0) / TILE; s <= (i + 2) / TILE; s++)
                    invalid[t][s] = true;
        }
    if (changed) {
        blur_misses++;
        // Separable tent kernel. Include the vertical halo of dirty tiles.
        for (int j = 0; j < rows; j++)
            for (int i = 0; i < cols; i++) {
                if (!invalid[j / TILE][i / TILE] && !invalid[MAX(0, j - 2) / TILE][i / TILE] &&
                    !invalid[(j + 2) / TILE][i / TILE])
                    continue;
                Color *p = b->source + j * COLS + i;
                tmp_blur[j * COLS + i] = blend_linear(
                    *p, blend_linear(p[-MIN(i, 2)], p[MIN(cols - i - 1, 2)], 128), 128);
            }
        for (int j = 0; j < rows; j++)
            for (int i = 0; i < cols; i++) {
                if (!invalid[j / TILE][i / TILE])
                    continue;
                Color *p = tmp_blur + j * COLS + i;
                b->result[j * COLS + i] = blend_linear(
                    *p, blend_linear(p[-MIN(j, 2) * COLS], p[MIN(rows - 1 - j, 2) * COLS], 128),
                    128);
            }
    } else
        blur_hits++;
    // Tint the filtered grid before upsampling. On the low tier, use flat
    // spans rather than reconstructing the backdrop for each pixel.
    for (int j = 0; j < rows; j++)
        for (int i = 0; i < cols; i++)
            tmp_blur[j * COLS + i] = blend_linear(b->result[j * COLS + i], color, opacity);
    for (int j = 0; j < h; j++) {
        if (y + j < 0 || y + j >= height)
            continue;
        int dy = MAX(0, radius - MIN(j + 1, h - j)), dx = 0;
        while (dx < radius && (radius - dx) * (radius - dx) + dy * dy > radius * radius)
            dx++;
        Color *row = tmp_blur + (j / step) * COLS;
        int end = MIN(w - dx, width - x);
        for (int i = MAX(dx, -x); i < end; i++) {
            Color *p = row + i / step;
            Color c = *p;
            if (step == 8) {
                Color a = mix(*p, p[1], (i % 8) * 32), b = mix(p[COLS], p[COLS + 1], (i % 8) * 32);
                c = mix(a, b, (j % 8) * 32);
            }
            buf[(y + j) * width + x + i] = c;
        }
    }
}
void symbol(int id, int x, int y, int size, Color color) {
    if (id < 0 || id >= SYMBOL_COUNT || size <= 0)
        return;
    const unsigned char *p = (const unsigned char *)(icons + 29 * 6400) + id * 48 * 48;
    for (int j = 0; j < size; j++)
        for (int i = 0; i < size; i++)
            pixel(x + i, y + j, color, p[(j * 48 / size) * 48 + i * 48 / size]);
}
