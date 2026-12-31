/* A small Java virtual machine, enough for the applets of 1996.
 *
 * Class files come from the network and are not verified beforehand. Instead
 * every value carries a tag with its type, and each instruction checks the tags,
 * the stack, the locals and the constants it uses. A bad class can therefore
 * only fail; it cannot reach the browser's own memory.
 *
 * Threads are not system threads: each is a stack of frames, and applet_tick
 * lets them run for a limited number of instructions. An applet that never
 * stops costs time but does not freeze the browser. The class library is
 * written in Java (java/lib) and kept in src/javalib.bin; what it cannot do by
 * itself is in the natives at the end of this file. */
#include "wilbur.h"
#include <math.h>
#include <stdio.h>
#include <time.h>

__asm__(".section __TEXT,__const\n .globl _javalib, _javalib_end\n"
        "_javalib: .incbin \"src/javalib.bin\"\n_javalib_end: .byte 0\n .text\n");
extern const uint8_t javalib[], javalib_end[];

enum { HEAP = 64 << 20, SLOTS = 24000, FRAMES = 800, THREADS = 64, CLASSES = 400, BUDGET = 1000000, SLICE = 10000, QUEUE = 64, SIDE = 2000 };
enum { O_OBJ, O_STR, O_ARR, O_GFX, O_IMG, O_CLS };
enum { A_STATIC = 8, A_FINAL = 16, A_SYNC = 32, A_NATIVE = 0x100, A_INTERFACE = 0x200, A_ABSTRACT = 0x400 };

typedef struct Class Class; typedef struct Obj Obj; typedef struct Thread Thread; typedef struct Method Method;
/* t: I F J D, A reference, R return address, x upper half of a J or D, 0 nothing */
typedef struct { char t; union { int32_t i; float f; int64_t j; double d; Obj *a; }; } Val;
struct Obj {
    Obj *next; Class *cls;
    Thread *owner; int count;            /* its monitor */
    uint8_t kind, mark; char et; int len; uint32_t hash;
    size_t size;
    void *nat;                           /* canvas, picture, class or characters */
    void *data;                          /* array elements, characters */
    Val f[];
};
typedef struct { uint8_t tag; uint16_t a, b; char *s; Val v; void *res; Class *on; char *args; char ret; } Const;
typedef struct { char *name, *desc; Class *cls; int stat, slot; char t; } Field;
typedef int (*Native)(struct Applet *, Thread *, Val *, Val *);
struct Method {
    char *name, *desc, *args; char ret; int flags, nslots;
    Class *cls; int maxst, maxloc; const uint8_t *code; uint32_t ncode;
    Class **acls;                        /* classes of the arguments, for natives */
    int nex; struct { uint16_t from, to, at, type; } *ex;
    Native fn;
};
struct Class {
    char *name; Class *super, *next; int flags, lib, kind, init; Thread *by;
    int ncp; Const *cp; int nif; Class **ifs;
    int nf; Field *fl; int nm; Method *me; int nslots; Val *tmpl, *stat; int nstat;
    char et; Class *elem; Obj *mirror;
    Class **all; int nall;               /* itself and everything it extends or implements */
};
typedef struct { Method *m; uint32_t pc, ip; Val *loc, *st; int sp; Obj *lock; } Frame;
struct Thread {
    Obj *obj; Frame *fr; int nf; Val *slot; int used;
    double wake; int susp, intr, waiting, saved; Obj *on;
};
typedef struct Gfx { Obj *im; int ox, oy, cx, cy, cw, ch; uint32_t rgb; int size, flags; } Gfx;
typedef struct Pic { void *canvas; Image *im; int w, h, state; } Pic;
typedef struct File { char *name; uint8_t *data; size_t n; int state, stalled; struct File *next; } File;   /* 0 loading 1 here 2 missing */
typedef struct Str { char *s; struct Str *next; } Str;

typedef struct Applet {
    struct Applet *next; int serial; Doc *doc; Node *node;
    char *base, *name; int w, h, started, dead, dirty, touched;
    Arena a; Str *names[512];
    Class *classes; int nclass;
    Obj *heap, *exc, *screen; size_t bytes, limit;
    Obj **intern; int nintern, cintern;
    Thread *th[THREADS]; int nth;        /* th[0] handles events */
    File *files; int again, yield, swap, serials, gets, nfiles, nobj, cost;
    Method *pushm; Obj *pusho;
    struct { int id, x, y, key, mods, clicks; } q[QUEUE]; int nq;
    char *fault;
} VM;
static VM *live; static int serials;

/* ---------- memory ---------- */
static void pic_free(Pic *p) { if (!p) return; if (p->canvas) pf_canvas_free(p->canvas); if (p->im) pf_image_free(p->im); free(p); }
static void obj_free(Obj *o) {
    if (o->kind == O_IMG) pic_free(o->nat);
    else if (o->kind != O_CLS) free(o->nat);
    free(o);
}
typedef struct { Obj **p; int n, cap; } Marks;
static void mark(Marks *k, Obj *o) {
    if (!o || o->mark) return;
    o->mark = 1;
    if (k->n == k->cap) k->p = realloc(k->p, sizeof *k->p * (size_t)(k->cap = k->cap ? k->cap * 2 : 256));
    k->p[k->n++] = o;
}
static void collect(VM *vm) {
    Marks k = {0};
    mark(&k, vm->exc); mark(&k, vm->screen); mark(&k, vm->pusho);
    for (int i = 0; i < vm->cintern; i++) mark(&k, vm->intern[i]);
    for (Class *c = vm->classes; c; c = c->next) {
        mark(&k, c->mirror);
        for (int i = 0; i < c->nstat; i++) if (c->stat[i].t == 'A') mark(&k, c->stat[i].a);
    }
    for (int i = 0; i < vm->nth; i++) {
        Thread *t = vm->th[i];
        mark(&k, t->obj); mark(&k, t->on);
        for (int j = 0; j < t->nf; j++) {
            Frame *f = &t->fr[j];
            mark(&k, f->lock);
            for (Val *v = f->loc; v < f->st + f->sp; v++) if (v->t == 'A') mark(&k, v->a);
        }
    }
    while (k.n) {
        Obj *o = k.p[--k.n];
        if (o->kind == O_ARR) { if (o->et == 'A') for (int i = 0; i < o->len; i++) mark(&k, ((Obj **)o->data)[i]); }
        else for (int i = 0; i < o->cls->nslots; i++) if (o->f[i].t == 'A') mark(&k, o->f[i].a);
        if (o->kind == O_GFX && o->nat) mark(&k, ((Gfx *)o->nat)->im);
    }
    free(k.p);
    for (Obj **p = &vm->heap, *o; (o = *p); ) if (o->mark) { o->mark = 0; p = &o->next; } else { *p = o->next; vm->bytes -= o->size; vm->nobj--; obj_free(o); }
    vm->cost += vm->nobj / 40;
    vm->limit = vm->bytes * 2 < 4 << 20 ? 4 << 20 : vm->bytes * 2;
    if (vm->limit > HEAP * 3 / 4) vm->limit = vm->bytes + (HEAP - vm->bytes) / 2;
}
static int throw_(VM *vm, const char *cls, const char *msg);
static int charge(VM *vm, Obj *o, size_t n) {
    if (n > HEAP || vm->bytes + n > HEAP) return throw_(vm, "java/lang/OutOfMemoryError", NULL);
    vm->bytes += n; vm->cost += (int)(n / 256); if (o) o->size += n;
    return 1;
}
static Obj *obj_raw(VM *vm, Class *c, int kind, size_t extra, int force) {
    size_t n = sizeof(Obj) + extra;
    if (!force && !charge(vm, NULL, n)) return NULL;
    if (force) vm->bytes += n;
    Obj *o = calloc(1, n);
    o->cls = c; o->kind = (uint8_t)kind; o->size = n; o->hash = (uint32_t)++vm->serials * 2654435761u >> 4;
    o->next = vm->heap; vm->heap = o; vm->nobj++;
    vm->cost += (int)(extra / 256);
    return o;
}
static Obj *obj_new(VM *vm, Class *c, int force) {
    Obj *o = obj_raw(vm, c, c->kind, sizeof(Val) * (size_t)c->nslots, force);
    if (o && c->nslots) memcpy(o->f, c->tmpl, sizeof(Val) * (size_t)c->nslots);
    return o;
}
static int esize(char t) { return t == 'B' || t == 'Z' ? 1 : t == 'C' || t == 'S' ? 2 : t == 'I' || t == 'F' ? 4 : 8; }
static Class *find_class(VM *, const char *);
static Obj *arr_new(VM *vm, Class *c, int n) {
    if (n < 0) { throw_(vm, "java/lang/NegativeArraySizeException", NULL); return NULL; }
    if ((size_t)n > HEAP / (size_t)esize(c->et)) { throw_(vm, "java/lang/OutOfMemoryError", NULL); return NULL; }
    Obj *o = obj_raw(vm, c, O_ARR, (size_t)n * (size_t)esize(c->et), 0);
    if (o) { o->et = c->et; o->len = n; o->data = o->f; }
    return o;
}
static Obj *str_new(VM *vm, const uint16_t *s, int n) {
    Class *c = find_class(vm, "java/lang/String");
    Obj *o = obj_raw(vm, c, O_STR, (size_t)n * 2, 0);
    if (!o) return NULL;
    o->len = n; o->data = o->f;
    if (n && s) memcpy(o->data, s, (size_t)n * 2);
    return o;
}
/* text from the browser (UTF-8) and from class files, which also use surrogates */
static Obj *str_u8(VM *vm, const char *s, size_t len) {
    uint16_t *b = malloc(len * 2 + 2); int n = 0;
    const char *e = s + len;
    while (s < e) {
        const uint8_t *p = (const uint8_t *)s;
        if (*p < 0x80) { b[n++] = *p; s++; }
        else if ((*p & 0xe0) == 0xc0 && s + 1 < e) { b[n++] = (uint16_t)((p[0] & 31) << 6 | (p[1] & 63)); s += 2; }
        else if ((*p & 0xf0) == 0xe0 && s + 2 < e) { b[n++] = (uint16_t)((p[0] & 15) << 12 | (p[1] & 63) << 6 | (p[2] & 63)); s += 3; }
        else { uint32_t c = u8_dec(&s, e); if (c > 0x10ffff) c = 0xfffd; if (c >= 0x10000) { c -= 0x10000; b[n++] = (uint16_t)(0xd800 | c >> 10); b[n++] = (uint16_t)(0xdc00 | (c & 1023)); } else b[n++] = (uint16_t)c; }
    }
    Obj *o = str_new(vm, b, n);
    free(b);
    return o;
}
static char *str_c(Obj *o) {
    char *b = malloc((size_t)(o ? o->len : 0) * 3 + 5); int n = 0;
    uint16_t *s = o ? o->data : NULL;
    for (int i = 0; o && s && i < o->len; i++) {
        uint32_t c = s[i];
        if (c >= 0xd800 && c < 0xdc00 && i + 1 < o->len && (s[i+1] & 0xfc00) == 0xdc00) c = 0x10000 + ((c & 1023) << 10 | (s[++i] & 1023));
        else if (c >= 0xd800 && c < 0xe000) c = 0xfffd;
        if (c) n += u8_enc(c, b + n);
    }
    b[n] = 0;
    return b;
}
static Obj *intern(VM *vm, Obj *o) {
    if ((vm->nintern + 1) * 2 > vm->cintern) {
        int old = vm->cintern; Obj **p = vm->intern;
        vm->intern = calloc((size_t)(vm->cintern = old ? old * 2 : 256), sizeof *p); vm->nintern = 0;
        for (int i = 0; i < old; i++) if (p[i]) intern(vm, p[i]);
        free(p);
    }
    uint32_t h = 7;
    for (int i = 0; i < o->len; i++) h = h * 31 + ((uint16_t *)o->data)[i];
    for (h %= (uint32_t)vm->cintern; vm->intern[h]; h = (h + 1) % (uint32_t)vm->cintern)
        if (vm->intern[h]->len == o->len && !memcmp(vm->intern[h]->data, o->data, (size_t)o->len * 2)) return vm->intern[h];
    vm->nintern++;
    return vm->intern[h] = o;
}

/* ---------- names: one copy of each, so that they compare as pointers ---------- */
static char *name(VM *vm, const char *s, size_t n) {
    uint32_t h = 5381;
    for (size_t i = 0; i < n; i++) h = h * 33 + (uint8_t)s[i];
    Str **p = &vm->names[h % 512];
    for (Str *x = *p; x; x = x->next) if (strlen(x->s) == n && !memcmp(x->s, s, n)) return x->s;
    Str *x = aalloc(&vm->a, sizeof *x);
    x->s = astrdup(&vm->a, s, n); x->next = *p; *p = x;
    vm->bytes += n + 64;                 /* names stay until the page is left */
    return x->s;
}
#define NAME(s) name(vm, s, strlen(s))

