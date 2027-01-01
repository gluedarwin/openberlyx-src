#ifndef OB_ABI
#define OB_ABI
#include <stdbool.h>
bool video_draw(int, int, int, int);
void video_done(void);
bool tty_raw(void);
bool tty_echo(void);
void tty_key(int, const char *);
void tty_draw(int, int, int);
void tty_reset(void);
void abi_init(void);
extern int cli_session;
int cli_active(void);
bool luma_running(void);
void luma_cancel(void);
void cli_key(int, const char *);
void abi_poll(void);
bool luma_active(void);
bool office_launcher(void);
void office_poll(void);
bool luma_launcher(void);
int luma_modifiers(void);
void luma_launch(char *line);
void luma_line(const char *);
void luma_poll(void);
long luma_output(unsigned long dest, unsigned long size);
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
