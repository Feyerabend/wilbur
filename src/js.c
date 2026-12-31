/* JavaScript as it was in 1996: the language of Netscape 2, and from Netscape 3 the
 * Array object, image swapping and a few methods.  No literals for arrays or objects,
 * no regular expressions, no switch, no exceptions: those came in 1997 and later.
 *
 * A tree-walking interpreter.  Values live in a garbage-collected heap that is swept
 * only between scripts, when the globals, the timers and the page are all there is to
 * keep.  Every run has limits on steps, depth and memory.  The host_ functions at the
 * bottom of wilbur.h are all a script can reach: no files, no network of its own.
 */
#include "wilbur.h"
#include <ctype.h>
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <strings.h>
#include <sys/time.h>
#include <time.h>

#define MAX_STEPS 20000000
#define MAX_DEPTH 1500
#define MAX_MEM   (96u << 20)
#define MAX_ARGS  64

enum { V_UNDEF, V_NULL, V_BOOL, V_NUM, V_STR, V_OBJ };
enum { G_STR, G_OBJ, G_SCOPE };
typedef struct Hdr { struct Hdr *next; uint8_t kind, mark, pin; } Hdr;
typedef struct Str { Hdr h; uint8_t own; int len, nch; uint32_t hash; char *p; struct Str *l, *r; } Str;
typedef struct Obj Obj;
typedef struct Val { int t; union { double n; Str *s; Obj *o; }; } Val;
typedef struct Prop { Str *k; Val v; int hide; } Prop;
typedef struct Scope { Hdr h; Obj *o; struct Scope *up; int with; } Scope;
typedef struct Ast Ast;
typedef Val (*Native)(Js *, Val self, Val *a, int n);
enum { O_PLAIN, O_FUNC, O_ARRAY, O_DATE, O_STRING, O_NUMBER, O_BOOL,
       H_WINDOW, H_DOC, H_LOC, H_HIST, H_NAV, H_FORM, H_ELEM, H_OPTION, H_IMAGE, H_LINK };
struct Obj {
    Hdr h; int cls; Obj *proto;
    Prop *pr; int np, cp, *ix, nix;
    Val *a; int na, ca;              /* arrays: length and stored part */
    Val prim;                        /* the value inside Date, String, Number, Boolean */
    Native nat; Ast *fn; Scope *sc; const char *name;
    Node *node;
};
typedef struct Timer { int id; double due; Val code; struct Timer *next; } Timer;
typedef struct Code { char *src; int len, handler; Ast *ast; struct Code *next; } Code;

struct Js {
    Doc *doc; Hdr *all; size_t mem, ast_mem;
    Obj *win, *document, *loc, *hist, *nav;
    Obj *p_obj, *p_func, *p_arr, *p_str, *p_num, *p_bool, *p_date;
    Arena ast; Code *code[256];
    jmp_buf jb; int live, dead, isnew; long steps; int depth, line;
    Val ret; char err[300];
    Timer *timers; int timer_id;
    char *out; size_t nout, cout; int writing;   /* document.write */
    int loading;
    char *name; char *defstatus;
};

static const Val UNDEF = {V_UNDEF, {0}}, NUL = {V_NULL, {0}};
static Val num(double n) { Val v; v.t = V_NUM; v.n = n; return v; }
static Val boolean(int b) { Val v; v.t = V_BOOL; v.n = b != 0; return v; }
static Val vobj(Obj *o) { Val v; v.t = V_OBJ; v.o = o; return v; }
static Val vstr(Str *s) { Val v; v.t = V_STR; v.s = s; return v; }

_Noreturn static void oops(Js *J, const char *fmt, ...) {
    va_list ap; char m[220];
    va_start(ap, fmt); vsnprintf(m, sizeof m, fmt, ap); va_end(ap);
    snprintf(J->err, sizeof J->err, "JavaScript error, line %d: %s", J->line, m);
    longjmp(J->jb, 1);
}
static void step(Js *J) {
    if (--J->steps < 0) { J->dead = 1; oops(J, "the script ran too long and was stopped"); }
}
static void grow(Js *J, size_t n) {
    J->mem += n;
    if (J->mem + J->ast_mem > MAX_MEM) { J->mem -= n; oops(J, "the script used too much memory"); }
}

/* ---------- heap ---------- */
static void *gc_new(Js *J, int kind, size_t n) {
    grow(J, n);
    Hdr *h = calloc(1, n);
    if (!h) abort();
    h->kind = (uint8_t)kind; h->next = J->all; J->all = h;
    return h;
}
static Str *str_new(Js *J, const char *s, size_t n) {
    if (n > MAX_MEM / 2) oops(J, "the text is too long");
    Str *t = gc_new(J, G_STR, sizeof *t + n + 1);
    t->p = (char *)(t + 1); t->len = (int)n; t->nch = -1;
    if (s) memcpy(t->p, s, n);
    return t;
}
static Str *S(Js *J, const char *s) { return str_new(J, s, strlen(s)); }
/* Long sums stay unjoined until someone reads them, so building a page piece by piece is cheap. */
static char *flat(Js *J, Str *s) {
    if (s->p) return s->p;
    grow(J, (size_t)s->len + 1);
    char *b = malloc((size_t)s->len + 1); int k = s->len;
    if (!b) abort();
    b[k] = 0;
    for (Str *t = s; ; t = t->l) {
        if (t->p) { memcpy(b, t->p, (size_t)t->len); break; }
        k -= t->r->len; memcpy(b + k, t->r->p, (size_t)t->r->len);
    }
    s->p = b; s->own = 1; s->l = s->r = NULL;
    return b;
}
static Str *cat(Js *J, Str *a, Str *b) {
    if (!a->len) return b;
    if (!b->len) return a;
    size_t n = (size_t)a->len + (size_t)b->len;
    if (n > MAX_MEM / 2) oops(J, "the text is too long");
    flat(J, b);
    if (n < 200) { Str *t = str_new(J, NULL, n); memcpy(t->p, flat(J, a), (size_t)a->len); memcpy(t->p + a->len, b->p, (size_t)b->len); return t; }
    Str *t = gc_new(J, G_STR, sizeof *t);
    t->len = (int)n; t->nch = -1; t->l = a; t->r = b;
    return t;
}
static int nchars(Js *J, Str *s) {
    if (s->nch < 0) { char *p = flat(J, s); int k = 0; for (int i = 0; i < s->len; i++) k += (p[i] & 0xC0) != 0x80; s->nch = k; }
    return s->nch;
}
static int byte_at(Js *J, Str *s, int ch) {      /* where character ch starts */
    if (nchars(J, s) == s->len) return ch;
    int i = 0;
    for (; i < s->len; i++) if ((s->p[i] & 0xC0) != 0x80 && ch-- == 0) break;
    return i;
}
static uint32_t hash_of(Js *J, Str *s) {
    if (!s->hash) { uint32_t h = 2166136261u; char *p = flat(J, s); for (int i = 0; i < s->len; i++) h = (h ^ (unsigned char)p[i]) * 16777619u; s->hash = h ? h : 1; }
    return s->hash;
}
static int str_eq(Js *J, Str *a, Str *b) {
    return a == b || (a->len == b->len && hash_of(J, a) == hash_of(J, b) && !memcmp(a->p, b->p, (size_t)a->len));
}
static Obj *obj_new(Js *J, int cls, Obj *proto) {
    Obj *o = gc_new(J, G_OBJ, sizeof *o);
    o->cls = cls; o->proto = proto;
    return o;
}
static Scope *scope_new(Js *J, Obj *o, Scope *up, int with) {
    Scope *s = gc_new(J, G_SCOPE, sizeof *s);
    s->o = o; s->up = up; s->with = with;
    return s;
}

/* mark and sweep, with a stack of its own */
typedef struct { Hdr **v; size_t n, cap; } Marks;
static void mark(Marks *m, void *p) {
    Hdr *h = p;
    if (!h || h->mark) return;
    h->mark = 1;
    if (h->kind == G_STR && !((Str *)h)->l) return;
    if (m->n == m->cap) { m->cap = m->cap ? m->cap * 2 : 256; m->v = realloc(m->v, m->cap * sizeof *m->v); }
    m->v[m->n++] = h;
}
static void markv(Marks *m, Val v) { if (v.t == V_STR) mark(m, v.s); else if (v.t == V_OBJ) mark(m, v.o); }
static void gc_free(Js *J, Hdr *h) {
    size_t n = sizeof(Scope);
    if (h->kind == G_STR) { Str *s = (Str *)h; n = sizeof *s; if (s->own) { n += (size_t)s->len + 1; free(s->p); } else if (s->p) n += (size_t)s->len + 1; }
    else if (h->kind == G_OBJ) {
        Obj *o = (Obj *)h;
        n = sizeof *o + (size_t)o->cp * sizeof(Prop) + (size_t)o->ca * sizeof(Val) + (size_t)o->nix * sizeof(int);
        free(o->pr); free(o->a); free(o->ix);
    }
    J->mem -= n < J->mem ? n : J->mem;
    free(h);
}
static void collect(Js *J) {
    Marks m = {0};
    Obj *roots[] = {J->win, J->document, J->loc, J->hist, J->nav, J->p_obj, J->p_func, J->p_arr, J->p_str, J->p_num, J->p_bool, J->p_date};
    for (size_t i = 0; i < sizeof roots / sizeof *roots; i++) mark(&m, roots[i]);
    for (Timer *t = J->timers; t; t = t->next) markv(&m, t->code);
    for (Hdr *h = J->all; h; h = h->next) if (h->pin) mark(&m, h);
    while (m.n) {
        Hdr *h = m.v[--m.n];
        if (h->kind == G_STR) { mark(&m, ((Str *)h)->l); mark(&m, ((Str *)h)->r); }
        else if (h->kind == G_SCOPE) { mark(&m, ((Scope *)h)->o); mark(&m, ((Scope *)h)->up); }
        else {
            Obj *o = (Obj *)h;
            mark(&m, o->proto); mark(&m, o->sc); markv(&m, o->prim);
            for (int i = 0; i < o->np; i++) { mark(&m, o->pr[i].k); markv(&m, o->pr[i].v); }
            for (int i = 0; i < o->ca; i++) markv(&m, o->a[i]);
        }
    }
    free(m.v);
    for (Hdr **p = &J->all; *p; ) {
        Hdr *h = *p;
        if (h->mark) { h->mark = 0; p = &h->next; } else { *p = h->next; gc_free(J, h); }
    }
}

/* ---------- properties ---------- */
static void reindex(Js *J, Obj *o, int cap) {
    if (cap != o->nix) { grow(J, (size_t)cap * sizeof(int)); J->mem -= (size_t)o->nix * sizeof(int); free(o->ix); o->ix = malloc((size_t)cap * sizeof(int)); o->nix = cap; }
    for (int i = 0; i < cap; i++) o->ix[i] = -1;
    for (int i = 0; i < o->np; i++) {
        uint32_t h = hash_of(J, o->pr[i].k) & (uint32_t)(cap - 1);
        while (o->ix[h] >= 0) h = (h + 1) & (uint32_t)(cap - 1);
        o->ix[h] = i;
    }
}
static Prop *find(Js *J, Obj *o, Str *k) {
    if (o->ix) {
        uint32_t h = hash_of(J, k) & (uint32_t)(o->nix - 1);
        for (; o->ix[h] >= 0; h = (h + 1) & (uint32_t)(o->nix - 1)) if (str_eq(J, o->pr[o->ix[h]].k, k)) return &o->pr[o->ix[h]];
        return NULL;
    }
    for (int i = 0; i < o->np; i++) if (str_eq(J, o->pr[i].k, k)) return &o->pr[i];
    return NULL;
}
static void own_put(Js *J, Obj *o, Str *k, Val v, int hide) {
    Prop *p = find(J, o, k);
    if (p) { p->v = v; return; }
    if (o->np == o->cp) {
        int c = o->cp ? o->cp * 2 : 4;
        grow(J, (size_t)(c - o->cp) * sizeof(Prop));
        o->pr = realloc(o->pr, (size_t)c * sizeof(Prop)); o->cp = c;
        if (!o->pr) abort();
    }
    flat(J, k);
    o->pr[o->np++] = (Prop){k, v, hide};
    if (o->np > 8 && o->np * 2 > o->nix) reindex(J, o, o->nix ? o->nix * 2 : 32);
    else if (o->ix) { uint32_t h = hash_of(J, k) & (uint32_t)(o->nix - 1); while (o->ix[h] >= 0) h = (h + 1) & (uint32_t)(o->nix - 1); o->ix[h] = o->np - 1; }
}
static int index_of(const char *s, int len) {      /* "12" -> 12, anything else -1 */
    if (!len || len > 9 || (*s == '0' && len > 1)) return -1;
    int v = 0;
    for (int i = 0; i < len; i++) { if (!isdigit((unsigned char)s[i])) return -1; v = v * 10 + s[i] - '0'; }
    return v;
}
static void arr_put(Js *J, Obj *o, int i, Val v) {
    if (i >= o->ca) {
        if (i > o->ca * 2 + 100000) oops(J, "the array has too large gaps");
        int c = o->ca ? o->ca * 2 : 8;
        if (c <= i) c = i + 1;
        grow(J, (size_t)(c - o->ca) * sizeof(Val));
        o->a = realloc(o->a, (size_t)c * sizeof(Val));
        if (!o->a) abort();
        for (int k = o->ca; k < c; k++) o->a[k] = UNDEF;
        o->ca = c;
    }
    o->a[i] = v;
    if (i >= o->na) o->na = i + 1;
}
static Obj *array(Js *J) { return obj_new(J, O_ARRAY, J->p_arr); }
static Obj *func(Js *J, const char *name, Native f) { Obj *o = obj_new(J, O_FUNC, J->p_func); o->nat = f; o->name = name; return o; }
static void def(Js *J, Obj *o, const char *name, Native f) { own_put(J, o, S(J, name), vobj(func(J, name, f)), 1); }

static int host_get(Js *J, Obj *o, const char *k, int klen, Val *out);
static int host_put(Js *J, Obj *o, const char *k, Val v);
static int isarr(Val v) { return v.t == V_OBJ && v.o->cls == O_ARRAY; }