static int subclass(Class *c, Class *of) {
    if (c == of) return 1;
    if (c->elem && of->elem) return c->elem->et && !c->elem->name[1] ? 0 : subclass(c->elem, of->elem);
    if (c->elem) c = c->super;
    for (int i = 0; i < c->nall; i++) if (c->all[i] == of) return 1;
    return 0;
}
static void list_all(VM *vm, Class *c) {
    int n = 1, k = 0;
    if (c->super) n += c->super->nall;
    for (int i = 0; i < c->nif; i++) n += c->ifs[i]->nall;
    Class **v = malloc(sizeof *v * (size_t)n);
    v[k++] = c;
    for (int i = -1; i < c->nif; i++) {
        Class *s = i < 0 ? c->super : c->ifs[i];
        for (int j = 0; s && j < s->nall; j++) { int q = 0; while (q < k && v[q] != s->all[j]) q++; if (q == k) v[k++] = s->all[j]; }
    }
    c->all = aalloc(&vm->a, sizeof *v * (size_t)k); memcpy(c->all, v, sizeof *v * (size_t)k); c->nall = k;
    free(v);
}
static Field *find_field(Class *c, const char *n, const char *d, int stat) {
    for (int k = 0; k < c->nall; k++) {
        Class *x = c->all[k];
        for (int i = 0; i < x->nf; i++) if (x->fl[i].name == n && x->fl[i].desc == d && x->fl[i].stat == stat) return &x->fl[i];
    }
    return NULL;
}
static Method *find_method(Class *c, const char *n, const char *d) {
    for (; c; c = c->super) for (int i = 0; i < c->nm; i++) if (c->me[i].name == n && c->me[i].desc == d) return &c->me[i];
    return NULL;
}

/* ---------- exceptions ---------- */
static int throw_(VM *vm, const char *cls, const char *msg) {
    Class *c = find_class(vm, cls);
    if (!c) { fprintf(stderr, "jvm: no %s: %s\n", cls, msg ? msg : ""); abort(); }      /* javalib.bin is damaged */
    vm->again = 0;
    Obj *o = obj_new(vm, c, 1);
    vm->exc = o;
    if (msg) {
        Field *f = find_field(c, NAME("message"), NAME("Ljava/lang/String;"), 0);
        Obj *s = vm->bytes < HEAP ? str_u8(vm, msg, strlen(msg)) : NULL;
        vm->exc = o;
        for (int i = 0; s && i < s->len; i++) if (((uint16_t *)s->data)[i] == '/' && strncmp(msg, "/ ", 2)) ((uint16_t *)s->data)[i] = '.';
        if (f && s) o->f[f->slot].a = s;
    }
    return 0;
}
static int throw_n(VM *vm, const char *cls, int n) { char b[16]; snprintf(b, sizeof b, "%d", n); return throw_(vm, cls, b); }
#define NPE() throw_(vm, "java/lang/NullPointerException", NULL)

/* ---------- class files ---------- */
typedef struct { const uint8_t *p, *e; int bad; } Rd;
static uint32_t rd(Rd *r, int n) {
    uint32_t v = 0;
    if (r->e - r->p < n) { r->bad = 1; r->p = r->e; return 0; }
    while (n--) v = v << 8 | *r->p++;
    return v;
}
/* the type at *d, as a tag; moves *d past it */
static char type1(const char **d) {
    const char *s = *d; int dim = 0;
    while (*s == '[') { s++; if (++dim > 255) return 0; }
    char c = *s;
    if (c == 'L') { s = strchr(s, ';'); if (!s) return 0; }
    else if (!c || !strchr("BCDFIJSZ", c)) return 0;
    *d = s + 1;
    return dim || c == 'L' ? 'A' : strchr("DFJ", c) ? c : 'I';
}
/* (IJLa;)V becomes args "IJA" and ret 'V' */
static int signature(VM *vm, const char *d, char **args, char *ret) {
    char b[256]; int n = 0;
    if (*d++ != '(') return 0;
    while (*d != ')') { if (n > 254 || !(b[n] = type1(&d))) return 0; n++; }
    d++;
    if (*d == 'V' && !d[1]) *ret = 'V';
    else if (!(*ret = type1(&d)) || *d) return 0;
    *args = astrdup(&vm->a, b, (size_t)n);
    return 1;
}
static int slots(const char *args) { int n = 0; for (; *args; args++) n += *args == 'J' || *args == 'D' ? 2 : 1; return n; }
static Val zero(char t) { Val v; memset(&v, 0, sizeof v); v.t = t; return v; }

static Native native(const char *cls, const char *name);
static void want(VM *, const char *);

static char *text_of(Class *c, uint32_t i) { return i && (int)i < c->ncp && c->cp[i].tag == 1 ? c->cp[i].s : NULL; }
static char *class_of(Class *c, uint32_t i) { return i && (int)i < c->ncp && c->cp[i].tag == 7 ? c->cp[i].s : NULL; }
#define UTF(i) text_of(c, i)
#define CLS(i) class_of(c, i)

/* NULL with vm->again set: not here yet; NULL with vm->exc set: failed */
static Class *load(VM *vm, char *nm, const uint8_t *data, size_t len, int lib) {
    Rd r = {data, data + len, 0};
    Class *c = aalloc(&vm->a, sizeof *c);
    memset(c, 0, sizeof *c);
    if (rd(&r, 4) != 0xcafebabe) goto bad;
    rd(&r, 4);
    c->ncp = (int)rd(&r, 2); c->lib = lib;
    c->cp = aalloc(&vm->a, sizeof(Const) * (size_t)(c->ncp + 1));
    memset(c->cp, 0, sizeof(Const) * (size_t)(c->ncp + 1));
    for (int i = 1; i < c->ncp && !r.bad; i++) {
        Const *k = &c->cp[i];
        switch (k->tag = (uint8_t)rd(&r, 1)) {
        case 1: { uint32_t n = rd(&r, 2); if ((size_t)(r.e - r.p) < n || memchr(r.p, 0, n)) goto bad; k->s = name(vm, (const char *)r.p, n); r.p += n; break; }
        case 3: k->v = zero('I'); k->v.i = (int32_t)rd(&r, 4); break;
        case 4: { uint32_t u = rd(&r, 4); k->v = zero('F'); memcpy(&k->v.f, &u, 4); break; }
        case 5: case 6: { uint64_t u = (uint64_t)rd(&r, 4) << 32; u |= rd(&r, 4); k->v = zero(k->tag == 5 ? 'J' : 'D'); memcpy(&k->v.j, &u, 8); i++; break; }
        case 7: case 8: case 16: case 19: case 20: k->a = (uint16_t)rd(&r, 2); break;
        case 9: case 10: case 11: case 12: case 17: case 18: k->a = (uint16_t)rd(&r, 2); k->b = (uint16_t)rd(&r, 2); break;
        case 15: rd(&r, 3); break;
        default: goto bad;
        }
    }
    for (int i = 1; i < c->ncp; i++) if (c->cp[i].tag == 7 && !(c->cp[i].s = UTF(c->cp[i].a))) goto bad;
    c->flags = (int)rd(&r, 2);
    uint32_t self = rd(&r, 2), sup = rd(&r, 2);
    if (CLS(self) != nm) goto bad;
    c->name = nm;
    if (sup) {
        if (!CLS(sup) || CLS(sup) == nm) goto bad;
        if (!(c->super = find_class(vm, CLS(sup)))) return NULL;
        if (c->super->flags & (A_FINAL | A_INTERFACE) || c->super->elem) goto bad;
        c->kind = c->super->kind;
    } else if (!lib) goto bad;
    if (lib) c->kind = !strcmp(nm, "java/lang/String") ? O_STR : !strcmp(nm, "java/lang/Class") ? O_CLS : !strcmp(nm, "java/awt/Graphics") ? O_GFX : !strcmp(nm, "java/awt/Image") ? O_IMG : c->kind;
    c->nif = (int)rd(&r, 2);
    if (r.bad || c->nif > 64) goto bad;
    c->ifs = aalloc(&vm->a, sizeof(Class *) * (size_t)(c->nif + 1));
    for (int i = 0; i < c->nif; i++) {
        char *s = CLS(rd(&r, 2));
        if (!s) goto bad;
        if (!(c->ifs[i] = find_class(vm, s))) return NULL;
        if (!(c->ifs[i]->flags & A_INTERFACE)) goto bad;
    }
    c->nf = (int)rd(&r, 2);
    if (r.bad || c->nf * 8 > r.e - r.p) goto bad;
    c->fl = aalloc(&vm->a, sizeof(Field) * (size_t)(c->nf + 1));
    int base = c->super ? c->super->nslots : 0;
    c->nslots = base;
    c->tmpl = aalloc(&vm->a, sizeof(Val) * (size_t)(base + c->nf + 1));
    c->stat = aalloc(&vm->a, sizeof(Val) * (size_t)(c->nf + 1));
    if (base) memcpy(c->tmpl, c->super->tmpl, sizeof(Val) * (size_t)base);
    if (c->nslots + c->nf > 20000) goto bad;
    for (int i = 0; i < c->nf; i++) {
        Field *f = &c->fl[i];
        f->stat = (rd(&r, 2) & A_STATIC) != 0; f->cls = c;
        uint32_t n = rd(&r, 2), d = rd(&r, 2), na = rd(&r, 2);
        f->name = UTF(n); f->desc = UTF(d);
        const char *p = f->desc;
        if (!f->name || !p || !(f->t = type1(&p)) || *p) goto bad;
        f->slot = f->stat ? c->nstat++ : c->nslots++;
        Val *v = f->stat ? &c->stat[f->slot] : &c->tmpl[f->slot];
        *v = zero(f->t);
        while (na-- && !r.bad) {
            char *an = UTF(rd(&r, 2)); uint32_t al = rd(&r, 4);
            if ((size_t)(r.e - r.p) < al) goto bad;
            if (an && !strcmp(an, "ConstantValue") && al == 2 && f->stat) {
                uint32_t k = (uint32_t)(r.p[0] << 8 | r.p[1]);
                if (k && (int)k < c->ncp) {
                    if (c->cp[k].tag >= 3 && c->cp[k].tag <= 6 && c->cp[k].v.t == f->t) *v = c->cp[k].v;
                    if (c->cp[k].tag == 8 && f->t == 'A' && UTF(c->cp[k].a) && !strcmp(f->desc, "Ljava/lang/String;")) {
                        Obj *o = str_u8(vm, UTF(c->cp[k].a), strlen(UTF(c->cp[k].a)));
                        if (!o) return NULL;
                        v->a = intern(vm, o);
                    }
                }
            }
            r.p += al;
        }
    }
    c->nm = (int)rd(&r, 2);
    if (r.bad || c->nm * 8 > r.e - r.p) goto bad;
    c->me = aalloc(&vm->a, sizeof(Method) * (size_t)(c->nm + 1));
    memset(c->me, 0, sizeof(Method) * (size_t)(c->nm + 1));
    for (int i = 0; i < c->nm; i++) {
        Method *m = &c->me[i];
        m->flags = (int)rd(&r, 2); m->cls = c;
        uint32_t n = rd(&r, 2), d = rd(&r, 2), na = rd(&r, 2);
        m->name = UTF(n); m->desc = UTF(d);
        if (!m->name || !m->desc || !signature(vm, m->desc, &m->args, &m->ret)) goto bad;
        m->nslots = slots(m->args) + !(m->flags & A_STATIC);
        if (m->flags & A_NATIVE && lib) m->fn = native(nm, m->name);
        while (na-- && !r.bad) {
            char *an = UTF(rd(&r, 2)); uint32_t al = rd(&r, 4);
            if ((size_t)(r.e - r.p) < al) goto bad;
            if (an && !strcmp(an, "Code")) {
                Rd q = {r.p, r.p + al, 0};
                m->maxst = (int)rd(&q, 2); m->maxloc = (int)rd(&q, 2); m->ncode = rd(&q, 4);
                if (q.bad || (size_t)(q.e - q.p) < m->ncode || m->ncode > 65535 || m->maxloc < m->nslots) goto bad;
                m->code = q.p; q.p += m->ncode;
                m->nex = (int)rd(&q, 2);
                if (q.bad || m->nex * 8 > q.e - q.p) goto bad;
                m->ex = aalloc(&vm->a, sizeof *m->ex * (size_t)(m->nex + 1));
                for (int k = 0; k < m->nex; k++) {
                    m->ex[k].from = (uint16_t)rd(&q, 2); m->ex[k].to = (uint16_t)rd(&q, 2);
                    m->ex[k].at = (uint16_t)rd(&q, 2); m->ex[k].type = (uint16_t)rd(&q, 2);
                }
            }
            r.p += al;
        }
    }
    if (r.bad) goto bad;
    list_all(vm, c);
    vm->bytes += len;
    c->next = vm->classes; vm->classes = c; vm->nclass++;
    return c;
bad:
    if (lib) { fprintf(stderr, "jvm: bad %s\n", nm); abort(); }
    throw_(vm, "java/lang/ClassFormatError", nm);
    return NULL;
}
static Class *find_class(VM *vm, const char *s) {
    static int depth;
    char *nm = NAME(s);
    Class *c;
    for (c = vm->classes; c; c = c->next) if (c->name == nm) return c;
    if (depth > 40 || vm->nclass >= CLASSES) { throw_(vm, "java/lang/ClassFormatError", s); return NULL; }
    if (*s == '[') {
        const char *d = s;
        if (!type1(&d) || *d) { throw_(vm, "java/lang/ClassFormatError", s); return NULL; }
        c = aalloc(&vm->a, sizeof *c); memset(c, 0, sizeof *c);
        c->name = nm; c->lib = 1; c->init = 2; c->kind = O_ARR; c->flags = A_FINAL;
        c->et = s[1] == 'L' || s[1] == '[' ? 'A' : s[1];
        if (!(c->super = find_class(vm, "java/lang/Object"))) return NULL;
        depth++;
        if (s[1] == '[') c->elem = find_class(vm, s + 1);
        else if (s[1] == 'L') { char *e = astrdup(&vm->a, s + 2, strlen(s) - 3); c->elem = find_class(vm, e); }
        else { c->elem = aalloc(&vm->a, sizeof *c); memset(c->elem, 0, sizeof *c); c->elem->name = NAME(s + 1); c->elem->et = s[1]; }
        depth--;
        if (!c->elem) return NULL;
        c->next = vm->classes; vm->classes = c; vm->nclass++;
        return c;
    }
    for (const uint8_t *p = javalib; p < javalib_end; ) {
        size_t n = p[0], len = (size_t)p[1] << 16 | (size_t)p[2] << 8 | p[3];
        if (strlen(s) == n && !memcmp(p + 4, s, n)) { depth++; c = load(vm, nm, p + 4 + n, len, 1); depth--; return c; }
        p += 4 + n + len;
    }
    if (strncmp(s, "java/", 5) && vm->nfiles < CLASSES) {
        File *f;
        for (f = vm->files; f; f = f->next) if (f->name == nm) break;
        if (!f) { want(vm, nm); for (f = vm->files; f && f->name != nm; f = f->next) ; }
        if (f && f->state == 0) { vm->again = 1; return NULL; }
        if (f && f->state == 1) {
            if (f->stalled) for (File *o = vm->files; o; o = o->next) if (!o->state) { vm->again = 1; return NULL; }
            depth++; c = load(vm, nm, f->data, f->n, 0); depth--;
            if (!c && vm->again) f->stalled = 1;     /* waits for a class it extends */
            else f->state = 2;
            return c;
        }
    }
    throw_(vm, "java/lang/NoClassDefFoundError", s);
    return NULL;
}

