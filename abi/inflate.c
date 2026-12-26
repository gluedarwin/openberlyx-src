/* GCC's freestanding nonlocal jump needs no process C runtime. */
#include <setjmp.h>
#undef setjmp
#undef longjmp
#define setjmp(buf) __builtin_setjmp((void **)(buf))
#define longjmp(buf, val) __builtin_longjmp((void **)(buf), 1)
#include "vendor/sdk/puff.c"
