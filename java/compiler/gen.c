/* The tree to class files, format 45.3, the one that Java 1.0 wrote; and the command line. */
#include "jc.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Buf { uint8_t *b; size_t n, cap; } Buf;
static void b1(Buf *b, int v) {
    if (b->n == b->cap && !(b->b = realloc(b->b, b->cap = b->cap * 2 + 256))) { fprintf(stderr, "out of memory\n"); exit(3); }
    b->b[b->n++] = (uint8_t)v;
}
static void b2(Buf *b, int v) { b1(b, v >> 8); b1(b, v); }
static void b4(Buf *b, uint32_t v) { b2(b, (int)(v >> 16)); b2(b, (int)(v & 0xffff)); }
static void bn(Buf *b, const void *p, size_t n) { for (size_t i = 0; i < n; i++) b1(b, ((const uint8_t *)p)[i]); }

static Class *C; static Method *M;
#define ERR(pos, ...) error(C->unit, pos, __VA_ARGS__)

/* ---- the constant pool ---- */
static Buf pool; static int npool; static struct { size_t at, n; int i; } *seen; static size_t nseen;
static int constant(const uint8_t *k, size_t n) {
    uint32_t h = 5381; for (size_t i = 0; i < n; i++) h = h * 33 ^ k[i];
    size_t i = h & (nseen - 1);
    for (; seen[i].i; i = (i + 1) & (nseen - 1)) if (seen[i].n == n && !memcmp(pool.b + seen[i].at, k, n)) return seen[i].i;
    if (npool > 65532) { ERR(C->pos, "Class %s is too large: it has too many constants.", dotted(C->name)); return 0; }
    seen[i].at = pool.n; seen[i].n = n; seen[i].i = npool; bn(&pool, k, n);
    int r = npool; npool += *k == 5 || *k == 6 ? 2 : 1;
    return r;
}
static int k_utf(const char *s) {
    size_t n = strlen(s);
    if (n > 65535) { ERR(M && M->pos ? M->pos : C->pos, "A string here is too long."); return 0; }
    uint8_t *b = malloc(n + 3); b[0] = 1; b[1] = (uint8_t)(n >> 8); b[2] = (uint8_t)n; memcpy(b + 3, s, n);
    int r = constant(b, n + 3); free(b); return r;
}
static int k_two(int tag, int a, int b) { uint8_t k[] = {(uint8_t)tag, (uint8_t)(a >> 8), (uint8_t)a, (uint8_t)(b >> 8), (uint8_t)b}; return constant(k, 5); }
static int k_one(int tag, const char *s) { int a = k_utf(s); uint8_t k[] = {(uint8_t)tag, (uint8_t)(a >> 8), (uint8_t)a}; return constant(k, 3); }
static int k_class(const char *s) { return k_one(7, s); }
static int k_type(Type *t) { return k_class(t->k == T_ARRAY ? desc(t) : t->c->name); }
static int k_ref(int tag, const char *c, const char *n, const char *d) { int k = k_class(c), a = k_utf(n), b = k_utf(d); return k_two(tag, k, k_two(12, a, b)); }
static int k_num(Type *t, int64_t i, double f) {
    uint8_t k[9]; uint64_t v = (uint64_t)i; int n = 4; k[0] = 3;
    if (t->k == T_FLOAT) { float x = (float)f; uint32_t u; memcpy(&u, &x, 4); if (x != x) u = 0x7fc00000; v = u; k[0] = 4; }
    else if (t->k == T_DOUBLE) { memcpy(&v, &f, 8); if (f != f) v = 0x7ff8000000000000ull; k[0] = 6; n = 8; }
    else if (t->k == T_LONG) { k[0] = 5; n = 8; }
    for (int j = 0; j < n; j++) k[1 + j] = (uint8_t)(v >> (8 * (n - 1 - j)));
    return constant(k, (size_t)n + 1);
}

/* ---- code ---- */
typedef struct Label { int at, depth, n, cap, *p; } Label;       /* p: places to fill in, and where each jump began */
typedef struct Env {                                      /* what a jump out of here has to pass */
    struct Env *up; Node *n; Label *brk, *cont;
    Label *sub; int never, ret, lock;                     /* a finally; a synchronized, counted from 1 */
    int *gap, ngap, cap;                                  /* stretches that are already outside */
} Env;
enum { X_START, X_END, X_AT, X_TYPE };
static Buf code, lines; static int depth, maxd, slot, maxs, dead, nlines, lastline, want_lines, far;
static int (*exc)[4], nexc, capexc; static Env *env;
#define PC ((int)code.n)
#define NEW_LABEL {-1, 0, 0, 0, NULL}