static int lookup(Js *J, Obj *o, Str *k, Val *out) {
    char *s = flat(J, k);
    if (o->cls == O_ARRAY) {
        int i = index_of(s, k->len);
        if (i >= 0 && i < o->na) { *out = i < o->ca ? o->a[i] : UNDEF; return 1; }
        if (!strcmp(s, "length")) { *out = num(o->na); return 1; }
    } else if (o->cls == O_STRING && !strcmp(s, "length")) { *out = num(nchars(J, o->prim.s)); return 1; }
    else if (o->cls == O_FUNC && !strcmp(s, "prototype") && !find(J, o, k)) own_put(J, o, k, vobj(obj_new(J, O_PLAIN, J->p_obj)), 1);
    Prop *p = find(J, o, k);
    if (p) { *out = p->v; return 1; }
    if (o->cls >= H_WINDOW && host_get(J, o, s, k->len, out)) return 1;
    for (o = o->proto; o; o = o->proto) if ((p = find(J, o, k))) { *out = p->v; return 1; }
    return 0;
}
static void put(Js *J, Obj *o, Str *k, Val v);

/* ---------- conversions ---------- */
static Val call(Js *J, Obj *f, Val self, Val *a, int n, int isnew);
static Str *tostr(Js *J, Val v);

static Str *numstr(Js *J, double n) {
    char b[40], d[40]; int e, k;
    if (isnan(n)) return S(J, "NaN");
    if (isinf(n)) return S(J, n < 0 ? "-Infinity" : "Infinity");
    if (n == 0) return S(J, "0");
    if (fabs(n) < 1e15 && n == trunc(n)) { snprintf(b, sizeof b, "%.0f", n); return S(J, b); }
    for (int p = 14; p < 17; p++) { snprintf(b, sizeof b, "%.*e", p, n); if (strtod(b, NULL) == n) break; }
    char out[80], *o = out, *q = b;
    if (*q == '-') *o++ = *q++;
    for (k = 0; *q && *q != 'e'; q++) if (*q != '.') d[k++] = *q;
    e = atoi(q + 1);
    while (k > 1 && d[k-1] == '0') k--;
    d[k] = 0;
    if (e >= 21 || e < -6) { *o++ = d[0]; if (k > 1) { *o++ = '.'; strcpy(o, d + 1); o += k - 1; } snprintf(o, 8, "e%+d", e); }
    else if (e < 0) { strcpy(o, "0."); o += 2; for (int i = -1; i > e; i--) *o++ = '0'; strcpy(o, d); }
    else {
        for (int i = 0; i <= e || i < k; i++) { if (i == e + 1) *o++ = '.'; *o++ = i < k ? d[i] : '0'; }
        *o = 0;
    }
    return S(J, out);
}
static double str2num(const char *s) {
    while (isspace((unsigned char)*s)) s++;
    if (!*s) return 0;
    const char *p = s; char *e; double v;
    if (*p == '+' || *p == '-') p++;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) { if (p != s || !isxdigit((unsigned char)p[2])) return NAN; v = (double)strtoull(p + 2, &e, 16); }
    else if (isdigit((unsigned char)*p) || (*p == '.' && isdigit((unsigned char)p[1]))) v = strtod(s, &e);
    else return NAN;
    while (isspace((unsigned char)*e)) e++;
    return *e ? NAN : v;
}
static Val method(Js *J, Obj *o, const char *name) { Val v; return lookup(J, o, S(J, name), &v) ? v : UNDEF; }
static int isfunc(Val v) { return v.t == V_OBJ && v.o->cls == O_FUNC; }
static Val toprim(Js *J, Val v, int want_num) {
    if (v.t != V_OBJ) return v;
    for (int i = 0; i < 2; i++) {
        Val f = method(J, v.o, (i == 0) == (want_num != 0) ? "valueOf" : "toString");
        if (isfunc(f)) { Val r = call(J, f.o, v, NULL, 0, 0); if (r.t != V_OBJ) return r; }
    }
    return vstr(S(J, "[object]"));
}
static double tonum(Js *J, Val v) {
    if (v.t == V_OBJ) v = toprim(J, v, 1);
    switch (v.t) { case V_NUM: case V_BOOL: return v.n; case V_NULL: return 0; case V_STR: return str2num(flat(J, v.s)); }
    return NAN;
}
static int32_t toint(Js *J, Val v) {
    double d = tonum(J, v);
    if (isnan(d) || isinf(d)) return 0;
    d = fmod(trunc(d), 4294967296.0);
    return (int32_t)(uint32_t)(int64_t)d;
}
static int clampi(Js *J, Val v, int lo, int hi) { double d = tonum(J, v); return isnan(d) ? (lo > 0 ? lo : 0) : d < lo ? lo : d > hi ? hi : (int)d; }
static int truth(Js *J, Val v) {
    switch (v.t) { case V_BOOL: return v.n != 0; case V_NUM: return v.n != 0 && !isnan(v.n); case V_STR: return v.s->len > 0; case V_OBJ: return 1; }
    (void)J; return 0;
}
static Str *tostr(Js *J, Val v) {
    if (v.t == V_OBJ) v = toprim(J, v, 0);
    switch (v.t) {
    case V_STR: return v.s;
    case V_NUM: return numstr(J, v.n);
    case V_BOOL: return S(J, v.n != 0 ? "true" : "false");
    case V_NULL: return S(J, "null");
    }
    return S(J, "undefined");
}
static char *cs(Js *J, Val v) { return flat(J, tostr(J, v)); }
static Val arg(Val *a, int n, int i) { return i < n ? a[i] : UNDEF; }

static void put(Js *J, Obj *o, Str *k, Val v) {
    char *s = flat(J, k);
    if (o->cls == O_ARRAY) {
        int i = index_of(s, k->len);
        if (i >= 0) { arr_put(J, o, i, v); return; }
        if (!strcmp(s, "length")) { int n = clampi(J, v, 0, 0x7ffffff); for (int x = n; x < o->ca; x++) o->a[x] = UNDEF; o->na = n; return; }
    }
    if (o->cls >= H_WINDOW && host_put(J, o, s, v)) return;
    own_put(J, o, k, v, 0);
}
static Val getv(Js *J, Val b, Str *k) {
    Val v = UNDEF;
    if (b.t == V_OBJ) { lookup(J, b.o, k, &v); return v; }
    if (b.t == V_STR) { if (!strcmp(flat(J, k), "length")) return num(nchars(J, b.s)); lookup(J, J->p_str, k, &v); return v; }
    if (b.t == V_NUM) { lookup(J, J->p_num, k, &v); return v; }
    if (b.t == V_BOOL) { lookup(J, J->p_bool, k, &v); return v; }
    oops(J, "%s has no property \"%.60s\"", b.t == V_NULL ? "null" : "an undefined value", flat(J, k));
}

/* ---------- lexer ---------- */
enum { E_EOF = 0, E_NUM = 1 << 24, E_STR, E_ID,
       KW_BREAK, KW_CONTINUE, KW_DELETE, KW_ELSE, KW_FALSE, KW_FOR, KW_FUNCTION, KW_IF, KW_IN, KW_NEW, KW_NULL, KW_RETURN,
       KW_THIS, KW_TRUE, KW_TYPEOF, KW_VAR, KW_VOID, KW_WHILE, KW_WITH };
static const char *const words[] = {"break","continue","delete","else","false","for","function","if","in","new","null","return",
       "this","true","typeof","var","void","while","with"};
enum { A_NUM, A_STR, A_NAME, A_THIS, A_CONST, A_MEMBER, A_CALL, A_NEW, A_UN, A_BIN, A_AND, A_OR, A_COND, A_ASSIGN, A_PRE, A_POST, A_COMMA,
       A_FUNC, A_VAR, A_IF, A_FOR, A_FORIN, A_WHILE, A_BREAK, A_CONTINUE, A_RETURN, A_WITH, A_EXPR, A_BLOCK, A_PROG };
struct Ast {
    int k, op, line, n;              /* n: number of arguments; for functions: 1 if "arguments" is used */
    Ast *a, *b, *c, *d, *next;
    Ast *vars, *funcs;               /* functions and programs: declared names */
    double num; Str *s; const char *src; int srclen;
};
typedef struct {
    Js *J; const char *s, *e; int line;
    int tok, nl; double num; Str *str; const char *at, *prev_end;
    int depth, loops; Ast *fn;
} Lex;

_Noreturn static void bad(Lex *L, const char *m) { L->J->line = L->line; oops(L->J, "%s", m); }
static Str *pinned(Js *J, const char *s, size_t n) { Str *t = str_new(J, s, n); t->h.pin = 1; return t; }
static int idch(int c) { return isalnum(c) || c == '_' || c == '$'; }
static void next(Lex *L) {
    const char *s = L->s, *e = L->e;
    L->prev_end = s; L->nl = 0;
    for (;;) {
        while (s < e && (isspace((unsigned char)*s) || (s + 1 < e && s[0] == '\xC2' && s[1] == '\xA0'))) { if (*s == '\n') { L->line++; L->nl = 1; } if (*s == '\xC2') s++; s++; }
        if (e - s >= 2 && s[0] == '/' && s[1] == '/') { while (s < e && *s != '\n') s++; continue; }
        if ((e - s >= 4 && !memcmp(s, "<!--", 4)) || (e - s >= 3 && !memcmp(s, "-->", 3) && (L->nl || L->tok == -1))) { while (s < e && *s != '\n') s++; continue; }
        if (e - s >= 2 && s[0] == '/' && s[1] == '*') {
            for (s += 2; ; s++) { if (e - s < 2) bad(L, "a comment does not end"); if (*s == '\n') { L->line++; L->nl = 1; } if (s[0] == '*' && s[1] == '/') break; }
            s += 2; continue;
        }
        break;
    }
    L->at = s;
    if (s >= e) { L->tok = E_EOF; L->s = s; return; }
    unsigned char c = (unsigned char)*s;
    if (isdigit(c) || (c == '.' && s + 1 < e && isdigit((unsigned char)s[1]))) {
        char *z;
        if (c == '0' && s + 1 < e && (s[1] == 'x' || s[1] == 'X')) L->num = (double)strtoull(s + 2, &z, 16);
        else if (c == '0' && s + 1 < e && s[1] >= '0' && s[1] <= '7') L->num = (double)strtoull(s, &z, 8);
        else L->num = strtod(s, &z);
        if (z > e) z = (char *)e;
        if (z < e && idch((unsigned char)*z)) bad(L, "a number is followed by a letter");
        L->tok = E_NUM; L->s = z; return;
    }
    if (idch(c)) {
        const char *b = s;
        while (s < e && idch((unsigned char)*s)) s++;
        L->s = s; L->tok = E_ID;
        for (int i = 0; i < (int)(sizeof words / sizeof *words); i++) if (strlen(words[i]) == (size_t)(s - b) && !memcmp(words[i], b, (size_t)(s - b))) L->tok = KW_BREAK + i;
        L->str = pinned(L->J, b, (size_t)(s - b));       /* keywords too: they may follow a dot */
        return;
    }
    if (c == '"' || c == '\'') {
        const char *q = ++s;
        while (q < e && *q != (char)c && *q != '\n') q += *q == '\\' && q + 1 < e ? 2 : 1;
        if (q >= e || *q != (char)c) bad(L, "a string does not end");
        Str *t = str_new(L->J, NULL, (size_t)(q - s) * 2 + 1); t->h.pin = 1;
        char *o = t->p;
        while (s < q) {
            if (*s != '\\') { *o++ = *s++; continue; }
            s++;
            char x = *s++; uint32_t v = 0; int k = 0;
            switch (x) {
            case 'n': *o++ = '\n'; break; case 't': *o++ = '\t'; break; case 'r': *o++ = '\r'; break;
            case 'b': *o++ = '\b'; break; case 'f': *o++ = '\f'; break;
            case '\n': L->line++; break;
            case 'x': case 'u':
                while (k < (x == 'x' ? 2 : 4) && s < q && isxdigit((unsigned char)*s)) { v = v * 16 + (uint32_t)(isdigit((unsigned char)*s) ? *s - '0' : tolower((unsigned char)*s) - 'a' + 10); s++; k++; }
                o += u8_enc(v, o); break;
            case '0': case '1': case '2': case '3': case '4': case '5': case '6': case '7':
                v = (uint32_t)(x - '0');
                while (k++ < 2 && s < q && *s >= '0' && *s <= '7') v = v * 8 + (uint32_t)(*s++ - '0');
                o += u8_enc(v, o); break;
            default: *o++ = x;
            }
        }
        L->J->mem -= 0; t->len = (int)(o - t->p); *o = 0;
        L->str = t; L->tok = E_STR; L->s = q + 1; return;
    }
    static const char *const ops[] = {">>>=","<<=",">>=",">>>","==","!=","<=",">=","&&","||","++","--","+=","-=","*=","/=","%=","&=","|=","^=","<<",">>"};
    for (size_t i = 0; i < sizeof ops / sizeof *ops; i++) {
        size_t n = strlen(ops[i]);
        if ((size_t)(e - s) >= n && !memcmp(s, ops[i], n)) { L->tok = 256 + (int)i; L->s = s + n; return; }
    }
    if (!strchr("+-*/%&|^~!<>=?:;,.(){}[]", c) || c == 0) bad(L, c == 0 ? "syntax error" : c < 128 ? "a character that does not belong in JavaScript" : "syntax error");
    L->tok = c; L->s = s + 1;
}
enum { OP_SHRA3 = 256, OP_SHLA, OP_SHRA, OP_SHR3, OP_EQ, OP_NE, OP_LE, OP_GE, OP_AND, OP_OR, OP_INC, OP_DEC,
       OP_ADDA, OP_SUBA, OP_MULA, OP_DIVA, OP_MODA, OP_ANDA, OP_ORA, OP_XORA, OP_SHL, OP_SHR };