/* ---------- running ---------- */
static int push_frame(VM *vm, Thread *t, Method *m, const Val *args) {
    int need = m->maxloc + m->maxst;
    if (!m->code) return throw_(vm, m->flags & A_NATIVE ? "java/lang/UnsatisfiedLinkError" : "java/lang/AbstractMethodError", m->name);
    if (t->nf == FRAMES || t->used + need > SLOTS) return throw_(vm, "java/lang/StackOverflowError", NULL);
    Frame *f = &t->fr[t->nf++];
    f->m = m; f->pc = f->ip = 0; f->sp = 0; f->lock = NULL;
    f->loc = t->slot + t->used; f->st = f->loc + m->maxloc;
    t->used += need;
    if (m->nslots) memcpy(f->loc, args, sizeof(Val) * (size_t)m->nslots);
    for (int i = m->nslots; i < m->maxloc; i++) f->loc[i].t = 0;
    return 1;
}
static int lock(Thread *t, Obj *o) {
    if (o->owner && o->owner != t) return 0;
    o->owner = t; o->count++;
    return 1;
}
static void unlock(Thread *t, Obj *o) { if (o && o->owner == t && --o->count == 0) o->owner = NULL; }
static void pop_frame(Thread *t) {
    Frame *f = &t->fr[--t->nf];
    unlock(t, f->lock);
    if (f->m->name[0] == '<' && f->m->name[1] == 'c' && f->m->cls->init == 1) f->m->cls->init = 2;
    t->used -= f->m->maxloc + f->m->maxst;
}
static void unlock_all(VM *vm, Thread *t) {
    vm->cost += vm->nobj / 40;
    for (Obj *o = vm->heap; o; o = o->next) if (o->owner == t) { o->owner = NULL; o->count = 0; }
    for (Class *c = vm->classes; c; c = c->next) if (c->init == 1 && c->by == t) c->init = 2;
}
static void end_thread(VM *vm, Thread *t) { t->nf = t->used = 0; t->on = NULL; t->waiting = 0; unlock_all(vm, t); }

/* 1: ready; 0: a frame was pushed, or another thread is at it: try again later */
static int initialized(VM *vm, Thread *t, Class *c) {
    if (c->init == 2 || (c->init == 1 && c->by == t)) return 1;
    if (c->init == 1) { vm->again = 1; return 0; }
    if (c->super && !initialized(vm, t, c->super)) return 0;
    Method *m = NULL;
    for (int i = 0; i < c->nm; i++) if (!strcmp(c->me[i].name, "<clinit>") && !strcmp(c->me[i].desc, "()V") && c->me[i].flags & A_STATIC && c->me[i].code) m = &c->me[i];
    if (!m) { c->init = 2; return 1; }
    if (push_frame(vm, t, m, NULL)) { c->init = 1; c->by = t; vm->swap = 1; }
    return 0;
}
static Const *constant(Class *c, uint32_t i) { return i && (int)i < c->ncp ? &c->cp[i] : NULL; }
static Class *class_at(VM *vm, Class *c, uint32_t i) {
    Const *k = constant(c, i);
    if (!k || k->tag != 7) { throw_(vm, "java/lang/VerifyError", "bad constant"); return NULL; }
    if (!k->res) k->res = find_class(vm, k->s);
    return k->res;
}
/* the class, name and type of a field or method constant */
static int member(VM *vm, Class *c, Const *k, Class **on, char **n, char **d) {
    Const *nt = constant(c, k->b), *a, *b;
    if (!nt || nt->tag != 12 || !(a = constant(c, nt->a)) || !(b = constant(c, nt->b)) || a->tag != 1 || b->tag != 1) return throw_(vm, "java/lang/VerifyError", "bad constant");
    *n = a->s; *d = b->s;
    return (*on = class_at(vm, c, k->a)) != NULL;
}
static Field *field_at(VM *vm, Class *c, uint32_t i, int stat) {
    Const *k = constant(c, i); Class *on; char *n, *d;
    if (!k || k->tag != 9) { throw_(vm, "java/lang/VerifyError", "bad constant"); return NULL; }
    if (k->res && ((Field *)k->res)->stat == stat) return k->res;
    if (!member(vm, c, k, &on, &n, &d)) return NULL;
    Field *f = find_field(on, n, d, stat);
    if (!f) throw_(vm, "java/lang/NoSuchFieldError", n);
    return k->res = f;
}
static int store_ok(Obj *arr, Obj *v) { return !v || !arr->cls->elem || subclass(v->cls, arr->cls->elem); }
static Obj *mirror(VM *vm, Class *c) {
    if (!c->mirror) { c->mirror = obj_new(vm, find_class(vm, "java/lang/Class"), 1); c->mirror->nat = c; }
    return c->mirror;
}
/* natives trust the kinds of their arguments, so these are checked here */
static int args_ok(VM *vm, Method *m, Val *a) {
    const char *d = m->desc + 1;
    if (!m->acls) { size_t n = sizeof(Class *) * (strlen(m->args) + 1); m->acls = aalloc(&vm->a, n); memset(m->acls, 0, n); }
    if (!(m->flags & A_STATIC)) { if (a->a) vm->cost += a->a->len / 16; a++; }
    for (const char *p = m->args; *p; p++) {
        const char *s = d;
        type1(&d);
        if (*p == 'A' && a->a) {
            Class *c = m->acls[p - m->args];
            if (!c) {
                char *n = *s == 'L' ? name(vm, s + 1, (size_t)(d - s - 2)) : name(vm, s, (size_t)(d - s));
                c = m->acls[p - m->args] = find_class(vm, n);
            }
            vm->cost += a->a->len / 16;
            if (!c || !subclass(a->a->cls, c) || (a->a->kind == O_STR && !a->a->data)) return throw_(vm, "java/lang/VerifyError", m->name);
        }
        a += *p == 'J' || *p == 'D' ? 2 : 1;
    }
    return 1;
}
static Obj *multi(VM *vm, Class *c, const int *dim, int n) {
    Obj *o = arr_new(vm, c, dim[0]);
    if (o && n > 1) for (int i = 0; i < o->len; i++) if (!(((Obj **)o->data)[i] = multi(vm, c->elem, dim + 1, n - 1))) return NULL;
    return o;
}
static int32_t d2i(double d) { return d != d ? 0 : d >= 2147483647.0 ? INT32_MAX : d <= -2147483648.0 ? INT32_MIN : (int32_t)d; }
static int64_t d2l(double d) { return d != d ? 0 : d >= 9223372036854775807.0 ? INT64_MAX : d <= -9223372036854775808.0 ? INT64_MIN : (int64_t)d; }

