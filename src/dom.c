/* Tree helpers, arena allocation, UTF-8. */
#include "wilbur.h"
#include <strings.h>

typedef struct Chunk { struct Chunk *next; size_t used, cap; } Chunk;

void *aalloc(Arena *a, size_t n) {
    n = (n + 15) & ~(size_t)15;
    if (!a->head || a->head->used + n > a->head->cap) {
        size_t cap = n > 65536 ? n : 65536;
        Chunk *c = calloc(1, sizeof *c + 16 + cap);
        if (!c) abort();
        c->cap = cap; c->next = a->head; a->head = c;
    }
    char *base = (char *)(((uintptr_t)(a->head + 1) + 15) & ~(uintptr_t)15);
    void *p = base + a->head->used;
    a->head->used += n;
    return p;
}
char *astrdup(Arena *a, const char *s, size_t n) {
    char *p = aalloc(a, n + 1);
    memcpy(p, s, n); p[n] = 0;
    return p;
}
void afree(Arena *a) {
    for (Chunk *c = a->head, *n; c; c = n) { n = c->next; free(c); }
    a->head = NULL;
}

static const struct { const char *name; int flags; } info[T_COUNT] = {
    [T_NONE] = {"", 0}, [T_TEXT] = {"#text", 0},
#define X(a,b,c) [T_##a] = {b, c},
    TAGS(X)
#undef X
};
const char *tag_name(int t) { return info[t].name; }
int tag_flags(int t) { return info[t].flags; }

int ieq(const char *a, const char *b) { return a && b && !strcasecmp(a, b); }

const char *attr(const Node *n, const char *name) {
    if (n) for (Attr *a = n->attrs; a; a = a->next) if (!strcmp(a->name, name)) return a->val;
    return NULL;
}
void set_attr(Doc *d, Node *n, const char *name, const char *val) {
    if (!n) return;
    Attr **p = &n->attrs;
    while (*p && strcmp((*p)->name, name)) p = &(*p)->next;
    if (!*p) { *p = aalloc(&d->a, sizeof **p); (*p)->name = astrdup(&d->a, name, strlen(name)); }
    (*p)->val = astrdup(&d->a, val, strlen(val));
}
int attr_int(const Node *n, const char *name, int def) {
    const char *v = attr(n, name);
    char *e;
    if (!v) return def;
    long x = strtol(v, &e, 10);
    if (e == v) return def;
    return x > 20000 ? 20000 : x < -20000 ? -20000 : (int)x;
}
Node *node_next(const Node *n, const Node *root) {
    if (n->first) return n->first;
    while (n && n != root) { if (n->next) return n->next; n = n->parent; }
    return NULL;
}
char *node_text(const Node *root) {
    size_t cap = 1;
    for (const Node *n = root; n; n = node_next(n, root)) if (n->tag == T_TEXT) cap += n->len;
    char *out = malloc(cap); size_t k = 0; int sp = 1;
    for (const Node *n = root; n; n = node_next(n, root)) if (n->tag == T_TEXT)
        for (int i = 0; i < n->len; i++) {
            char c = n->text[i];
            if (c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f') {
                if (!sp) out[k++] = ' ';
                sp = 1;
            } else { out[k++] = c; sp = 0; }
        }
    while (k && out[k-1] == ' ') k--;
    out[k] = 0;
    return out;
}

int u8_enc(uint32_t c, char *o) {
    if (c == 0 || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000)) c = 0xFFFD;
    if (c < 0x80) { o[0] = (char)c; return 1; }
    if (c < 0x800) { o[0] = (char)(0xC0|c>>6); o[1] = (char)(0x80|(c&63)); return 2; }
    if (c < 0x10000) { o[0] = (char)(0xE0|c>>12); o[1] = (char)(0x80|((c>>6)&63)); o[2] = (char)(0x80|(c&63)); return 3; }
    o[0] = (char)(0xF0|c>>18); o[1] = (char)(0x80|((c>>12)&63)); o[2] = (char)(0x80|((c>>6)&63)); o[3] = (char)(0x80|(c&63));
    return 4;
}
/* Decode one code point; returns 0xFFFFFFFF and advances one byte if malformed. */
uint32_t u8_dec(const char **ps, const char *e) {
    const unsigned char *s = (const unsigned char *)*ps;
    size_t left = (size_t)(e - *ps);
    uint32_t c = s[0]; int n;
    if (c < 0x80) { (*ps)++; return c; }
    if (c >= 0xC2 && c < 0xE0) { n = 1; c &= 31; }
    else if (c >= 0xE0 && c < 0xF0) { n = 2; c &= 15; }
    else if (c >= 0xF0 && c < 0xF5) { n = 3; c &= 7; }
    else { (*ps)++; return 0xFFFFFFFF; }
    if (left < (size_t)n + 1) { (*ps)++; return 0xFFFFFFFF; }
    for (int i = 1; i <= n; i++) {
        if ((s[i] & 0xC0) != 0x80) { (*ps)++; return 0xFFFFFFFF; }
        c = c << 6 | (s[i] & 63);
    }
    if ((n == 2 && (c < 0x800 || (c >= 0xD800 && c < 0xE000))) || (n == 3 && (c < 0x10000 || c > 0x10FFFF))) {
        (*ps)++; return 0xFFFFFFFF;
    }
    *ps += n + 1;
    return c;
}
