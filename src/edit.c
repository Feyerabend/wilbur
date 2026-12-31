/* A small text editor shared by form fields and the location bar. */
#include "wilbur.h"

static int prev(Edit *e, int i) { if (i > 0) i--; while (i > 0 && (e->b[i] & 0xC0) == 0x80) i--; return i; }
static int next(Edit *e, int i) { if (i < e->len) i++; while (i < e->len && (e->b[i] & 0xC0) == 0x80) i++; return i; }
static int bol(Edit *e, int i) { while (i > 0 && e->b[i-1] != '\n') i--; return i; }
static int eol(Edit *e, int i) { while (i < e->len && e->b[i] != '\n') i++; return i; }
static int chars(const char *s, int n) { int k = 0; for (int i = 0; i < n; i++) k += (s[i] & 0xC0) != 0x80; return k; }

void edit_set(Edit *e, const char *s, int n) {
    char *b = malloc((size_t)n + 1);
    memcpy(b, s, (size_t)n); b[n] = 0;
    free(e->b);
    e->b = b; e->len = n; e->cap = n + 1;
    e->caret = e->anchor = e->multi ? 0 : n;
    e->sx = e->sy = 0;
}
static void cut(Edit *e) {
    int a = e->caret < e->anchor ? e->caret : e->anchor, z = e->caret + e->anchor - a;
    memmove(e->b + a, e->b + z, (size_t)(e->len - z + 1));
    e->len -= z - a;
    e->caret = e->anchor = a;
}
void edit_insert(Edit *e, const char *s, int n) {
    cut(e);
    char *t = malloc((size_t)n + 1); int k = 0;
    for (int i = 0; i < n; i++) {
        if (s[i] == '\r') continue;
        if (s[i] == '\n' && !e->multi) break;             /* single-line: first line only */
        t[k++] = s[i];
    }
    if (e->max > 0) while (k > 0 && chars(e->b, e->len) + chars(t, k) > e->max) { k--; while (k > 0 && (t[k] & 0xC0) == 0x80) k--; }
    if (e->len + k + 1 > e->cap) { e->cap = (e->len + k + 1) * 2; e->b = realloc(e->b, (size_t)e->cap); }
    memmove(e->b + e->caret + k, e->b + e->caret, (size_t)(e->len - e->caret + 1));
    memcpy(e->b + e->caret, t, (size_t)k);
    e->len += k; e->caret += k; e->anchor = e->caret;
    free(t);
}
char *edit_selection(Edit *e) {
    int a = e->caret < e->anchor ? e->caret : e->anchor, z = e->caret + e->anchor - a;
    if (a == z) return NULL;
    char *s = malloc((size_t)(z - a) + 1);
    memcpy(s, e->b + a, (size_t)(z - a)); s[z - a] = 0;
    return s;
}
void edit_key(Edit *e, int key, int shift) {
    int c = e->caret, sel = e->caret != e->anchor;
    switch (key) {
    case K_LEFT:  c = sel && !shift ? (e->caret < e->anchor ? e->caret : e->anchor) : prev(e, c); break;
    case K_RIGHT: c = sel && !shift ? (e->caret > e->anchor ? e->caret : e->anchor) : next(e, c); break;
    case K_HOME:  c = bol(e, c); break;
    case K_END:   c = eol(e, c); break;
    case K_UP: case K_DOWN: {
        if (!e->multi) { c = key == K_UP ? 0 : e->len; break; }
        int b = bol(e, c), col = chars(e->b + b, c - b), l;
        if (key == K_UP) { if (!b) { c = 0; break; } l = bol(e, b - 1); }
        else { l = eol(e, c); if (l == e->len) { c = l; break; } l++; }
        for (c = l; col > 0 && c < e->len && e->b[c] != '\n'; col--) c = next(e, c);
        break; }
    case K_BACK: if (!sel) e->anchor = prev(e, c); cut(e); return;
    case K_DEL:  if (!sel) e->anchor = next(e, c); cut(e); return;
    case K_SELALL: e->anchor = 0; e->caret = e->len; return;
    default: return;
    }
    e->caret = c;
    if (!shift) e->anchor = c;
}