/* gives back what is left of the budget */
static int run(VM *vm, Thread *t, int budget) {
    Frame *f; Method *m; const uint8_t *code; Val *st, *loc; int sp; uint32_t pc, ip = 0; int op;
#define LOAD() (f = &t->fr[t->nf - 1], m = f->m, code = m->code, st = f->st, loc = f->loc, sp = f->sp, pc = f->pc)
#define SAVE() (f->sp = sp, f->pc = pc, f->ip = ip)
#define BAD(why) do { msg = why; goto bad; } while (0)
#define ROOM(n) do { if (sp + (n) > m->maxst) BAD("stack"); } while (0)
#define HAS(k, T) (sp >= (k) && st[sp - (k)].t == (T))
#define WIDE(T) (sp >= 2 && st[sp-1].t == 'x' && st[sp-2].t == (T))
#define PUSH(T, F, X) do { ROOM(1); st[sp].F = (X); st[sp++].t = T; } while (0)
#define PUSH2(T, F, X) do { ROOM(2); st[sp].F = (X); st[sp].t = T; st[sp+1].t = 'x'; sp += 2; } while (0)
#define CODE(n) do { if (m->ncode - pc < (uint32_t)(n)) BAD("code"); } while (0)
#define U1() (code[pc++])
#define U2() (pc += 2, (uint32_t)(code[pc-2] << 8 | code[pc-1]))
#define S4(p) ((int32_t)((uint32_t)code[p] << 24 | (uint32_t)code[(p)+1] << 16 | (uint32_t)code[(p)+2] << 8 | code[(p)+3]))
#define JUMP(d) do { int64_t to_ = (int64_t)ip + (d); if (to_ < 0 || to_ >= m->ncode) BAD("jump"); pc = (uint32_t)to_; } while (0)
#define FAIL() goto fail
#define THROW(c, s) do { throw_(vm, c, s); FAIL(); } while (0)
    const char *msg;
    if (!t->nf) return budget;
    LOAD();
    if (t->intr) { t->intr = 0; ip = f->ip; throw_(vm, "java/lang/InterruptedException", NULL); goto fail; }
    for (;;) {
        budget -= 1 + vm->cost; vm->cost = 0;
        if (budget < 0) { SAVE(); return budget; }
        if (vm->bytes > vm->limit) { SAVE(); collect(vm); }
        ip = pc;
        if (pc >= m->ncode) BAD("code");
        op = U1();
        switch (op) {
        case 0: break;
        case 1: PUSH('A', a, NULL); break;
        case 2: case 3: case 4: case 5: case 6: case 7: case 8: PUSH('I', i, op - 3); break;
        case 9: case 10: PUSH2('J', j, op - 9); break;
        case 11: case 12: case 13: PUSH('F', f, (float)(op - 11)); break;
        case 14: case 15: PUSH2('D', d, op - 14); break;
        case 16: CODE(1); PUSH('I', i, (int8_t)U1()); break;
        case 17: CODE(2); PUSH('I', i, (int16_t)U2()); break;
        case 18: case 19: case 20: {
            CODE(op == 18 ? 1 : 2);
            uint32_t i = op == 18 ? U1() : U2();
            Const *k = constant(m->cls, i);
            if (!k) BAD("constant");
            if (k->tag == 3 || k->tag == 4) { ROOM(1); st[sp++] = k->v; }
            else if (k->tag == 5 || k->tag == 6) { ROOM(2); st[sp] = k->v; st[sp+1].t = 'x'; sp += 2; }
            else if (k->tag == 8) {
                if (!k->res) {
                    Const *u = constant(m->cls, k->a);
                    if (!u || u->tag != 1) BAD("constant");
                    Obj *o = str_u8(vm, u->s, strlen(u->s));
                    if (!o) FAIL();
                    k->res = intern(vm, o);
                }
                PUSH('A', a, k->res);
            } else if (k->tag == 7) { Class *c = class_at(vm, m->cls, i); if (!c) FAIL(); PUSH('A', a, mirror(vm, c)); }
            else BAD("constant");
            break; }
#define LOADL(n, T) do { uint32_t n_ = (n); if (n_ >= (uint32_t)m->maxloc || loc[n_].t != (T)) BAD("local"); \
            if ((T) == 'J' || (T) == 'D') { ROOM(2); st[sp] = loc[n_]; st[sp+1].t = 'x'; sp += 2; } else { ROOM(1); st[sp++] = loc[n_]; } } while (0)
#define STOREL(n, T) do { uint32_t n_ = (n); if ((T) == 'J' || (T) == 'D') { if (n_ + 1 >= (uint32_t)m->maxloc || !WIDE(T)) BAD("local"); sp -= 2; loc[n_] = st[sp]; loc[n_+1].t = 'x'; } \
            else { if (n_ >= (uint32_t)m->maxloc || !(HAS(1, T) || ((T) == 'A' && HAS(1, 'R')))) BAD("local"); loc[n_] = st[--sp]; } } while (0)
        case 21: case 22: case 23: case 24: case 25: CODE(1); { uint32_t n = U1(); LOADL(n, "IJFDA"[op - 21]); } break;
        case 26: case 27: case 28: case 29: LOADL(op - 26, 'I'); break;
        case 30: case 31: case 32: case 33: LOADL(op - 30, 'J'); break;
        case 34: case 35: case 36: case 37: LOADL(op - 34, 'F'); break;
        case 38: case 39: case 40: case 41: LOADL(op - 38, 'D'); break;
        case 42: case 43: case 44: case 45: LOADL(op - 42, 'A'); break;
#define INDEX(at, k) Obj *arr = st[at].a; int idx = st[(at)+1].i; \
            if (!arr) { NPE(); FAIL(); } if (arr->kind != O_ARR || !strchr(k, arr->et)) BAD("array"); \
            if (idx < 0 || idx >= arr->len) { throw_n(vm, "java/lang/ArrayIndexOutOfBoundsException", idx); FAIL(); }
        case 46: case 47: case 48: case 49: case 50: case 51: case 52: case 53: {
            static const char *k[] = {"I","J","F","D","A","BZ","C","S"};
            if (!HAS(1, 'I') || !HAS(2, 'A')) BAD("array");
            INDEX(sp - 2, k[op - 46]);
            sp -= 2;
            switch (arr->et) {
            case 'I': PUSH('I', i, ((int32_t *)arr->data)[idx]); break;
            case 'J': PUSH2('J', j, ((int64_t *)arr->data)[idx]); break;
            case 'F': PUSH('F', f, ((float *)arr->data)[idx]); break;
            case 'D': PUSH2('D', d, ((double *)arr->data)[idx]); break;
            case 'A': PUSH('A', a, ((Obj **)arr->data)[idx]); break;
            case 'C': PUSH('I', i, ((uint16_t *)arr->data)[idx]); break;
            case 'S': PUSH('I', i, ((int16_t *)arr->data)[idx]); break;
            default: PUSH('I', i, ((int8_t *)arr->data)[idx]);
            }
            break; }
        case 54: case 55: case 56: case 57: case 58: CODE(1); { uint32_t n = U1(); STOREL(n, "IJFDA"[op - 54]); } break;
        case 59: case 60: case 61: case 62: STOREL(op - 59, 'I'); break;
        case 63: case 64: case 65: case 66: STOREL(op - 63, 'J'); break;
        case 67: case 68: case 69: case 70: STOREL(op - 67, 'F'); break;
        case 71: case 72: case 73: case 74: STOREL(op - 71, 'D'); break;
        case 75: case 76: case 77: case 78: STOREL(op - 75, 'A'); break;
        case 79: case 80: case 81: case 82: case 83: case 84: case 85: case 86: {
            static const char *k[] = {"I","J","F","D","A","BZ","C","S"};
            int w = op == 80 || op == 82 ? 2 : 1; char T = "IJFDAIII"[op - 79];
            if (!(w == 2 ? WIDE(T) : HAS(1, T)) || !HAS(w + 1, 'I') || !HAS(w + 2, 'A')) BAD("array");
            Val v = st[sp - w];
            INDEX(sp - w - 2, k[op - 79]);
            switch (arr->et) {
            case 'I': ((int32_t *)arr->data)[idx] = v.i; break;
            case 'J': ((int64_t *)arr->data)[idx] = v.j; break;
            case 'F': ((float *)arr->data)[idx] = v.f; break;
            case 'D': ((double *)arr->data)[idx] = v.d; break;
            case 'A': if (!store_ok(arr, v.a)) THROW("java/lang/ArrayStoreException", v.a->cls->name); ((Obj **)arr->data)[idx] = v.a; break;
            case 'C': case 'S': ((uint16_t *)arr->data)[idx] = (uint16_t)v.i; break;
            case 'Z': ((int8_t *)arr->data)[idx] = v.i & 1; break;
            default: ((int8_t *)arr->data)[idx] = (int8_t)v.i;
            }
            sp -= w + 2;
            break; }
        case 87: if (sp < 1) BAD("stack"); sp--; break;
        case 88: if (sp < 2) BAD("stack"); sp -= 2; break;
        case 89: case 90: case 91: case 92: case 93: case 94: {   /* dup n values under k more */
            int n = op < 92 ? 1 : 2, k = (op - 89) % 3;
            if (sp < n + k) BAD("stack");
            ROOM(n);
            memmove(st + sp - k, st + sp - n - k, sizeof(Val) * (size_t)(n + k));
            memcpy(st + sp - n - k, st + sp, sizeof(Val) * (size_t)n);
            sp += n;
            break; }
        case 95: { if (sp < 2) BAD("stack"); Val v = st[sp-1]; st[sp-1] = st[sp-2]; st[sp-2] = v; break; }
        case 96: case 100: case 104: case 108: case 112: case 126: case 128: case 130: {
            if (!HAS(1, 'I') || !HAS(2, 'I')) BAD("int");
            int32_t b = st[sp-1].i, a = st[sp-2].i; uint32_t ua = (uint32_t)a, ub = (uint32_t)b;
            if ((op == 108 || op == 112) && !b) THROW("java/lang/ArithmeticException", "/ by zero");
            st[--sp - 1].i = op == 96 ? (int32_t)(ua + ub) : op == 100 ? (int32_t)(ua - ub) : op == 104 ? (int32_t)(ua * ub) :
                op == 108 ? (int32_t)((int64_t)a / b) : op == 112 ? (int32_t)((int64_t)a % b) : op == 126 ? a & b : op == 128 ? a | b : a ^ b;
            break; }
        case 97: case 101: case 105: case 109: case 113: case 127: case 129: case 131: {
            if (!WIDE('J') || !HAS(4, 'J') || !HAS(3, 'x')) BAD("long");
            int64_t b = st[sp-2].j, a = st[sp-4].j; uint64_t ua = (uint64_t)a, ub = (uint64_t)b;
            if ((op == 109 || op == 113) && !b) THROW("java/lang/ArithmeticException", "/ by zero");
            sp -= 2;
            st[sp-2].j = op == 97 ? (int64_t)(ua + ub) : op == 101 ? (int64_t)(ua - ub) : op == 105 ? (int64_t)(ua * ub) :
                op == 109 ? (b == -1 ? (int64_t)(0 - ua) : a / b) : op == 113 ? (b == -1 ? 0 : a % b) : op == 127 ? a & b : op == 129 ? a | b : a ^ b;
            break; }
        case 98: case 102: case 106: case 110: case 114: {
            if (!HAS(1, 'F') || !HAS(2, 'F')) BAD("float");
            float b = st[sp-1].f, a = st[sp-2].f;
            st[--sp - 1].f = op == 98 ? a + b : op == 102 ? a - b : op == 106 ? a * b : op == 110 ? a / b : fmodf(a, b);
            break; }
        case 99: case 103: case 107: case 111: case 115: {
            if (!WIDE('D') || !HAS(4, 'D') || !HAS(3, 'x')) BAD("double");
            double b = st[sp-2].d, a = st[sp-4].d;
            sp -= 2;
            st[sp-2].d = op == 99 ? a + b : op == 103 ? a - b : op == 107 ? a * b : op == 111 ? a / b : fmod(a, b);
            break; }
        case 116: if (!HAS(1, 'I')) BAD("int"); st[sp-1].i = (int32_t)(0 - (uint32_t)st[sp-1].i); break;
        case 117: if (!WIDE('J')) BAD("long"); st[sp-2].j = (int64_t)(0 - (uint64_t)st[sp-2].j); break;
        case 118: if (!HAS(1, 'F')) BAD("float"); st[sp-1].f = -st[sp-1].f; break;
        case 119: if (!WIDE('D')) BAD("double"); st[sp-2].d = -st[sp-2].d; break;
        case 120: case 122: case 124: {
            if (!HAS(1, 'I') || !HAS(2, 'I')) BAD("int");
            int s = st[sp-1].i & 31; int32_t a = st[sp-2].i;
            st[--sp - 1].i = op == 120 ? (int32_t)((uint32_t)a << s) : op == 122 ? a >> s : (int32_t)((uint32_t)a >> s);
            break; }
        case 121: case 123: case 125: {
            if (!HAS(1, 'I') || !HAS(2, 'x') || !HAS(3, 'J')) BAD("long");
            int s = st[sp-1].i & 63; int64_t a = st[sp-3].j;
            sp--;
            st[sp-2].j = op == 121 ? (int64_t)((uint64_t)a << s) : op == 123 ? a >> s : (int64_t)((uint64_t)a >> s);
            break; }
        case 132: { CODE(2); uint32_t n = U1(); int d = (int8_t)U1(); if (n >= (uint32_t)m->maxloc || loc[n].t != 'I') BAD("local"); loc[n].i = (int32_t)((uint32_t)loc[n].i + (uint32_t)d); break; }
        case 133: case 134: case 135: { if (!HAS(1, 'I')) BAD("int"); int32_t a = st[--sp].i; if (op == 133) PUSH2('J', j, a); else if (op == 134) PUSH('F', f, (float)a); else PUSH2('D', d, a); break; }
        case 136: case 137: case 138: { if (!WIDE('J')) BAD("long"); int64_t a = st[sp -= 2].j; if (op == 136) PUSH('I', i, (int32_t)a); else if (op == 137) PUSH('F', f, (float)a); else PUSH2('D', d, (double)a); break; }
        case 139: case 140: case 141: { if (!HAS(1, 'F')) BAD("float"); float a = st[--sp].f; if (op == 139) PUSH('I', i, d2i(a)); else if (op == 140) PUSH2('J', j, d2l(a)); else PUSH2('D', d, a); break; }
        case 142: case 143: case 144: { if (!WIDE('D')) BAD("double"); double a = st[sp -= 2].d; if (op == 142) PUSH('I', i, d2i(a)); else if (op == 143) PUSH2('J', j, d2l(a)); else PUSH('F', f, (float)a); break; }
        case 145: case 146: case 147: { if (!HAS(1, 'I')) BAD("int"); int32_t a = st[sp-1].i; st[sp-1].i = op == 145 ? (int8_t)a : op == 146 ? (uint16_t)a : (int16_t)a; break; }
        case 148: { if (!WIDE('J') || !HAS(4, 'J') || !HAS(3, 'x')) BAD("long"); int64_t b = st[sp-2].j, a = st[sp-4].j; sp -= 4; PUSH('I', i, (a > b) - (a < b)); break; }
        case 149: case 150: { if (!HAS(1, 'F') || !HAS(2, 'F')) BAD("float"); float b = st[sp-1].f, a = st[sp-2].f; sp -= 2; PUSH('I', i, a != a || b != b ? (op == 149 ? -1 : 1) : (a > b) - (a < b)); break; }
        case 151: case 152: { if (!WIDE('D') || !HAS(4, 'D') || !HAS(3, 'x')) BAD("double"); double b = st[sp-2].d, a = st[sp-4].d; sp -= 4; PUSH('I', i, a != a || b != b ? (op == 151 ? -1 : 1) : (a > b) - (a < b)); break; }
        case 153: case 154: case 155: case 156: case 157: case 158: case 159: case 160: case 161: case 162: case 163: case 164: {
            CODE(2); int d = (int16_t)U2(), two = op >= 159; int32_t a, b = 0;
            if (!HAS(1, 'I') || (two && !HAS(2, 'I'))) BAD("int");
            if (two) b = st[--sp].i;
            a = st[--sp].i;
            int yes = 0;
            switch ((op - 153) % 6) { case 0: yes = a == b; break; case 1: yes = a != b; break; case 2: yes = a < b; break; case 3: yes = a >= b; break; case 4: yes = a > b; break; case 5: yes = a <= b; }
            if (yes) JUMP(d);
            break; }
        case 165: case 166: { CODE(2); int d = (int16_t)U2(); if (!HAS(1, 'A') || !HAS(2, 'A')) BAD("reference"); sp -= 2; if ((st[sp].a == st[sp+1].a) == (op == 165)) JUMP(d); break; }
        case 198: case 199: { CODE(2); int d = (int16_t)U2(); if (!HAS(1, 'A')) BAD("reference"); sp--; if (!st[sp].a == (op == 198)) JUMP(d); break; }
        case 167: { CODE(2); int d = (int16_t)U2(); JUMP(d); break; }
        case 200: { CODE(4); int d = S4(pc); JUMP(d); break; }
        case 168: { CODE(2); int d = (int16_t)U2(); PUSH('R', i, (int32_t)pc); JUMP(d); break; }
        case 201: { CODE(4); int d = S4(pc); pc += 4; PUSH('R', i, (int32_t)pc); JUMP(d); break; }
        case 169: { CODE(1); uint32_t n = U1(); if (n >= (uint32_t)m->maxloc || loc[n].t != 'R') BAD("local"); pc = (uint32_t)loc[n].i; break; }
        case 170: case 171: {
            pc = (pc + 3) & ~3u;
            if (pc + 12 > m->ncode || !HAS(1, 'I')) BAD("switch");
            int32_t v = st[--sp].i, d = S4(pc);
            if (op == 170) {
                int32_t lo = S4(pc + 4), hi = S4(pc + 8);
                if (v >= lo && v <= hi) { int64_t at = (int64_t)pc + 12 + ((int64_t)v - lo) * 4; if (at + 4 > m->ncode) BAD("switch"); d = S4(at); }
            } else {
                int32_t n = S4(pc + 4);
                if (n < 0 || (int64_t)pc + 8 + (int64_t)n * 8 > m->ncode) BAD("switch");
                for (int lo = 0, hi = n - 1; lo <= hi; ) { int k = (lo + hi) / 2; int32_t x = S4(pc + 8 + (uint32_t)k * 8); if (x == v) { d = S4(pc + 12 + (uint32_t)k * 8); break; } if (x < v) lo = k + 1; else hi = k - 1; }
            }
            JUMP(d);
            break; }
        case 172: case 173: case 174: case 175: case 176: case 177: {
            char T = "IJFDAV"[op - 172]; int w = T == 'J' || T == 'D' ? 2 : T == 'V' ? 0 : 1; Val v = zero(0);
            if (T != m->ret || (w == 2 ? !WIDE(T) : w && !HAS(1, T))) BAD("return");
            if (w) v = st[sp - w];
            pop_frame(t);
            if (!t->nf) { end_thread(vm, t); return budget; }
            LOAD();
            if (w) { ROOM(w); st[sp] = v; if (w == 2) st[sp+1].t = 'x'; sp += w; }
            break; }
        case 178: case 179: {
            CODE(2); Field *x = field_at(vm, m->cls, U2(), 1);
            if (!x) FAIL();
            if (!initialized(vm, t, x->cls)) FAIL();
            int w = x->t == 'J' || x->t == 'D' ? 2 : 1; Val *v = &x->cls->stat[x->slot];
            if (op == 178) { ROOM(w); st[sp] = *v; if (w == 2) st[sp+1].t = 'x'; sp += w; }
            else { if (w == 2 ? !WIDE(x->t) : !HAS(1, x->t)) BAD("field"); if (x->cls->lib && !m->cls->lib) BAD("field"); sp -= w; *v = st[sp]; }
            break; }
        case 180: case 181: {
            CODE(2); Field *x = field_at(vm, m->cls, U2(), 0);
            if (!x) FAIL();
            int w = x->t == 'J' || x->t == 'D' ? 2 : 1, k = op == 180 ? 1 : w + 1;
            if (!HAS(k, 'A') || (op == 181 && (w == 2 ? !WIDE(x->t) : !HAS(1, x->t)))) BAD("field");
            Obj *o = st[sp - k].a;
            if (!o) { NPE(); FAIL(); }
            if (o->kind == O_ARR || (o->cls != x->cls && !subclass(o->cls, x->cls))) BAD("field");
            if (op == 180) { sp--; ROOM(w); st[sp] = o->f[x->slot]; if (w == 2) st[sp+1].t = 'x'; sp += w; }
            else { o->f[x->slot] = st[sp - w]; sp -= w + 1; }
            break; }
        case 182: case 183: case 184: case 185: {
            CODE(op == 185 ? 4 : 2);
            Const *k = constant(m->cls, U2()); Class *on; char *n, *d; Method *x; Obj *o = NULL;
            if (op == 185) pc += 2;
            if (!k || (k->tag != 10 && k->tag != 11)) BAD("constant");
            if (!k->args) {
                if (!member(vm, m->cls, k, &on, &n, &d)) FAIL();
                if (n[0] == '<' && (op != 183 || strcmp(n, "<init>"))) BAD("call");
                char *a; char rt;
                if (!signature(vm, d, &a, &rt)) BAD("call");
                k->args = a; k->ret = rt; k->v.i = slots(a);
            }
            int ns = k->v.i + (op != 184);
            if (sp < ns) BAD("stack");
            Val *a = st + sp - ns, *v = a;
            if (op != 184) { if (v->t != 'A') BAD("call"); o = v->a; v++; }
            for (const char *p = k->args; *p; p++) { if (v->t != *p) BAD("call"); v++; if (*p == 'J' || *p == 'D') { if (v->t != 'x') BAD("call"); v++; } }
            if (op != 184 && !o) { NPE(); FAIL(); }
            if ((op == 182 || op == 185) && k->on == o->cls && k->res) x = k->res;
            else if ((op == 183 || op == 184) && k->res && !k->on && !(((Method *)k->res)->flags & A_STATIC) == (op == 183)) x = k->res;
            else {
                if (!member(vm, m->cls, k, &on, &n, &d)) FAIL();
                if (op == 183 && !strcmp(n, "<init>")) { x = find_method(on, n, d); if (x && x->cls != on) x = NULL; }
                else x = find_method(op == 183 || op == 184 ? on : o->cls, n, d);
                if (!x || !(x->flags & A_STATIC) != (op != 184)) THROW("java/lang/NoSuchMethodError", n);
                k->res = x; k->on = op == 182 || op == 185 ? o->cls : NULL;
            }
            if (op == 183 && o->cls != x->cls && !subclass(o->cls, x->cls)) BAD("call");
            if (op == 184 && !initialized(vm, t, x->cls)) FAIL();
            Obj *lk = NULL;
            if (x->flags & A_SYNC) {
                lk = o;
                if (!lk) { lk = mirror(vm, x->cls); }
                if (lk->owner && lk->owner != t) { vm->again = 1; FAIL(); }
            }
            if (x->fn) {
                Val r = zero(0);
                if (!args_ok(vm, x, a)) FAIL();
                f->sp = sp; f->ip = ip;
                if (!x->fn(vm, t, a, &r)) FAIL();
                if (!t->nf) return budget;
                sp -= ns;
                if (x->ret != 'V') { int w = x->ret == 'J' || x->ret == 'D' ? 2 : 1; ROOM(w); st[sp] = r; st[sp].t = x->ret; if (w == 2) st[sp+1].t = 'x'; sp += w; }
                SAVE();
                if (vm->pushm) {
                    Val self = zero('A'); self.a = vm->pusho;
                    Method *p = vm->pushm;
                    vm->pushm = NULL; vm->pusho = NULL;
                    if (!push_frame(vm, t, p, &self)) FAIL();
                    LOAD();
                }
                if (vm->yield) { vm->yield = 0; return budget; }
            } else {
                SAVE();
                if (!push_frame(vm, t, x, a)) FAIL();
                f->sp -= ns;
                if (lk) { lock(t, lk); t->fr[t->nf - 1].lock = lk; }
                LOAD();
            }
            break; }
        case 187: {
            CODE(2); Class *c = class_at(vm, m->cls, U2());
            if (!c) FAIL();
            if (!initialized(vm, t, c)) FAIL();
            if (c->flags & (A_ABSTRACT | A_INTERFACE) || c->elem || c->kind == O_CLS) THROW("java/lang/IncompatibleClassChangeError", c->name);
            ROOM(1);
            Obj *o = obj_new(vm, c, 0);
            if (!o) FAIL();
            PUSH('A', a, o);
            break; }
        case 188: case 189: {
            CODE(op == 188 ? 1 : 2);
            char b[600]; Class *c;
            if (op == 188) { int k = U1(); if (k < 4 || k > 11) BAD("array"); snprintf(b, sizeof b, "[%c", "ZCFDBSIJ"[k - 4]); }
            else { Class *e = class_at(vm, m->cls, U2()); if (!e) FAIL(); if (strlen(e->name) > 500) BAD("array"); snprintf(b, sizeof b, e->elem ? "[%s" : "[L%s;", e->name); }
            if (!(c = find_class(vm, b))) FAIL();
            if (!HAS(1, 'I')) BAD("array");
            Obj *o = arr_new(vm, c, st[sp-1].i);
            if (!o) FAIL();
            st[sp-1].a = o; st[sp-1].t = 'A';
            break; }
        case 190: { if (!HAS(1, 'A')) BAD("array"); Obj *o = st[sp-1].a; if (!o) { NPE(); FAIL(); } if (o->kind != O_ARR) BAD("array"); st[sp-1].t = 'I'; st[sp-1].i = o->len; break; }
        case 191: { if (!HAS(1, 'A')) BAD("throw"); Obj *o = st[sp-1].a; if (!o) { NPE(); FAIL(); } if (!subclass(o->cls, find_class(vm, "java/lang/Throwable"))) BAD("throw"); vm->exc = o; FAIL(); }
        case 192: case 193: {
            CODE(2); Class *c = class_at(vm, m->cls, U2());
            if (!c) FAIL();
            if (!HAS(1, 'A')) BAD("cast");
            Obj *o = st[sp-1].a; int is = o && subclass(o->cls, c);
            if (op == 193) { st[sp-1].t = 'I'; st[sp-1].i = is; }
            else if (o && !is) THROW("java/lang/ClassCastException", o->cls->name);
            break; }
        case 194: case 195: {
            if (!HAS(1, 'A')) BAD("monitor");
            Obj *o = st[sp-1].a;
            if (!o) { NPE(); FAIL(); }
            if (op == 194) { if (!lock(t, o)) { vm->again = 1; FAIL(); } } else unlock(t, o);
            sp--;
            break; }
        case 196: {
            CODE(3); op = U1(); uint32_t n = U2();
            if (op == 132) { CODE(2); int d = (int16_t)U2(); if (n >= (uint32_t)m->maxloc || loc[n].t != 'I') BAD("local"); loc[n].i = (int32_t)((uint32_t)loc[n].i + (uint32_t)d); }
            else if (op >= 21 && op <= 25) LOADL(n, "IJFDA"[op - 21]);
            else if (op >= 54 && op <= 58) STOREL(n, "IJFDA"[op - 54]);
            else if (op == 169) { if (n >= (uint32_t)m->maxloc || loc[n].t != 'R') BAD("local"); pc = (uint32_t)loc[n].i; }
            else BAD("wide");
            break; }
        case 197: {
            CODE(3); Class *c = class_at(vm, m->cls, U2()), *e; int n = U1(), dim[8], i;
            if (!c) FAIL();
            if (n < 1 || n > 8 || sp < n) BAD("array");
            for (i = 0, e = c; i < n; i++, e = e->elem) { if (!e || !e->elem || st[sp - n + i].t != 'I') BAD("array"); dim[i] = st[sp - n + i].i; if (dim[i] < 0) THROW("java/lang/NegativeArraySizeException", NULL); }
            Obj *o = multi(vm, c, dim, n);
            if (!o) FAIL();
            sp -= n;
            PUSH('A', a, o);
            break; }
        default: BAD("instruction");
        }
        continue;
    bad: {
            char b[200]; snprintf(b, sizeof b, "%s in %.60s.%.60s", msg, m->cls->name, m->name);
            throw_(vm, "java/lang/VerifyError", b); }
    fail:
        /* a class is still to come, a lock is taken, or an initializer runs first: same instruction again */
        if (vm->swap) { vm->swap = 0; vm->again = 0; f->sp = sp; f->pc = f->ip = ip; LOAD(); continue; }
        if (vm->again) { vm->again = 0; f->sp = sp; f->pc = f->ip = ip; return budget; }
        for (Obj *x = vm->exc; ; ) {
            int k, at = -1;
            for (k = 0; k < m->nex && at < 0; k++) if (ip >= m->ex[k].from && ip < m->ex[k].to && m->ex[k].at < m->ncode) {
                if (m->ex[k].type) {
                    Const *c = constant(m->cls, m->ex[k].type); Class *h = c && c->tag == 7 ? c->res ? c->res : find_class(vm, c->s) : NULL;
                    vm->again = 0; vm->exc = x;
                    if (!h || !subclass(x->cls, h)) continue;
                }
                at = m->ex[k].at;
            }
            if (at >= 0 && m->maxst > 0) { st[0].t = 'A'; st[0].a = x; sp = 1; pc = (uint32_t)at; vm->exc = NULL; break; }
            pop_frame(t);
            if (!t->nf) { end_thread(vm, t); return budget; }     /* vm->exc stays: reported by the caller */
            LOAD(); ip = f->ip;
        }
    }
}

