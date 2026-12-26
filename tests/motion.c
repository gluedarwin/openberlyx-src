#include "desktop/compositor.h"
#include <assert.h>
#include <stdio.h>

static void check_springs(void) {
    Spring s;
    spring_set(&s, 0);
    s.target = 500;
    assert(spring_step(&s, 42, WINDOW_MOVE));
    int64_t pos = s.value, speed = s.velocity;
    assert(pos > 0 && speed > 0);
    s.target = 0;
    assert(s.value == pos && s.velocity == speed);
    for (int i = 0; i < 18; i++)
        spring_step(&s, 16, WINDOW_MOVE);
    assert(spring_px(&s) == 0);
    for (int i = 0; i <= EDGE_RETURN; i++) {
        spring_set(&s, -500);
        s.target = 0;
        spring_step(&s, 300, i);
        assert(spring_px(&s) == 0);
    }
}

static void check_damage(void) {
    Rect a = {1, 1, 50, 100}, b = {51, 1, 50, 100}, both = rect_union(a, b);
    Rect parts[] = {a, b};
    assert(covered(both, parts, 2));
    parts[0].w--;
    assert(!covered(both, parts, 2));
    assert(!rect_clip(a, b).w);
    assert(rect_clip(a, (Rect){-4, -2, 8, 8}).h == 5);
}

static void check_outputs(void) {
    Pace a, b;
    pace_init(&a, 60000, 0, 0);
    pace_init(&b, 120000, 48000, 120000);
    assert(a.period == 16666 && b.period == 8333);
    uint64_t start = 100000;
    assert(pace_target(&a, start, false) == start);
    pace_finish(&a, start, 1500);
    assert(a.next == 116666);
    pace_finish(&b, start, 1500);
    assert(pace_target(&b, start + 3000, true) == 108333);
    assert(pace_target(&b, start + 12000, true) > 112000);
    assert(pace_target(&b, start + 20500, true) == 120833);
    assert(pace_target(&a, 200001, false) >= 200001);
    for (int i = 0; i < 2; i++)
        pace_finish(&a, a.next + 20000, 20000);
    assert(a.cheap);
    for (int i = 0; i < 132; i++)
        pace_finish(&a, a.next, 3000);
    assert(!a.cheap);
    unsigned white[] = {255, 255, 255}, black[] = {0, 0, 0}, red[] = {255, 0, 0};
    encode_pq(white);
    encode_pq(black);
    encode_pq(red);
    for (int i = 0; i < 3; i++)
        assert(white[i] == 594 && black[i] == 0);
    assert(red[0] > red[1] && red[1] > red[2]);
    // Midpoint of opaque black and white in linear light is sRGB 188.
    assert(blend_linear(0, 0xffffff, 128) == 0xbcbcbc);
    assert(blend_linear(0x123456, 0, 0) == 0x123456);
    assert(blend_linear(0x123456, 0x654321, 255) == 0x654321);
}
int main(void) {
    check_damage();
    check_springs();
    check_outputs();
    puts("PASS spring reversals, damage, occlusion, pacing, VRR, HDR, adaptive quality and linear "
         "light");
}