/* ---------- parser ---------- */
static Ast *mk(Lex *L, int k, Ast *a, Ast *b) {
    Js *J = L->J;
    J->ast_mem += sizeof(Ast);
    if (J->ast_mem > MAX_MEM / 2) oops(J, "the script is too large");
    Ast *n = aalloc(&J->ast, sizeof *n);
    n->k = k; n->a = a; n->b = b; n->line = L->line;
    return n;
}
static void want(Lex *L, int t, const char *m) { if (L->tok != t) bad(L, m); next(L); }
static void down(Lex *L) { if (++L->depth > 250) bad(L, "the script is nested too deeply"); }
static Ast *expr(Lex *L);
static Ast *assign(Lex *L);
static Ast *stmt(Lex *L);
static Ast *function(Lex *L);

static Ast *args(Lex *L, int *n) {
    Ast *first = NULL, **t = &first; *n = 0;
    next(L);
    while (L->tok != ')') {
        *t = mk(L, A_EXPR, assign(L), NULL); t = &(*t)->next;
        if (++*n > MAX_ARGS) bad(L, "too many arguments");
        if (L->tok == ',') { next(L); if (L->tok == ')') bad(L, "an argument is missing"); }
        else if (L->tok != ')') bad(L, "missing ) after the arguments");
    }
    next(L);
    return first;
}
static Ast *primary(Lex *L) {
    Ast *n;
    switch (L->tok) {
    case E_NUM: n = mk(L, A_NUM, NULL, NULL); n->num = L->num; next(L); return n;
    case E_STR: n = mk(L, A_STR, NULL, NULL); n->s = L->str; next(L); return n;
    case E_ID: n = mk(L, A_NAME, NULL, NULL); n->s = L->str; if (!strcmp(L->str->p, "arguments")) L->fn->n = 1; next(L); return n;
    case KW_THIS: next(L); return mk(L, A_THIS, NULL, NULL);
    case KW_TRUE: case KW_FALSE: case KW_NULL: n = mk(L, A_CONST, NULL, NULL); n->op = L->tok; next(L); return n;
    case KW_FUNCTION: return function(L);
    case '(': next(L); n = expr(L); want(L, ')', "missing )"); return n;
    case E_EOF: bad(L, "the script ends too early");
    }
    bad(L, "syntax error");
}
static Ast *postfix(Lex *L, int calls) {
    Ast *n;
    down(L);
    if (L->tok == KW_NEW) {
        next(L);
        n = mk(L, A_NEW, postfix(L, 0), NULL);
        if (L->tok == '(') n->b = args(L, &n->n);
    } else n = primary(L);
    for (;;) {
        if (L->tok == '.') {
            next(L);
            if (L->tok < E_ID) bad(L, "a name is missing after the dot");
            Ast *s = mk(L, A_STR, NULL, NULL); s->s = L->str;
            if (!strcmp(L->str->p, "arguments")) L->fn->n = 1;
            next(L); n = mk(L, A_MEMBER, n, s);
        } else if (L->tok == '[') { next(L); Ast *i = expr(L); want(L, ']', "missing ]"); n = mk(L, A_MEMBER, n, i); }
        else if (L->tok == '(' && calls) { Ast *c = mk(L, A_CALL, n, NULL); c->b = args(L, &c->n); n = c; }
        else break;
    }
    L->depth--;
    return n;
}
static int islval(Ast *n) { return n->k == A_NAME || n->k == A_MEMBER; }
static Ast *unary(Lex *L) {
    int t = L->tok; Ast *n;
    if (t == '-' || t == '+' || t == '!' || t == '~' || t == KW_TYPEOF || t == KW_VOID || t == KW_DELETE) {
        down(L); next(L); n = mk(L, A_UN, unary(L), NULL); n->op = t; L->depth--;
        return n;
    }
    if (t == OP_INC || t == OP_DEC) {
        down(L); next(L); n = mk(L, A_PRE, unary(L), NULL); n->op = t; L->depth--;
        if (!islval(n->a)) bad(L, "++ and -- need a variable");
        return n;
    }
    n = postfix(L, 1);
    if ((L->tok == OP_INC || L->tok == OP_DEC) && !L->nl) {
        if (!islval(n)) bad(L, "++ and -- need a variable");
        n = mk(L, A_POST, n, NULL); n->op = L->tok; next(L);
    }
    return n;
}
static int prec(int t) {
    switch (t) {
    case OP_OR: return 1; case OP_AND: return 2; case '|': return 3; case '^': return 4; case '&': return 5;
    case OP_EQ: case OP_NE: return 6; case '<': case '>': case OP_LE: case OP_GE: return 7;
    case OP_SHL: case OP_SHR: case OP_SHR3: return 8; case '+': case '-': return 9; case '*': case '/': case '%': return 10;
    }
    return 0;
}
static Ast *binary(Lex *L, int min) {
    Ast *l = unary(L); int p;
    while ((p = prec(L->tok)) >= min && p) {
        int t = L->tok; next(L);
        down(L); Ast *r = binary(L, p + 1); L->depth--;
        l = mk(L, t == OP_OR ? A_OR : t == OP_AND ? A_AND : A_BIN, l, r); l->op = t;
    }
    return l;
}
static Ast *assign(Lex *L) {
    down(L);
    Ast *l = binary(L, 1); int t = L->tok, op = -1;
    if (t == '?') {
        next(L); Ast *n = mk(L, A_COND, l, assign(L)); want(L, ':', "missing : in a conditional expression"); n->c = assign(L);
        L->depth--; return n;
    }
    switch (t) {
    case '=': op = 0; break;
    case OP_ADDA: op = '+'; break; case OP_SUBA: op = '-'; break; case OP_MULA: op = '*'; break; case OP_DIVA: op = '/'; break;
    case OP_MODA: op = '%'; break; case OP_ANDA: op = '&'; break; case OP_ORA: op = '|'; break; case OP_XORA: op = '^'; break;
    case OP_SHLA: op = OP_SHL; break; case OP_SHRA: op = OP_SHR; break; case OP_SHRA3: op = OP_SHR3; break;
    }
    if (op >= 0) {
        if (!islval(l)) bad(L, "the left side cannot be assigned to");
        next(L); l = mk(L, A_ASSIGN, l, assign(L)); l->op = op;
    }
    L->depth--;
    return l;
}
static Ast *expr(Lex *L) {
    Ast *n = assign(L);
    while (L->tok == ',') { next(L); n = mk(L, A_COMMA, n, assign(L)); }
    return n;
}
static void semi(Lex *L) {
    if (L->tok == ';') { next(L); return; }
    if (L->tok == '}' || L->tok == E_EOF || L->nl) return;
    bad(L, "missing ; before the statement");
}
static Ast *vars(Lex *L) {               /* after "var" */
    Ast *first = NULL, **t = &first;
    do {
        next(L);
        if (L->tok != E_ID) bad(L, "a variable name is missing");
        Ast *v = mk(L, A_VAR, NULL, NULL); v->s = L->str;
        Ast *d = mk(L, A_NAME, NULL, NULL); d->s = L->str; d->next = L->fn->vars; L->fn->vars = d;
        next(L);
        if (L->tok == '=') { next(L); v->a = assign(L); }
        *t = v; t = &v->next;
    } while (L->tok == ',');
    return first;
}
static Ast *body(Lex *L) {
    Ast *b = mk(L, A_BLOCK, NULL, NULL), **t = &b->a;
    want(L, '{', "missing {");
    while (L->tok != '}') { if (L->tok == E_EOF) bad(L, "missing } at the end"); if ((*t = stmt(L))) t = &(*t)->next; }
    return b;                            /* the caller steps over } */
}
static Ast *function(Lex *L) {
    const char *from = L->at; Ast *f = mk(L, A_FUNC, NULL, NULL), *up = L->fn, **t = &f->b; int loops = L->loops;
    down(L);
    next(L);
    if (L->tok == E_ID) { f->s = L->str; next(L); }
    want(L, '(', "missing ( in a function");
    while (L->tok != ')') {
        if (L->tok != E_ID) bad(L, "a parameter name is missing");
        *t = mk(L, A_NAME, NULL, NULL); (*t)->s = L->str; t = &(*t)->next;
        next(L);
        if (L->tok == ',') next(L); else if (L->tok != ')') bad(L, "missing ) after the parameters");
    }
    next(L);
    L->fn = f; L->loops = 0;
    f->a = body(L);
    f->src = from; f->srclen = (int)(L->s - from);
    L->fn = up; L->loops = loops;
    next(L);
    L->depth--;
    return f;
}
static Ast *stmt(Lex *L) {
    Ast *n = NULL, *x;
    down(L);
    int line = L->line;
    switch (L->tok) {
    case ';': next(L); break;
    case '{': n = body(L); next(L); break;
    case KW_FUNCTION: x = function(L); if (!x->s) bad(L, "the function has no name"); x->next = L->fn->funcs; L->fn->funcs = x; break;
    case KW_VAR: n = mk(L, A_BLOCK, vars(L), NULL); semi(L); break;
    case KW_IF:
        next(L); want(L, '(', "missing ( after if"); x = expr(L); want(L, ')', "missing ) after the condition");
        n = mk(L, A_IF, x, stmt(L));
        if (L->tok == KW_ELSE) { next(L); n->c = stmt(L); }
        break;
    case KW_WHILE:
        next(L); want(L, '(', "missing ( after while"); x = expr(L); want(L, ')', "missing ) after the condition");
        L->loops++; n = mk(L, A_WHILE, x, stmt(L)); L->loops--; break;
    case KW_FOR:
        next(L); want(L, '(', "missing ( after for");
        n = mk(L, A_FOR, NULL, NULL);
        if (L->tok == KW_VAR) { n->a = mk(L, A_BLOCK, vars(L), NULL); if (L->tok == KW_IN) { x = mk(L, A_NAME, NULL, NULL); x->s = n->a->a->s; n->a = x; } }
        else if (L->tok != ';') { x = expr(L); n->a = L->tok == KW_IN ? x : mk(L, A_EXPR, x, NULL); }
        if (L->tok == KW_IN) {
            if (!islval(n->a)) bad(L, "for ... in needs a variable");
            next(L); n->k = A_FORIN; n->b = expr(L);
        } else {
            want(L, ';', "missing ; in for");
            if (L->tok != ';') n->b = expr(L);
            want(L, ';', "missing ; in for");
            if (L->tok != ')') n->c = expr(L);
        }
        want(L, ')', "missing ) in for");
        L->loops++; n->d = stmt(L); L->loops--; break;
    case KW_BREAK: case KW_CONTINUE:
        if (!L->loops) bad(L, "break and continue belong in a loop");
        n = mk(L, L->tok == KW_BREAK ? A_BREAK : A_CONTINUE, NULL, NULL); next(L); semi(L); break;
    case KW_RETURN:
        if (L->fn->k == A_PROG && !L->fn->op) bad(L, "return belongs in a function");
        next(L); n = mk(L, A_RETURN, NULL, NULL);
        if (L->tok != ';' && L->tok != '}' && L->tok != E_EOF && !L->nl) n->a = expr(L);
        semi(L); break;
    case KW_WITH:
        next(L); want(L, '(', "missing ( after with"); x = expr(L); want(L, ')', "missing )");
        n = mk(L, A_WITH, x, stmt(L)); break;
    default: n = mk(L, A_EXPR, expr(L), NULL); semi(L);
    }
    if (n) n->line = line;
    L->depth--;
    return n;
}
/* Compiled code is kept for the life of the page: a timer runs the same words again and again. */
static Ast *compile(Js *J, const char *src, int len, int handler) {
    uint32_t h = 5381; for (int i = 0; i < len; i++) h = h * 33 + (unsigned char)src[i];
    Code **b = &J->code[h & 255];
    for (Code *c = *b; c; c = c->next) if (c->len == len && c->handler == handler && !memcmp(c->src, src, (size_t)len)) return c->ast;
    J->ast_mem += (size_t)len + sizeof(Code);
    if (J->ast_mem > MAX_MEM / 2) oops(J, "the script is too large");
    Code *c = aalloc(&J->ast, sizeof *c);
    c->src = astrdup(&J->ast, src, (size_t)len); c->len = len; c->handler = handler;
    Lex L = {0};
    L.J = J; L.s = c->src; L.e = c->src + len; L.line = 1; L.tok = -1;
    Ast *p = mk(&L, A_PROG, NULL, NULL), **t = &p->a;
    p->op = handler; L.fn = p;
    next(&L);
    while (L.tok != E_EOF) if ((*t = stmt(&L))) t = &(*t)->next;
    c->ast = p; c->next = *b; *b = c;
    return p;
}

/* ---------- evaluation ---------- */
typedef struct { Scope *sc; Obj *act; Val self; } Env;
enum { X_NORMAL, X_BREAK, X_CONTINUE, X_RETURN };
static Val eval(Js *J, Env *E, Ast *n);
static int exec(Js *J, Env *E, Ast *n);