static void op(int o, int d) { if (dead) return; b1(&code, o); depth += d; if (depth > maxd) maxd = depth; }
static void a1(int v) { if (!dead) b1(&code, v); }
static void a2(int v) { if (!dead) b2(&code, v); }
static void place(Label *l, int from, int wide) {
    if (l->at >= 0) { int d = l->at - from; if (wide) b4(&code, (uint32_t)d); else { if (d < -32768) far = 1; b2(&code, d); } return; }
    if (l->n + 2 > l->cap) l->p = realloc(l->p, sizeof(int) * (size_t)(l->cap = l->cap * 2 + 8));
    l->p[l->n++] = PC; l->p[l->n++] = wide ? ~from : from; l->depth = depth;
    if (wide) b4(&code, 0); else b2(&code, 0);
}
static void jump(int o, int d, Label *l) {
    if (dead) return;
    int from = PC; op(o, d); place(l, from, 0);
    if (o == 167) dead = 1;
}
static void bind(Label *l) {
    l->at = PC;
    for (int i = 0; i < l->n; i += 2) {
        int at = l->p[i], from = l->p[i + 1], wide = from < 0, d = PC - (wide ? ~from : from); uint8_t *q = code.b + at;
        if (wide) { *q++ = (uint8_t)(d >> 24); *q++ = (uint8_t)(d >> 16); } else if (d > 32767) far = 1;
        *q++ = (uint8_t)(d >> 8); *q = (uint8_t)d;
    }
    if (l->n) { dead = 0; depth = l->depth; }
    free(l->p); l->p = NULL; l->n = l->cap = 0;
}
static void revive(int d) { dead = 0; depth = d; if (d > maxd) maxd = d; }        /* something will come here */

static int kind(Type *t) { return t->k <= T_INT ? 0 : t->k == T_LONG ? 1 : t->k == T_FLOAT ? 2 : t->k == T_DOUBLE ? 3 : 4; }
static int size(Type *t) { return t->k == T_VOID ? 0 : t->k == T_LONG || t->k == T_DOUBLE ? 2 : 1; }
static int new_slot(int n) { int s = slot; slot += n; if (slot > maxs) maxs = slot; return s; }
static void with_slot(int o, int s, int d) { if (s > 255) { op(196, 0); op(o, d); a2(s); } else { op(o, d); a1(s); } }
static void load_at(int k, int s) { int d = k & 1 ? 2 : 1; if (s < 4) op(26 + 4 * k + s, d); else with_slot(21 + k, s, d); }
static void store_at(int k, int s) { int d = k & 1 ? -2 : -1; if (s < 4) op(59 + 4 * k + s, d); else with_slot(54 + k, s, d); }

static void push(int64_t v) {
    if (v >= -1 && v <= 5) op(3 + (int)v, 1);
    else if (v >= -128 && v <= 127) { op(16, 1); a1((int)v); }
    else if (v >= -32768 && v <= 32767) { op(17, 1); a2((int)v); }
    else if (!dead) { int k = k_num(&t_int, v, 0); if (k < 256) { op(18, 1); a1(k); } else { op(19, 1); a2(k); } }
}
static void literal(Node *n) {
    if (dead) return;
    int k;
    if (n->t->k == T_NULL) { op(1, 1); return; }
    if (n->t->k == T_CLASS) k = k_one(8, n->s);
    else if (n->t->k <= T_INT) { push(n->i); return; }
    else if (n->t->k == T_LONG) { if (n->i == 0 || n->i == 1) { op(9 + (int)n->i, 2); return; } op(20, 2); a2(k_num(n->t, n->i, 0)); return; }
    else if (n->t->k == T_DOUBLE) { if ((n->f == 0 && !signbit(n->f)) || n->f == 1) { op(14 + (int)n->f, 2); return; } op(20, 2); a2(k_num(n->t, 0, n->f)); return; }
    else if ((n->f == 0 && !signbit(n->f)) || n->f == 1 || n->f == 2) { op(11 + (int)n->f, 1); return; }
    else k = k_num(n->t, 0, n->f);
    if (k < 256) { op(18, 1); a1(k); } else { op(19, 1); a2(k); }
}
static void conv(Type *a, Type *b) {
    static const int c[4][4] = {{0,133,134,135},{136,0,137,138},{139,140,0,141},{142,143,144,0}};
    if (a == b || a->k == T_BOOL) return;
    int x = kind(a), y = kind(b);
    if (x != y) op(c[x][y], (y & 1) - (x & 1));
    if (b->k < T_INT && !(a->k == T_BYTE && b->k == T_SHORT)) op(b->k == T_BYTE ? 145 : b->k == T_CHAR ? 146 : 147, 0);
}
static void invoke(int o, const char *c, const char *n, const char *d, int delta) {
    if (dead) return;
    int k = k_ref(10, c, n, d); op(o, delta); a2(k);
}

