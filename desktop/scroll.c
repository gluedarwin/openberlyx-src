#include "desktop/apps.h"
#include "desktop/compositor.h"

// Fractional scroll stays with its viewport, even when the pointer moves to
// another application. A new gesture cancels the old kinetic velocity.
static int fraction[LAST_GUI + 1], owner, velocity;
static uint64_t last;
static int residual;
static Spring stretch;
static bool bouncing;
static int step(int id, int rows) {
    if (id == EDITOR)
        return edit_step(rows);
    if (id == TERMINAL)
        return shell_step(rows);
    return browser_step(rows);
}
static int line(int id) {
    return id == EDITOR ? 29 : id == TERMINAL ? 25 : 30;
}
int scroll_pixels(int id) {
    return fraction[id] + (owner == id ? spring_px(&stretch) : 0);
}
void scroll_stop(void) {
    if (bouncing)
        dirty = true;
    velocity = owner = residual = 0;
    bouncing = false;
    spring_set(&stretch, 0);
}
void scroll_reset(int id) {
    if (id > 0 && id <= LAST_GUI)
        fraction[id] = 0;
    if (owner == id)
        scroll_stop();
}
bool scroll_pending(void) {
    return velocity || bouncing;
}
static void move(int id, int px) {
    int size = line(id);
    int v = fraction[id] + px;
    int rows = (v >= 0 ? v : v - size + 1) / size;
    int done = rows ? step(id, rows) : 0;
    if (done == INT32_MIN) {
        scroll_stop();
        return;
    }
    v -= done * size;
    if (done != rows || (v > 0 && step(id, 0) == 0)) {
        fraction[id] = 0;
        velocity = 0;
        if (!(desktop_flags & REDUCE_MOTION)) {
            int sign = v < 0 ? -1 : 1, d = v * sign;
            spring_set(&stretch, sign * 64 * d / (64 + d));
            stretch.target = 0;
            stretch.velocity = sign * 220LL * 65536;
            bouncing = true;
        }
    } else
        fraction[id] = v;
}
void scroll_impulse(int id, int amount) {
    if (!amount)
        return;
    if (id != owner || (velocity > 0 && amount < 0) || (velocity < 0 && amount > 0))
        scroll_stop();
    owner = id;
    int px = line(id) * CLAMP(amount, -8, 8);
    if (desktop_flags & REDUCE_MOTION) {
        step(id, amount * 3);
        fraction[id] = 0;
        dirty = true;
        return;
    }
    velocity = CLAMP(velocity + px * 8, -2200, 2200);
    last = ticks;
    move(id, px);
    dirty = true;
}
void scroll_update(int id, int pixels) {
    if (id != owner)
        scroll_stop();
    owner = id;
    last = ticks;
    velocity = 0;
    move(id, CLAMP(pixels, -2048, 2048));
    dirty = true;
}
void scroll_release(int speed) {
    if (owner && !(desktop_flags & REDUCE_MOTION) && !bouncing)
        velocity = CLAMP(speed, -2600, 2600);
    last = ticks;
}
bool scroll_frame(int elapsed) {
    if (!owner)
        return false;
    if (desktop_flags & REDUCE_MOTION) {
        scroll_stop();
        return true;
    }
    if (bouncing) {
        bouncing = spring_step(&stretch, elapsed, EDGE_RETURN);
        return true;
    }
    if (!velocity)
        return false;
    int dt = MIN(ticks - last, 120ULL);
    if (!dt)
        return false;
    last = ticks;
    // Rational approximation to exp(-dt / tau). Integrate distance using
    // the velocity difference so travel remains independent of refresh rate.
    int tau = timing[SCROLL].duration_ms;
    int next = velocity * (2 * tau - dt) / (2 * tau + dt);
    if (next > -15 && next < 15)
        next = 0;
    residual += (velocity - next) * tau;
    int px = residual / 1000;
    residual -= 1000 * px;
    velocity = next;
    if (px)
        move(owner, px);
    return px != 0;
}
