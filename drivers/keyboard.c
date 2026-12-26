/* Translated PS/2 scan set 1. One producer (IRQ or polling), one consumer. */
#include "keyboard.h"
#include <stddef.h>

enum { DATA = 0x60, STATUS = 0x64, LEFT_SHIFT = 1, RIGHT_SHIFT = 2,
       LEFT_ALT = 4, RIGHT_ALT = 8, SHIFTS = 3, ALTS = 12 };
static uint8_t held, pause_bytes;
static bool extended, persian, initialized;
static unsigned char queue[256];
static uint8_t head, tail;

/* The first two levels of the standard Persian (ISIRI 9147) layout. */
static const char *const keys[4][58] = {
    {
        [2]="1","2","3","4","5","6","7","8","9","0","-","=",
        [16]="q","w","e","r","t","y","u","i","o","p","[","]",
        [30]="a","s","d","f","g","h","j","k","l",";","'","`",
        [43]="\\","z","x","c","v","b","n","m",",",".","/", [57]=" "
    }, {
        [2]="!","@","#","$","%","^","&","*","(",")","_","+",
        [16]="Q","W","E","R","T","Y","U","I","O","P","{","}",
        [30]="A","S","D","F","G","H","J","K","L",":","\"","~",
        [43]="|","Z","X","C","V","B","N","M","<",">","?", [57]=" "
    }, {
        [2]="۱","۲","۳","۴","۵","۶","۷","۸","۹","۰","-","=",
        [16]="ض","ص","ث","ق","ف","غ","ع","ه","خ","ح","ج","چ",
        [30]="ش","س","ی","ب","ل","ا","ت","ن","م","ک","گ","\u200d",
        [43]="\\","ظ","ط","ز","ر","ذ","د","پ","و",".","/", [57]=" "
    }, {
        [2]="!","٬","٫","﷼","٪","×","،","*",")","(","ـ","+",
        [16]="ْ","ٌ","ٍ","ً","ُ","ِ","َ","ّ","]","[","}","{",
        [30]="ؤ","ئ","ي","إ","أ","آ","ة","»","«",":","؛","÷",
        [43]="|","ك","ٓ","ژ","ٰ","\u200c","ٔ","ء",">","<","؟", [57]="\u200c"
    }
};

static inline uint8_t inb(uint16_t port) {
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

void keyboard_reset(void) {
    head = tail = held = pause_bytes = 0;
    extended = persian = false;
    initialized = true;
}

void keyboard_send_command(uint8_t command) {
    /* Controller commands wait for a free input register, never a keystroke. */
    for (unsigned i = 0; i < 100000; ++i) {
        if (!(inb(STATUS) & 2)) {
            __asm__ volatile ("outb %0, %1" : : "a"(command), "Nd"((uint16_t)STATUS));
            return;
        }
    }
}

void keyboard_initialize(void) {
    keyboard_reset();
    keyboard_send_command(0xae);
}

static void enqueue(const char *s) {
    if (!s) return;
    uint8_t pos = __atomic_load_n(&tail, __ATOMIC_RELAXED);
    uint8_t limit = __atomic_load_n(&head, __ATOMIC_ACQUIRE);
    while (*s) {
        queue[pos++] = (unsigned char)*s++;
        if (pos == limit) return; /* No space. Discard the whole code point. */
    }
    __atomic_store_n(&tail, pos, __ATOMIC_RELEASE);
}

void keyboard_handle_scancode(uint8_t code) {
    if (!initialized) return;
    if (pause_bytes) { --pause_bytes; return; }
    if (code == 0xe1) { pause_bytes = 5; return; }
    if (code == 0xe0) { extended = true; return; }

    bool ext = extended;
    extended = false;
    uint8_t key = code & 0x7f;
    bool release = code & 0x80;
    uint8_t modifier = 0;
    if (key == 0x38) modifier = ext ? RIGHT_ALT : LEFT_ALT;
    if (!ext && key == 0x2a) modifier = LEFT_SHIFT;
    if (!ext && key == 0x36) modifier = RIGHT_SHIFT;
    if (modifier) {
        bool chord = (held & SHIFTS) && (held & ALTS);
        if (release) held &= ~modifier;
        else held |= modifier;
        if (!chord && (held & SHIFTS) && (held & ALTS)) persian = !persian;
        return;
    }

    if (release || (ext && key != 0x1c) || key >= 58) return;
    if (key == 0x1c) enqueue("\n");
    else if (key == 0x0e) enqueue("\b");
    else if (key == 0x0f) enqueue("\t");
    else enqueue(keys[(persian ? 2 : 0) + !!(held & SHIFTS)][key]);
}

uint8_t keyboard_read_status(void) { return inb(STATUS); }

void keyboard_interrupt_handler(void) {
    if (initialized && (keyboard_read_status() & 0x21) == 1)
        keyboard_handle_scancode(inb(DATA));
}

bool keyboard_is_persian(void) { return persian; }
bool keyboard_has_data(void) {
    return __atomic_load_n(&head, __ATOMIC_RELAXED) != __atomic_load_n(&tail, __ATOMIC_ACQUIRE);
}
char keyboard_getchar(void) {
    if (!keyboard_has_data()) return 0;
    uint8_t pos = __atomic_load_n(&head, __ATOMIC_RELAXED);
    char c = (char)queue[pos++];
    __atomic_store_n(&head, pos, __ATOMIC_RELEASE);
    return c;
}
void keyboard_clear_buffer(void) {
    __atomic_store_n(&head, __atomic_load_n(&tail, __ATOMIC_ACQUIRE), __ATOMIC_RELEASE);
}
void keyboard_wait_for_input(void) {
    while (!keyboard_has_data()) __asm__ volatile ("pause");
}

void keyboard_set_persian(bool enabled) { persian = enabled; }

const char *keyboard_label(int code, bool shift) {
    if (code < 0 || code >= 58) return "";
    const char *s = keys[(persian ? 2 : 0) + shift][code];
    return s ? s : "";
}