static void ex(Node *), exv(Node *);
static void jump_if(Node *n, int sense, Label *l) {
    int o = n->o;
    if (n->op == N_LIT) { if (!n->i == !sense) jump(167, 0, l); return; }
    if (n->op == N_UN && o == O_NOT) { jump_if(n->a, !sense, l); return; }
    if (n->op == N_BIN && (o == O_LAND || o == O_LOR)) {
        if ((o == O_LOR) == sense) { jump_if(n->a, sense, l); jump_if(n->b, sense, l); }
        else { Label skip = NEW_LABEL; jump_if(n->a, !sense, &skip); jump_if(n->b, sense, l); bind(&skip); }
        return;
    }
    if (n->op == N_BIN && o >= O_LT && o <= O_NE) {
        static const int w[] = {2, 4, 5, 3, 0, 1};         /* < > <= >= == != as eq ne lt ge gt le */
        int c = w[o - O_LT] ^ !sense, k = kind(n->a->t);
        ex(n->a);
        if (k == 4 && n->b->t->k == T_NULL) { jump(198 + c, -1, l); return; }
        if (k == 0 && n->b->op == N_LIT && !n->b->i) { jump(153 + c, -1, l); return; }
        ex(n->b);
        if (k == 0) jump(159 + c, -2, l);
        else if (k == 4) jump(165 + c, -2, l);
        else { op(k == 1 ? 148 : (k == 2 ? 149 : 151) + (o == O_LT || o == O_LE), k == 2 ? -1 : -3); jump(153 + c, -1, l); }   /* so that NaN is never less or more */
        return;
    }
    ex(n); jump(153 + sense, -1, l);
}

