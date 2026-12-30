#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
int strcmp(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return (int)(unsigned char)*a - (int)(unsigned char)*b; }
int memcmp(const void *a, const void *b, size_t n) {
    const unsigned char *pa = a, *pb = b;
    for (size_t i = 0; i < n; i++) if (pa[i] != pb[i]) return (int)pa[i] - (int)pb[i];
    return 0;
}
void *memcpy(void *d, const void *s, size_t n) {
    unsigned char *pd = d; const unsigned char *ps = s;
    for (size_t i = 0; i < n; i++) pd[i] = ps[i];
    return d;
}
void *memset(void *d, int c, size_t n) {
    unsigned char *pd = d;
    for (size_t i = 0; i < n; i++) pd[i] = (unsigned char)c;
    return d;
}
char *strchr(const char *s, int c) {
    char ch = (char)c;
    for (;; s++) { if (*s == ch) return (char *)s; if (!*s) return 0; }
}
char *strstr(const char *hay, const char *needle) {
    size_t n = strlen(needle);
    if (!n) return (char *)hay;
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < n && hay[i] == needle[i]) i++;
        if (i == n) return (char *)hay;
    }
    return 0;
}

static void put_ch(char *out, size_t cap, size_t *pos, char c) {
    if (*pos + 1 < cap) out[*pos] = c;
    (*pos)++;
}
static void put_s(char *out, size_t cap, size_t *pos, const char *s) {
    if (!s) s = "";
    while (*s) put_ch(out, cap, pos, *s++);
}
static void put_d(char *out, size_t cap, size_t *pos, int v) {
    char tmp[16];
    int n = 0;
    unsigned int u;
    if (v < 0) { put_ch(out, cap, pos, '-'); u = (unsigned int)(-(v + 1)) + 1u; }
    else u = (unsigned int)v;
    if (!u) { put_ch(out, cap, pos, '0'); return; }
    while (u > 0 && n < (int)sizeof(tmp)) { tmp[n++] = (char)('0' + (u % 10u)); u /= 10u; }
    while (n > 0) put_ch(out, cap, pos, tmp[--n]);
}
int snprintf(char *out, size_t cap, const char *fmt, ...) {
    size_t pos = 0;
    va_list ap;
    va_start(ap, fmt);
    while (*fmt) {
        if (*fmt != '%') { put_ch(out, cap, &pos, *fmt++); continue; }
        fmt++;
        if (*fmt == '%') { put_ch(out, cap, &pos, '%'); fmt++; }
        else if (*fmt == 's') { put_s(out, cap, &pos, va_arg(ap, const char *)); fmt++; }
        else if (*fmt == 'd') { put_d(out, cap, &pos, va_arg(ap, int)); fmt++; }
        else if (*fmt == '\0') break;
        else { put_ch(out, cap, &pos, '%'); put_ch(out, cap, &pos, *fmt++); }
    }
    va_end(ap);
    if (cap > 0) out[pos < cap ? pos : cap - 1] = '\0';
    return (int)pos;
}
char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++)) {} return r; }
