#ifndef OB_ABI
#define OB_ABI
#include <stdbool.h>
bool tty_raw(void);
bool tty_echo(void);
void tty_key(int, const char *);
void tty_draw(int, int, int);
void tty_reset(void);
void abi_init(void);
int cli_active(void);
void cli_key(int, const char *);
void abi_poll(void);
bool abi_direct(const char *cmd, char *args, void (*print)(const char *));
void abi_command(const char *cmd, char *args, void (*print)(const char *));
void gui_start(const char *);
void gui_draw(int x, int y, int w, int h);
void gui_close(int app);
bool gui_request_close(int id);
void gui_pointer(bool down, bool click);
void gui_viewport(int id, int x, int y, int w, int h);
void gui_key(int action, const char *text);
void gui_wheel(int id, int amount);
#endif