/* places that can be set: on the stack is nothing, an object, or an array and an index */
static int parts(Node *n) { return n->op == N_INDEX ? 2 : n->op == N_FIELD && !(n->fld->flags & A_STATIC); }
static void place_push(Node *n) {
    if (n->op == N_INDEX) { ex(n->a); ex(n->b); }
    else if (n->op == N_FIELD && n->a) { if (parts(n)) ex(n->a); else exv(n->a); }
}
static const char *owner(Node *n) { return n->cls ? n->cls->name : n->fld->cls->name; }
static int elem(Type *t) { return t->k <= T_BYTE ? 5 : t->k == T_CHAR ? 6 : t->k == T_SHORT ? 7 : kind(t); }
static void place_get(Node *n) {
    int s = size(n->t);
    if (dead) return;
    if (n->op == N_LOCAL) load_at(kind(n->t), n->var->slot);
    else if (n->op == N_INDEX) op(46 + elem(n->t), s - 2);
    else { int k = k_ref(9, owner(n), n->fld->name, desc(n->t)), p = parts(n); op(p ? 180 : 178, s - p); a2(k); }
}
static void place_set(Node *n, int keep) {
    int s = size(n->t), p = parts(n);
    if (dead) return;
    if (keep) op((s == 2 ? 92 : 89) + p, s);
    if (n->op == N_LOCAL) store_at(kind(n->t), n->var->slot);
    else if (n->op == N_INDEX) op(79 + elem(n->t), -2 - s);
    else { int k = k_ref(9, owner(n), n->fld->name, desc(n->t)); op(p ? 181 : 179, -s - p); a2(k); }
}
static const char SB[] = "java/lang/StringBuffer";
static int is_str(Type *t) { return t->k == T_CLASS && t->c == c_string; }
static void append(Node *n) {
    if (n->op == N_BIN && is_str(n->t)) { append(n->a); append(n->b); return; }
    ex(n);
    int k = n->t->k;
    const char *d = is_str(n->t) ? "Ljava/lang/String;" : k >= T_NULL ? "Ljava/lang/Object;" : k == T_BYTE || k == T_SHORT ? "I" : desc(n->t);
    invoke(182, SB, "append", fmt("(%s)Ljava/lang/StringBuffer;", d), -size(n->t));
}
static void inc(int s, int by) {
    if (s > 255 || by < -128 || by > 127) { op(196, 0); op(132, 0); a2(s); a2(by); } else { op(132, 0); a1(s); a1(by); }
}
static void math(int o, Type *t) {
    static const int c[] = {0, 96, 100, 104, 108, 112, 120, 122, 124, 126, 128, 130};
    op(c[o] + kind(t), o >= O_SHL && o <= O_USHR ? -1 : -size(t));
}
static void change(Node *n, int keep) {                   /* ++, --, += and the rest */
    Node *a = n->a; Type *x = a->t, *p; int isinc = n->op == N_INC, s = size(x);
    if (a->op == N_LOCAL && x->k == T_INT) {
        int64_t by = 0; int can = 0;
        if (isinc) by = n->i, can = 1;
        else if ((n->o == O_ADD || n->o == O_SUB) && n->b->op == N_LIT && n->b->t->k == T_INT) { by = n->o == O_ADD ? n->b->i : -n->b->i; can = by >= -32768 && by <= 32767; }
        if (can) {
            if (keep && n->dims) load_at(0, a->var->slot);
            inc(a->var->slot, (int)by);
            if (keep && !n->dims) load_at(0, a->var->slot);
            return;
        }
    }
    place_push(a);
    if (parts(a)) op(parts(a) == 2 ? 92 : 89, parts(a));
    place_get(a);
    if (isinc) {
        if (keep && n->dims) op((s == 2 ? 92 : 89) + parts(a), s);
        p = x->k < T_INT ? &t_int : x; Node one = {0}; one.op = N_LIT; one.t = p; one.i = 1; one.f = 1;
        conv(x, p); literal(&one); math(n->i > 0 ? O_ADD : O_SUB, p); conv(p, x);
        place_set(a, keep && !n->dims);
        return;
    }
    if (is_str(x)) {
        if (!dead) {
            invoke(184, "java/lang/String", "valueOf", "(Ljava/lang/Object;)Ljava/lang/String;", 0);
            int k = k_class(SB); op(187, 1); a2(k); op(90, 1); op(95, 0);
            invoke(183, SB, "<init>", "(Ljava/lang/String;)V", -2);
        }
        append(n->b); invoke(182, SB, "toString", "()Ljava/lang/String;", 0);
    } else {
        int shift = n->o >= O_SHL && n->o <= O_USHR;
        p = shift ? (x->k < T_INT ? &t_int : x) : n->b->t;
        conv(x, p); ex(n->b); math(n->o, p); conv(p, x);
    }
    place_set(a, keep);
}
static void new_array(Type *e) {                          /* the length is on the stack */
    static const int c[] = {0, 4, 8, 5, 9, 10, 11, 6, 7};
    if (dead) return;
    if (e->k <= T_DOUBLE) { op(188, 0); a1(c[e->k]); } else { int k = k_type(e); op(189, 0); a2(k); }
}
static int args(Node *b) { int w = 0; for (; b; b = b->next) ex(b), w++; return w; }
static int words(Method *m) { int w = 0; for (int i = 0; i < m->np; i++) w += size(m->p[i]); return w; }
static void call(Node *n) {
    Method *m = n->m; int st = m->flags & A_STATIC, sup = n->a && n->a->op == N_SUPER;
    if (n->a) { if (st) exv(n->a); else ex(n->a); }
    args(n->b);
    if (dead) return;
    Class *c = !n->cls || m->cls == c_object ? c_object : n->cls; int w = words(m), face = !st && c->flags & A_INTERFACE;
    if (sup) c = C->super; else if (m->flags & A_PRIVATE) c = m->cls;
    int k = k_ref(face ? 11 : 10, c->name, m->name, method_desc(m));
    op(st ? 184 : face ? 185 : sup || m->flags & A_PRIVATE ? 183 : 182, size(m->ret) - w - !st); a2(k);
    if (face) { a1(w + 1); a1(0); }
}
static void exv(Node *n) {                                /* only for what it does */
    switch (n->op) {
    case N_THIS: case N_LIT: case N_LOCAL: case N_SUPER: return;
    case N_INC: case N_OPASSIGN: change(n, 0); return;
    case N_ASSIGN: place_push(n->a); ex(n->b); place_set(n->a, 0); return;
    }
    ex(n);
    if (n->t->k != T_VOID) op(size(n->t) == 2 ? 88 : 87, -size(n->t));
}
static void ex(Node *n) {
    Type *t = n->t; int k;
    if (dead) return;
    switch (n->op) {
    case N_LIT: literal(n); break;
    case N_THIS: case N_SUPER: load_at(4, 0); break;
    case N_LOCAL: place_get(n); break;
    case N_FIELD: case N_INDEX: place_push(n); place_get(n); break;
    case N_ARRLEN: ex(n->a); op(190, 0); break;
    case N_ASSIGN: place_push(n->a); ex(n->b); place_set(n->a, 1); break;
    case N_INC: case N_OPASSIGN: change(n, 1); break;
    case N_CALL: call(n); break;
    case N_NEW:
        k = k_class(n->cls->name); op(187, 1); a2(k); op(89, 1); args(n->b);
        invoke(183, n->cls->name, "<init>", method_desc(n->m), -1 - words(n->m)); break;
    case N_NEWARR:
        args(n->b);
        if (n->dims == 1) new_array(t->elem);
        else if (!dead) { k = k_type(t); op(197, 1 - n->dims); a2(k); a1(n->dims); }
        break;
    case N_ARRINIT: {
        int i = 0;
        push(n->i); new_array(t->elem);
        for (Node *a = n->a; a; a = a->next, i++) { op(89, 1); push(i); ex(a); op(79 + elem(t->elem), -2 - size(t->elem)); }
        break;
    }
    case N_CAST:
        ex(n->b);
        if (t->k <= T_DOUBLE) conv(n->b->t, t);
        else if (!dead && !(t->k == T_CLASS && n->b->t->k == T_CLASS && subclass(n->b->t->c, t->c)) && n->b->t->k != T_NULL) { k = k_type(t); op(192, 0); a2(k); }
        break;
    case N_INSTOF: ex(n->a); if (!dead) { k = k_type(n->b->t); op(193, 0); a2(k); } break;
    case N_COND: {
        Label no = NEW_LABEL, end = NEW_LABEL;
        jump_if(n->a, 0, &no); ex(n->b); jump(167, 0, &end); bind(&no); ex(n->c); bind(&end);
        break;
    }
    case N_UN:
        if (n->o == O_NOT) goto truth;
        ex(n->a);
        if (n->o == O_NEG) op(116 + kind(t), 0);
        if (n->o == O_COM) { if (t->k == T_LONG) { Node m = {0}; m.op = N_LIT; m.t = t; m.i = -1; literal(&m); } else push(-1); math(O_XOR, t); }
        break;
    case N_BIN:
        if (is_str(t)) {
            k = k_class(SB); op(187, 1); a2(k); op(89, 1); invoke(183, SB, "<init>", "()V", -1);
            append(n); invoke(182, SB, "toString", "()Ljava/lang/String;", 0); break;
        }
        if (n->o >= O_LT) goto truth;
        ex(n->a); ex(n->b); math(n->o, t); break;
    default: ERR(n->pos, "Internal error: expression %d.", n->op);
    }
    return;
truth: {
        Label no = NEW_LABEL, end = NEW_LABEL;
        jump_if(n, 0, &no); push(1); jump(167, 0, &end); bind(&no); if (!dead) push(0); bind(&end);
    }
}

