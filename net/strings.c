#include <stdint.h>
#include <string.h>
int memcmp(const void *a, const void *b, size_t n) {
    const unsigned char *x = a, *y = b;
    for (size_t i = 0; i < n; i++)
        if (x[i] != y[i])
            return x[i] - y[i];
    return 0;
}
void *memmove(void *d, const void *s, size_t len) {
    if ((uintptr_t)d <= (uintptr_t)s)
        return memcpy(d, s, len);
    while (len) {
        len--;
        ((char *)d)[len] = ((const char *)s)[len];
    }
    return d;
}
int strncmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (!a[i] || a[i] != b[i])
            return (unsigned char)a[i] - (unsigned char)b[i];
    return 0;
}
char *strchr(const char *p, int c) {
    do {
        if (*p == (char)c)
            return (char *)p;
    } while (*p++);
    return NULL;
}
char *strstr(const char *p, const char *s) {
    if (!*s)
        return (char *)p;
    size_t n = strlen(s);
    for (; *p; p++)
        if (!strncmp(p, s, n))
            return (char *)p;
    return NULL;
}
void *memchr(const void *q, int c, size_t n) {
    const unsigned char *p = q;
    for (size_t i = 0; i < n; i++)
        if (p[i] == (unsigned char)c)
            return (void *)(p + i);
    return NULL;
}