static Val make_func(Js *J, Env *E, Ast *n) {
    Obj *f = obj_new(J, O_FUNC, J->p_func);
    f->fn = n; f->sc = E->sc; f->name = n->s ? n->s->p : "";
    return vobj(f);
}
static void declare(Js *J, Env *E, Ast *n) {
    for (Ast *v = n->vars; v; v = v->next) if (!find(J, E->act, v->s)) { Val x; if (E->act != J->win || !host_get(J, J->win, v->s->p, v->s->len, &x)) own_put(J, E->act, v->s, UNDEF, 0); }
    Ast *order[512]; int k = 0;          /* the list is backwards; the last definition of a name wins */
    for (Ast *f = n->funcs; f; f = f->next) if (k < 512) order[k++] = f; else { Prop *p = find(J, E->act, f->s); if (!p) own_put(J, E->act, f->s, make_func(J, E, f), 0); }
    while (k--) own_put(J, E->act, order[k]->s, make_func(J, E, order[k]), 0);
}
static Val run_prog(Js *J, Env *E, Ast *p) {
    J->ret = UNDEF;
    declare(J, E, p);
    for (Ast *s = p->a; s; s = s->next) if (exec(J, E, s) != X_NORMAL) break;
    Val r = J->ret; J->ret = UNDEF;
    return r;
}
static Val call(Js *J, Obj *f, Val self, Val *a, int n, int isnew) {
    if (f->cls != O_FUNC) oops(J, "this is not a function");
    J->depth += 4; step(J);
    if (J->depth > MAX_DEPTH) oops(J, "too much recursion");
    Val r; int line = J->line;
    if (f->nat) { J->isnew = isnew; r = f->nat(J, self, a, n); }
    else {
        Env E; Ast *p = f->fn; int i = 0;
        E.act = obj_new(J, O_PLAIN, NULL); E.sc = scope_new(J, E.act, f->sc, 0); E.self = self;
        for (Ast *q = p->b; q; q = q->next, i++) own_put(J, E.act, q->s, arg(a, n, i), 0);
        if (p->n) {
            Obj *v = array(J);
            for (i = 0; i < n; i++) arr_put(J, v, i, a[i]);
            own_put(J, v, S(J, "callee"), vobj(f), 1);
            own_put(J, E.act, S(J, "arguments"), vobj(v), 1); own_put(J, f, S(J, "arguments"), vobj(v), 1);
        }
        declare(J, &E, p);
        J->ret = UNDEF;
        exec(J, &E, p->a);
        r = J->ret; J->ret = UNDEF;
    }
    J->depth -= 4; J->line = line;
    return r;
}
static Val construct(Js *J, Obj *f, Val *a, int n) {
    if (f->nat) return call(J, f, UNDEF, a, n, 1);
    Val p = method(J, f, "prototype");
    Obj *o = obj_new(J, O_PLAIN, p.t == V_OBJ ? p.o : J->p_obj);
    own_put(J, o, S(J, "constructor"), vobj(f), 1);
    Val r = call(J, f, vobj(o), a, n, 1);
    return r.t == V_OBJ ? r : vobj(o);
}
static int same(Js *J, Val a, Val b) {
    if (a.t == b.t) switch (a.t) { case V_NUM: case V_BOOL: return a.n == b.n; case V_STR: return str_eq(J, a.s, b.s); case V_OBJ: return a.o == b.o || (a.o->node && a.o->node == b.o->node); default: return 1; }
    if (a.t <= V_NULL || b.t <= V_NULL) return a.t <= V_NULL && b.t <= V_NULL;
    if (a.t == V_OBJ) a = toprim(J, a, b.t != V_STR);
    if (b.t == V_OBJ) b = toprim(J, b, a.t != V_STR);
    if (a.t == V_STR && b.t == V_STR) return str_eq(J, a.s, b.s);
    return tonum(J, a) == tonum(J, b);
}
static Val binop(Js *J, int op, Val a, Val b) {
    double x, y;
    switch (op) {
    case '+':
        a = toprim(J, a, !(a.t == V_OBJ && a.o->cls == O_DATE)); b = toprim(J, b, !(b.t == V_OBJ && b.o->cls == O_DATE));
        if (a.t == V_STR || b.t == V_STR) { Str *l = tostr(J, a), *r = tostr(J, b); return vstr(cat(J, l, r)); }
        x = tonum(J, a); return num(x + tonum(J, b));
    case OP_EQ: return boolean(same(J, a, b));
    case OP_NE: return boolean(!same(J, a, b));
    case '<': case '>': case OP_LE: case OP_GE:
        a = toprim(J, a, 1); b = toprim(J, b, 1);
        if (a.t == V_STR && b.t == V_STR) { x = strcmp(flat(J, a.s), flat(J, b.s)); y = 0; } else { x = tonum(J, a); y = tonum(J, b); }
        return boolean(op == '<' ? x < y : op == '>' ? x > y : op == OP_LE ? x <= y : x >= y);
    case '-': x = tonum(J, a); return num(x - tonum(J, b));
    case '*': x = tonum(J, a); return num(x * tonum(J, b));
    case '/': x = tonum(J, a); return num(x / tonum(J, b));
    case '%': x = tonum(J, a); return num(fmod(x, tonum(J, b)));
    }
    int32_t i = toint(J, a), k = toint(J, b);
    switch (op) {
    case '&': return num(i & k); case '|': return num(i | k); case '^': return num(i ^ k);
    case OP_SHL: return num((int32_t)((uint32_t)i << (k & 31))); case OP_SHR: return num(i >> (k & 31));
    case OP_SHR3: return num((uint32_t)i >> (k & 31));
    }
    return UNDEF;
}
/* Finds a name along the scope chain; *in is the object that has it. */
static int resolve(Js *J, Env *E, Str *k, Val *v, Scope **in) {
    for (Scope *s = E->sc; s; s = s->up) if (lookup(J, s->o, k, v)) { *in = s; return 1; }
    return 0;
}
typedef struct { Obj *o; Str *k; int idx; } Ref;
static Ref ref(Js *J, Env *E, Ast *n) {
    Ref r = {J->win, NULL, -1};
    if (n->k == A_NAME) { Scope *s; Val v; r.k = n->s; if (resolve(J, E, n->s, &v, &s)) r.o = s->o; return r; }
    Val b = eval(J, E, n->a), k = eval(J, E, n->b);
    if (b.t <= V_NULL) oops(J, "%s has no properties", b.t == V_NULL ? "null" : "an undefined value");
    if (b.t != V_OBJ) { r.o = obj_new(J, O_PLAIN, NULL); r.k = tostr(J, k); return r; }
    r.o = b.o;
    if (isarr(b) && k.t == V_NUM && k.n >= 0 && k.n < 0x7ffffff && k.n == floor(k.n)) r.idx = (int)k.n; else r.k = tostr(J, k);
    return r;
}
static Val ref_get(Js *J, Ref *r) {
    Val v = UNDEF;
    if (r->idx >= 0) return r->idx < r->o->na && r->idx < r->o->ca ? r->o->a[r->idx] : UNDEF;
    lookup(J, r->o, r->k, &v);
    return v;
}
static void ref_put(Js *J, Ref *r, Val v) { if (r->idx >= 0) arr_put(J, r->o, r->idx, v); else put(J, r->o, r->k, v); }
static const char *callee_name(Ast *n) { return n->k == A_NAME ? n->s->p : n->k == A_MEMBER && n->b->k == A_STR ? n->b->s->p : "this"; }

static Val eval(Js *J, Env *E, Ast *n) {
    Val v = UNDEF, w; Scope *s;
    step(J);
    if (++J->depth > MAX_DEPTH) oops(J, "too much recursion");
    J->line = n->line;
    switch (n->k) {
    case A_NUM: v = num(n->num); break;
    case A_STR: v = vstr(n->s); break;
    case A_NAME: if (!resolve(J, E, n->s, &v, &s)) oops(J, "%.60s is not defined", n->s->p); break;
    case A_THIS: v = E->self; break;
    case A_CONST: v = n->op == KW_NULL ? NUL : boolean(n->op == KW_TRUE); break;
    case A_MEMBER: { Val b = eval(J, E, n->a); w = eval(J, E, n->b);
        if (isarr(b) && w.t == V_NUM && w.n >= 0 && w.n < b.o->ca && w.n < b.o->na && w.n == floor(w.n)) v = b.o->a[(int)w.n];
        else v = getv(J, b, tostr(J, w));
        break; }
    case A_CALL: {
        Val self = vobj(J->win), f = UNDEF, a[n->n + 1]; int i = 0;
        if (n->a->k == A_MEMBER) { self = eval(J, E, n->a->a); w = eval(J, E, n->a->b); f = getv(J, self, tostr(J, w)); }
        else if (n->a->k == A_NAME) { if (!resolve(J, E, n->a->s, &f, &s)) oops(J, "%.60s is not defined", n->a->s->p); if (s->with) self = vobj(s->o); }
        else f = eval(J, E, n->a);
        for (Ast *q = n->b; q; q = q->next) a[i++] = eval(J, E, q->a);
        J->line = n->line;
        if (!isfunc(f)) oops(J, "%.60s is not a function", callee_name(n->a));
        if (f.o->name && !strcmp(f.o->name, "eval") && f.o->nat) {     /* eval sees the caller's variables */
            v = arg(a, i, 0);
            if (v.t == V_STR) {
                Ast *p = compile(J, flat(J, v.s), v.s->len, 0);
                Val keep = J->ret; J->ret = UNDEF; v = UNDEF;
                declare(J, E, p);
                for (Ast *q = p->a; q; q = q->next) { if (q->k == A_EXPR) v = eval(J, E, q->a); else exec(J, E, q); }
                J->ret = keep;
            }
        } else v = call(J, f.o, self, a, i, 0);
        break; }
    case A_NEW: {
        Val f = eval(J, E, n->a), a[n->n + 1]; int i = 0;
        for (Ast *q = n->b; q; q = q->next) a[i++] = eval(J, E, q->a);
        if (!isfunc(f)) oops(J, "%.60s is not a constructor", callee_name(n->a));
        v = construct(J, f.o, a, i);
        break; }
    case A_UN:
        if (n->op == KW_TYPEOF) {
            if (n->a->k == A_NAME) resolve(J, E, n->a->s, &v, &s); else v = eval(J, E, n->a);
            static const char *const ty[] = {"undefined", "object", "boolean", "number", "string", "object"};
            v = vstr(S(J, isfunc(v) ? "function" : ty[v.t])); break;
        }
        if (n->op == KW_DELETE) {
            if (!islval(n->a)) { eval(J, E, n->a); v = boolean(1); break; }
            Ref r = ref(J, E, n->a);
            if (r.idx >= 0) { if (r.idx < r.o->ca) r.o->a[r.idx] = UNDEF; }
            else { Prop *p = find(J, r.o, r.k); if (p) { int at = (int)(p - r.o->pr); memmove(p, p + 1, (size_t)(r.o->np - at - 1) * sizeof *p); r.o->np--; if (r.o->ix) reindex(J, r.o, r.o->nix); } }
            v = boolean(1); break;
        }
        w = eval(J, E, n->a);
        switch (n->op) { case '-': v = num(-tonum(J, w)); break; case '+': v = num(tonum(J, w)); break; case '!': v = boolean(!truth(J, w)); break; case '~': v = num(~toint(J, w)); break; }
        break;
    case A_BIN: v = eval(J, E, n->a); w = eval(J, E, n->b); v = binop(J, n->op, v, w); break;
    case A_AND: v = eval(J, E, n->a); if (truth(J, v)) v = eval(J, E, n->b); break;
    case A_OR: v = eval(J, E, n->a); if (!truth(J, v)) v = eval(J, E, n->b); break;
    case A_COND: v = eval(J, E, truth(J, eval(J, E, n->a)) ? n->b : n->c); break;
    case A_COMMA: eval(J, E, n->a); v = eval(J, E, n->b); break;
    case A_ASSIGN: { Ref r = ref(J, E, n->a); if (n->op) { w = n->a->k == A_NAME ? eval(J, E, n->a) : ref_get(J, &r); v = binop(J, n->op, w, eval(J, E, n->b)); } else v = eval(J, E, n->b); J->line = n->line; ref_put(J, &r, v); break; }
    case A_PRE: case A_POST: { Ref r = ref(J, E, n->a); double d = tonum(J, ref_get(J, &r)); v = num(d + (n->op == OP_INC ? 1 : -1)); ref_put(J, &r, v); if (n->k == A_POST) v = num(d); break; }
    case A_FUNC: v = make_func(J, E, n); break;
    }
    J->depth--;
    return v;
}
static int exec(Js *J, Env *E, Ast *n) {
    int r = X_NORMAL;
    if (!n) return r;
    step(J);
    if (++J->depth > MAX_DEPTH) oops(J, "too much recursion");
    J->line = n->line;
    switch (n->k) {
    case A_EXPR: eval(J, E, n->a); break;
    case A_BLOCK: for (Ast *s = n->a; s && r == X_NORMAL; s = s->next) r = exec(J, E, s); break;
    case A_VAR: if (n->a) { Val v = eval(J, E, n->a); put(J, E->act, n->s, v); } break;
    case A_IF: r = exec(J, E, truth(J, eval(J, E, n->a)) ? n->b : n->c); break;
    case A_WHILE: while (truth(J, eval(J, E, n->a))) { r = exec(J, E, n->b); if (r >= X_RETURN) break; if (r == X_BREAK) { r = X_NORMAL; break; } r = X_NORMAL; } break;
    case A_FOR:
        for (exec(J, E, n->a); !n->b || truth(J, eval(J, E, n->b)); n->c ? (void)eval(J, E, n->c) : (void)0) {
            step(J);
            r = exec(J, E, n->d); if (r >= X_RETURN) break; if (r == X_BREAK) { r = X_NORMAL; break; } r = X_NORMAL;
        }
        break;
    case A_FORIN: {
        Val o = eval(J, E, n->b);
        if (o.t != V_OBJ) break;
        Obj *keys = array(J); int k = 0;
        for (int i = 0; i < o.o->ca && i < o.o->na; i++) if (o.o->a[i].t != V_UNDEF) arr_put(J, keys, k++, vstr(numstr(J, i)));
        for (int i = 0; i < o.o->np; i++) if (!o.o->pr[i].hide) arr_put(J, keys, k++, vstr(o.o->pr[i].k));
        for (int i = 0; i < k; i++) {
            Ref rf = ref(J, E, n->a); ref_put(J, &rf, keys->a[i]);
            r = exec(J, E, n->d); if (r >= X_RETURN) break; if (r == X_BREAK) { r = X_NORMAL; break; } r = X_NORMAL;
        }
        break; }
    case A_BREAK: r = X_BREAK; break;
    case A_CONTINUE: r = X_CONTINUE; break;
    case A_RETURN: { Val v = n->a ? eval(J, E, n->a) : UNDEF; J->ret = v; r = X_RETURN; break; }
    case A_WITH: {
        Val o = eval(J, E, n->a);
        if (o.t != V_OBJ) oops(J, "with needs an object");
        Env F = *E; F.sc = scope_new(J, o.o, E->sc, 1);
        r = exec(J, &F, n->b); break; }
    }
    J->depth--;
    return r;
}

/* ---------- built-in objects ---------- */
#define N(name) static Val name(Js *J, Val self, Val *a, int n)
#define UNUSED (void)J, (void)self, (void)a, (void)n