/* ---- statements ---- */
static void line(int pos) {
    static Unit *u; static uint32_t o; static int l;
    if (dead || !want_lines) return;
    uint32_t to = C->unit->off[pos];
    if (u != C->unit || to < o) { u = C->unit; o = 0; l = 1; }
    for (; o < to; o++) if (u->src[o] == '\n' || (u->src[o] == '\r' && u->src[o + 1] != '\n')) l++;
    if (l != lastline && l < 65536 && nlines < 65535) { b2(&lines, PC); b2(&lines, l); nlines++; lastline = l; }
}
static void catches(int from, int to, Env *e, Label *h, int type) {        /* from..to without the gaps */
    for (int i = 0; from < to; i += 2) {
        int end = e && i < e->ngap ? e->gap[i] : to, next = e && i < e->ngap ? e->gap[i + 1] : to;
        if (end > from) {
            if (nexc == capexc) exc = realloc(exc, sizeof *exc * (size_t)(capexc = capexc * 2 + 8));
            exc[nexc][X_START] = from; exc[nexc][X_END] = end; exc[nexc][X_AT] = h->at; exc[nexc++][X_TYPE] = type;
        }
        from = next;
    }
}
static void gap(Env *e, int v) { if (e->ngap == e->cap) e->gap = realloc(e->gap, sizeof(int) * (size_t)(e->cap = e->cap * 2 + 8)); e->gap[e->ngap++] = v; }
static void jsr(Label *sub) { if (dead) return; int from = PC; op(168, 1); depth--; place(sub, from, 0); }
static void leave(Env *to, Type *t) {                     /* pass every finally up to there; t: a value goes along */
    int s = -1, k = t ? kind(t) : 0;
    for (Env *e = env; e != to && !dead; e = e->up) {
        gap(e, PC);
        if (e->sub) {
            if (t) { if (s >= 0) load_at(k, s); store_at(k, s = e->ret); }
            jsr(e->sub); if (e->never) dead = 1;
        } else if (e->lock) {
            if (t && s < 0) store_at(k, s = new_slot(size(t)));
            load_at(4, e->lock - 1); op(195, -1);
        }
    }
    if (t && s >= 0) load_at(k, s);
}
static void left(Env *to) { for (Env *e = env; e != to; e = e->up) if (e->ngap & 1) gap(e, PC); }
static void st(Node *);
static void list(Node *n) { for (; n; n = n->next) st(n); }
static void loop(Node *n, Node *c, Node *step, Node *body, int first) {   /* the test is at the bottom */
    Label top = NEW_LABEL, test = NEW_LABEL, cont = NEW_LABEL, end = NEW_LABEL; Env e = {0};
    int ever = !c || (c->op == N_LIT && c->i);
    e.up = env; e.n = n; e.brk = &end; e.cont = &cont;
    if (first && !ever) jump(167, 0, &test);
    revive(0); bind(&top);
    env = &e; st(body); env = e.up;
    bind(&cont); list(step); bind(&test);
    if (c && !dead) line(c->pos);
    if (ever) jump(167, 0, &top); else jump_if(c, 1, &top);
    bind(&end); free(e.gap);
}
static int by_value(const void *a, const void *b) { int64_t x = (*(Node *const *)a)->a->i, y = (*(Node *const *)b)->a->i; return x < y ? -1 : x > y; }
static void choose(Node *n) {
    Label end = NEW_LABEL; Env e = {0}; int nc = 0, i = 0, from; Node *dflt = NULL;
    for (Node *c = n->b; c; c = c->next) if (c->a) nc++; else dflt = c;
    int all = nc + !!dflt; Label *l = calloc((size_t)all + 1, sizeof *l); Node **v = calloc((size_t)nc + 1, sizeof *v);
    for (Node *c = n->b; c; c = c->next) { l[i].at = -1; c->i = i++; }
    i = 0; for (Node *c = n->b; c; c = c->next) if (c->a) v[i++] = c;
    qsort(v, (size_t)nc, sizeof *v, by_value);
    ex(n->a);
    if (!nc) op(87, -1);
    if (nc && !dead) {
        int64_t lo = v[0]->a->i, hi = v[nc - 1]->a->i, range = hi - lo + 1; int table = range + 10 <= 5 * (int64_t)nc && range < 16000;
        Label *d = dflt ? &l[dflt->i] : &end;
        from = PC; op(table ? 170 : 171, -1); while (PC & 3) b1(&code, 0);
        place(d, from, 1);
        if (table) { b4(&code, (uint32_t)lo); b4(&code, (uint32_t)hi); i = 0; for (int64_t x = lo; x <= hi; x++) place(v[i]->a->i == x ? &l[v[i++]->i] : d, from, 1); }
        else { b4(&code, (uint32_t)nc); for (i = 0; i < nc; i++) { b4(&code, (uint32_t)v[i]->a->i); place(&l[v[i]->i], from, 1); } }
        dead = 1;
    }
    e.up = env; e.n = n; e.brk = &end; env = &e;
    for (Node *c = n->b; c; c = c->next) { bind(&l[c->i]); list(c->b); }
    env = e.up; bind(&end); free(l); free(v); free(e.gap);
}
static void try(Node *n) {
    Label sub = NEW_LABEL, done = NEW_LABEL, h; Env fin = {0}, in = {0}; int ex_slot = 0, addr = 0, start = PC;
    if (n->c) {
        fin.up = env; fin.sub = &sub; fin.never = n->flag & 4; fin.ret = M ? new_slot(size(M->ret)) : 0; ex_slot = new_slot(1); addr = new_slot(1);
        env = &fin;
    }
    in.up = env; env = &in; st(n->a); env = in.up;
    int end = PC; jump(167, 0, &done);
    for (Node *c = n->b; c; c = c->next) {
        int s = slot;
        if (end == start) break;
        h = (Label)NEW_LABEL; revive(1); bind(&h); catches(start, end, &in, &h, k_type(c->a->t));
        c->a->var->slot = new_slot(1); store_at(4, c->a->var->slot);
        st(c->b); slot = s; jump(167, 0, &done);
    }
    if (n->c) {
        int to = PC; env = fin.up;
        if (to > start) {
            h = (Label)NEW_LABEL; revive(1); bind(&h); catches(start, to, &fin, &h, 0);
            store_at(4, ex_slot); jsr(&sub);
            if (fin.never) dead = 1;
            load_at(4, ex_slot); op(191, -1); dead = 1;
        }
        revive(1); bind(&sub); depth = 1; store_at(4, addr); st(n->c);
        with_slot(169, addr, 0); dead = 1;
        bind(&done); jsr(&sub);
        if (fin.never) dead = 1;
    } else bind(&done);
    free(in.gap); free(fin.gap);
}
static void synced(Node *n) {
    Label end = NEW_LABEL, h = NEW_LABEL; Env e = {0};
    ex(n->a); e.lock = new_slot(1) + 1; op(89, 1); store_at(4, e.lock - 1); op(194, -1);
    int start = PC; e.up = env; env = &e; st(n->b); env = e.up;
    int to = PC;
    load_at(4, e.lock - 1); op(195, -1); jump(167, 0, &end);
    if (to > start) { revive(1); bind(&h); catches(start, to, &e, &h, 0); load_at(4, e.lock - 1); op(195, -1); op(191, -1); dead = 1; }
    bind(&end); free(e.gap);
}
static void inits(int stat);
static void st(Node *n) {
    int s = slot;
    if (!n || dead) return;
    if (n->op != N_BLOCK && n->op != N_LABEL && n->op != N_TRY && n->op != N_EMPTY) line(n->pos);
    switch (n->op) {
    case N_BLOCK: list(n->a); slot = s; break;
    case N_VAR: n->var->slot = new_slot(size(n->t)); if (n->b) { ex(n->b); store_at(kind(n->t), n->var->slot); } break;
    case N_EXPR: exv(n->a); break;
    case N_IF: {
        Label no = NEW_LABEL, end = NEW_LABEL;
        jump_if(n->a, 0, &no); st(n->b); if (n->c) jump(167, 0, &end);
        bind(&no); st(n->c); bind(&end); break;
    }
    case N_WHILE: loop(n, n->a, NULL, n->b, 1); break;
    case N_DO: loop(n, n->a, NULL, n->b, 0); break;
    case N_FOR: list(n->a); loop(n, n->b, n->c, n->d, 1); slot = s; break;
    case N_SWITCH: choose(n); slot = s; break;
    case N_LABEL: { Label end = NEW_LABEL; Env e = {0}; e.up = env; e.n = n; e.brk = &end; env = &e; st(n->a); env = e.up; bind(&end); free(e.gap); break; }
    case N_BREAK: case N_CONT: {
        Env *e = env; while (e && e->n != n->a) e = e->up;
        if (!e) { ERR(n->pos, "Internal error: jump."); break; }
        leave(e, NULL); jump(167, 0, n->op == N_BREAK ? e->brk : e->cont); left(e); break;
    }
    case N_RETURN:
        if (n->a) { ex(n->a); leave(NULL, M->ret); op(172 + kind(M->ret), -size(M->ret)); }
        else { leave(NULL, NULL); op(177, 0); }
        left(NULL); dead = 1; slot = s; break;
    case N_THROW: ex(n->a); op(191, -1); dead = 1; break;
    case N_SYNC: synced(n); slot = s; break;
    case N_TRY: try(n); slot = s; break;
    case N_CTOR:
        load_at(4, 0); args(n->b); invoke(183, n->cls->name, "<init>", method_desc(n->m), -1 - words(n->m));
        if (n->o) inits(0);
        break;
    }
}
static void inits(int stat) {
    for (Node *n = C->inits; n; n = n->next) {
        if (!(n->flag & 2) != !stat) continue;
        if (n->fld && stat && n->fld->flags & A_FINAL && n->fld->init->con) continue;       /* in the class file already */
        st(n);
    }
}
static void start_code(int s) { code.n = lines.n = 0; nlines = nexc = depth = maxd = dead = far = 0; lastline = -1; slot = maxs = s; env = NULL; }
static void end_code(Buf *o, int pos) {
    if (far || code.n > 65535) { ERR(pos, "This method is too large for a class file."); return; }
    int at = k_utf("Code"), ln = nlines ? k_utf("LineNumberTable") : 0;
    b2(o, at); b4(o, (uint32_t)(12 + code.n + (size_t)nexc * 8 + (nlines ? 8 + lines.n : 0)));
    b2(o, maxd); b2(o, maxs); b4(o, (uint32_t)code.n); bn(o, code.b, code.n);
    b2(o, nexc);
    for (int i = 0; i < nexc; i++) for (int j = 0; j < 4; j++) b2(o, exc[i][j]);
    b2(o, nlines > 0);
    if (nlines) { b2(o, ln); b4(o, (uint32_t)(2 + lines.n)); b2(o, nlines); bn(o, lines.b, lines.n); }
}
uint8_t *generate(Class *c, size_t *len, int with_lines) {
    static Buf body, out; Buf *o = &body; int n = 0;
    C = c; M = NULL; body.n = out.n = pool.n = 0; npool = 1; want_lines = with_lines;
    if (!seen) seen = malloc(sizeof *seen * (nseen = 1 << 18));
    memset(seen, 0, sizeof *seen * nseen);
    int face = c->flags & A_INTERFACE;
    b2(o, (c->flags & (A_PUBLIC | A_FINAL | A_INTERFACE | A_ABSTRACT)) | (face ? 0 : 0x20));
    b2(o, k_class(c->name)); b2(o, c->super ? k_class(c->super->name) : 0);
    b2(o, c->nif); for (int i = 0; i < c->nif; i++) b2(o, k_class(c->ifs[i]->name));
    for (Field *f = c->fields; f; f = f->next) n++;
    b2(o, n);
    for (Field *f = c->fields; f; f = f->next) {
        int v = f->flags & A_STATIC && f->flags & A_FINAL && f->init && f->init->con;
        b2(o, f->flags); b2(o, k_utf(f->name)); b2(o, k_utf(desc(f->t))); b2(o, v);
        if (v) {
            b2(o, k_utf("ConstantValue")); b4(o, 2);
            b2(o, is_str(f->t) ? k_one(8, f->init->s) : k_num(f->t->k < T_INT ? &t_int : f->t, f->init->i, f->init->f));
        }
    }
    int st_code = 0; n = 0;
    for (Node *i = c->inits; i; i = i->next) if (i->flag & 2 && !(i->fld && i->fld->flags & A_FINAL && i->fld->init->con)) st_code = 1;
    for (Method *m = c->methods; m; m = m->next) n++;
    b2(o, n + st_code);
    for (Method *m = c->methods; m; m = m->next) {
        M = m; b2(o, m->flags); b2(o, k_utf(m->name)); b2(o, k_utf(method_desc(m))); b2(o, !!m->body + (m->nex > 0));
        int w = words(m) + !(m->flags & A_STATIC);
        if (w > 255) ERR(m->pos, "Too many parameters.");
        if (m->body) {
            int s = !(m->flags & A_STATIC);
            for (Node *p = m->params; p; p = p->next) { p->var->slot = s; s += size(p->t); }
            start_code(s);
            if (m->ctor && !c->super) inits(0);
            st(m->body);
            if (!dead) { if (m->ret != &t_void) ERR(m->pos, "Internal error: no return."); line(m->end); op(177, 0); }
            end_code(o, m->pos);
        }
        if (m->nex) { b2(o, k_utf("Exceptions")); b4(o, (uint32_t)(2 + 2 * m->nex)); b2(o, m->nex); for (int i = 0; i < m->nex; i++) b2(o, k_class(m->ex[i]->name)); }
    }
    M = NULL;
    if (st_code) {
        b2(o, A_STATIC); b2(o, k_utf("<clinit>")); b2(o, k_utf("()V")); b2(o, 1);
        start_code(0); inits(1); op(177, 0); end_code(o, c->pos);
    }
    b2(o, with_lines);
    if (with_lines) { char *f = strrchr(c->unit->file, '/'); b2(o, k_utf("SourceFile")); b4(o, 2); b2(o, k_utf(f ? f + 1 : c->unit->file)); }
    b4(&out, 0xcafebabe); b2(&out, 3); b2(&out, 45); b2(&out, npool); bn(&out, pool.b, pool.n); bn(&out, body.b, body.n);
    *len = out.n;
    return out.b;
}