/* ---------- files from the network ---------- */
typedef struct { int serial, picture; char *name; } Want;
static VM *by_serial(int n) { for (VM *v = live; v; v = v->next) if (v->serial == n) return v; return NULL; }
static void came(Reply *r, void *ud) {
    Want *w = ud; VM *vm = by_serial(w->serial);
    int ok = !r->err && r->status < 400 && r->len > 0 && r->len < 8 << 20;
    if (vm && !w->picture) {
        for (File *f = vm->files; f; f = f->next) if (!f->state && !strcmp(f->name, w->name)) {
            f->state = 2;
            if (ok) { f->state = 1; f->data = aalloc(&vm->a, r->len); f->n = r->len; memcpy(f->data, r->data, r->len); }
        }
    } else if (vm) for (Obj *o = vm->heap; o; o = o->next) if (o->kind == O_IMG && (int)o->hash == w->picture && o->nat) {
        Pic *p = o->nat;
        p->state = 2;
        if (ok && (p->im = pf_image_new(r->data, r->len))) {
            p->w = pf_image_w(p->im); p->h = pf_image_h(p->im); p->state = 1;
            size_t n = (size_t)p->w * (size_t)p->h * 4;
            if (n > HEAP / 2 || vm->bytes + n > HEAP) { pf_image_free(p->im); p->im = NULL; p->w = p->h = 0; p->state = 2; }
            else { vm->bytes += n; o->size += n; }
        }
        vm->dirty = 2;
    }
    free(w->name); free(w); reply_free(r);
}
static void get(VM *vm, const char *url, const char *nm, int picture) {
    Want *w = malloc(sizeof *w);
    w->serial = vm->serial; w->picture = picture; w->name = strdup(nm);
    vm->gets++;
    net_get(url, NULL, 0, NULL, came, w);
}
static void want(VM *vm, const char *nm) {
    File *f = aalloc(&vm->a, sizeof *f);
    memset(f, 0, sizeof *f);
    f->name = NAME(nm); vm->nfiles++; f->next = vm->files; vm->files = f; f->state = 2;
    size_t n = strlen(nm), i;
    for (i = 0; i < n; i++) if ((uint8_t)nm[i] <= ' ' || strchr("?#%:\\<>\"", nm[i]) || (nm[i] == '.' && (!i || nm[i-1] == '.' || nm[i-1] == '/'))) return;
    if (!n || n > 200 || *nm == '/') return;
    char *b = malloc(n + 7), *u;
    snprintf(b, n + 7, "%s.class", nm);
    u = url_resolve(vm->base, b);
    if (u && vm->gets < 500 && host_allowed(u)) { f->state = 0; get(vm, u, nm, 0); }
    free(u); free(b);
}
/* an applet may only talk to the server it came from */
static int same_host(const char *a, const char *b) {
    const char *p = strstr(a, "://"), *q = strstr(b, "://");
    if (!p || !q || p - a != q - b || strncasecmp(a, b, (size_t)(p - a))) return 0;
    size_t n = strcspn(p + 3, "/?#"), k = strcspn(q + 3, "/?#");
    return n == k && !strncasecmp(p + 3, q + 3, n);
}

