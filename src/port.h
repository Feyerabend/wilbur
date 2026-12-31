/* The small differences between macOS, Linux and Windows. Windows and drawing are in plat_*.c. */
#ifndef PORT_H
#define PORT_H
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* puts a file into the program, as name[] up to name_end[] */
#if defined __APPLE__
#define INCBIN(name, file) __asm__(".section __TEXT,__const\n .globl _" name ", _" name "_end\n_" name ": .incbin \"" file "\"\n_" name "_end: .byte 0\n .text\n")
#elif defined _WIN32
#define INCBIN(name, file) __asm__(".section .rdata,\"dr\"\n .globl " name ", " name "_end\n" name ": .incbin \"" file "\"\n" name "_end: .byte 0\n .text\n")
#else
#define INCBIN(name, file) __asm__(".section .rodata\n .globl " name ", " name "_end\n" name ": .incbin \"" file "\"\n" name "_end: .byte 0\n .text\n")
#endif

#ifndef _WIN32
#include <sys/stat.h>
#ifndef __APPLE__
#include <unistd.h>
#endif
static inline void port_start(int argc, char **argv) { (void)argc; (void)argv; }
static inline int make_dir(const char *p) { return mkdir(p, 0777); }
static inline uint32_t random_bits(void) {
#ifdef __APPLE__
    return arc4random();
#else
    uint32_t v;
    if (getentropy(&v, sizeof v)) v = (uint32_t)rand();
    return v;
#endif
}

#else
#include <direct.h>
#include <fcntl.h>
#include <io.h>
#include <strings.h>
int __cdecl rand_s(unsigned *);
static inline void port_start(int argc, char **argv) {      /* plain line ends, and / in paths */
    for (int k = 1; k <= 2; k++) { FILE *f = k == 1 ? stdout : stderr; if (_fileno(f) >= 0) _setmode(_fileno(f), _O_BINARY); }
    for (int i = 1; i < argc; i++) for (char *p = argv[i]; *p; p++) if (*p == '\\') *p = '/';
}
static inline int make_dir(const char *p) { return _mkdir(p); }
static inline uint32_t random_bits(void) { unsigned v = 0; rand_s(&v); return v; }
static inline char *port_strndup(const char *s, size_t n) {
    size_t k = strnlen(s, n); char *p = malloc(k + 1);
    if (p) { memcpy(p, s, k); p[k] = 0; }
    return p;
}
static inline char *port_strcasestr(const char *s, const char *t) {
    size_t n = strlen(t);
    for (; ; s++) { if (!strncasecmp(s, t, n)) return (char *)s; if (!*s) return NULL; }
}
static inline char *port_realpath(const char *p, char *out) {    /* only of what exists, and with / */
    char *r = _access(p, 0) ? NULL : _fullpath(out, p, 0);
    for (char *q = r; q && *q; q++) if (*q == '\\') *q = '/';
    return r;
}
/* Windows has no time before 1970 */
static inline int64_t port_timegm(const struct tm *t) {
    int64_t y = (int64_t)t->tm_year + 1900 + t->tm_mon / 12, m = t->tm_mon % 12;
    if (m < 0) { m += 12; y--; }
    m++; y -= m <= 2;                                       /* the year begins in March */
    int64_t era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5;
    int64_t days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy + t->tm_mday - 1 - 719468;
    return ((days * 24 + t->tm_hour) * 60 + t->tm_min) * 60 + t->tm_sec;
}
static inline struct tm *port_gmtime(const time_t *s, struct tm *t) {
    int64_t days = *s / 86400, sec = *s % 86400;
    if (sec < 0) { sec += 86400; days--; }
    int64_t z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    int64_t m = mp < 10 ? mp + 3 : mp - 9, y = yoe + era * 400 + (m <= 2);
    memset(t, 0, sizeof *t);
    t->tm_year = (int)(y - 1900); t->tm_mon = (int)(m - 1); t->tm_mday = (int)(doy - (153 * mp + 2) / 5 + 1);
    t->tm_hour = (int)(sec / 3600); t->tm_min = (int)(sec / 60 % 60); t->tm_sec = (int)(sec % 60);
    t->tm_wday = (int)(((days + 4) % 7 + 7) % 7);
    struct tm jan = {.tm_year = t->tm_year, .tm_mday = 1};
    t->tm_yday = (int)(days - port_timegm(&jan) / 86400);
    return t;
}
static inline int64_t port_zone(void) { long z = 0; _tzset(); _get_timezone(&z); return z; }
static inline struct tm *port_localtime(const time_t *s, struct tm *t) {
    if (*s >= 86400 && !_localtime64_s(t, s)) return t;
    time_t u = *s - port_zone();
    return port_gmtime(&u, t);
}
static inline time_t port_mktime(struct tm *t) {
    struct tm c = *t; time_t s = _mktime64(&c);
    return s != -1 ? s : port_timegm(t) + port_zone();
}
#define strndup port_strndup                         /* newer Windows libraries have some of these */
#define strcasestr port_strcasestr
#define realpath port_realpath
#define timegm port_timegm
#define mktime port_mktime
#define gmtime_r port_gmtime
#define localtime_r port_localtime
#endif

/* seconds east of Greenwich at a time */
static inline int64_t zone_at(time_t s) { struct tm m; return localtime_r(&s, &m) ? (int64_t)timegm(&m) - s : 0; }
#endif