/* ---- the command line ---- */
static int save(const char *path, const void *p, size_t n) {
    char *d = strdup(path);
    for (char *q = strchr(d + 1, '/'); q; q = strchr(q + 1, '/')) { *q = 0; make_dir(d); *q = '/'; }
    free(d);
    FILE *f = fopen(path, "wb"); int ok = f && fwrite(p, 1, n, f) == n;
    if (f && fclose(f)) ok = 0;
    if (!ok) { fprintf(stderr, "error: Can't write: %s (%s)\n", path, strerror(errno)); nerrors++; }
    return ok;
}
int main(int argc, char **argv) {
    port_start(argc, argv);
    const char *dir = NULL, *lib = NULL; int i; Buf pack = {0};
    for (i = 1; i < argc && *argv[i] == '-'; i++) {
        if (i + 1 < argc && !strcmp(argv[i], "-d")) dir = argv[++i];
        else if (i + 1 < argc && !strcmp(argv[i], "-cp")) class_dir = argv[++i];
        else if (i + 1 < argc && !strcmp(argv[i], "-lib")) { lib = argv[++i]; no_lib = 1; }
        else { i = argc; break; }
    }
    if (i >= argc) {
        fprintf(stderr, "wjavac, a compiler for Java 1.0\n\nusage: wjavac [-d directory] [-cp directory] file.java ...\n"
                "  -d    where the class files go; otherwise next to the source\n  -cp   where other classes are, as .java or .class; otherwise here\n"
                "  -lib  file: compile the class library itself into one file\n");
        return 2;
    }
    c_object = get_class("java/lang/Object"); c_string = get_class("java/lang/String");
    for (; i < argc; i++) parse(argv[i]);
    if (!nerrors && (!load(c_object) || !load(c_string) || !load(get_class("java/lang/Throwable")) || !load(get_class(SB)))) { fprintf(stderr, "error: The class library is missing.\n"); nerrors++; }
    if (!nerrors) for (Class *c = worklist; c; c = c->wnext) check_class(c);
    if (!nerrors) for (Class *c = worklist; c; c = c->wnext) {
        flow_inits(c);
        for (Method *m = c->methods; m; m = m->next) if (m->body) flow_method(c, m);
    }
    for (int pass = 0; pass < 2 && !nerrors; pass++) for (Class *c = worklist; c; c = c->wnext) {    /* write nothing unless all is well */
        size_t n; uint8_t *b = generate(c, &n, !lib);
        if (!pass || nerrors) continue;
        if (lib) { size_t l = strlen(c->name); b1(&pack, (int)l); b1(&pack, (int)(n >> 16)); b2(&pack, (int)(n & 0xffff)); bn(&pack, c->name, l); bn(&pack, b, n); continue; }
        char *base = strrchr(c->name, '/'), *sl = strrchr(c->unit->file, '/'); base = base ? base + 1 : c->name;
        save(dir ? fmt("%s/%s.class", dir, c->name) : fmt("%.*s%s.class", sl ? (int)(sl + 1 - c->unit->file) : 0, c->unit->file, base), b, n);
    }
    if (lib && !nerrors) save(lib, pack.b, pack.n);
    if (nerrors) fprintf(stderr, "%d error%s\n", nerrors, nerrors == 1 ? "" : "s");
    return nerrors > 0;
}