/* ---------- natives ---------- */
#define N(name_) static int name_(VM *vm, Thread *t, Val *a, Val *r)
#define UNUSED (void)vm; (void)t; (void)a; (void)r
#define ARG(k, F) (a[k].F)
N(o_getClass) { UNUSED; r->a = mirror(vm, a[0].a->cls); return 1; }
N(o_hash) { UNUSED; r->i = (int32_t)a[0].a->hash; return 1; }
N(o_clone) {
    UNUSED; Obj *o = a[0].a, *n;
    if (o->kind == O_ARR) { if (!(n = arr_new(vm, o->cls, o->len))) return 0; memcpy(n->data, o->data, (size_t)o->len * (size_t)esize(o->et)); }
    else {
        if (o->kind != O_OBJ || !subclass(o->cls, find_class(vm, "java/lang/Cloneable"))) return throw_(vm, "java/lang/CloneNotSupportedException", o->cls->name);
        if (!(n = obj_new(vm, o->cls, 0))) return 0;
        memcpy(n->f, o->f, sizeof(Val) * (size_t)o->cls->nslots);
    }
    r->a = n;
    return 1;
}
static int notify(VM *vm, Thread *t, Obj *o, int all) {
    if (o->owner != t) return throw_(vm, "java/lang/IllegalMonitorStateException", NULL);
    for (int i = 0; i < vm->nth; i++) if (vm->th[i]->waiting == 1 && vm->th[i]->on == o) { vm->th[i]->waiting = 2; vm->th[i]->wake = 0; if (!all) break; }
    return 1;
}
N(o_notify) { UNUSED; return notify(vm, t, a[0].a, 0); }
N(o_notifyAll) { UNUSED; return notify(vm, t, a[0].a, 1); }
N(o_wait) {
    UNUSED; Obj *o = a[0].a;
    if (!t->waiting) {
        if (o->owner != t) return throw_(vm, "java/lang/IllegalMonitorStateException", NULL);
        t->saved = o->count; o->owner = NULL; o->count = 0;
        t->waiting = 1; t->on = o; t->wake = a[1].j > 0 ? host_now() + (double)a[1].j / 1000 : 1e300;
        vm->again = 1;
        return 0;
    }
    if (o->owner && o->owner != t) { vm->again = 1; return 0; }
    o->owner = t; o->count = t->saved; t->waiting = 0; t->on = NULL; t->wake = 0;
    return 1;
}
N(s_init) {
    UNUSED; Obj *o = a[0].a, *c = a[1].a; int off = a[2].i, n = a[3].i;
    if (!c) return NPE();
    if (o->data || o->kind != O_STR) return throw_(vm, "java/lang/VerifyError", "String");
    if (off < 0 || n < 0 || off > c->len - n) return throw_n(vm, "java/lang/StringIndexOutOfBoundsException", off);
    if (!charge(vm, o, (size_t)n * 2)) return 0;
    o->data = o->nat = malloc((size_t)n * 2 + 2); o->len = n;
    memcpy(o->data, (uint16_t *)c->data + off, (size_t)n * 2);
    return 1;
}
#define SELF() Obj *o = a[0].a; uint16_t *s = o->data; if (!s) return throw_(vm, "java/lang/VerifyError", "String"); (void)s
N(s_length) { UNUSED; r->i = a[0].a->len; return 1; }
N(s_charAt) { UNUSED; SELF(); if (a[1].i < 0 || a[1].i >= o->len) return throw_n(vm, "java/lang/StringIndexOutOfBoundsException", a[1].i); r->i = s[a[1].i]; return 1; }
N(s_substring) {
    UNUSED; SELF(); int i = a[1].i, j = a[2].i;
    if (i < 0 || i > j) return throw_n(vm, "java/lang/StringIndexOutOfBoundsException", i);
    if (j > o->len) return throw_n(vm, "java/lang/StringIndexOutOfBoundsException", j);
    return (r->a = str_new(vm, s + i, j - i)) != NULL;
}
N(s_concat) {
    UNUSED; SELF(); Obj *b = a[1].a;
    if (!b) return NPE();
    if (!(r->a = str_new(vm, NULL, o->len + b->len))) return 0;
    memcpy(r->a->data, s, (size_t)o->len * 2); memcpy((uint16_t *)r->a->data + o->len, b->data, (size_t)b->len * 2);
    return 1;
}
N(s_hash) { UNUSED; SELF(); uint32_t h = 0; for (int i = 0; i < o->len; i++) h = h * 31 + s[i]; r->i = (int32_t)h; return 1; }
N(s_compareTo) {
    UNUSED; SELF(); Obj *b = a[1].a;
    if (!b) return NPE();
    uint16_t *q = b->data;
    for (int i = 0; i < o->len && i < b->len; i++) if (s[i] != q[i]) { r->i = s[i] - q[i]; return 1; }
    r->i = o->len - b->len;
    return 1;
}
N(s_same) { UNUSED; SELF(); Obj *b = a[1].a; r->i = b && b->len == o->len && !memcmp(s, b->data, (size_t)o->len * 2); return 1; }
N(s_intern) { UNUSED; SELF(); r->a = intern(vm, o); return 1; }
N(s_find) { UNUSED; SELF(); r->i = -1; for (int i = a[2].i < 0 ? 0 : a[2].i; i < o->len; i++) if (s[i] == a[1].i) { r->i = i; break; } return 1; }
N(s_search) {
    UNUSED; SELF(); Obj *b = a[1].a;
    if (!b) return NPE();
    r->i = -1;
    for (int i = a[2].i < 0 ? 0 : a[2].i; i <= o->len - b->len; i++) if (!memcmp(s + i, b->data, (size_t)b->len * 2)) { r->i = i; break; }
    return 1;
}
N(s_getChars) {
    UNUSED; SELF(); int i = a[1].i, j = a[2].i, at = a[4].i; Obj *d = a[3].a;
    if (!d) return NPE();
    if (i < 0 || j > o->len || i > j || at < 0 || at > d->len - (j - i)) return throw_n(vm, "java/lang/ArrayIndexOutOfBoundsException", at);
    memcpy((uint16_t *)d->data + at, s + i, (size_t)(j - i) * 2);
    return 1;
}
N(c_getName) {
    UNUSED; Class *c = a[0].a->nat;
    if (!c) return NPE();
    char *b = strdup(c->name);
    for (char *p = b; *p; p++) if (*p == '/') *p = '.';
    r->a = str_u8(vm, b, strlen(b));
    free(b);
    return r->a != NULL;
}
N(c_forName) {
    UNUSED; if (!a[0].a) return NPE();
    char *b = str_c(a[0].a);
    for (char *p = b; *p; p++) if (*p == '.') *p = '/';
    Class *c = find_class(vm, b);
    if (!c && vm->exc && !strcmp(vm->exc->cls->name, "java/lang/NoClassDefFoundError")) throw_(vm, "java/lang/ClassNotFoundException", b);
    free(b);
    if (!c || !initialized(vm, t, c)) return 0;
    r->a = mirror(vm, c);
    return 1;
}
N(c_newInstance) {
    UNUSED; Class *c = a[0].a->nat; Method *m = NULL;
    if (!c) return NPE();
    if (!initialized(vm, t, c)) return 0;
    if (!c->elem && !(c->flags & (A_ABSTRACT | A_INTERFACE)) && c->kind == O_OBJ) m = find_method(c, NAME("<init>"), NAME("()V"));
    if (!m || m->cls != c) return throw_(vm, "java/lang/InstantiationException", c->name);
    if (!(r->a = obj_new(vm, c, 0))) return 0;
    vm->pusho = r->a; vm->pushm = m;
    return 1;
}
N(sys_time) { UNUSED; r->j = (int64_t)(host_time() * 1000); return 1; }
N(sys_arraycopy) {
    UNUSED; Obj *x = a[0].a, *y = a[2].a; int i = a[1].i, j = a[3].i, n = a[4].i;
    if (!x || !y) return NPE();
    if (x->kind != O_ARR || y->kind != O_ARR || x->et != y->et) return throw_(vm, "java/lang/ArrayStoreException", NULL);
    if (i < 0 || j < 0 || n < 0 || i > x->len - n || j > y->len - n) return throw_n(vm, "java/lang/ArrayIndexOutOfBoundsException", n);
    if (x->et == 'A' && !subclass(x->cls, y->cls)) for (int k = 0; k < n; k++) if (!store_ok(y, ((Obj **)x->data)[i + k])) return throw_(vm, "java/lang/ArrayStoreException", NULL);
    size_t w = (size_t)esize(x->et);
    memmove((char *)y->data + (size_t)j * w, (char *)x->data + (size_t)i * w, (size_t)n * w);
    return 1;
}
N(out_write) { UNUSED; char *b = str_c(a[1].a); host_java_print(b); free(b); return 1; }
#define MATH(nm, X) N(nm) { UNUSED; double x = a[0].d; r->d = X; return 1; }
MATH(m_sin, sin(x)) MATH(m_cos, cos(x)) MATH(m_tan, tan(x)) MATH(m_asin, asin(x)) MATH(m_acos, acos(x)) MATH(m_atan, atan(x))
MATH(m_exp, exp(x)) MATH(m_log, log(x)) MATH(m_sqrt, sqrt(x)) MATH(m_floor, floor(x)) MATH(m_ceil, ceil(x)) MATH(m_rint, rint(x))
MATH(m_atan2, atan2(x, a[2].d)) MATH(m_pow, pow(x, a[2].d))
/* the shortest digits that read back as the same number, laid out Java's way */
static int number(VM *vm, double d, int single, Val *r) {
    char b[40], out[60]; int p, n = 0;
    if (d != d || isinf(d)) { const char *s = d != d ? "NaN" : d > 0 ? "Infinity" : "-Infinity"; return (r->a = str_u8(vm, s, strlen(s))) != NULL; }
    if (d == 0) { const char *s = signbit(d) ? "-0.0" : "0.0"; return (r->a = str_u8(vm, s, strlen(s))) != NULL; }
    for (p = 0; p < 17; p++) { snprintf(b, sizeof b, "%.*e", p, d); if (single ? strtof(b, NULL) == (float)d : strtod(b, NULL) == d) break; }
    char dg[20]; int k = 0, e = atoi(strchr(b, 'e') + 1);
    for (char *q = b; *q != 'e'; q++) if (*q >= '0' && *q <= '9') dg[k++] = *q;
    if (d < 0) out[n++] = '-';
    if (e >= -3 && e < 7) {
        if (e < 0) { out[n++] = '0'; out[n++] = '.'; for (int i = -1; i > e; i--) out[n++] = '0'; for (int i = 0; i < k; i++) out[n++] = dg[i]; }
        else { for (int i = 0; i <= e || i <= k - 1 || i == e + 1; i++) { if (i == e + 1) out[n++] = '.'; out[n++] = i < k ? dg[i] : '0'; } }
    } else {
        out[n++] = dg[0]; out[n++] = '.';
        if (k == 1) out[n++] = '0';
        for (int i = 1; i < k; i++) out[n++] = dg[i];
        n += snprintf(out + n, 8, "E%d", e);
    }
    return (r->a = str_u8(vm, out, (size_t)n)) != NULL;
}
N(d_toString) { UNUSED; return number(vm, a[0].d, 0, r); }
N(f_toString) { UNUSED; return number(vm, a[0].f, 1, r); }
N(d_bits) { UNUSED; double d = a[0].d; if (d != d) r->j = 0x7ff8000000000000; else memcpy(&r->j, &d, 8); return 1; }
N(d_from) { UNUSED; int64_t j = a[0].j; memcpy(&r->d, &j, 8); return 1; }
N(d_parse) {
    UNUSED; if (!a[0].a) return NPE();
    char *b = str_c(a[0].a), *e, *s = b + strspn(b, " \t\r\n");
    double d = strtod(s, &e);
    int ok = e != s && !e[strspn(e, " \t\r\n")] && strspn(s, "+-.0123456789eE \t\r\n") == strlen(s);
    if (ok) r->d = d; else throw_(vm, "java/lang/NumberFormatException", b);
    free(b);
    return ok;
}
static Thread *thread_new(VM *vm, Obj *o) {
    Thread *t = calloc(1, sizeof *t);
    t->obj = o; t->fr = calloc(FRAMES, sizeof(Frame)); t->slot = calloc(SLOTS, sizeof(Val));
    return vm->th[vm->nth++] = t;
}
static Thread *thread_of(VM *vm, Obj *o) { for (int i = 0; i < vm->nth; i++) if (vm->th[i]->obj == o) return vm->th[i]; return NULL; }
N(t_start) {
    UNUSED; Obj *o = a[0].a;
    if (thread_of(vm, o)) return throw_(vm, "java/lang/IllegalThreadStateException", NULL);
    if (vm->nth == THREADS) return throw_(vm, "java/lang/OutOfMemoryError", "too many threads");
    Method *m = find_method(o->cls, NAME("run"), NAME("()V"));
    Val v = zero('A'); v.a = o;
    if (!m || m->flags & A_STATIC) return throw_(vm, "java/lang/NoSuchMethodError", "run");
    Thread *n = thread_new(vm, o);
    if (!push_frame(vm, n, m, &v)) return 0;
    if (m->flags & A_SYNC && lock(n, o)) n->fr[0].lock = o;
    return 1;
}
N(t_stop) { UNUSED; Thread *x = thread_of(vm, a[0].a); if (x) end_thread(vm, x); return 1; }
N(t_suspend) { UNUSED; Thread *x = thread_of(vm, a[0].a); if (x) { x->susp = 1; if (x == t) vm->yield = 1; } return 1; }
N(t_resume) { UNUSED; Thread *x = thread_of(vm, a[0].a); if (x) x->susp = 0; return 1; }
N(t_isAlive) { UNUSED; Thread *x = thread_of(vm, a[0].a); r->i = x && (x->nf || x == vm->th[0]); return 1; }
N(t_interrupt) { UNUSED; Thread *x = thread_of(vm, a[0].a); if (x && x != t && x->wake > host_now() && !x->waiting) { x->wake = 0; x->intr = 1; } return 1; }
N(t_current) {
    UNUSED;
    if (!t->obj && !(t->obj = obj_new(vm, find_class(vm, "java/lang/Thread"), 0))) return 0;
    r->a = t->obj;
    return 1;
}
N(t_yield) { UNUSED; vm->yield = 1; return 1; }
N(t_sleep) { UNUSED; t->wake = host_now() + (a[0].j > 0 ? (double)a[0].j : 0) / 1000; vm->yield = 1; return 1; }
N(url_native) {
    UNUSED; char *b = str_c(a[0].a), *s = str_c(a[1].a), *u = *b ? url_resolve(b, s) : NULL;
    r->a = str_u8(vm, u ? u : s, strlen(u ? u : s));
    free(u); free(b); free(s);
    return r->a != NULL;
}
N(date_make) {
    UNUSED; struct tm m = {0};
    m.tm_year = a[0].i; m.tm_mon = a[1].i; m.tm_mday = a[2].i; m.tm_hour = a[3].i; m.tm_min = a[4].i; m.tm_sec = a[5].i; m.tm_isdst = -1;
    r->j = (int64_t)mktime(&m) * 1000;
    return 1;
}
static struct tm when(int64_t ms) { struct tm m = {0}; time_t s = (time_t)(ms / 1000 - (ms % 1000 < 0)); localtime_r(&s, &m); return m; }
N(date_part) {
    UNUSED; struct tm m = when(a[0].j);
    int v[8] = {m.tm_sec, m.tm_min, m.tm_hour, m.tm_mday, m.tm_mon, m.tm_year, m.tm_wday, (int)(-m.tm_gmtoff / 60)};
    r->i = v[a[2].i & 7];
    return 1;
}
N(date_text) { UNUSED; struct tm m = when(a[0].j); char b[64]; size_t n = strftime(b, sizeof b, "%a %b %d %H:%M:%S %Z %Y", &m); return (r->a = str_u8(vm, b, n)) != NULL; }

