#ifndef OB_LWIP_CC
#define OB_LWIP_CC
#include <stdint.h>
#define LWIP_NO_CTYPE_H 1
typedef long ssize_t;
#define LWIP_TIMEVAL_PRIVATE 1
#define LWIP_PLATFORM_DIAG(x) ob_diag x
#define LWIP_PLATFORM_ASSERT(x) ob_assert(x)
void ob_diag(const char *s, ...);
void ob_assert(const char *s) __attribute__((noreturn));
uint32_t ob_rand(void);
#define LWIP_RAND() ob_rand()
#endif
