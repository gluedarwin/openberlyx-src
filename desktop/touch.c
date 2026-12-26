#include "desktop/apps.h"

static bool shown, shifted, top;
bool keyboard_visible(void) {
    return shown;
}
enum { HIDE = 710, SHIFT_KEY, SWAP, SEND, REMOVE, SPACE, SWITCH, ARROW_L, ARROW_R, GLYPH = 740 };
static void tile(int x, int y, int w, const char *label, int id, bool active) {
    ui_button(x, y, w, 46, 9, label, id,
              active              ? accent
              : over(x, y, w, 46) ? tint
                                  : bg,
              active ? WHITE : ink, BODY);
}
void touch_draw(void) {
    if (!shown)
        return;
    int x = (width - 984) / 2, y = top ? 58 : height - 300;
    glass(x - 5, y - 5, 994, 294, 24, 0x071429, 65);
    roundbox(x, y, 984, 284, 20, side);
    hit(x, y, 984, 284, TOUCH_FRAME);
    int starts[] = {2, 16, 30, 44};
    int counts[] = {12, 12, 11, 10};
    for (int row = 0; row < 4; row++) {
        int a = x + 18 + row * 14, b = y + 14 + row * 53;
        for (int j = 0; j < counts[row]; j++) {
            int code = starts[row] + j;
            tile(a + j * 68, b, 62, keyboard_label(code, shifted), GLYPH + code, false);
        }
        int left = a + counts[row] * 68;
        int ids[] = {REMOVE, SWAP, SEND, SHIFT_KEY};
        const char *names[] = {"Back", top ? "Move down" : "Move up", "Enter", "Shift"};
        tile(left, b, x + 966 - left, names[row], ids[row], row == 3 && shifted);
    }
    y += 226;
    tile(x + 18, y, 125, "EN / فا", SWITCH, false);
    tile(x + 151, y, 75, "<", ARROW_L, false);
    tile(x + 234, y, 513, tr("Space", "فاصله"), SPACE, false);
    tile(x + 755, y, 75, ">", ARROW_R, false);
    tile(x + 838, y, 128, tr("Hide", "پنهان"), HIDE, true);
}
void touch_action(int id) {
    if (id == TOUCH || id == HIDE) {
        shown = !shown;
        shifted = false;
    } else if (id == SHIFT_KEY)
        shifted = !shifted;
    else if (id == SWAP)
        top = !top;
    else if (id == SWITCH)
        layout(!keyboard_is_persian());
    else if (id == REMOVE)
        key(BACK, "");
    else if (id == SEND)
        key(ENTER, "");
    else if (id == ARROW_L || id == ARROW_R)
        key(id == ARROW_L ? LEFT : RIGHT, "");
    else if (id == SPACE || id >= GLYPH) {
        key(0, keyboard_label(id == SPACE ? 57 : id - GLYPH, shifted));
        shifted = false;
    }
}