N(n_eval) { UNUSED; return UNDEF; }                       /* handled in eval() */
N(n_obj) { UNUSED; return n && a[0].t == V_OBJ ? a[0] : vobj(obj_new(J, O_PLAIN, J->p_obj)); }
N(n_obj_str) {
    UNUSED;
    if (self.t != V_OBJ) return vstr(tostr(J, self));
    static const char *const nm[] = {"Object", "Function", "Array", "Date", "String", "Number", "Boolean", "Window", "Document", "Location", "History", "Navigator", "Form", "Element", "Option", "Image", "Link"};
    char b[40]; snprintf(b, sizeof b, "[object %s]", nm[self.o->cls]);
    return vstr(S(J, b));
}
N(n_self) { UNUSED; return self; }
N(n_prim) { UNUSED; return self.t == V_OBJ && self.o->cls >= O_DATE && self.o->cls <= O_BOOL ? self.o->prim : self; }
N(n_prim_str) { return vstr(tostr(J, n_prim(J, self, a, n))); }
N(n_func) {                                               /* new Function("a", "b", "return a + b") */
    UNUSED;
    Str *s = S(J, "(function ("), *none = S(J, "");
    for (int i = 0; i + 1 < n; i++) { if (i) s = cat(J, s, S(J, ",")); s = cat(J, s, tostr(J, a[i])); }
    s = cat(J, cat(J, s, S(J, ") {\n")), n ? tostr(J, a[n-1]) : none); s = cat(J, s, S(J, "\n})"));
    Ast *p = compile(J, flat(J, s), s->len, 0);
    Env E = {scope_new(J, J->win, NULL, 0), J->win, vobj(J->win)};
    return p->a && p->a->k == A_EXPR ? eval(J, &E, p->a->a) : UNDEF;
}
N(n_func_str) {
    UNUSED;
    if (!isfunc(self)) return vstr(S(J, "function"));
    if (self.o->fn) return vstr(str_new(J, self.o->fn->src, (size_t)self.o->fn->srclen));
    return vstr(cat(J, cat(J, S(J, "function "), S(J, self.o->name)), S(J, "() { [native code] }")));
}
N(n_boolean) { UNUSED; int isnew = J->isnew; Val v = boolean(truth(J, arg(a, n, 0))); if (!isnew) return v; Obj *o = obj_new(J, O_BOOL, J->p_bool); o->prim = v; return vobj(o); }
N(n_number) { UNUSED; int isnew = J->isnew; Val v = num(n ? tonum(J, a[0]) : 0); if (!isnew) return v; Obj *o = obj_new(J, O_NUMBER, J->p_num); o->prim = v; return vobj(o); }
N(n_string) { UNUSED; int isnew = J->isnew; Val v = vstr(n ? tostr(J, a[0]) : S(J, "")); if (!isnew) return v; Obj *o = obj_new(J, O_STRING, J->p_str); o->prim = v; return vobj(o); }
N(n_parseint) {
    UNUSED;
    char *s = cs(J, arg(a, n, 0)); int neg = 0, base = toint(J, arg(a, n, 1)), any = 0; double v = 0;
    while (isspace((unsigned char)*s)) s++;
    if (*s == '-' || *s == '+') neg = *s++ == '-';
    if ((!base || base == 16) && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { s += 2; base = 16; }
    else if (!base) base = *s == '0' && isdigit((unsigned char)s[1]) ? 8 : 10;      /* parseInt("08") is 0, as it was */
    if (base < 2 || base > 36) return num(NAN);
    for (; *s; s++) { int d = isdigit((unsigned char)*s) ? *s - '0' : isalpha((unsigned char)*s) ? tolower((unsigned char)*s) - 'a' + 10 : 99; if (d >= base) break; v = v * base + d; any = 1; }
    return num(any ? neg ? -v : v : NAN);
}
N(n_parsefloat) {
    UNUSED;
    char *s = cs(J, arg(a, n, 0)), b[64]; int k = 0, dot = 0, dig = 0;
    while (isspace((unsigned char)*s)) s++;
    for (; *s && k < 60; s++) {
        if (isdigit((unsigned char)*s)) dig = 1;
        else if (*s == '.' && !dot) dot = 1;
        else if ((*s == '-' || *s == '+') && (!k || tolower((unsigned char)b[k-1]) == 'e')) ;
        else if ((*s == 'e' || *s == 'E') && dig && dot < 2) dot = 2;
        else break;
        b[k++] = *s;
    }
    b[k] = 0;
    return num(dig ? strtod(b, NULL) : NAN);
}
N(n_isnan) { UNUSED; return boolean(isnan(tonum(J, arg(a, n, 0)))); }
N(n_escape) {
    UNUSED;
    Str *s = tostr(J, arg(a, n, 0)); int k; flat(J, s);
    char *l = u8_to_1252(s->p, s->len, &k); size_t m = 0;
    Str *o = str_new(J, NULL, (size_t)k * 3);              /* may leak l if memory runs out; harmless */
    for (int i = 0; i < k; i++) { unsigned char c = (unsigned char)l[i]; if (isalnum(c) || (c && strchr("*@-_+./", c))) o->p[m++] = (char)c; else m += (size_t)snprintf(o->p + m, 4, "%%%02X", c); }
    free(l); o->p[m] = 0;
    return vstr(str_new(J, o->p, m));
}
N(n_unescape) {
    UNUSED;
    Str *s = tostr(J, arg(a, n, 0)); char *p = flat(J, s); Str *o = str_new(J, NULL, (size_t)s->len * 2); size_t m = 0;
    for (; *p; p++) {
        if (*p == '%' && isxdigit((unsigned char)p[1]) && isxdigit((unsigned char)p[2])) { char h[3] = {p[1], p[2], 0}; long c = strtol(h, NULL, 16); if (c) m += (size_t)u8_enc((uint32_t)c, o->p + m); p += 2; }
        else o->p[m++] = *p;
    }
    return vstr(str_new(J, o->p, m));
}

/* String */
static Val self_str(Js *J, Val self) { return self.t == V_OBJ && self.o->cls == O_STRING ? self.o->prim : vstr(tostr(J, self)); }
static Val piece(Js *J, Str *s, int from, int to) { int x = byte_at(J, s, from), y = byte_at(J, s, to); return vstr(str_new(J, flat(J, s) + x, (size_t)(y > x ? y - x : 0))); }
N(s_charat) { Str *s = self_str(J, self).s; int len = nchars(J, s); double i = n ? tonum(J, a[0]) : 0; if (isnan(i)) i = 0; return i < 0 || i >= len ? vstr(S(J, "")) : piece(J, s, (int)i, (int)i + 1); }
N(s_code) {
    Str *s = self_str(J, self).s; double i = n ? tonum(J, a[0]) : 0; if (isnan(i)) i = 0;
    if (i < 0 || i >= nchars(J, s)) return num(NAN);
    const char *p = flat(J, s) + byte_at(J, s, (int)i);
    return num(u8_dec(&p, s->p + s->len));
}
N(s_from) { UNUSED; char b[MAX_ARGS * 4 + 4]; int k = 0; for (int i = 0; i < n && i < MAX_ARGS; i++) k += u8_enc((uint32_t)toint(J, a[i]) & 0xFFFF, b + k); return vstr(str_new(J, b, (size_t)k)); }
N(s_substring) {
    Str *s = self_str(J, self).s; int len = nchars(J, s), x = clampi(J, arg(a, n, 0), 0, len), y = n > 1 ? clampi(J, a[1], 0, len) : len;
    return x < y ? piece(J, s, x, y) : piece(J, s, y, x);
}
static int char_index(const char *s, int bytes) { int k = 0; for (int i = 0; i < bytes; i++) k += (s[i] & 0xC0) != 0x80; return k; }
N(s_indexof) {
    Str *s = self_str(J, self).s, *t = tostr(J, arg(a, n, 0)); char *p = flat(J, s), *q = flat(J, t);
    for (int i = byte_at(J, s, clampi(J, arg(a, n, 1), 0, nchars(J, s))); i + t->len <= s->len; i++) { if (!(i & 63)) step(J); if (!memcmp(p + i, q, (size_t)t->len)) return num(char_index(p, i)); }
    return num(-1);
}
N(s_lastindexof) {
    Str *s = self_str(J, self).s, *t = tostr(J, arg(a, n, 0)); char *p = flat(J, s), *q = flat(J, t);
    int i = n > 1 ? byte_at(J, s, clampi(J, a[1], 0, nchars(J, s))) : s->len;
    if (i > s->len - t->len) i = s->len - t->len;
    for (; i >= 0; i--) { if (!(i & 63)) step(J); if (!memcmp(p + i, q, (size_t)t->len)) return num(char_index(p, i)); }
    return num(-1);
}
static Val recase(Js *J, Val self, int up) {
    Str *s = self_str(J, self).s, *t = str_new(J, flat(J, s), (size_t)s->len);
    for (int i = 0; i < t->len; i++) {
        unsigned char c = (unsigned char)t->p[i];
        if (c < 128) t->p[i] = (char)(up ? toupper(c) : tolower(c));
        else if (c == 0xC3 && i + 1 < t->len) {            /* accented Latin letters differ in one bit */
            unsigned char d = (unsigned char)t->p[++i];
            if (up && d >= 0xA0 && d != 0xB7 && d != 0xBF) d -= 32; else if (!up && d < 0x9F && d != 0x97) d += 32;
            t->p[i] = (char)d;
        }
    }
    return vstr(t);
}
N(s_upper) { UNUSED; return recase(J, self, 1); }
N(s_lower) { UNUSED; return recase(J, self, 0); }
N(s_split) {
    Str *s = self_str(J, self).s; Obj *o = array(J); char *p = flat(J, s); int k = 0;
    if (!n) { arr_put(J, o, 0, vstr(s)); return vobj(o); }
    Str *t = tostr(J, a[0]); char *q = flat(J, t);
    if (!t->len) { int len = nchars(J, s); for (int i = 0; i < len; i++) { step(J); arr_put(J, o, i, piece(J, s, i, i + 1)); } return vobj(o); }
    int from = 0;
    for (int i = 0; i + t->len <= s->len; ) { if (!memcmp(p + i, q, (size_t)t->len)) { step(J); arr_put(J, o, k++, vstr(str_new(J, p + from, (size_t)(i - from)))); i += t->len; from = i; } else i++; }
    arr_put(J, o, k, vstr(str_new(J, p + from, (size_t)(s->len - from))));
    return vobj(o);
}
static Val wrap(Js *J, Val self, const char *open, Val *val, const char *close) {
    Str *s = S(J, open);
    if (val) s = cat(J, cat(J, s, tostr(J, *val)), S(J, "\">"));
    return vstr(cat(J, cat(J, s, self_str(J, self).s), S(J, close)));
}
#define W(f, tag) N(f) { UNUSED; return wrap(J, self, "<" tag ">", NULL, "</" tag ">"); }
W(s_big, "BIG") W(s_blink, "BLINK") W(s_bold, "B") W(s_fixed, "TT") W(s_italics, "I") W(s_small, "SMALL") W(s_strike, "STRIKE") W(s_sub, "SUB") W(s_sup, "SUP")
N(s_anchor) { Val v = arg(a, n, 0); return wrap(J, self, "<A NAME=\"", &v, "</A>"); }
N(s_link) { Val v = arg(a, n, 0); return wrap(J, self, "<A HREF=\"", &v, "</A>"); }
N(s_color) { Val v = arg(a, n, 0); return wrap(J, self, "<FONT COLOR=\"", &v, "</FONT>"); }
N(s_size) { Val v = arg(a, n, 0); return wrap(J, self, "<FONT SIZE=\"", &v, "</FONT>"); }

/* Array */
N(n_array) {
    UNUSED; Obj *o = array(J);
    if (n == 1 && a[0].t == V_NUM) { if (a[0].n < 0 || a[0].n > 0x7ffffff) oops(J, "bad array length"); o->na = (int)a[0].n; }
    else for (int i = 0; i < n; i++) arr_put(J, o, i, a[i]);
    return vobj(o);
}
static Obj *self_arr(Js *J, Val self) { if (!isarr(self)) oops(J, "this method needs an array"); return self.o; }
N(a_join) {
    Obj *o = self_arr(J, self); Str *s = S(J, ""), *sep = n ? tostr(J, a[0]) : S(J, ",");
    for (int i = 0; i < o->na; i++) { step(J); if (i) s = cat(J, s, sep); if (i < o->ca && o->a[i].t > V_NULL) s = cat(J, s, tostr(J, o->a[i])); }
    return vstr(s);
}
N(a_tostr) { UNUSED; return a_join(J, self, NULL, 0); }
N(a_reverse) {
    UNUSED; Obj *o = self_arr(J, self);
    if (o->na > o->ca && o->na) arr_put(J, o, o->na - 1, UNDEF);
    for (int i = 0, k = o->na - 1; i < k; i++, k--) { Val t = o->a[i]; o->a[i] = o->a[k]; o->a[k] = t; }
    return self;
}
static int after(Js *J, Val x, Val y, Val f) {
    step(J);
    if (x.t == V_UNDEF || y.t == V_UNDEF) return y.t != V_UNDEF;
    if (isfunc(f)) { Val v[2] = {x, y}; return tonum(J, call(J, f.o, UNDEF, v, 2, 0)) > 0; }
    return strcmp(cs(J, x), cs(J, y)) > 0;
}
N(a_sort) {                                               /* merge sort on a copy, so a wild comparison does no harm */
    Obj *o = self_arr(J, self), *t = array(J); Val f = arg(a, n, 0); int c = o->na;
    if (c < 2) return self;
    if (c > o->ca) arr_put(J, o, c - 1, UNDEF);
    arr_put(J, t, c - 1, UNDEF);
    Obj *s = array(J); for (int i = 0; i < c; i++) arr_put(J, s, i, o->a[i]);
    for (int w = 1; w < c; w *= 2) {
        for (int lo = 0; lo < c; lo += 2 * w) {
            int mid = lo + w < c ? lo + w : c, hi = lo + 2 * w < c ? lo + 2 * w : c, i = lo, k = mid;
            for (int m = lo; m < hi; m++) { if (k >= hi || (i < mid && !after(J, s->a[i], s->a[k], f))) t->a[m] = s->a[i++]; else t->a[m] = s->a[k++]; }
        }
        Obj *x = s; s = t; t = x;
    }
    for (int i = 0; i < c; i++) arr_put(J, o, i, s->a[i]);
    return self;
}

/* Math */
#define M1(f, e) N(f) { UNUSED; double x = tonum(J, arg(a, n, 0)); return num(e); }
M1(m_abs, fabs(x)) M1(m_acos, acos(x)) M1(m_asin, asin(x)) M1(m_atan, atan(x)) M1(m_ceil, ceil(x)) M1(m_cos, cos(x)) M1(m_exp, exp(x))
M1(m_floor, floor(x)) M1(m_log, log(x)) M1(m_round, floor(x + 0.5)) M1(m_sin, sin(x)) M1(m_sqrt, sqrt(x)) M1(m_tan, tan(x))
N(m_atan2) { UNUSED; double x = tonum(J, arg(a, n, 0)); return num(atan2(x, tonum(J, arg(a, n, 1)))); }
N(m_pow) { UNUSED; double x = tonum(J, arg(a, n, 0)); return num(pow(x, tonum(J, arg(a, n, 1)))); }
N(m_max) { UNUSED; double x = tonum(J, arg(a, n, 0)), y = tonum(J, arg(a, n, 1)); return num(isnan(x) || isnan(y) ? NAN : x > y ? x : y); }
N(m_min) { UNUSED; double x = tonum(J, arg(a, n, 0)), y = tonum(J, arg(a, n, 1)); return num(isnan(x) || isnan(y) ? NAN : x < y ? x : y); }
N(m_random) { UNUSED; return num((random_bits() >> 2) / (double)(1u << 30)); }

/* Date */
static const char *const mon = "JanFebMarAprMayJunJulAugSepOctNovDec", *const wday = "SunMonTueWedThuFriSat";
static int split_time(double ms, int utc, struct tm *t) {
    memset(t, 0, sizeof *t);
    if (isnan(ms) || fabs(ms) > 8.64e15) return 0;
    time_t s = (time_t)floor(ms / 1000);
    return (utc ? gmtime_r(&s, t) : localtime_r(&s, t)) != NULL;
}
static double join_time(struct tm *t, double ms, int utc) { t->tm_isdst = -1; return (double)(utc ? timegm(t) : mktime(t)) * 1000 + ms; }
static double now_ms(void) { struct timeval t; gettimeofday(&t, NULL); return floor((double)t.tv_sec * 1000 + (double)t.tv_usec / 1000); }
/* "Dec 25, 1995 13:30:00", "Mon, 25 Dec 1995 13:30:00 GMT+0130", "12/25/95" */
static double parse_date(const char *s) {
    int year = -1, month = -1, day = -1, h = -1, m = 0, sec = 0, utc = 0, off = 0;
    while (*s) {
        if (*s == '(') { while (*s && *s != ')') s++; continue; }
        if (isdigit((unsigned char)*s)) {
            long v = 0; const char *b = s; char prev = s[-1];
            while (isdigit((unsigned char)*s)) { if (v < 1000000) v = v * 10 + *s - '0'; s++; }
            if (utc && (prev == '+' || prev == '-')) { off = (int)(v < 24 ? v * 60 : v / 100 * 60 + v % 100) * (prev == '-' ? -1 : 1); }
            else if (*s == ':' && h < 0) { h = (int)v; s++; m = (int)strtol(s, (char **)&s, 10); if (*s == ':') { s++; sec = (int)strtol(s, (char **)&s, 10); } }
            else if (*s == '/' && month < 0) { month = (int)v - 1; s++; day = (int)strtol(s, (char **)&s, 10); if (*s == '/') { s++; year = (int)strtol(s, (char **)&s, 10); } }
            else if (day < 0 && v <= 31 && s - b <= 2) day = (int)v;
            else if (year < 0) year = (int)v;
            else return NAN;
        } else if (isalpha((unsigned char)*s)) {
            const char *b = s; int k;
            while (isalpha((unsigned char)*s)) s++;
            if (s - b == 2 && !strncasecmp(b, "pm", 2)) { if (h >= 0 && h < 12) h += 12; continue; }
            if (s - b == 2 && !strncasecmp(b, "am", 2)) { if (h == 12) h = 0; continue; }
            if ((s - b == 3 && (!strncasecmp(b, "GMT", 3) || !strncasecmp(b, "UTC", 3)))) { utc = 1; continue; }
            if (s - b < 3) return NAN;
            for (k = 0; k < 12 && strncasecmp(b, mon + k * 3, 3); k++) ;
            if (k < 12) month = k;
            else { for (k = 0; k < 7 && strncasecmp(b, wday + k * 3, 3); k++) {} if (k == 7) return NAN; }
        } else s++;
    }
    if (year < 0 || month < 0 || day < 0) return NAN;
    struct tm t = {0};
    t.tm_year = year < 100 ? year : year - 1900; t.tm_mon = month; t.tm_mday = day; t.tm_hour = h < 0 ? 0 : h; t.tm_min = m; t.tm_sec = sec;
    return join_time(&t, 0, utc) - off * 60000.0;
}
static double date_from(Js *J, Val *a, int n, int utc) {
    struct tm t = {0}; int v[7] = {0, 0, 1, 0, 0, 0, 0};
    for (int i = 0; i < n && i < 7; i++) v[i] = clampi(J, a[i], -100000000, 100000000);
    t.tm_year = v[0] >= 0 && v[0] < 100 ? v[0] : v[0] - 1900; t.tm_mon = v[1]; t.tm_mday = v[2]; t.tm_hour = v[3]; t.tm_min = v[4]; t.tm_sec = v[5];
    return join_time(&t, v[6], utc);
}
static Val date_text(Js *J, double ms, int kind) {
    struct tm t; char b[120], z[16];
    if (!split_time(ms, kind == 1, &t)) return vstr(S(J, "Invalid Date"));
    if (kind == 1) snprintf(b, sizeof b, "%.3s, %02d %.3s %d %02d:%02d:%02d GMT", wday + t.tm_wday * 3, t.tm_mday, mon + t.tm_mon * 3, t.tm_year + 1900, t.tm_hour, t.tm_min, t.tm_sec);
    else if (kind == 2) snprintf(b, sizeof b, "%02d/%02d/%02d %02d:%02d:%02d", t.tm_mon + 1, t.tm_mday, (t.tm_year % 100 + 100) % 100, t.tm_hour, t.tm_min, t.tm_sec);
    else { strftime(z, sizeof z, "%z", &t); snprintf(b, sizeof b, "%.3s %.3s %02d %02d:%02d:%02d GMT%s %d", wday + t.tm_wday * 3, mon + t.tm_mon * 3, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, z, t.tm_year + 1900); }
    return vstr(S(J, b));
}
N(n_date) {
    UNUSED;
    if (!J->isnew) return date_text(J, now_ms(), 0);
    double ms = !n ? now_ms() : n > 1 ? date_from(J, a, n, 0) : a[0].t == V_STR ? parse_date(flat(J, a[0].s)) : floor(tonum(J, a[0]));
    Obj *o = obj_new(J, O_DATE, J->p_date); o->prim = num(ms);
    return vobj(o);
}
N(d_parse) { UNUSED; return num(parse_date(cs(J, arg(a, n, 0)))); }
N(d_utc) { UNUSED; return num(date_from(J, a, n, 1)); }
static double *self_date(Js *J, Val v) { if (v.t != V_OBJ || v.o->cls != O_DATE) oops(J, "this method needs a Date"); return &v.o->prim.n; }
N(d_str) { UNUSED; return date_text(J, *self_date(J, self), 0); }
N(d_gmt) { UNUSED; return date_text(J, *self_date(J, self), 1); }
N(d_locale) { UNUSED; return date_text(J, *self_date(J, self), 2); }
N(d_time) { UNUSED; return num(*self_date(J, self)); }
N(d_settime) { *self_date(J, self) = tonum(J, arg(a, n, 0)); return self; }
N(d_zone) { UNUSED; struct tm t; return split_time(*self_date(J, self), 0, &t) ? num(-(double)zone_at((time_t)floor(*self_date(J, self) / 1000)) / 60) : num(NAN); }
#define DGET(f, e) N(f) { UNUSED; struct tm t; double ms = *self_date(J, self); return split_time(ms, 0, &t) ? num(e) : num(NAN); }
DGET(d_date, t.tm_mday) DGET(d_day, t.tm_wday) DGET(d_hours, t.tm_hour) DGET(d_minutes, t.tm_min) DGET(d_month, t.tm_mon) DGET(d_seconds, t.tm_sec) DGET(d_year, t.tm_year) DGET(d_fullyear, t.tm_year + 1900)
#define DSET(f, field) N(f) { struct tm t; double *ms = self_date(J, self); int v = clampi(J, arg(a, n, 0), -100000000, 100000000); if (split_time(*ms, 0, &t)) { double part = *ms - floor(*ms / 1000) * 1000; t.field; *ms = join_time(&t, part, 0); } return num(*ms); }
DSET(d_setdate, tm_mday = v) DSET(d_sethours, tm_hour = v) DSET(d_setminutes, tm_min = v) DSET(d_setmonth, tm_mon = v) DSET(d_setseconds, tm_sec = v) DSET(d_setyear, tm_year = v >= 0 && v < 100 ? v : v - 1900)

/* ---------- the page ---------- */
static Obj *node_obj(Js *J, Node *n) {
    if (n->js) return n->js;
    int c = n->tag == T_FORM ? H_FORM : n->tag == T_IMG ? H_IMAGE : n->tag == T_A || n->tag == T_AREA ? H_LINK : n->tag == T_OPTION ? H_OPTION : H_ELEM;
    Obj *o = obj_new(J, c, J->p_obj);
    o->node = n; o->h.pin = 1; n->js = o;
    return o;
}
static int is_control(Node *n) { return n->ctl && n->tag != T_ISINDEX && n->ctl->type != C_IMAGE; }
enum { L_FORMS, L_LINKS, L_ANCHORS, L_IMAGES, L_ELEMENTS };
static int belongs(Node *x, int kind, Node *form) {
    switch (kind) {
    case L_FORMS: return x->tag == T_FORM;
    case L_LINKS: return (x->tag == T_A || x->tag == T_AREA) && attr(x, "href");
    case L_ANCHORS: return x->tag == T_A && attr(x, "name");
    case L_IMAGES: return x->tag == T_IMG;
    default: return is_control(x) && x->form == form;
    }
}
static Node *nth(Js *J, int kind, Node *form, int i) {
    for (Node *x = J->doc->root; x; x = node_next(x, J->doc->root)) { if (!(++J->steps & 0)) step(J); if (belongs(x, kind, form) && i-- == 0) return x; }
    return NULL;
}
static Val coll(Js *J, int kind, Node *form) {
    Obj *o = array(J); int k = 0;
    for (Node *x = J->doc->root; x; x = node_next(x, J->doc->root)) if (belongs(x, kind, form)) {
        step(J);
        Val v = vobj(node_obj(J, x)); const char *nm = attr(x, "name");
        arr_put(J, o, k++, v);
        if (nm && *nm && kind != L_LINKS) { Str *s = S(J, nm); if (!find(J, o, s)) own_put(J, o, s, v, 1); }
    }
    return vobj(o);
}
/* An element by name; several with one name (radio buttons) come as an array. */
static int named(Js *J, int kind, Node *form, const char *k, Val *out) {
    Node *one = NULL; Obj *many = NULL; int c = 0;
    for (Node *x = J->doc->root; x; x = node_next(x, J->doc->root)) {
        const char *nm = attr(x, "name");
        if (!nm || !belongs(x, kind, form) || strcmp(nm, k)) continue;
        if (!one) { one = x; c = 1; continue; }
        if (kind != L_ELEMENTS) break;
        if (!many) { many = array(J); arr_put(J, many, 0, vobj(node_obj(J, one))); }
        arr_put(J, many, c++, vobj(node_obj(J, x)));
    }
    if (one) *out = many ? vobj(many) : vobj(node_obj(J, one));
    return one != NULL;
}
static Val attr_val(Js *J, Node *n, const char *k) { const char *v = attr(n, k); return vstr(S(J, v ? v : "")); }
static Val url_part(Js *J, const char *u, const char *k, int *ok) {
    const char *c = strchr(u, ':'), *h = c && c[1] == '/' && c[2] == '/' ? c + 3 : c ? c + 1 : u;
    size_t hl = c && c[1] == '/' ? strcspn(h, "/?#") : 0; const char *p = h + hl, *port = memchr(h, ':', hl);
    const char *q = strchr(p, '?'), *f = strchr(p, '#');
    *ok = 1;
    if (q && f && q > f) q = NULL;
    if (!strcmp(k, "href")) return vstr(S(J, u));
    if (!strcmp(k, "protocol")) return vstr(str_new(J, u, c ? (size_t)(c + 1 - u) : 0));
    if (!strcmp(k, "host")) return vstr(str_new(J, h, hl));
    if (!strcmp(k, "hostname")) return vstr(str_new(J, h, port ? (size_t)(port - h) : hl));
    if (!strcmp(k, "port")) return vstr(port ? str_new(J, port + 1, (size_t)(h + hl - port - 1)) : S(J, ""));
    if (!strcmp(k, "pathname")) return vstr(str_new(J, p, strcspn(p, "?#")));
    if (!strcmp(k, "search")) return vstr(q ? str_new(J, q, strcspn(q, "#")) : S(J, ""));
    if (!strcmp(k, "hash")) return vstr(S(J, f ? f : ""));
    *ok = 0;
    return UNDEF;
}
static void open_url(Js *J, const char *ref) { char *u = url_resolve(J->doc->base, ref); host_open(u); free(u); }

N(w_alert) { UNUSED; host_alert(cs(J, arg(a, n, 0))); return UNDEF; }
N(w_confirm) { UNUSED; return boolean(host_confirm(cs(J, arg(a, n, 0)))); }
N(w_prompt) {
    UNUSED; Str *d = n > 1 ? tostr(J, a[1]) : S(J, ""); char *r = host_prompt(cs(J, arg(a, n, 0)), flat(J, d));
    if (!r) return NUL;
    Str *s = S(J, r); free(r);
    return vstr(s);
}
N(w_timeout) {
    UNUSED; Val c = arg(a, n, 0); double ms = tonum(J, arg(a, n, 1)); int k = 0;
    for (Timer *t = J->timers; t; t = t->next) k++;
    if (k > 500) oops(J, "too many timers");
    if (!isfunc(c)) c = vstr(tostr(J, c));
    Timer *t = calloc(1, sizeof *t), **p = &J->timers;
    t->id = ++J->timer_id; t->due = host_now() + (ms > 10 && ms < 1e12 ? ms / 1000 : 0.01); t->code = c;
    while (*p) p = &(*p)->next;
    *p = t;
    return num(t->id);
}
N(w_cleartimeout) { UNUSED; int id = toint(J, arg(a, n, 0)); for (Timer **p = &J->timers; *p; p = &(*p)->next) if ((*p)->id == id) { Timer *t = *p; *p = t->next; free(t); break; } return UNDEF; }
N(w_open) { UNUSED; host_status("The page wanted to open a new window; Wilbur has only one."); return NUL; }
N(w_none) { UNUSED; return UNDEF; }
N(w_scroll) { UNUSED; int x = clampi(J, arg(a, n, 0), 0, 1000000); host_scroll(x, clampi(J, arg(a, n, 1), 0, 1000000)); return UNDEF; }
static void out(Js *J, const char *s, size_t n) {
    if (J->nout + n > MAX_MEM / 4) oops(J, "the script wrote too much");
    if (J->nout + n + 1 > J->cout) { J->cout = (J->nout + n + 1) * 2; J->out = realloc(J->out, J->cout); if (!J->out) abort(); }
    memcpy(J->out + J->nout, s, n); J->nout += n; J->out[J->nout] = 0; J->writing = 1;
}
N(d_write) { UNUSED; for (int i = 0; i < n; i++) { Str *s = tostr(J, a[i]); out(J, flat(J, s), (size_t)s->len); } return UNDEF; }
N(d_writeln) { d_write(J, self, a, n); out(J, "\n", 1); return UNDEF; }
N(d_open) { UNUSED; if (!J->loading) { J->nout = 0; J->writing = 1; } return UNDEF; }
N(l_reload) { UNUSED; host_go(0); return UNDEF; }
N(l_replace) { UNUSED; open_url(J, cs(J, arg(a, n, 0))); return UNDEF; }
N(l_str) { UNUSED; return vstr(S(J, J->doc->url)); }
N(h_go) { UNUSED; if (arg(a, n, 0).t == V_NUM) host_go(clampi(J, a[0], -1000, 1000)); return UNDEF; }
N(h_back) { UNUSED; host_go(-1); return UNDEF; }
N(h_forward) { UNUSED; host_go(1); return UNDEF; }
N(n_yes) { UNUSED; return boolean(1); }
static Node *self_node(Js *J, Val v) { if (v.t != V_OBJ || !v.o->node) oops(J, "this method needs a part of the page"); return v.o->node; }
N(f_submit) { UNUSED; Node *f = self_node(J, self); if (f->tag == T_FORM) host_submit(f); return UNDEF; }
N(f_reset) { UNUSED; Node *f = self_node(J, self); for (Node *x = J->doc->root; x; x = node_next(x, J->doc->root)) if (x->ctl && x->form == f) ctl_init(x); host_changed(0); return UNDEF; }
N(e_focus) { UNUSED; host_focus(self_node(J, self), 0); return UNDEF; }
N(e_select) { UNUSED; host_focus(self_node(J, self), 1); return UNDEF; }
N(e_blur) { UNUSED; self_node(J, self); host_focus(NULL, 0); return UNDEF; }
N(e_click) { UNUSED; host_click(self_node(J, self)); return UNDEF; }
N(e_str) { UNUSED; Node *x = self.t == V_OBJ ? self.o->node : NULL; const char *h = x ? attr(x, "href") : NULL; if (!h) return n_obj_str(J, self, a, n); char *u = url_resolve(J->doc->base, h); Str *s = S(J, u); free(u); return vstr(s); }
N(n_image) { UNUSED; Obj *o = obj_new(J, O_PLAIN, J->p_obj); own_put(J, o, S(J, "src"), vstr(S(J, "")), 0); own_put(J, o, S(J, "complete"), boolean(1), 0); return vobj(o); }

static Val method_of(Js *J, Obj *o, const char *k, Native f) { Val v = vobj(func(J, k, f)); own_put(J, o, S(J, k), v, 1); return v; }
static const struct { const char *js, *at, *def; } colors[] = {{"bgColor","bgcolor","#c0c0c0"},{"fgColor","text","#000000"},{"linkColor","link","#0000ee"},{"vlinkColor","vlink","#551a8b"},{"alinkColor","alink","#ff0000"}};

static int host_get(Js *J, Obj *o, const char *k, int klen, Val *v) {
#define IS(s) !strcmp(k, s)
#define FN(name, f) if (IS(name)) { *v = method_of(J, o, name, f); return 1; }
    Node *n = o->node; Doc *d = J->doc; int ok, i = index_of(k, klen);
    switch (o->cls) {
    case H_WINDOW:
        if (IS("window") || IS("self") || IS("top") || IS("parent")) { *v = vobj(o); return 1; }
        if (IS("document")) { *v = vobj(J->document); return 1; }
        if (IS("location")) { *v = vobj(J->loc); return 1; }
        if (IS("history")) { *v = vobj(J->hist); return 1; }
        if (IS("navigator")) { *v = vobj(J->nav); return 1; }
        if (IS("status")) { *v = vstr(S(J, host_get_status())); return 1; }
        if (IS("defaultStatus")) { *v = vstr(S(J, J->defstatus ? J->defstatus : "")); return 1; }
        if (IS("name")) { *v = vstr(S(J, J->name ? J->name : "")); return 1; }
        if (IS("length")) { *v = num(0); return 1; }
        if (IS("frames")) { *v = vobj(array(J)); return 1; }
        if (IS("opener")) { *v = NUL; return 1; }
        return 0;
    case H_DOC:
        if (IS("forms")) { *v = coll(J, L_FORMS, NULL); return 1; }
        if (IS("links")) { *v = coll(J, L_LINKS, NULL); return 1; }
        if (IS("anchors")) { *v = coll(J, L_ANCHORS, NULL); return 1; }
        if (IS("images")) { *v = coll(J, L_IMAGES, NULL); return 1; }
        if (IS("applets") || IS("embeds")) { *v = vobj(array(J)); return 1; }
        if (IS("title")) { *v = vstr(S(J, d->title ? d->title : "")); return 1; }
        if (IS("location")) { *v = vobj(J->loc); return 1; }
        if (IS("URL")) { *v = vstr(S(J, d->url)); return 1; }
        if (IS("referrer") || IS("cookie") || IS("lastModified") || IS("domain")) { *v = vstr(S(J, "")); return 1; }
        for (size_t c = 0; c < sizeof colors / sizeof *colors; c++) if (IS(colors[c].js)) { const char *x = attr(d->body, colors[c].at); *v = vstr(S(J, x ? x : colors[c].def)); return 1; }
        return named(J, L_FORMS, NULL, k, v) || named(J, L_IMAGES, NULL, k, v);
    case H_LOC: *v = url_part(J, d->url, k, &ok); return ok;
    case H_HIST: if (IS("length")) { *v = num(host_history()); return 1; } return 0;
    case H_FORM:
        if (IS("elements")) { *v = coll(J, L_ELEMENTS, n); own_put(J, v->o, S(J, "form"), vobj(o), 1); return 1; }
        if (IS("length")) { *v = num(coll(J, L_ELEMENTS, n).o->na); return 1; }
        if (IS("name") || IS("action") || IS("method") || IS("target")) { *v = attr_val(J, n, k); return 1; }
        if (IS("encoding")) { *v = attr_val(J, n, "enctype"); return 1; }
        FN("submit", f_submit) FN("reset", f_reset)
        if (i >= 0) { Node *x = nth(J, L_ELEMENTS, n, i); if (x) *v = vobj(node_obj(J, x)); return x != NULL; }
        return named(J, L_ELEMENTS, n, k, v) || named(J, L_IMAGES, NULL, k, v);
    case H_IMAGE:
        if (IS("src")) { const char *s = attr(n, "src"); char *u = url_resolve(d->base, s ? s : ""); *v = vstr(S(J, u)); free(u); return 1; }
        if (IS("width") || IS("height") || IS("border") || IS("hspace") || IS("vspace")) { *v = num(attr_int(n, k, 0)); return 1; }
        if (IS("name") || IS("lowsrc")) { *v = attr_val(J, n, k); return 1; }
        if (IS("complete")) { *v = boolean(!n->img || n->img->state != IMG_LOADING); return 1; }
        return 0;
    case H_LINK: {
        if (IS("target") || IS("name")) { *v = attr_val(J, n, k); return 1; }
        FN("toString", e_str)
        const char *h = attr(n, "href"); if (!h) return 0;
        char *u = url_resolve(d->base, h); Str *s = S(J, u); free(u);
        *v = url_part(J, s->p, k, &ok); return ok; }
    case H_OPTION: {
        Node *sel = n->parent; Ctl *c = sel ? sel->ctl : NULL; int at = -1;
        for (int x = 0; c && x < c->nopt; x++) if (c->opt[x] == n) at = x;
        if (IS("text")) { char *t = node_text(n); *v = vstr(S(J, t)); free(t); return 1; }
        if (IS("value")) { *v = attr_val(J, n, k); return 1; }
        if (IS("index")) { *v = num(at); return 1; }
        if (IS("selected")) { *v = boolean(at >= 0 && c->on[at]); return 1; }
        if (IS("defaultSelected")) { *v = boolean(attr(n, "selected") != NULL); return 1; }
        return 0; }
    case H_ELEM: {
        Ctl *c = n->ctl;
        if (!c) return 0;
        if (IS("form")) { *v = n->form ? vobj(node_obj(J, n->form)) : NUL; return 1; }
        if (IS("name")) { *v = attr_val(J, n, k); return 1; }
        if (IS("type")) {
            static const char *const ty[] = {"text","password","checkbox","radio","submit","image","reset","file","hidden","select-one","select-one","textarea","text","button"};
            *v = vstr(S(J, n->tag == T_SELECT && attr(n, "multiple") ? "select-multiple" : ty[c->type])); return 1;
        }
        FN("focus", e_focus) FN("blur", e_blur) FN("select", e_select) FN("click", e_click)
        if (n->tag == T_SELECT) {
            if (IS("length")) { *v = num(c->nopt); return 1; }
            if (IS("selectedIndex")) { int at = -1; for (int x = c->nopt - 1; x >= 0; x--) if (c->on[x]) at = x; *v = num(at); return 1; }
            if (IS("options")) { Obj *l = array(J); for (int x = 0; x < c->nopt; x++) arr_put(J, l, x, vobj(node_obj(J, c->opt[x]))); own_put(J, l, S(J, "selectedIndex"), getv(J, vobj(o), S(J, "selectedIndex")), 1); *v = vobj(l); return 1; }
            if (i >= 0 && i < c->nopt) { *v = vobj(node_obj(J, c->opt[i])); return 1; }
            return 0;
        }
        if (IS("checked")) { *v = boolean(c->checked); return 1; }
        if (IS("defaultChecked")) { *v = boolean(attr(n, "checked") != NULL); return 1; }
        if (IS("defaultValue")) { *v = n->tag == T_TEXTAREA ? vstr(S(J, n->first ? n->first->text : "")) : attr_val(J, n, "value"); return 1; }
        if (IS("value")) {
            if (c->type == C_FILE) { *v = vstr(S(J, "")); return 1; }          /* a page is not told where files live */
            if (c->type == C_CHECKBOX || c->type == C_RADIO) *v = attr(n, "value") ? attr_val(J, n, "value") : vstr(S(J, "on"));
            else if (c->type == C_SUBMIT || c->type == C_RESET || c->type == C_BUTTON) *v = attr_val(J, n, "value");
            else *v = vstr(str_new(J, c->e.b ? c->e.b : "", (size_t)c->e.len));
            return 1;
        }
        return 0; }
    }
    return 0;
}
static int host_put(Js *J, Obj *o, const char *k, Val v) {
    Node *n = o->node; Doc *d = J->doc;
    switch (o->cls) {
    case H_WINDOW:
        if (IS("status")) { host_status(cs(J, v)); return 1; }
        if (IS("defaultStatus")) { char *s = cs(J, v); free(J->defstatus); J->defstatus = strdup(s); host_status(s); return 1; }
        if (IS("location")) { open_url(J, cs(J, v)); return 1; }
        if (IS("name")) { char *s = cs(J, v); free(J->name); J->name = strdup(s); return 1; }
        return IS("document") || IS("window") || IS("self") || IS("navigator") || IS("history") || IS("top") || IS("parent");
    case H_DOC:
        if (IS("location")) { open_url(J, cs(J, v)); return 1; }
        for (size_t c = 0; c < sizeof colors / sizeof *colors; c++) if (IS(colors[c].js)) { set_attr(d, d->body, colors[c].at, cs(J, v)); host_changed(1); return 1; }
        return IS("title") || IS("cookie") || IS("forms") || IS("links") || IS("images") || IS("anchors");
    case H_LOC: {
        int ok; Val old = url_part(J, d->url, k, &ok);
        if (!ok) return 0;
        char *s = cs(J, v);
        if (IS("href")) { open_url(J, s); return 1; }
        if (IS("hash")) { Str *t = cat(J, S(J, *s == '#' ? "" : "#"), S(J, s)); open_url(J, flat(J, t)); return 1; }
        if (IS("search")) { Str *t = cat(J, cat(J, url_part(J, d->url, "pathname", &ok).s, S(J, *s == '?' ? "" : "?")), S(J, s)); open_url(J, flat(J, t)); return 1; }
        if (IS("pathname")) open_url(J, s);
        (void)old;
        return 1; }
    case H_FORM:
        if (IS("action") || IS("method") || IS("target")) { set_attr(d, n, k, cs(J, v)); return 1; }
        if (IS("encoding")) { set_attr(d, n, "enctype", cs(J, v)); return 1; }
        return IS("elements") || IS("length") || IS("name");
    case H_IMAGE:
        if (IS("src")) { char *s = cs(J, v); const char *was = attr(n, "src"); if (!was || strcmp(was, s)) { set_attr(d, n, "src", s); n->img = NULL; host_changed(2); } return 1; }
        return IS("width") || IS("height") || IS("border") || IS("complete") || IS("name");
    case H_LINK: if (IS("href")) { set_attr(d, n, "href", cs(J, v)); return 1; } return 0;
    case H_OPTION: {
        Ctl *c = n->parent ? n->parent->ctl : NULL;
        if (IS("selected")) {
            for (int x = 0; c && x < c->nopt; x++) if (c->opt[x] == n) { int on = truth(J, v); if (on && !attr(n->parent, "multiple")) memset(c->on, 0, (size_t)c->nopt); c->on[x] = (unsigned char)on; if (on) c->sel = x; }
            host_changed(0); return 1;
        }
        if (IS("value")) { set_attr(d, n, k, cs(J, v)); return 1; }
        if (IS("text")) {
            Str *s = tostr(J, v); flat(J, s);
            if (n->first && n->first->tag == T_TEXT) { n->first->text = astrdup(&d->a, s->p, (size_t)s->len); n->first->len = s->len; n->first->next = NULL; n->last = n->first; host_changed(1); }
            return 1;
        }
        return IS("index"); }
    case H_ELEM: {
        Ctl *c = n->ctl;
        if (!c) return 0;
        if (IS("value")) {
            Str *s = tostr(J, v); flat(J, s);
            if (c->type == C_FILE || n->tag == T_SELECT) return 1;
            if (c->type == C_CHECKBOX || c->type == C_RADIO) set_attr(d, n, "value", s->p);
            else if (c->type == C_SUBMIT || c->type == C_RESET || c->type == C_BUTTON) { const char *was = attr(n, "value"); if (!was || strcmp(was, s->p)) { set_attr(d, n, "value", s->p); host_changed(1); } }
            else { int m = c->e.max; c->e.max = 0; edit_set(&c->e, s->p, s->len); c->e.max = m; host_changed(0); }
            return 1;
        }
        if (IS("checked")) {
            int on = truth(J, v);
            if (on && c->type == C_RADIO && attr(n, "name")) for (Node *x = d->root; x; x = node_next(x, d->root))
                if (x->ctl && x->ctl->type == C_RADIO && x->form == n->form && attr(x, "name") && !strcmp(attr(x, "name"), attr(n, "name"))) x->ctl->checked = 0;
            c->checked = on; host_changed(0); return 1;
        }
        if (IS("selectedIndex") && n->tag == T_SELECT) {
            int x = toint(J, v);
            if (c->nopt) memset(c->on, 0, (size_t)c->nopt);
            c->sel = x >= 0 && x < c->nopt ? x : -1; if (c->sel >= 0) c->on[x] = 1;
            host_changed(0); return 1;
        }
        return IS("form") || IS("type") || IS("options") || IS("length") || IS("name"); }
    }
    return 0;
}

/* ---------- entry points ---------- */
static void setup(Js *J) {
    J->p_obj = obj_new(J, O_PLAIN, NULL);
#define PROTO(f, c) J->f = obj_new(J, c, J->p_obj)
    PROTO(p_func, O_PLAIN); PROTO(p_arr, O_PLAIN); PROTO(p_str, O_PLAIN); PROTO(p_num, O_PLAIN); PROTO(p_bool, O_PLAIN); PROTO(p_date, O_PLAIN);
    J->win = obj_new(J, H_WINDOW, J->p_obj); J->document = obj_new(J, H_DOC, J->p_obj); J->loc = obj_new(J, H_LOC, J->p_obj);
    J->hist = obj_new(J, H_HIST, J->p_obj); J->nav = obj_new(J, H_NAV, J->p_obj);
    typedef struct { const char *n; Native f; } Fn;
#define DEFS(o, ...) { static const Fn t[] = {__VA_ARGS__}; for (size_t i = 0; i < sizeof t / sizeof *t; i++) def(J, o, t[i].n, t[i].f); }
    DEFS(J->p_obj, {"toString", n_obj_str}, {"valueOf", n_self})
    DEFS(J->p_func, {"toString", n_func_str})
    DEFS(J->p_arr, {"join", a_join}, {"reverse", a_reverse}, {"sort", a_sort}, {"toString", a_tostr})
    DEFS(J->p_num, {"toString", n_prim_str}, {"valueOf", n_prim})
    DEFS(J->p_bool, {"toString", n_prim_str}, {"valueOf", n_prim})
    DEFS(J->p_str, {"toString", n_prim_str}, {"valueOf", n_prim}, {"charAt", s_charat}, {"charCodeAt", s_code}, {"indexOf", s_indexof}, {"lastIndexOf", s_lastindexof},
        {"substring", s_substring}, {"toUpperCase", s_upper}, {"toLowerCase", s_lower}, {"split", s_split}, {"anchor", s_anchor}, {"link", s_link}, {"fontcolor", s_color}, {"fontsize", s_size},
        {"big", s_big}, {"blink", s_blink}, {"bold", s_bold}, {"fixed", s_fixed}, {"italics", s_italics}, {"small", s_small}, {"strike", s_strike}, {"sub", s_sub}, {"sup", s_sup})
    DEFS(J->p_date, {"toString", d_str}, {"valueOf", d_time}, {"getTime", d_time}, {"setTime", d_settime}, {"toGMTString", d_gmt}, {"toLocaleString", d_locale}, {"getTimezoneOffset", d_zone},
        {"getDate", d_date}, {"getDay", d_day}, {"getHours", d_hours}, {"getMinutes", d_minutes}, {"getMonth", d_month}, {"getSeconds", d_seconds}, {"getYear", d_year}, {"getFullYear", d_fullyear},
        {"setDate", d_setdate}, {"setHours", d_sethours}, {"setMinutes", d_setminutes}, {"setMonth", d_setmonth}, {"setSeconds", d_setseconds}, {"setYear", d_setyear})
    DEFS(J->win, {"eval", n_eval}, {"parseInt", n_parseint}, {"parseFloat", n_parsefloat}, {"isNaN", n_isnan}, {"escape", n_escape}, {"unescape", n_unescape},
        {"Object", n_obj}, {"Function", n_func}, {"Array", n_array}, {"String", n_string}, {"Number", n_number}, {"Boolean", n_boolean}, {"Date", n_date}, {"Image", n_image},
        {"alert", w_alert}, {"confirm", w_confirm}, {"prompt", w_prompt}, {"setTimeout", w_timeout}, {"clearTimeout", w_cleartimeout}, {"open", w_open}, {"close", w_none}, {"focus", w_none}, {"blur", w_none}, {"scroll", w_scroll})
    DEFS(J->document, {"write", d_write}, {"writeln", d_writeln}, {"open", d_open}, {"clear", d_open}, {"close", w_none})
    DEFS(J->loc, {"reload", l_reload}, {"replace", l_replace}, {"toString", l_str})
    DEFS(J->hist, {"go", h_go}, {"back", h_back}, {"forward", h_forward})
    DEFS(J->nav, {"javaEnabled", n_yes})
    static const struct { const char *k, *v; } nv[] = {{"appName","Wilbur"},{"appCodeName","Wilbur"},{"appVersion","1.0 (Macintosh)"},{"userAgent","Wilbur/1.0 (Macintosh)"}};
    for (int i = 0; i < 4; i++) own_put(J, J->nav, S(J, nv[i].k), vstr(S(J, nv[i].v)), 0);
    Obj *protos[] = {J->p_obj, J->p_func, J->p_arr, J->p_str, J->p_num, J->p_bool, J->p_date};
    static const char *const ctor[] = {"Object", "Function", "Array", "String", "Number", "Boolean", "Date"};
    for (int i = 0; i < 7; i++) { Val f; lookup(J, J->win, S(J, ctor[i]), &f); own_put(J, f.o, S(J, "prototype"), vobj(protos[i]), 1); own_put(J, protos[i], S(J, "constructor"), f, 1); }
    Val f; lookup(J, J->win, S(J, "Date"), &f); def(J, f.o, "parse", d_parse); def(J, f.o, "UTC", d_utc);
    lookup(J, J->win, S(J, "String"), &f); def(J, f.o, "fromCharCode", s_from);
    Obj *m = obj_new(J, O_PLAIN, J->p_obj); own_put(J, J->win, S(J, "Math"), vobj(m), 1);
    DEFS(m, {"abs", m_abs}, {"acos", m_acos}, {"asin", m_asin}, {"atan", m_atan}, {"atan2", m_atan2}, {"ceil", m_ceil}, {"cos", m_cos}, {"exp", m_exp}, {"floor", m_floor}, {"log", m_log}, {"max", m_max},
        {"min", m_min}, {"pow", m_pow}, {"random", m_random}, {"round", m_round}, {"sin", m_sin}, {"sqrt", m_sqrt}, {"tan", m_tan})
    static const struct { const char *k; double v; } mc[] = {{"E",M_E},{"LN2",M_LN2},{"LN10",M_LN10},{"LOG2E",M_LOG2E},{"LOG10E",M_LOG10E},{"PI",M_PI},{"SQRT1_2",M_SQRT1_2},{"SQRT2",M_SQRT2}};
    for (int i = 0; i < 8; i++) own_put(J, m, S(J, mc[i].k), num(mc[i].v), 1);
}
Js *js_new(Doc *d) {
    Js *J = calloc(1, sizeof *J);
    J->doc = d; J->loading = 1; J->steps = MAX_STEPS;
    if (setjmp(J->jb)) abort();                           /* cannot happen: set-up is small */
    setup(J);
    return J;
}
void js_free(Js *J) {
    if (!J) return;
    for (Hdr *h = J->all, *n; h; h = n) { n = h->next; gc_free(J, h); }
    for (Timer *t = J->timers, *n; t; t = n) { n = t->next; free(t); }
    afree(&J->ast); free(J->out); free(J->name); free(J->defstatus); free(J);
}
void js_loaded(Js *J) { if (J) J->loading = 0; }
int js_busy(Js *J) { return J && J->live; }
int js_waiting(Js *J) { return J && J->timers && !J->dead; }
char *js_error(Js *J) { return J && *J->err ? J->err : NULL; }

/* Runs code or calls a function under the limits. *ret, if wanted, is good until the next run. */
static int guarded(Js *J, const char *src, int len, Val fn, Node *node, Val *ret, int handler) {
    if (J->live || J->dead) return 0;
    J->live = 1; J->steps = MAX_STEPS; J->depth = 0; J->line = 1;
    volatile int ok = 0;                                 /* kept when an error jumps back */
    if (!setjmp(J->jb)) {
        Scope *sc = scope_new(J, J->win, NULL, 0); Val v = UNDEF, self = vobj(J->win);
        if (node && node != J->doc->body) {               /* a handler sees its element, form and document first */
            self = vobj(node_obj(J, node));
            sc = scope_new(J, J->document, sc, 1);
            if (node->form && node->form != node) sc = scope_new(J, node_obj(J, node->form), sc, 1);
            sc = scope_new(J, self.o, sc, 1);
        }
        if (isfunc(fn)) v = call(J, fn.o, self, NULL, 0, 0);
        else {
            Ast *p = compile(J, src, len, handler);
            Env E = {sc, J->win, self};
            if (handler == 1) { E.act = obj_new(J, O_PLAIN, NULL); E.sc = scope_new(J, E.act, sc, 0); }
            if (handler == 2) { declare(J, &E, p); for (Ast *q = p->a; q; q = q->next) { if (q->k == A_EXPR) v = eval(J, &E, q->a); else if (exec(J, &E, q)) break; else v = UNDEF; } }
            else v = run_prog(J, &E, p);
        }
        if (ret) *ret = v;
        ok = 1;
    } else host_script_error(J->err);
    J->live = 0;
    if (J->mem > MAX_MEM / 8 || J->timer_id % 64 == 63) { if (ret) ret->t == V_STR || ret->t == V_OBJ ? (void)0 : collect(J); else collect(J); }
    return ok;
}
static char *take(Js *J) {
    if (!J->writing) return NULL;
    char *s = J->out ? J->out : calloc(1, 1);
    J->out = NULL; J->nout = J->cout = 0; J->writing = 0;
    return s;
}
char *js_script(Js *J, const char *src, int len) { guarded(J, src, len, UNDEF, NULL, NULL, 0); return take(J); }
char *js_written(Js *J) { return J ? take(J) : NULL; }
/* Returns 0 if the page's handler said no. */
int js_event(Js *J, Node *n, const char *name) {
    if (!J || J->live || J->dead || !n) return 1;
    Obj *o = n == J->doc->body ? J->win : n->js; Val f = UNDEF, r = UNDEF;
    if (o) for (int i = 0; i < o->np; i++) if (!strcmp(o->pr[i].k->p, name)) f = o->pr[i].v;
    const char *src = attr(n, name);
    if (!isfunc(f) && !src) return 1;
    guarded(J, src, src ? (int)strlen(src) : 0, f, n, &r, 1);
    if (!strcmp(name, "onmouseover")) return !(r.t == V_BOOL && r.n != 0);       /* true means: the status line is mine */
    return !(r.t == V_BOOL && r.n == 0);
}
/* javascript: links; the value of the last expression becomes a page, unless there is none. */
char *js_url(Js *J, const char *code) {
    Val r = UNDEF;
    if (!J || !guarded(J, code, (int)strlen(code), UNDEF, NULL, &r, 2)) return NULL;
    char *w = take(J);
    if (w) return w;
    return r.t == V_STR ? strdup(r.s->p ? r.s->p : "") : r.t == V_NUM || r.t == V_BOOL ? strdup(flat(J, tostr(J, r))) : NULL;
}
int js_tick(Js *J, double now) {
    int ran = 0;
    if (!J || J->live || J->dead) return 0;
    for (int last = J->timer_id; ; ran = 1) {
        Timer **p = &J->timers, *t;
        while (*p && ((*p)->due > now || (*p)->id > last)) p = &(*p)->next;
        if (!(t = *p)) return ran;
        *p = t->next;
        Val c = t->code; free(t);
        if (c.t == V_STR) { char *s = strndup(flat(J, c.s), (size_t)c.s->len); guarded(J, s, (int)strlen(s), UNDEF, NULL, NULL, 0); free(s); }
        else guarded(J, NULL, 0, c, NULL, NULL, 0);
        if (J->dead || J->writing) return 1;
    }
}
