/* The external loader exposes only mini_api_get, so keep these routines local. */
#include <stddef.h>
void *memset(void *dst, int value, size_t count)
{
    unsigned char *p = dst;
    while (count--) *p++ = (unsigned char)value;
    return dst;
}
int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return (unsigned char)*a - (unsigned char)*b;
}
void *memcpy(void *dst, const void *src, size_t count)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    while (count--) *d++ = *s++;
    return dst;
}
