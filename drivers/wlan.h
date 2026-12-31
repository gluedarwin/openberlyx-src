#ifndef OB_WLAN_H
#define OB_WLAN_H
#include <stdbool.h>
#include <stdint.h>
bool wlan_present(void);
bool wlan_up(void);
const char *wlan_status(void);
int wlan_count(void);
const char *wlan_name(int);
int wlan_signal(int);
int wlan_security(int);
void wlan_scan(void);
void wlan_join(int, const char *);
void wlan_leave(void);
void wlan_poll(void);
bool wlan_rx(const uint8_t *, int);
#endif
