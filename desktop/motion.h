#ifndef OB_MOTION_H
#define OB_MOTION_H
#include <stdbool.h>
#include <stdint.h>

// All motion uses logical pixels and monotonic presentation time.
enum Effect { FEEDBACK, MENU_SLIDE, WINDOW_MOVE, EDGE_RETURN, SCROLL };
struct Timing {
    int duration_ms, frequency, damping;
};
extern const struct Timing timing[];
enum { REDUCE_MOTION = 16, OPAQUE = 32, CONTRAST = 64 };
typedef struct {
    int64_t value, velocity;
    int target;
} Spring;
typedef struct {
    int x, y, w, h;
} Rect;
typedef struct {
    uint64_t next, period, last, minimum, maximum;
    unsigned cost, misses, run, normal_ms;
    bool cheap;
} Pace;
void spring_set(Spring *s, int px);
int spring_px(const Spring *s);
bool spring_step(Spring *s, int ms, enum Effect effect);
Rect rect_union(Rect a, Rect b);
Rect rect_clip(Rect a, Rect b);
bool covered(Rect r, const Rect *above, int count);
void pace_init(Pace *p, unsigned millihz, unsigned low, unsigned high);
void pace_finish(Pace *p, uint64_t now, unsigned render_us);
uint64_t pace_target(Pace *p, uint64_t now, bool interactive);
#endif