static Font *font(int size, int flags) { return pf_font((float)(size < 4 ? 4 : size > 200 ? 200 : size), flags & 15); }
N(fm_width) { UNUSED; if (!a[2].a) return NPE(); if (a[2].a->len > 4000) { r->i = a[2].a->len * 8; return 1; } vm->cost += 50 + a[2].a->len * 20; char *b = str_c(a[2].a); r->i = (int)ceilf(pf_width(font(a[0].i, a[1].i), b, (int)strlen(b))); free(b); return 1; }
N(fm_height) { UNUSED; Font *f = font(a[0].i, a[1].i); r->i = (int)ceilf(a[2].i ? pf_descent(f) : pf_ascent(f)); return 1; }
N(im_alloc) {
    UNUSED; Obj *o = a[0].a; int w = a[1].i, h = a[2].i;
    if (o->nat) return 1;
    if (w <= 0 || h <= 0 || w > SIDE || h > SIDE) return throw_(vm, "java/lang/IllegalArgumentException", "image size");
    if (vm->bytes + (size_t)w * (size_t)h * 16 > HEAP) collect(vm);
    if (!charge(vm, o, (size_t)w * (size_t)h * 16)) return 0;
    Pic *p = calloc(1, sizeof *p);
    p->canvas = pf_canvas_new(w, h); p->w = w; p->h = h; p->state = 1;
    o->nat = p;
    return 1;
}
N(im_load) {
    UNUSED; Obj *o = a[0].a;
    if (o->nat) return 1;
    Pic *p = calloc(1, sizeof *p);
    char *u = str_c(a[1].a);
    o->nat = p; p->state = 2;
    o->hash = (uint32_t)++vm->serials; 
    if (vm->gets < 500 && host_allowed(u) && same_host(u, vm->base)) { p->state = 0; get(vm, u, "", (int)o->hash); }
    free(u);
    return 1;
}
N(im_get) { UNUSED; Pic *p = a[0].a->nat; r->i = !p ? (a[1].i ? -1 : 2) : a[1].i == 0 ? p->state : p->state != 1 ? -1 : a[1].i == 1 ? p->w : p->h; return 1; }

