#ifndef OB_WEB
#define OB_WEB
#include "kernel/native.h"
extern char web_location[1025];
extern char web_status[192];
extern unsigned char web_body[8388609];
extern int web_size;
extern bool web_busy;
const char *dns_lookup(const char *host);
bool https_get(const char *url);
bool hardware_random(uint32_t *);
uint64_t rtc_seconds(void);
void web_init(void);
#endif
