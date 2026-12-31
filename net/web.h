#ifndef OB_WEB
#define OB_WEB
#include "kernel/native.h"
extern char web_location[8193];
extern char web_status[192];
extern unsigned char web_body[8388609];
extern int64_t web_size, web_total;
extern bool web_busy;
const char *dns_lookup(const char *host);
bool web_start(const char *, bool, unsigned char *, int64_t, void (*)(bool));
void web_cancel(void);
void web_poll(void);
bool hardware_random(uint32_t *);
uint64_t rtc_seconds(void);
void web_init(void);
#endif
