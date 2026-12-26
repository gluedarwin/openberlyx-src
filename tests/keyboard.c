#include "keyboard.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define SEND(...) do { \
    const uint8_t scan[] = {__VA_ARGS__}; \
    for (size_t n = 0; n < sizeof(scan); ++n) keyboard_handle_scancode(scan[n]); \
} while (0)

static void expect(const char *value) {
    while (*value) assert(keyboard_getchar() == *value++);
    assert(!keyboard_has_data());
}

int main(void) {
    keyboard_reset();
    SEND(0x1e,0x9e,0x2a,0x1e,0xaa,0x39,0x0e,0x0f,0x1c);
    expect("aA \b\t\n");
    SEND(0x38,0x2a,0x2a,0xaa,0xb8);
    assert(keyboard_is_persian());
    SEND(0x1f,0x22,0x23,0x26,0x39,0x02,0x03,0x04,0x36,0x2e,0x39,0xb6);
    expect("سلام ۱۲۳ژ\u200c");
    SEND(0x36,0x38,0x38,0xb8,0xb6,0x10);
    assert(!keyboard_is_persian());
    expect("q");
    SEND(0x2a,0x36,0xaa,0x1e,0xb6,0xe0,0x2a,0xe0,0x37,0x1e);
    expect("Aa");
    for (int i = 0; i < 254; ++i) SEND(0x1e);
    SEND(0xe0,0x38,0x36,0xb6,0xe0,0xb8,0x1f,0x1c);
    for (int i = 0; i < 254; ++i) assert(keyboard_getchar() == 'a');
    expect("\n");
    SEND(0x1f);
    expect("س");
    puts("PASS native EN/FA input, both orders, repeats, extended keys and UTF-8 overflow");
}
