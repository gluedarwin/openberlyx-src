#include "desktop/motion.h"
#include "kernel/native.h"
// Settling time, angular frequency (rad/s), damping ratio in thousandths.
const struct Timing timing[] = {[FEEDBACK] = {90, 76, 980},
                                [MENU_SLIDE] = {160, 45, 960},
                                [WINDOW_MOVE] = {240, 36, 960},
                                [EDGE_RETURN] = {250, 34, 930},
                                [SCROLL] = {250, 0, 0}};
#define UNIT 65536LL
void spring_set(Spring *s, int px) {
    *s = (Spring){px * UNIT, 0, px};
}
int spring_px(const Spring *s) {
    return (s->value + (s->value < 0 ? -UNIT / 2 : UNIT / 2)) / UNIT;
}
static int64_t mag(int64_t a) {
    return a < 0 ? -a : a;
}
bool spring_step(Spring *s, int ms, enum Effect effect) {
    // Substep semi-implicit Euler, maintaining velocity across target changes.
    const struct Timing t = timing[effect];
    int64_t end = s->target * UNIT;
    if (ms <= t.duration_ms * 2) {
        while (ms > 0) {
            int dt = MIN(2, ms);
            int64_t acc = (end - s->value) * t.frequency * t.frequency -
                          2 * t.frequency * t.damping * s->velocity / 1000;
            s->velocity += acc * dt / 1000;
            s->value += s->velocity * dt / 1000;
            ms -= dt;
        }
        if (mag(end - s->value) > UNIT / 4 || mag(s->velocity) > UNIT * 5)
            return true;
    }
    spring_set(s, s->target);
    return false;
}
Rect rect_union(Rect a, Rect b) {
    if (a.w <= 0 || a.h <= 0)
        return b;
    if (b.w <= 0 || b.h <= 0)
        return a;
    int x = MIN(a.x, b.x), y = MIN(a.y, b.y);
    return (Rect){x, y, MAX(a.x + a.w, b.x + b.w) - x, MAX(a.y + a.h, b.y + b.h) - y};
}
Rect rect_clip(Rect a, Rect b) {
    int x = MAX(a.x, b.x), y = MAX(a.y, b.y);
    return (Rect){x, y, MAX(0, MIN(a.x + a.w, b.x + b.w) - x),
                  MAX(0, MIN(a.y + a.h, b.y + b.h) - y)};
}
// Sweep only the vertical boundaries of opaque rectangles. Ignore rounded
// corners by supplying inset coverage, never transparent shadow bounds.
bool covered(Rect r, const Rect *above, int count) {
    for (int y = r.y; y < r.y + r.h;) {
        int x = r.x, next = r.y + r.h;
        while (x < r.x + r.w) {
            int right = x;
            for (int i = 0; i < count; i++) {
                Rect b = above[i];
                if (b.y <= y && y < b.y + b.h && b.x <= x && x < b.x + b.w) {
                    right = MAX(right, b.x + b.w);
                    next = MIN(next, b.y + b.h);
                }
            }
            if (right == x)
                return false;
            x = right;
        }
        y = next;
    }
    return true;
}
void pace_init(Pace *p, unsigned hz, unsigned low, unsigned high) {
    hz = CLAMP(hz, 24000u, 240000u);
    if (low < 20000 || high > 240000 || high < low) {
        low = high = hz;
    }
    *p = (Pace){.period = 1000000000ULL / hz,
                .minimum = 1000000000ULL / high,
                .maximum = 1000000000ULL / low,
                .cost = 1500};
}
uint64_t pace_target(Pace *p, uint64_t now, bool interactive) {
    if (!p->next)
        p->next = now;
    if (p->minimum != p->maximum && interactive && p->last) {
        p->next = CLAMP(now + p->cost, p->last + p->minimum, p->last + p->maximum);
        if (p->next < now)
            p->next = now;
    } else if (now > p->next + p->period)
        p->next += ((now - p->next + p->period - 1) / p->period) * p->period;
    return p->next;
}
void pace_finish(Pace *p, uint64_t now, unsigned cost) {
    uint64_t interval = p->last ? now - p->last : 0;
    if (cost > p->period ||
        (interval && interval < 4 * p->period && now > p->next + p->period / 2)) {
        p->misses++;
        p->normal_ms = 0;
        if (++p->run >= 2)
            p->cheap = true;
    } else {
        p->run = 0;
        if (interval)
            p->normal_ms = MIN(2000ULL, p->normal_ms + interval / 1000);
        if (p->normal_ms >= 2000)
            p->cheap = false;
    }
    p->cost = MIN((uint64_t)(p->cost * 3 + cost) / 4, p->period - 1000);
    p->last = now;
    p->next += p->period;
    if (now >= p->next)
        p->next += ((now - p->next) / p->period + 1) * p->period;
}
