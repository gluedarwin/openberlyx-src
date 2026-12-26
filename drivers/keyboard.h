#ifndef BERLYX_KEYBOARD_H
#define BERLYX_KEYBOARD_H

#include <stdbool.h>
#include <stdint.h>

void keyboard_initialize(void);
const char *keyboard_label(int code, bool shift);
void keyboard_set_persian(bool enabled);
void keyboard_reset(void);
void keyboard_interrupt_handler(void);
void keyboard_handle_scancode(uint8_t scancode);
bool keyboard_is_persian(void);
bool keyboard_has_data(void);
char keyboard_getchar(void); /* One UTF-8 byte or zero when empty. */
void keyboard_clear_buffer(void);
void keyboard_wait_for_input(void);
void keyboard_send_command(uint8_t command);
uint8_t keyboard_read_status(void);

#endif