/* Drawing. A Graphics is an origin, a clip and a color on a canvas. */
static int far(int v) { return v < -30000 ? -30000 : v > 30000 ? 30000 : v; }
static void cut(Gfx *g, int x, int y, int w, int h) {
    int x2 = g->cx + g->cw, y2 = g->cy + g->ch;
    if (x + w < x2) x2 = x + w;
    if (y + h < y2) y2 = y + h;
    if (x > g->cx) g->cx = x;
    if (y > g->cy) g->cy = y;
    g->cw = x2 > g->cx ? x2 - g->cx : 0; g->ch = y2 > g->cy ? y2 - g->cy : 0;
}
static Gfx *begin(VM *vm, Obj *o) {
    Gfx *g = o->nat;
    if (!g || !g->im || g->cw <= 0 || g->ch <= 0) return NULL;
    if (g->im == vm->screen) vm->touched = 1;
    vm->cost += 100 + g->cw * g->ch / 32;
    pf_canvas_begin(((Pic *)g->im->nat)->canvas);
    pf_clip((float)g->cx, (float)g->cy, (float)g->cw, (float)g->ch);
    return g;
}
static void done(void) { pf_unclip(); pf_canvas_end(); }
N(g_init) {
    UNUSED; Obj *o = a[0].a, *im = a[1].a;
    if (!im) return NPE();
    Pic *p = im->nat;
    if (o->nat || im->kind != O_IMG || o->kind != O_GFX || !p || !p->canvas) return throw_(vm, "java/lang/IllegalArgumentException", "no canvas");
    Gfx *g = o->nat = calloc(1, sizeof *g);
    g->im = im; g->ox = far(a[2].i); g->oy = far(a[3].i); g->cw = p->w; g->ch = p->h; g->size = 12; g->flags = 8;
    cut(g, g->ox, g->oy, far(a[4].i), far(a[5].i));
    return 1;
}
N(g_copy) { UNUSED; Obj *o = a[0].a, *f = a[1].a; if (!f || !f->nat || f->kind != O_GFX || o->kind != O_GFX) return NPE(); if (!o->nat) o->nat = malloc(sizeof(Gfx)); memcpy(o->nat, f->nat, sizeof(Gfx)); return 1; }
#define GFX() Gfx *g = a[0].a->nat; if (!g) return NPE()
#define X_(k) ((float)(far(a[k].i) + g->ox))
#define Y_(k) ((float)(far(a[k].i) + g->oy))
#define S_(k) ((float)far(a[k].i))
N(g_rgb) { UNUSED; GFX(); g->rgb = (uint32_t)a[1].i & 0xffffff; return 1; }
N(g_face) { UNUSED; GFX(); g->size = a[1].i; g->flags = a[2].i; return 1; }
N(g_translate) { UNUSED; GFX(); g->ox = far(g->ox + far(a[1].i)); g->oy = far(g->oy + far(a[2].i)); return 1; }
N(g_clipRect) { UNUSED; GFX(); cut(g, g->ox + far(a[1].i), g->oy + far(a[2].i), far(a[3].i), far(a[4].i)); return 1; }
N(g_clip) { UNUSED; GFX(); r->i = a[1].i == 0 ? g->cx - g->ox : a[1].i == 1 ? g->cy - g->oy : a[1].i == 2 ? g->cw : g->ch; return 1; }
N(g_line) { UNUSED; GFX(); if (begin(vm, a[0].a)) { pf_line(X_(1), Y_(2), X_(3), Y_(4), g->rgb); done(); } return 1; }
N(g_fill) { UNUSED; GFX(); if (a[3].i > 0 && a[4].i > 0 && begin(vm, a[0].a)) { pf_fill(X_(1), Y_(2), S_(3), S_(4), g->rgb); done(); } return 1; }
N(g_string) {
    UNUSED; GFX(); if (!a[1].a) return NPE();
    if (a[1].a->len > 4000) return 1;
    vm->cost += a[1].a->len * 20;
    if (begin(vm, a[0].a)) { char *b = str_c(a[1].a); pf_text(font(g->size, g->flags), X_(2), Y_(3), b, (int)strlen(b), g->rgb); free(b); done(); }
    return 1;
}
N(g_poly) {
    UNUSED; GFX(); Obj *x = a[1].a, *y = a[2].a; int n = a[3].i;
    if (!x || !y) return NPE();
    if (n < 0 || n > x->len || n > y->len || n > 10000) return throw_n(vm, "java/lang/ArrayIndexOutOfBoundsException", n);
    vm->cost += n * 10;
    if (n < 2 || !begin(vm, a[0].a)) return 1;
    float *p = malloc(sizeof(float) * 2 * (size_t)n);
    for (int i = 0; i < n; i++) { p[2*i] = (float)(far(((int32_t *)x->data)[i]) + g->ox); p[2*i+1] = (float)(far(((int32_t *)y->data)[i]) + g->oy); }
    if (a[4].i) pf_poly(p, n, g->rgb);
    else for (int i = 1; i < n; i++) pf_line(p[2*i-2], p[2*i-1], p[2*i], p[2*i+1], g->rgb);     /* Java 1.0 leaves it open */
    free(p); done();
    return 1;
}
N(g_arc) { UNUSED; GFX(); if (a[3].i > 0 && a[4].i > 0 && begin(vm, a[0].a)) { pf_arc(X_(1), Y_(2), S_(3), S_(4), (float)(a[5].i % 360), S_(6), g->rgb, a[7].i); done(); } return 1; }
N(g_image) {
    UNUSED; GFX(); Obj *im = a[1].a; Pic *p = im ? im->nat : NULL;
    if (!p || p->state != 1 || a[4].i <= 0 || a[5].i <= 0 || !begin(vm, a[0].a)) return 1;
    if (p->canvas) pf_canvas_draw(p->canvas, X_(2), Y_(3), S_(4), S_(5)); else pf_image_draw(p->im, host_now(), X_(2), Y_(3), S_(4), S_(5));
    done();
    return 1;
}
N(g_copyArea) {
    UNUSED; GFX(); if (a[3].i <= 0 || a[4].i <= 0 || !begin(vm, a[0].a)) return 1;
    pf_clip(X_(1) + S_(5), Y_(2) + S_(6), S_(3), S_(4));
    Pic *p = g->im->nat;
    pf_canvas_draw(p->canvas, S_(5), S_(6), (float)p->w, (float)p->h);
    pf_unclip(); done();
    return 1;
}
N(p_wake) { UNUSED; if (!vm->dirty) vm->dirty = 1; return 1; }
N(p_show) { UNUSED; vm->screen = a[0].a; return 1; }
N(ap_ask) {
    UNUSED; char *q = str_c(a[0].a); const char *v = NULL;
    if (*q == 'D') v = vm->doc->url;
    else if (*q == 'C') v = vm->base;
    else for (Node *n = vm->node->first; n; n = node_next(n, vm->node)) if (n->tag == T_PARAM && ieq(attr(n, "name"), q + 1)) { v = attr(n, "value"); if (!v) v = ""; break; }
    if (!v && *q == 'P' && (ieq(q + 1, "width") || ieq(q + 1, "height"))) v = attr(vm->node, q + 1);
    r->a = v ? str_u8(vm, v, strlen(v)) : NULL;
    free(q);
    return !v || r->a;
}
N(ap_status) { UNUSED; char *b = str_c(a[0].a); host_status(b); free(b); return 1; }
N(ap_open) {
    UNUSED; char *u = str_c(a[0].a);
    if (url_scheme_is(u, "http") || url_scheme_is(u, "https") || url_scheme_is(u, "file")) host_open(u);
    else throw_(vm, "java/lang/SecurityException", u);
    free(u);
    return !vm->exc;
}
static Native native(const char *cls, const char *nm) {
    static const struct { const char *c, *n; Native f; } k[] = {
#define JL "java/lang/"
        {JL"Object","getClass",o_getClass},{JL"Object","hashCode",o_hash},{JL"Object","clone",o_clone},{JL"Object","wait",o_wait},
        {JL"Object","notify",o_notify},{JL"Object","notifyAll",o_notifyAll},
        {JL"String","init",s_init},{JL"String","length",s_length},{JL"String","charAt",s_charAt},{JL"String","substring",s_substring},
        {JL"String","concat",s_concat},{JL"String","hashCode",s_hash},{JL"String","compareTo",s_compareTo},{JL"String","same",s_same},
        {JL"String","intern",s_intern},{JL"String","find",s_find},{JL"String","search",s_search},{JL"String","getChars",s_getChars},
        {JL"Class","getName",c_getName},{JL"Class","forName",c_forName},{JL"Class","newInstance",c_newInstance},
        {JL"System","currentTimeMillis",sys_time},{JL"System","arraycopy",sys_arraycopy},
        {JL"Math","sin",m_sin},{JL"Math","cos",m_cos},{JL"Math","tan",m_tan},{JL"Math","asin",m_asin},{JL"Math","acos",m_acos},{JL"Math","atan",m_atan},
        {JL"Math","atan2",m_atan2},{JL"Math","exp",m_exp},{JL"Math","log",m_log},{JL"Math","sqrt",m_sqrt},{JL"Math","pow",m_pow},
        {JL"Math","floor",m_floor},{JL"Math","ceil",m_ceil},{JL"Math","rint",m_rint},
        {JL"Double","toString",d_toString},{JL"Double","doubleToLongBits",d_bits},{JL"Double","longBitsToDouble",d_from},{JL"Double","parse",d_parse},
        {JL"Float","toString",f_toString},
        {JL"Thread","start",t_start},{JL"Thread","stop",t_stop},{JL"Thread","suspend",t_suspend},{JL"Thread","resume",t_resume},
        {JL"Thread","isAlive",t_isAlive},{JL"Thread","interrupt",t_interrupt},{JL"Thread","currentThread",t_current},{JL"Thread","yield",t_yield},{JL"Thread","sleep",t_sleep},
#undef JL
        {"java/io/PrintStream","write",out_write},{"java/net/URL","resolve",url_native},
        {"java/util/Date","make",date_make},{"java/util/Date","part",date_part},{"java/util/Date","text",date_text},
#define G "java/awt/"
        {G"FontMetrics","width",fm_width},{G"FontMetrics","height",fm_height},
        {G"Image","alloc",im_alloc},{G"Image","load",im_load},{G"Image","get",im_get},
        {G"Graphics","init",g_init},{G"Graphics","copy",g_copy},{G"Graphics","rgb",g_rgb},{G"Graphics","face",g_face},{G"Graphics","poly",g_poly},
        {G"Graphics","arc",g_arc},{G"Graphics","image",g_image},{G"Graphics","translate",g_translate},{G"Graphics","clipRect",g_clipRect},
        {G"Graphics","drawLine",g_line},{G"Graphics","fillRect",g_fill},{G"Graphics","drawString",g_string},{G"Graphics","copyArea",g_copyArea},{G"Graphics","clip",g_clip},
        {G"Peer","wake",p_wake},{G"Peer","show",p_show},
#undef G
        {"java/applet/Applet","ask",ap_ask},{"java/applet/Applet","status",ap_status},{"java/applet/Applet","open",ap_open} };
    for (size_t i = 0; i < sizeof k / sizeof *k; i++) if (!strcmp(k[i].c, cls) && !strcmp(k[i].n, nm)) return k[i].f;
    fprintf(stderr, "wilbur: no native %s.%s\n", cls, nm);
    return NULL;
}

/* ---------- what the browser uses ---------- */
Applet *applet_new(Doc *d, Node *n, int w, int h) {
    const char *code = attr(n, "code"), *cb = attr(n, "codebase");
    if (!code || !*code) return NULL;
    VM *vm = calloc(1, sizeof *vm);
    vm->serial = ++serials; vm->next = live; live = vm;
    vm->doc = d; vm->node = n; vm->w = w; vm->h = h; vm->limit = 4 << 20;
    size_t k = strlen(code);
    if (k > 6 && ieq(code + k - 6, ".class")) k -= 6;
    vm->name = astrdup(&vm->a, code, k);
    for (char *p = vm->name; *p; p++) if (*p == '/') *p = '.';
    char *b = cb && *cb ? url_resolve(d->base ? d->base : d->url, cb) : strdup(d->base ? d->base : d->url);
    if (!b) b = strdup("");
    if (cb && *cb && *b && b[strlen(b) - 1] != '/') { b = realloc(b, strlen(b) + 2); strcat(b, "/"); }
    b[strcspn(b, "?#")] = 0;
    char *sl = strrchr(b, '/'); if (sl) sl[1] = 0;
    vm->base = astrdup(&vm->a, b, strlen(b));
    free(b);
    thread_new(vm, NULL);
    return vm;
}
void applet_free(Applet *vm) {
    if (!vm) return;
    for (VM **p = &live; *p; p = &(*p)->next) if (*p == vm) { *p = vm->next; break; }
    for (Obj *o = vm->heap, *n; o; o = n) { n = o->next; obj_free(o); }
    for (int i = 0; i < vm->nth; i++) { free(vm->th[i]->fr); free(vm->th[i]->slot); free(vm->th[i]); }
    free(vm->intern); free(vm->fault); afree(&vm->a); free(vm);
}
static int peer(VM *vm, const char *nm, const char *desc, const Val *args) {
    Class *c = find_class(vm, "java/awt/Peer");
    Method *m = c ? find_method(c, NAME(nm), NAME(desc)) : NULL;
    c->init = 2;
    return m && push_frame(vm, vm->th[0], m, args);
}
static void report(VM *vm) {
    Obj *o = vm->exc; Field *f; char b[400], *s = NULL;
    vm->exc = NULL;
    if (!o || !strcmp(o->cls->name, "java/lang/ThreadDeath")) return;
    f = find_field(o->cls, NAME("message"), NAME("Ljava/lang/String;"), 0);
    if (f && o->f[f->slot].a && o->f[f->slot].a->kind == O_STR) s = str_c(o->f[f->slot].a);
    snprintf(b, sizeof b, "Applet %s: %s%s%s", vm->name, o->cls->name, s ? ": " : "", s ? s : "");
    for (char *p = b; *p; p++) if (*p == '/' && strncmp(p, "/ by", 4)) *p = '.';
    free(s);
    host_java_error(b);
    if (!vm->fault) vm->fault = strdup(b);
    if (vm->started < 2) vm->dead = 1;
}
void applet_size(Applet *vm, float *w, float *h) { *w = (float)vm->w; *h = (float)vm->h; }
/* 1: the picture changed */
int applet_tick(Applet *vm) {
    double now = host_now();
    int left = BUDGET, painted = 0;
    if (vm->dead) return 0;
    vm->touched = 0;
    if (!vm->started) {
        Val v[3] = {zero('A'), zero('I'), zero('I')};
        v[0].a = str_u8(vm, vm->name, strlen(vm->name)); v[1].i = vm->w; v[2].i = vm->h;
        vm->started = 1;
        if (!v[0].a || !peer(vm, "start", "(Ljava/lang/String;II)V", v)) { report(vm); return 1; }
    }
    for (int busy = 1; busy && left > 0; ) {
        busy = 0;
        for (int i = 1; i < vm->nth; i++) if (!vm->th[i]->nf) {
            Thread *t = vm->th[i];
            free(t->fr); free(t->slot); free(t);
            memmove(vm->th + i, vm->th + i + 1, sizeof *vm->th * (size_t)(--vm->nth - i)); i--;
        }
        for (int i = 0; i < vm->nth && left > 0; i++) {
            Thread *t = vm->th[i];
            if (t->susp || now < t->wake) continue;
            if (i == 0 && !t->nf) {                    /* the event thread takes its next job */
                if (vm->started == 1) vm->started = 2;
                if (vm->nq) {
                    Val v[6]; int e[6] = {vm->q[0].id, vm->q[0].x, vm->q[0].y, vm->q[0].key, vm->q[0].mods, vm->q[0].clicks};
                    for (int k = 0; k < 6; k++) { v[k] = zero('I'); v[k].i = e[k]; }
                    memmove(vm->q, vm->q + 1, sizeof *vm->q * (size_t)--vm->nq);
                    peer(vm, "event", "(IIIIII)V", v);
                } else if (vm->dirty && !painted) {
                    if (vm->dirty == 2) { Class *c = find_class(vm, "java/awt/Peer"); Field *f = find_field(c, NAME("applet"), NAME("Ljava/applet/Applet;"), 1); Obj *o = f ? c->stat[f->slot].a : NULL;
                        Field *d = o ? find_field(o->cls, NAME("dirty"), NAME("Z"), 0) : NULL; if (d) o->f[d->slot].i = 1; }
                    vm->dirty = 0; painted = 1; peer(vm, "paint", "()V", NULL);
                } else continue;
            }
            if (!t->nf) continue;
            if (t->waiting == 1) { t->waiting = 2; t->wake = 0; }     /* its time is up */
            uint32_t pc = t->fr[t->nf - 1].pc; int nf = t->nf;
            int used = SLICE - run(vm, t, SLICE);
            left -= used + 20;
            if (vm->exc) report(vm);
            if (vm->dead) return 1;
            if (used > 50 || t->nf != nf || (t->nf && t->fr[t->nf - 1].pc != pc) || now < t->wake) busy = 1;
        }
    }
    return vm->touched;
}
void applet_paint(Applet *vm, float x, float y, float w, float h) {
    if (vm->screen && vm->screen->nat && ((Pic *)vm->screen->nat)->canvas && !vm->dead) { pf_canvas_draw(((Pic *)vm->screen->nat)->canvas, x, y, w, h); return; }
    const char *s = vm->fault ? vm->fault : "Loading Java applet"; Font *f = pf_font(12, FO_SANS);
    pf_fill(x, y, w, h, 0xc0c0c0);
    pf_clip(x, y, w, h);
    pf_text(f, x + 6, y + 6 + pf_ascent(f), s, (int)strlen(s), 0);
    pf_unclip();
}
void applet_event(Applet *vm, int id, float x, float y, int key, int mods, int clicks) {
    int k = vm->nq;
    if (k && (id == AE_MOVE || id == AE_DRAG) && vm->q[k-1].id == id) k--;      /* only the last place matters */
    else if (k == QUEUE) return;
    vm->q[k].id = id; vm->q[k].x = (int)x; vm->q[k].y = (int)y; vm->q[k].key = key; vm->q[k].mods = mods; vm->q[k].clicks = clicks;
    vm->nq = k + 1;
}
