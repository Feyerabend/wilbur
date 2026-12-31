/* Names, types and constants. Every expression gets its type here, and conversions
 * that Java makes silently are written into the tree as casts, so gen.c need not think. */
#include "jc.h"
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the library that Wilbur has inside, packed by gen.c */
__asm__(".section __TEXT,__const\n .globl _javalib, _javalib_end\n"
        "_javalib: .incbin \"src/javalib.bin\"\n_javalib_end: .byte 0\n .text\n");
extern const uint8_t javalib[], javalib_end[];

Class *worklist, *c_object, *c_string;
int no_lib; const char *class_dir = ".";
static Class *tab[1024], **wend = &worklist;
enum { UNKNOWN, MISSING, LOADED };

/* ---- classes ---- */
Class *get_class(const char *s) {
    char *n = intern(s, strlen(s)); unsigned h = (unsigned)((uintptr_t)n >> 4) & 1023;
    for (Class *c = tab[h]; c; c = c->hnext) if (c->name == n) return c;
    Class *c = alloc(sizeof *c); c->name = n; c->hnext = tab[h]; tab[h] = c;
    return c;
}
void declare(Unit *u, Class *c) { c->unit = u; c->state = LOADED; *wend = c; wend = &c->wnext; }
Type *class_type(Class *c) {
    if (!c->type) { c->type = alloc(sizeof(Type)); c->type->k = T_CLASS; c->type->c = c; }
    return c->type;
}
Type *array_of(Type *t) {
    if (t->k == T_ERR) return t;
    if (!t->arr) { t->arr = alloc(sizeof(Type)); t->arr->k = T_ARRAY; t->arr->elem = t; }
    return t->arr;
}
char *desc(Type *t) {
    static const char *p[] = {"V","Z","B","C","S","I","J","F","D"};
    if (t->k == T_ARRAY) return fmt("[%s", desc(t->elem));
    if (t->k == T_CLASS) return fmt("L%s;", t->c->name);
    return (char *)(t->k <= T_DOUBLE ? p[t->k] : "V");
}
char *method_desc(Method *m) {
    char *s = (char *)"(";
    for (int i = 0; i < m->np; i++) s = fmt("%s%s", s, desc(m->p[i]));
    return fmt("%s)%s", s, desc(m->ret));
}
char *dotted(const char *s) { char *d = strdup(s); for (char *q = d; *q; q++) if (*q == '/') *q = '.'; return d; }
char *show(Type *t) {
    static const char *p[] = {"void","boolean","byte","char","short","int","long","float","double","null"};
    if (t->k == T_ARRAY) return fmt("%s[]", show(t->elem));
    return t->k == T_CLASS ? dotted(t->c->name) : (char *)(t->k <= T_NULL ? p[t->k] : "?");
}

typedef struct Rd { const uint8_t *p, *e; int bad; } Rd;
static uint32_t rd(Rd *r, int n) {
    uint32_t v = 0;
    if (r->e - r->p < n) { r->bad = 1; r->p = r->e; return 0; }
    while (n--) v = v << 8 | *r->p++;
    return v;
}
static Type *type_from(const char **s) {
    static Type *p[128] = {['Z'] = &t_bool, ['B'] = &t_byte, ['C'] = &t_char, ['S'] = &t_short, ['I'] = &t_int,
                           ['J'] = &t_long, ['F'] = &t_float, ['D'] = &t_double, ['V'] = &t_void};
    int d = 0; Type *t = NULL;
    while (**s == '[') { (*s)++; if (++d > 255) return NULL; }
    if (**s == 'L') {
        const char *e = strchr(*s, ';');
        if (!e) return NULL;
        t = class_type(get_class(intern(*s + 1, (size_t)(e - *s - 1)))); *s = e + 1;
    } else if (**s > 0 && (t = p[(int)**s])) (*s)++;
    if (!t || (d && t == &t_void)) return NULL;
    while (d--) t = array_of(t);
    return t;
}
typedef struct Cp { int tag, a; char *s; int64_t i; double f; } Cp;
static int read_class(Class *c, const uint8_t *data, size_t len) {
    Rd r = {data, data + len, 0};
    if (rd(&r, 4) != 0xcafebabe) return 0;
    rd(&r, 4);
    int n = (int)rd(&r, 2); Cp *cp = calloc((size_t)n + 2, sizeof *cp); int ok = 0;
    for (int i = 1; i < n && !r.bad; i++) {
        Cp *k = &cp[i];
        switch (k->tag = (int)rd(&r, 1)) {
        case 1: { uint32_t l = rd(&r, 2); if ((size_t)(r.e - r.p) < l) goto out; k->s = intern((const char *)r.p, l); r.p += l; break; }
        case 3: k->i = (int32_t)rd(&r, 4); break;
        case 4: { uint32_t u = rd(&r, 4); float f; memcpy(&f, &u, 4); k->f = f; break; }
        case 5: case 6: { uint64_t u = (uint64_t)rd(&r, 4) << 32; u |= rd(&r, 4); k->i = (int64_t)u; memcpy(&k->f, &u, 8); i++; break; }
        case 7: case 8: case 16: case 19: case 20: k->a = (int)rd(&r, 2); break;
        case 9: case 10: case 11: case 12: case 17: case 18: rd(&r, 4); break;
        case 15: rd(&r, 3); break;
        default: goto out;
        }
    }
#define UTF(x) ((x) > 0 && (x) < n && cp[x].tag == 1 ? cp[x].s : NULL)
#define CLS(x) ((x) > 0 && (x) < n && cp[x].tag == 7 ? UTF(cp[x].a) : NULL)
    c->flags = (int)rd(&r, 2) & ~A_SYNC;
    int self = (int)rd(&r, 2), sup = (int)rd(&r, 2);
    if (CLS(self) != c->name) goto out;
    if (sup) { char *s = CLS(sup); if (!s) goto out; c->super = get_class(s); }
    c->nif = (int)rd(&r, 2); c->ifs = alloc(sizeof(Class *) * (size_t)(c->nif + 1));
    for (int i = 0; i < c->nif; i++) { int x = (int)rd(&r, 2); char *s = CLS(x); if (!s) goto out; c->ifs[i] = get_class(s); }
    Field **fe = &c->fields; Method **me = &c->methods;
    for (int kind = 0; kind < 2; kind++) for (int k = (int)rd(&r, 2); k && !r.bad; k--) {
        int fl = (int)rd(&r, 2), nx = (int)rd(&r, 2), dx = (int)rd(&r, 2), na = (int)rd(&r, 2);
        char *nm = UTF(nx), *ds = UTF(dx); const char *q = ds;
        if (!nm || !ds) goto out;
        Field *f = NULL; Method *m = NULL;
        if (!kind) {
            f = alloc(sizeof *f); f->cls = c; f->name = nm; f->flags = fl;
            if (!(f->t = type_from(&q)) || *q) goto out;
            *fe = f; fe = &f->next;
        } else {
            m = alloc(sizeof *m); m->cls = c; m->name = nm; m->flags = fl; m->ctor = !strcmp(nm, "<init>");
            m->p = alloc(sizeof(Type *) * (strlen(ds) + 1));
            if (*q++ != '(') goto out;
            while (*q != ')') if (!(m->p[m->np++] = type_from(&q))) goto out;
            q++;
            if (!(m->ret = type_from(&q)) || *q) goto out;
            if (!(fl & 0x1000) && *nm != '<') { *me = m; me = &m->next; }
            else if (m->ctor && !(fl & 0x1000)) { *me = m; me = &m->next; }
        }
        while (na-- && !r.bad) {
            int ax = (int)rd(&r, 2); uint32_t al = rd(&r, 4); char *an = UTF(ax);
            if ((size_t)(r.e - r.p) < al) goto out;
            Rd a = {r.p, r.p + al, 0}; r.p += al;
            if (f && an && !strcmp(an, "ConstantValue")) {
                int v = (int)rd(&a, 2);
                if (v > 0 && v < n && f->flags & A_FINAL) {
                    Node *l = f->init = mk(N_LIT, 0); l->con = 1; l->t = f->t; l->i = cp[v].i; l->f = cp[v].f;
                    if (cp[v].tag == 8 && !(l->s = UTF(cp[v].a))) goto out;
                }
            }
            if (m && an && !strcmp(an, "Exceptions")) {
                m->nex = (int)rd(&a, 2); m->ex = alloc(sizeof(Class *) * (size_t)(m->nex + 1));
                for (int i = 0; i < m->nex; i++) { int x = (int)rd(&a, 2); char *s = CLS(x); if (!s) goto out; m->ex[i] = get_class(s); }
            }
        }
    }
    ok = !r.bad;
out:
    free(cp);
    return ok;
}
static char *in_dir(const char *name, const char *ext) {      /* exact, also on disks that ignore case */
    char *p = fmt("%s/%s%s", class_dir, name, ext); char *s = strrchr(p, '/');
    DIR *d = opendir(fmt("%.*s", (int)(s - p), p)); struct dirent *e; int found = 0;
    if (!d) return NULL;
    while (!found && (e = readdir(d))) found = !strcmp(e->d_name, s + 1);
    closedir(d);
    return found ? p : NULL;
}
static int comes_back(Class *a, Class *c, int *steps) {     /* does the family of a lead to c, or never end */
    if (!a) return 0;
    if (a == c || ++*steps > 9999) return 1;
    if (!load(a)) return 0;
    for (int i = 0; i < a->nif; i++) if (comes_back(a->ifs[i], c, steps)) return 1;
    return comes_back(a->super, c, steps);
}
int load(Class *c) {
    if (c->state != UNKNOWN) return c->state == LOADED;
    c->state = MISSING;
    char *f = in_dir(c->name, ".java");
    if (f) { parse(f); if (c->state == LOADED) return 1; }
    if (!no_lib) for (const uint8_t *p = javalib; p < javalib_end; ) {
        size_t n = p[0], len = (size_t)p[1] << 16 | (size_t)p[2] << 8 | p[3];
        if (!n) break;
        if (strlen(c->name) == n && !memcmp(p + 4, c->name, n)) return c->hdr = c->mem = read_class(c, p + 4 + n, len), c->state = c->hdr ? LOADED : MISSING, c->hdr;
        p += 4 + n + len;
    }
    if ((f = in_dir(c->name, ".class"))) {
        size_t n; char *b = read_all(f, &n);
        if (b && read_class(c, (uint8_t *)b, n)) {
            int steps = 0, round; c->hdr = c->mem = 1; c->state = LOADED; round = comes_back(c->super, c, &steps);
            for (int i = 0; i < c->nif; i++) round |= comes_back(c->ifs[i], c, &steps);
            if (round) { fprintf(stderr, "error: Cyclic class inheritance: %s\n", f); nerrors++; c->super = c_object; c->nif = 0; }
        }
        else { fprintf(stderr, "error: Invalid class file format: %s\n", f); nerrors++; }
    }
    return c->state == LOADED;
}
static Class *lookup(Unit *u, const char *s) {              /* a name as written, or NULL */
    Class *c;
    if (strchr(s, '.')) { char *t = strdup(s); for (char *q = t; *q; q++) if (*q == '.') *q = '/'; c = get_class(t); return load(c) ? c : NULL; }
    for (Node *i = u->imports; i; i = i->next) { char *q = strrchr(i->s, '.'); if (!strcmp(q ? q + 1 : i->s, s)) return lookup(u, i->s); }
    if (load(c = get_class(*u->pkg ? fmt("%s/%s", u->pkg, s) : s))) return c;
    Class *hit = NULL;
    for (Node *i = u->stars; i; i = i->next) {
        char *t = strdup(i->s); for (char *q = t; *q; q++) if (*q == '.') *q = '/';
        c = get_class(fmt("%s/%s", t, s));
        if (c == hit || !load(c) || (!(c->flags & A_PUBLIC) && strcmp(t, u->pkg))) continue;
        if (hit) { error(u, 0, "Ambiguous class: %s and %s.", dotted(hit->name), dotted(c->name)); return hit; }
        hit = c;
    }
    return hit ? hit : load(c = get_class(fmt("java/lang/%s", s))) ? c : NULL;
}
static int same_pkg(Class *a, Class *b) {
    char *x = strrchr(a->name, '/'), *y = strrchr(b->name, '/');
    size_t n = x ? (size_t)(x - a->name) : 0, m = y ? (size_t)(y - b->name) : 0;
    return n == m && !memcmp(a->name, b->name, n);
}
static Class *resolve(Class *c, Node *n) {
    Class *k = lookup(c->unit, n->s);
    if (!k) error(c->unit, n->pos, "Class %s not found.", n->s);
    else if (!(k->flags & A_PUBLIC) && !same_pkg(k, c)) error(c->unit, n->pos, "Class %s is not public in its package.", dotted(k->name));
    return k;
}
static Type *resolve_type(Class *c, Node *n, int extra) {
    Type *t = n->t;
    if (!t) { Class *k = resolve(c, n); if (!k) return &t_err; t = class_type(k); }
    for (int d = n->dims + extra; d > 0; d--) t = array_of(t);
    return t;
}
/* who extends whom; hdr: 0 not yet, 2 busy, 1 done */
static void header(Class *c) {
    if (!load(c) || c->hdr == 1) return;
    if (c->hdr == 2) { error(c->unit, c->pos, "Cyclic class inheritance."); c->super = c_object; c->nif = 0; c->hdr = 1; c->cyclic = 1; return; }
    c->hdr = 2;
    int face = c->flags & A_INTERFACE;
    if (c != c_object) c->super = c_object;
    if (c->supern) {
        Class *s = resolve(c, c->supern);
        if (s && s->flags & A_INTERFACE) error(c->unit, c->supern->pos, "Can't extend interface %s; use implements.", dotted(s->name));
        else if (s && s->flags & A_FINAL) error(c->unit, c->supern->pos, "Can't subclass final class %s.", dotted(s->name));
        else if (s) { header(s); if (!c->cyclic && subclass(s, c)) error(c->unit, c->pos, "Cyclic class inheritance."); else if (!c->cyclic) c->super = s; }
    }
    for (Node *n = c->ifn; n; n = n->next) c->nif++;
    c->ifs = alloc(sizeof(Class *) * (size_t)(c->nif + 1)); c->nif = 0;
    for (Node *n = c->ifn; n; n = n->next) {
        Class *s = resolve(c, n);
        if (!s) continue;
        if (!(s->flags & A_INTERFACE)) { error(c->unit, n->pos, "Can't %s class %s; only interfaces.", face ? "extend" : "implement", dotted(s->name)); continue; }
        header(s);
        if (!c->cyclic && subclass(s, c)) error(c->unit, c->pos, "Cyclic class inheritance."); else if (!c->cyclic) c->ifs[c->nif++] = s;
    }
    c->hdr = 1;
    for (Class *s = c->super; s; s = s->super) if (s == c) { c->super = c_object; break; }
}
int subclass(Class *a, Class *b) {
    if (a == b) return 1;
    header(a);
    if (b == c_object) return 1;
    for (int i = 0; i < a->nif; i++) if (subclass(a->ifs[i], b)) return 1;
    return a->super && subclass(a->super, b);
}
int is_checked(Class *c) { return !subclass(c, get_class("java/lang/RuntimeException")) && !subclass(c, get_class("java/lang/Error")); }
void members(Class *c) {
    header(c);
    if (c->mem || c->state != LOADED) return;
    c->mem = 1;
    for (Field *f = c->fields; f; f = f->next) f->t = resolve_type(c, f->type, 0);
    for (Method *m = c->methods; m; m = m->next) {
        m->ret = m->type ? resolve_type(c, m->type, 0) : &t_void;
        m->p = alloc(sizeof(Type *) * (size_t)(m->np + 1)); int i = 0;
        for (Node *n = m->params; n; n = n->next) m->p[i++] = n->t = resolve_type(c, n->a, n->dims);
        for (Node *n = m->throws_; n; n = n->next) m->nex++;
        m->ex = alloc(sizeof(Class *) * (size_t)(m->nex + 1)); m->nex = 0;
        for (Node *n = m->throws_; n; n = n->next) {
            Class *e = resolve(c, n);
            if (e && !subclass(e, get_class("java/lang/Throwable"))) error(c->unit, n->pos, "Class %s in the throws clause must be a subclass of class java.lang.Throwable.", dotted(e->name));
            else if (e) m->ex[m->nex++] = e;
        }
    }
    if (!(c->flags & A_INTERFACE)) {
        Method *m; for (m = c->methods; m && !m->ctor; m = m->next) ;
        if (!m) {                                         /* the constructor nobody wrote */
            m = alloc(sizeof *m); m->cls = c; m->ctor = 1; m->name = intern("<init>", 6); m->ret = &t_void; m->flags = c->flags & A_PUBLIC;
            m->pos = m->end = c->pos; m->body = mk(N_BLOCK, c->pos); m->p = alloc(sizeof(Type *)); m->next = c->methods; c->methods = m;
        }
    }
}
static int same_args(Method *a, Method *b) {
    if (a->np != b->np) return 0;
    for (int i = 0; i < a->np; i++) if (a->p[i] != b->p[i]) return 0;
    return 1;
}
Method *find_method(Class *c, const char *name, const char *d) {
    members(c); name = intern(name, strlen(name));
    for (Method *m = c->methods; m; m = m->next) if (m->name == name && !strcmp(method_desc(m), d)) return m;
    return NULL;
}
static char *sig(Method *m) {
    char *s = fmt("%s(", m->ctor ? strrchr(m->cls->name, '/') ? strrchr(m->cls->name, '/') + 1 : m->cls->name : m->name);
    for (int i = 0; i < m->np; i++) s = fmt("%s%s%s", s, i ? ", " : "", show(m->p[i]));
    return fmt("%s)", s);
}

/* ---- where we are ---- */
typedef struct Jump { struct Jump *up; Node *st; } Jump;
static Class *C; static Method *M; static Var *vars; static Jump *jumps; static int still, nvar, setting;   /* still: there is no this */
#define ERR(pos, ...) error(C->unit, pos, __VA_ARGS__)

static int is_num(Type *t) { return t->k >= T_BYTE && t->k <= T_DOUBLE; }
static int is_int(Type *t) { return t->k >= T_BYTE && t->k <= T_LONG; }
static int is_ref(Type *t) { return t->k >= T_NULL && t->k <= T_ARRAY; }
static int is_str(Type *t) { return t->k == T_CLASS && t->c == c_string; }
static int accessible(int flags, Class *of, Class *via) {
    if (flags & A_PUBLIC || of == C) return 1;
    if (flags & A_PRIVATE) return 0;
    if (same_pkg(of, C)) return 1;
    return flags & A_PROTECTED && subclass(C, of) && (!via || subclass(via, C) || flags & A_STATIC);
}

/* may a value of type a go where b is wanted, without a cast? */
static int widens(Type *a, Type *b) {
    if (a == b || a->k == T_ERR || b->k == T_ERR) return 1;
    if (is_num(a) && is_num(b)) return b->k != T_CHAR && !(a->k == T_CHAR && b->k == T_SHORT) && a->k < b->k;
    if (!is_ref(a) || !is_ref(b) || b->k == T_NULL) return 0;
    if (a->k == T_NULL) return 1;
    if (b->k == T_CLASS && b->c == c_object) return 1;
    if (a->k == T_ARRAY) return b->k == T_ARRAY ? is_ref(a->elem) && widens(a->elem, b->elem) : !strcmp(b->c->name, "java/lang/Cloneable");
    return b->k == T_CLASS && subclass(a->c, b->c);
}
static int castable(Type *a, Type *b) {
    if (widens(a, b)) return 1;
    if (is_num(a) && is_num(b)) return 1;
    if (!is_ref(a) || !is_ref(b) || b->k == T_NULL) return 0;
    if (widens(b, a)) return 1;
    if (a->k == T_ARRAY && b->k == T_ARRAY) return is_ref(a->elem) && castable(a->elem, b->elem);
    if (a->k != T_CLASS || b->k != T_CLASS) return 0;
    int ia = a->c->flags & A_INTERFACE, ib = b->c->flags & A_INTERFACE;
    return ia && ib ? 1 : ia ? !(b->c->flags & A_FINAL) : ib ? !(a->c->flags & A_FINAL) : 0;
}

/* ---- constants ---- */
static int64_t to_int(double d, int k) {
    if (d != d) return 0;
    if (k == T_LONG) return d >= 9223372036854775808.0 ? INT64_MAX : d <= -9223372036854775808.0 ? INT64_MIN : (int64_t)d;
    return d >= 2147483647.0 ? INT32_MAX : d <= -2147483648.0 ? INT32_MIN : (int32_t)d;
}
static void con_cast(Node *n, Type *t) {                  /* a known number becomes type t */
    if (is_num(t)) {
        if (n->t->k >= T_FLOAT && t->k < T_FLOAT) n->i = to_int(n->f, t->k);
        else if (n->t->k < T_FLOAT && t->k >= T_FLOAT) n->f = t->k == T_FLOAT ? (double)(float)n->i : (double)n->i;
        switch (t->k) {
        case T_BYTE: n->i = (int8_t)n->i; break; case T_SHORT: n->i = (int16_t)n->i; break;
        case T_CHAR: n->i = (uint16_t)n->i; break; case T_INT: n->i = (int32_t)n->i; break;
        case T_FLOAT: n->f = (float)n->f; break;
        }
    }
    n->t = t;
}
static Node *cast(Node *n, Type *t) {
    if (n->t == t || n->t->k == T_ERR || t->k == T_ERR) return n;
    if (n->con && (is_num(t) || is_str(t))) { con_cast(n, t); return n; }
    if (is_ref(t) && widens(n->t, t) && n->t->k != T_NULL) return n;     /* already is one */
    if (n->t->k == T_NULL) return n;
    Node *c = mk(N_CAST, n->pos); c->b = n; c->t = t;
    return c;
}
static void make_con(Node *n, Type *t) { n->op = N_LIT; n->con = 1; n->t = t; n->a = n->b = n->c = NULL; }
static char *con_text(Node *n) {
    if (is_str(n->t)) return n->s;
    if (n->t->k == T_BOOL) return (char *)(n->i ? "true" : "false");
    if (n->t->k == T_CHAR) {
        unsigned c = (unsigned)n->i; char b[4] = {0};
        if (c && c < 0x80) b[0] = (char)c;
        else if (c < 0x800) { b[0] = (char)(0xc0 | c >> 6); b[1] = (char)(0x80 | (c & 63)); }
        else { b[0] = (char)(0xe0 | c >> 12); b[1] = (char)(0x80 | (c >> 6 & 63)); b[2] = (char)(0x80 | (c & 63)); }
        return intern(b, strlen(b));
    }
    if (is_int(n->t)) return fmt("%lld", (long long)n->i);
    return NULL;                                          /* float, double: the library writes those when the program runs */
}
static void fold(Node *n, Type *t) {                      /* both sides are known and of type t */
    Node *a = n->a, *b = n->b; int64_t x = a->i, y = b->i, r = 0; double p = a->f, q = b->f, d = 0; int o = n->o;
    if (is_str(t)) return;
    int real = t->k >= T_FLOAT, sh = t->k == T_LONG ? (int)(y & 63) : (int)(y & 31);
    if (o >= O_LT && o <= O_NE) {
#define CMP(x, y) (o == O_LT ? x < y : o == O_GT ? x > y : o == O_LE ? x <= y : o == O_GE ? x >= y : o == O_EQ ? x == y : x != y)
        n->i = real ? CMP(p, q) : CMP(x, y); make_con(n, &t_bool); return;
    }
    switch (o) {
    case O_ADD: r = (int64_t)((uint64_t)x + (uint64_t)y); d = p + q; break;
    case O_SUB: r = (int64_t)((uint64_t)x - (uint64_t)y); d = p - q; break;
    case O_MUL: r = (int64_t)((uint64_t)x * (uint64_t)y); d = p * q; break;
    case O_DIV: if (!real && !y) return; r = real ? 0 : y == -1 ? (int64_t)(0 - (uint64_t)x) : x / y; d = p / q; break;
    case O_REM: if (!real && !y) return; r = real || y == -1 ? 0 : x % y; d = fmod(p, q); break;
    case O_SHL: r = (int64_t)((uint64_t)x << sh); break;
    case O_SHR: r = x >> sh; break;
    case O_USHR: r = t->k == T_LONG ? (int64_t)((uint64_t)x >> sh) : (int64_t)((uint32_t)x >> sh); break;
    case O_AND: case O_LAND: r = x & y; break;
    case O_OR: case O_LOR: r = x | y; break;
    case O_XOR: r = x ^ y; break;
    }
    if (t->k == T_INT) r = (int32_t)r;
    if (t->k == T_FLOAT) d = (float)d;
    n->i = r; n->f = d; make_con(n, t);
}

/* ---- expressions ---- */
static Node *ex(Node *), *want(Node *, Type *, const char *);
static Node *bad(Node *n) { n->op = N_ERR; n->t = &t_err; n->con = 0; return n; }
static const char *op_name(int o) {
    static const char *s[] = {"","+","-","*","/","%","<<",">>",">>>","&","|","^","<",">","<=",">=","==","!=","&&","||","!","~","-","+"};
    return s[o];
}
static int fits(Node *n, Type *t) {
    return n->con && n->t->k >= T_BYTE && n->t->k <= T_INT &&
        ((t->k == T_BYTE && n->i >= -128 && n->i <= 127) || (t->k == T_SHORT && n->i >= -32768 && n->i <= 32767) || (t->k == T_CHAR && n->i >= 0 && n->i <= 65535));
}
static Node *want(Node *n, Type *t, const char *what) {   /* n has been checked */
    if (n->t->k == T_ERR || t->k == T_ERR) return n;
    if (widens(n->t, t) || fits(n, t)) return cast(n, t);
    if (castable(n->t, t)) ERR(n->pos, "Incompatible type for %s. Explicit cast needed to convert %s to %s.", what, show(n->t), show(t));
    else ERR(n->pos, "Incompatible type for %s. Can't convert %s to %s.", what, show(n->t), show(t));
    return bad(n);
}
static Node *init_value(Node *n, Type *t, const char *what) {      /* also {1, 2, 3} */
    if (n->op != N_ARRINIT) return want(ex(n), t, what);
    if (t->k == T_ERR) return bad(n);
    if (t->k != T_ARRAY) { ERR(n->pos, "Can't use an array initializer for %s.", show(t)); return bad(n); }
    n->t = t;
    for (Node **e = &n->a; *e; e = &(*e)->next) { Node *next = (*e)->next; *e = init_value(*e, t->elem, "array initializer"); (*e)->next = next; n->i++; }
    return n;
}
static Type *promote(Type *a, Type *b) {
    int k = a->k > b->k ? a->k : b->k;
    return k == T_DOUBLE ? &t_double : k == T_FLOAT ? &t_float : k == T_LONG ? &t_long : &t_int;
}
static Field *find_field(Class *c, const char *s) {
    members(c);
    for (Field *f = c->fields; f; f = f->next) if (f->name == s) return f;
    Field *r;
    for (int i = 0; i < c->nif; i++) if ((r = find_field(c->ifs[i], s))) return r;
    return c->super ? find_field(c->super, s) : NULL;
}
static void field_init(Field *f) {                        /* checks x in "int k = x", once, from anywhere */
    if (!f->init || f->busy || !f->cls->unit) return;
    f->busy = 1;
    Class *c = C; Method *m = M; Var *v = vars; Jump *j = jumps; int s = still, k = nvar;
    C = f->cls; M = NULL; vars = NULL; jumps = NULL; still = f->flags & A_STATIC; nvar = 0;
    f->init = init_value(f->init, f->t, "declaration");
    C = c; M = m; vars = v; jumps = j; still = s; nvar = k;
    f->busy = 2;
}
static Node *use_field(Node *n, Field *f, Node *obj, Class *via) {
    if (!accessible(f->flags, f->cls, obj && obj->op != N_SUPER ? via : NULL)) { ERR(n->pos, "Variable %s in class %s not accessible from class %s.", f->name, dotted(f->cls->name), dotted(C->name)); return bad(n); }
    n->op = N_FIELD; n->fld = f; n->a = obj; n->t = f->t; n->cls = via;
    if (f->flags & A_FINAL && (f->t->k <= T_DOUBLE || is_str(f->t)) && f->init) {
        if (f->busy == 0) field_init(f);
        if (f->init->con && f->busy != 1 && (!obj || f->flags & A_STATIC) && (!obj || obj->op == N_THIS)) {
            n->i = f->init->i; n->f = f->init->f; n->s = f->init->s; make_con(n, f->t);
        }
    }
    return n;
}
static Node *this_node(int pos) { Node *t = mk(N_THIS, pos); t->t = class_type(C); return t; }
static Node *ambig(Node *n) {                             /* a, a.b, a.b.c: a variable, a class or a package? */
    if (n->op == N_NAME) {
        for (Var *v = vars; v; v = v->up) if (v->name == n->s) { n->op = N_LOCAL; n->var = v; n->t = v->t; return n; }
        Field *f = find_field(C, n->s);
        if (f) {
            if (!(f->flags & A_STATIC) && still) { ERR(n->pos, "Can't make a static reference to nonstatic variable %s in class %s.", n->s, dotted(f->cls->name)); return bad(n); }
            if (!M && !setting && f->cls == C && f->pos >= n->pos && !(f->flags & A_STATIC) == !still) { ERR(n->pos, "Can't make forward reference to %s in class %s.", n->s, dotted(C->name)); return bad(n); }
            return use_field(n, f, f->flags & A_STATIC ? NULL : this_node(n->pos), C);
        }
        Class *c = lookup(C->unit, n->s);
        if (c) { n->op = N_TYPE; n->cls = c; n->t = class_type(c); } else n->op = N_PKG;
        return n;
    }
    if (n->op != N_DOT) return ex(n);
    Node *a = n->a = ambig(n->a);
    if (a->op == N_ERR || (a->t && a->t->k == T_ERR)) return bad(n);
    if (a->op == N_PKG) {
        Class *c = get_class(fmt("%s/%s", a->s, n->s)); char *full = c->name;
        if (load(c)) {
            if (!(c->flags & A_PUBLIC) && !same_pkg(c, C)) ERR(n->pos, "Class %s is not public in its package.", dotted(c->name));
            n->op = N_TYPE; n->cls = c; n->t = class_type(c);
        } else { n->op = N_PKG; n->s = full; }
        return n;
    }
    if (a->op == N_TYPE) {
        Field *f = find_field(a->cls, n->s);
        if (!f) { ERR(n->pos, "No variable %s defined in class %s.", n->s, dotted(a->cls->name)); return bad(n); }
        if (!(f->flags & A_STATIC)) { ERR(n->pos, "Can't make a static reference to nonstatic variable %s in class %s.", n->s, dotted(f->cls->name)); return bad(n); }
        return use_field(n, f, NULL, a->cls);
    }
    if (a->t->k == T_ARRAY) {
        if (!strcmp(n->s, "length")) { n->op = N_ARRLEN; n->t = &t_int; return n; }
        ERR(n->pos, "No variable %s defined in %s.", n->s, show(a->t)); return bad(n);
    }
    if (a->t->k != T_CLASS) { ERR(n->pos, "Attempt to reference field %s in a %s.", n->s, show(a->t)); return bad(n); }
    Field *f = find_field(a->t->c, n->s);
    if (!f) { ERR(n->pos, "No variable %s defined in class %s.", n->s, dotted(a->t->c->name)); return bad(n); }
    return use_field(n, f, a, a->t->c);
}
typedef struct Cand { Method **m; int n, cap; } Cand;
static void collect(Class *c, const char *s, Cand *k) {
    members(c);
    for (Method *m = c->methods; m; m = m->next) if (m->name == s) {
        int hidden = 0; for (int i = 0; i < k->n; i++) hidden |= same_args(k->m[i], m);
        if (hidden) continue;
        if (k->n == k->cap) k->m = realloc(k->m, sizeof(Method *) * (size_t)(k->cap = k->cap * 2 + 8));
        k->m[k->n++] = m;
    }
    if (*s == '<') return;
    if (c->super) collect(c->super, s, k);
    for (int i = 0; i < c->nif; i++) collect(c->ifs[i], s, k);
}
static Method *choose(Node *n, Class *c, const char *s, Class *via) {      /* the most specific one that fits; converts the arguments */
    Cand k = {0}; Method *best = NULL; int na = 0, err = 0, hidden = 0, narrow = 0;
    for (Node **e = &n->b; *e; e = &(*e)->next, na++) { Node *next = (*e)->next; *e = ex(*e); (*e)->next = next; if ((*e)->t->k == T_ERR) err = 1; else if ((*e)->t->k == T_VOID) { ERR((*e)->pos, "Can't use void as an argument."); err = 1; } }
    collect(c, s, &k);
    if (err) { free(k.m); return NULL; }
    int fit = 0;
    for (int i = 0; i < k.n; i++) {
        Method *m = k.m[i]; int j = 0; Node *a = n->b;
        if (m->np != na) continue;
        while (a && widens(a->t, m->p[j])) a = a->next, j++;
        if (a) { narrow = 1; continue; }
        if (!accessible(m->flags, m->cls, via)) { hidden = 1; continue; }
        k.m[fit++] = m;
    }
    for (int i = 0; i < fit && !best; i++) {
        int ok = 1;
        for (int j = 0; j < fit && ok; j++) for (int p = 0; p < na && ok; p++) ok = widens(k.m[i]->p[p], k.m[j]->p[p]);
        if (ok) best = k.m[i];
    }
    const char *kind = *s == '<' ? "constructor" : "method"; char *types = (char *)"";
    for (Node *a = n->b; a; a = a->next) types = fmt("%s%s%s", types, *types ? ", " : "", show(a->t));
    const char *cn = strrchr(c->name, '/'); char *call = fmt("%s(%s)", *s == '<' ? cn ? cn + 1 : c->name : s, types);
    if (!best) {
        if (fit) ERR(n->pos, "Reference to %s is ambiguous. It is defined in %s and %s.", call, sig(k.m[0]), sig(k.m[1]));
        else if (hidden) ERR(n->pos, "No %s matching %s is accessible from class %s.", kind, call, dotted(C->name));
        else if (k.n == 1 && narrow) ERR(n->pos, "Incompatible type for %s. The arguments are (%s) but %s is wanted.", kind, types, sig(k.m[0]));
        else if (k.n == 1) ERR(n->pos, "Wrong number of arguments in %s. %s is wanted.", kind, sig(k.m[0]));
        else ERR(n->pos, "No %s matching %s found in class %s.", kind, call, dotted(c->name));
    } else {
        int j = 0;
        for (Node **e = &n->b; *e; e = &(*e)->next, j++) { Node *next = (*e)->next; *e = cast(*e, best->p[j]); (*e)->next = next; }
    }
    free(k.m);
    return best;
}
static Node *call(Node *n) {
    Class *c = C, *via = NULL; Node *a = n->a; int type = 0;
    if (a) {
        a = n->a = a->op == N_SUPER ? ex(a) : ambig(a);
        if (a->op == N_PKG) { char *q = strchr(a->s, '/'); ERR(a->pos, "Undefined variable or class name: %.*s.", (int)(q ? q - a->s : (long)strlen(a->s)), a->s); bad(a); }
        if (a->t->k == T_ERR) { for (Node *b = n->b; b; ) { Node *next = b->next; ex(b); b = next; } return bad(n); }
        if (a->t->k == T_ARRAY) c = c_object;
        else if (a->t->k != T_CLASS) { ERR(n->pos, "Can't invoke a method on a %s.", show(a->t)); return bad(n); }
        else c = a->t->c;
        type = a->op == N_TYPE;
        if (!type && a->op != N_SUPER && a->t->k != T_ARRAY) via = c;
    }
    Method *m = choose(n, c, n->s, via);
    if (!m) return bad(n);
    if (!(m->flags & A_STATIC)) {
        if (type || (!a && still)) { ERR(n->pos, "Can't make static reference to method %s in class %s.", sig(m), dotted(m->cls->name)); return bad(n); }
        if (!a) n->a = this_node(n->pos);
        else if (a->op == N_SUPER && m->flags & A_ABSTRACT) { ERR(n->pos, "Abstract methods can't be called directly: %s in class %s.", sig(m), dotted(m->cls->name)); return bad(n); }
    } else if (type || (a && (a->op == N_SUPER || a->op == N_THIS))) n->a = NULL;
    n->m = m; n->t = m->ret; n->cls = a && a->t->k == T_ARRAY ? NULL : c;
    return n;
}
static Node *lvalue(Node *n, int first) {                 /* something that can be set */
    Node *a = n->a; int pos = a->pos;
    if (a->op != N_NAME && a->op != N_DOT && a->op != N_INDEX) { ERR(pos, "Invalid left hand side of assignment."); n->a = bad(a); return n->a; }
    Field *f = NULL;
    if (a->op == N_NAME || a->op == N_DOT) {              /* final ones must not turn into their value */
        setting = first && a->op == N_NAME; a = ambig(a); setting = 0;
        if (a->op == N_LIT || (a->op == N_FIELD && a->fld->flags & A_FINAL)) f = a->fld;
        if (a->op == N_LIT || f) { ERR(pos, "Can't assign a value to final variable %s.", f ? f->name : "here"); a = bad(a); }
        else if (a->op == N_TYPE || a->op == N_PKG) { ERR(pos, "Undefined variable: %s", dotted(a->s)); a = bad(a); }
        else if (a->op == N_ARRLEN) { ERR(pos, "Can't assign a value to final variable length."); a = bad(a); }
    } else a = ex(a);
    return n->a = a;
}
static Node *binary(Node *n) {
    Node *a = n->a = ex(n->a), *b = n->b = ex(n->b); Type *x = a->t, *y = b->t, *t; int o = n->o;
    if (x->k == T_ERR || y->k == T_ERR) return bad(n);
    if (o == O_ADD && (is_str(x) || is_str(y)) && x->k != T_VOID && y->k != T_VOID) {
        n->t = class_type(c_string);
        char *s, *r;
        if (a->con && b->con && (s = con_text(a)) && (r = con_text(b))) { n->s = fmt("%s%s", s, r); make_con(n, n->t); }
        return n;
    }
    if (o == O_LAND || o == O_LOR || ((o == O_AND || o == O_OR || o == O_XOR) && x->k == T_BOOL && y->k == T_BOOL)) {
        if (x->k != T_BOOL || y->k != T_BOOL) goto no;
        n->t = &t_bool; if (a->con && b->con) fold(n, &t_bool);
        return n;
    }
    if (o == O_EQ || o == O_NE) {
        if (x->k == T_BOOL && y->k == T_BOOL) { n->t = &t_bool; if (a->con && b->con) { fold(n, &t_int); n->t = &t_bool; } return n; }
        if (is_ref(x) && is_ref(y)) {
            if (!castable(x, y) && !castable(y, x)) { ERR(n->pos, "Incompatible types for %s: %s and %s can never be the same.", op_name(o), show(x), show(y)); return bad(n); }
            n->t = &t_bool;
            if (a->con && b->con) { n->i = (a->s == b->s) == (o == O_EQ); make_con(n, &t_bool); }
            return n;
        }
    }
    if (!is_num(x) || !is_num(y)) goto no;
    if (o == O_SHL || o == O_SHR || o == O_USHR) {
        if (!is_int(x) || !is_int(y)) goto no;
        n->a = cast(a, t = promote(x, &t_int)); n->b = cast(b, &t_int); n->t = t;
    } else {
        if ((o == O_AND || o == O_OR || o == O_XOR) && (!is_int(x) || !is_int(y))) goto no;
        t = promote(x, y); n->a = cast(a, t); n->b = cast(b, t); n->t = o >= O_LT && o <= O_NE ? &t_bool : t;
    }
    if (n->a->con && n->b->con) fold(n, t);
    return n;
no:
    ERR(n->pos, "Incompatible type for %s. Can't use it with %s and %s.", op_name(o), show(x), show(y));
    return bad(n);
}
static Node *ex(Node *n) {
    Type *t;
    if (n->t && n->op != N_LIT && n->op != N_ERR && n->op != N_TYPEREF) return n;         /* done before */
    switch (n->op) {
    case N_LIT: if (!n->t) n->t = class_type(c_string); return n;
    case N_ERR: return n;
    case N_NAME: case N_DOT:
        n = ambig(n);
        if (n->op == N_TYPE) { ERR(n->pos, "Undefined variable: %s", dotted(n->s)); return bad(n); }
        if (n->op == N_PKG) { char *q = strchr(n->s, '/'); Node *f = n; while (f->a) f = f->a; ERR(f->pos, "Undefined variable: %.*s", (int)(q ? q - n->s : (long)strlen(n->s)), n->s); return bad(n); }
        return n;
    case N_THIS: case N_SUPER:
        if (still) { ERR(n->pos, "Undefined variable: %s", n->op == N_THIS ? "this" : "super"); return bad(n); }
        if (n->op == N_SUPER && !C->super) { ERR(n->pos, "This class has no superclass."); return bad(n); }
        n->t = class_type(n->op == N_THIS ? C : C->super); return n;
    case N_INDEX:
        n->a = ex(n->a); n->b = ex(n->b);
        if (n->a->t->k == T_ERR || n->b->t->k == T_ERR) return bad(n);
        if (n->a->t->k != T_ARRAY) { ERR(n->pos, "[] can only be applied to arrays. It can't be applied to %s.", show(n->a->t)); return bad(n); }
        n->b = want(n->b, &t_int, "[]"); n->t = n->a->t->elem;
        return n;
    case N_CALL: return call(n);
    case N_NEW: {
        t = resolve_type(C, n->a, 0);
        if (t->k == T_ERR) { for (Node *b = n->b; b; ) { Node *next = b->next; ex(b); b = next; } return bad(n); }
        members(t->c);
        if (t->c->flags & A_ABSTRACT) { ERR(n->pos, "%s %s is abstract. It can't be instantiated.", t->c->flags & A_INTERFACE ? "Interface" : "Class", dotted(t->c->name)); return bad(n); }
        if (!(n->m = choose(n, t->c, intern("<init>", 6), t->c))) return bad(n);
        n->cls = t->c; n->t = t; return n;
    }
    case N_NEWARR:
        t = resolve_type(C, n->a, 0);
        for (Node **e = &n->b; *e; e = &(*e)->next) { Node *next = (*e)->next; *e = want(ex(*e), &t_int, "array dimension"); (*e)->next = next; n->dims++; }
        if (t->k == T_ERR) return bad(n);
        n->t = t; return n;
    case N_ARRINIT: ERR(n->pos, "Array initializers can only be used in declarations."); return bad(n);
    case N_UN: {
        Node *a = n->a = ex(n->a); int o = n->o;
        if (a->t->k == T_ERR) return bad(n);
        if (o == O_NOT ? a->t->k != T_BOOL : o == O_COM ? !is_int(a->t) : !is_num(a->t)) { ERR(n->pos, "Incompatible type for %s. Can't use it with %s.", op_name(o), show(a->t)); return bad(n); }
        t = o == O_NOT ? &t_bool : promote(a->t, &t_int);
        if (o != O_NOT) a = n->a = cast(a, t);
        n->t = t;
        if (a->con) {
            n->i = o == O_NOT ? !a->i : o == O_COM ? ~a->i : o == O_NEG ? (int64_t)(0 - (uint64_t)a->i) : a->i; n->f = o == O_NEG ? -a->f : a->f;
            if (t->k == T_INT) n->i = (int32_t)n->i;
            make_con(n, t);
        }
        return n;
    }
    case N_INC:
        lvalue(n, 0);
        if (n->a->t->k == T_ERR) return bad(n);
        if (!is_num(n->a->t)) { ERR(n->pos, "Incompatible type for %s. Can't use it with %s.", n->i > 0 ? "++" : "--", show(n->a->t)); return bad(n); }
        n->t = n->a->t; return n;
    case N_BIN: return binary(n);
    case N_ASSIGN:
        lvalue(n, 1); n->b = ex(n->b);
        if (n->a->t->k == T_ERR || n->b->t->k == T_ERR) return bad(n);
        n->b = want(n->b, n->a->t, "="); n->t = n->a->t;
        return n->b->t->k == T_ERR ? bad(n) : n;
    case N_OPASSIGN: {
        lvalue(n, 0); n->b = ex(n->b);
        Type *x = n->a->t, *y = n->b->t; int o = n->o;
        if (x->k == T_ERR || y->k == T_ERR) return bad(n);
        n->t = x;
        if (o == O_ADD && is_str(x) && y->k != T_VOID) return n;
        if (x->k == T_BOOL && y->k == T_BOOL && (o == O_AND || o == O_OR || o == O_XOR)) return n;
        int ints = o >= O_SHL && o <= O_XOR, shift = o >= O_SHL && o <= O_USHR;
        if (!is_num(x) || !is_num(y) || (ints && (!is_int(x) || !is_int(y)))) { ERR(n->pos, "Incompatible type for %s=. Can't use it with %s and %s.", op_name(o), show(x), show(y)); return bad(n); }
        n->b = cast(n->b, shift ? &t_int : promote(x, y));
        return n;
    }
    case N_COND: {
        n->a = want(ex(n->a), &t_bool, "?"); n->b = ex(n->b); n->c = ex(n->c);
        Type *x = n->b->t, *y = n->c->t;
        if (n->a->t->k == T_ERR || x->k == T_ERR || y->k == T_ERR) return bad(n);
        if (x == y && x->k != T_VOID) t = x;
        else if (is_num(x) && is_num(y)) t = fits(n->c, x) ? x : fits(n->b, y) ? y : (x->k == T_BYTE && y->k == T_SHORT) || (x->k == T_SHORT && y->k == T_BYTE) ? &t_short : promote(x, y);
        else if (is_ref(x) && is_ref(y) && widens(x, y)) t = y;
        else if (is_ref(x) && is_ref(y) && widens(y, x)) t = x;
        else { ERR(n->pos, "Incompatible type for ?:. Can't convert %s to %s.", show(y), show(x)); return bad(n); }
        n->b = cast(n->b, t); n->c = cast(n->c, t); n->t = t;
        if (n->a->con && n->b->con && n->c->con) { Node *r = n->a->i ? n->b : n->c; n->i = r->i; n->f = r->f; n->s = r->s; make_con(n, t); }
        return n;
    }
    case N_INSTOF:
        n->a = ex(n->a); t = n->b->t && !n->b->dims ? n->b->t : resolve_type(C, n->b, 0);
        if (n->a->t->k == T_ERR || t->k == T_ERR) return bad(n);
        if (!is_ref(t) || !is_ref(n->a->t) || !castable(n->a->t, t)) { ERR(n->pos, "Impossible for %s to be instance of %s.", show(n->a->t), show(t)); return bad(n); }
        n->b = mk(N_TYPE, n->b->pos); n->b->t = t; n->t = &t_bool; return n;
    case N_CAST: {
        t = resolve_type(C, n->a, 0); Node *b = ex(n->b);
        if (b->t->k == T_ERR || t->k == T_ERR) return bad(n);
        if (!castable(b->t, t)) { ERR(n->pos, "Invalid cast from %s to %s.", show(b->t), show(t)); return bad(n); }
        n->a = NULL; n->b = b;
        if (b->con && (is_num(t) || t == b->t)) { con_cast(b, t); return b; }
        n->t = t; return n;
    }
    }
    return bad(n);
}

/* ---- statements ---- */
static void st(Node *);
static void list(Node *n) { for (; n; n = n->next) st(n); }
static void new_var(Node *n) {
    for (Var *v = vars; v; v = v->up) if (v->name == n->s) { ERR(n->pos, "Variable '%s' is already defined in this method.", n->s); break; }
    Var *v = alloc(sizeof *v); v->name = n->s; v->t = n->t; v->idx = nvar++; v->up = vars; vars = v; n->var = v;
    if (nvar == 513) ERR(n->pos, "Too many variables in one method.");
}
static void inside(Node *n, Node *body) { Jump j = {jumps, n}; jumps = &j; Var *v = vars; st(body); vars = v; jumps = j.up; }
static void cond(Node **e, const char *w) { *e = want(ex(*e), &t_bool, w); }
static void st(Node *n) {
    Var *v = vars;
    if (!n) return;
    switch (n->op) {
    case N_BLOCK: list(n->a); vars = v; break;
    case N_VAR: n->t = resolve_type(C, n->a, n->dims); new_var(n); if (n->b) n->b = init_value(n->b, n->t, "declaration"); break;
    case N_EXPR: n->a = ex(n->a); break;
    case N_IF: cond(&n->a, "if"); st(n->b); vars = v; st(n->c); vars = v; break;
    case N_WHILE: cond(&n->a, "while"); inside(n, n->b); break;
    case N_DO: inside(n, n->b); cond(&n->a, "do"); break;
    case N_FOR: list(n->a); if (n->b) cond(&n->b, "for"); for (Node *c = n->c; c; c = c->next) st(c); inside(n, n->d); vars = v; break;
    case N_SWITCH: {
        n->a = ex(n->a); int ok = n->a->t->k >= T_BYTE && n->a->t->k <= T_INT, dflt = 0; Jump j = {jumps, n};
        if (!ok && is_str(n->a->t)) ERR(n->a->pos, "Switching on strings came with Java 7 (2011). This compiler knows Java 1.0.");
        else if (!ok && n->a->t->k != T_ERR) ERR(n->a->pos, "Incompatible type for switch. Can't convert %s to int.", show(n->a->t));
        jumps = &j;
        for (Node *c = n->b; c; c = c->next) {
            if (c->a) {
                c->a = ex(c->a);
                if (ok && c->a->t->k != T_ERR) {
                    if (!c->a->con) ERR(c->a->pos, "Constant expression required.");
                    else c->a = want(c->a, n->a->t, "case");
                    for (Node *d = n->b; d != c; d = d->next) if (d->a && d->a->con && c->a->con && d->a->i == c->a->i) { ERR(c->a->pos, "Duplicate case label: %lld", (long long)c->a->i); break; }
                }
            } else if (dflt++) ERR(c->pos, "Duplicate default label.");
            list(c->b);
        }
        jumps = j.up; vars = v; break;
    }
    case N_LABEL:
        for (Jump *j = jumps; j; j = j->up) if (j->st->op == N_LABEL && j->st->s == n->s) ERR(n->pos, "Label %s is already used around this one.", n->s);
        inside(n, n->a); break;
    case N_BREAK: case N_CONT:
        for (Jump *j = jumps; j; j = j->up) {
            Node *s = j->st; int loop = s->op == N_WHILE || s->op == N_DO || s->op == N_FOR;
            if (n->s) {
                if (s->op != N_LABEL || s->s != n->s) continue;
                if (n->op == N_CONT) {
                    while (s->op == N_LABEL) s = s->a;
                    if (s->op != N_WHILE && s->op != N_DO && s->op != N_FOR) { ERR(n->pos, "Can't continue %s: it is not a loop.", n->s); return; }
                }
            } else if (!loop && !(n->op == N_BREAK && s->op == N_SWITCH)) continue;
            n->a = s; return;
        }
        if (n->s) ERR(n->pos, "Undefined label: %s", n->s);
        else ERR(n->pos, "'%s' outside of %s.", n->op == N_BREAK ? "break" : "continue", n->op == N_BREAK ? "loop or switch" : "loop");
        break;
    case N_RETURN:
        if (!M) { ERR(n->pos, "'return' outside of a method."); if (n->a) ex(n->a); break; }
        if (n->a) {
            n->a = ex(n->a);
            if (M->ret == &t_void) ERR(n->pos, "'return' with value from %s.", M->ctor ? "constructor" : fmt("void %s", sig(M)));
            else n->a = want(n->a, M->ret, "return");
        } else if (M->ret != &t_void) ERR(n->pos, "'return' without value from %s.", sig(M));
        break;
    case N_THROW:
        n->a = ex(n->a);
        if (n->a->t->k != T_ERR && !(n->a->t->k == T_CLASS && subclass(n->a->t->c, get_class("java/lang/Throwable")))) ERR(n->a->pos, "Incompatible type for throw. Can't convert %s to java.lang.Throwable.", show(n->a->t));
        break;
    case N_SYNC:
        n->a = ex(n->a);
        if (n->a->t->k != T_ERR && (!is_ref(n->a->t) || n->a->t->k == T_NULL)) ERR(n->a->pos, "Incompatible type for synchronized. An object is wanted.");
        st(n->b); break;
    case N_TRY:
        st(n->a);
        for (Node *c = n->b; c; c = c->next) {
            Node *p = c->a; p->t = resolve_type(C, p->a, 0);
            if (p->t->k != T_ERR && !(p->t->k == T_CLASS && subclass(p->t->c, get_class("java/lang/Throwable")))) { ERR(p->a->pos, "Can't catch class %s; it must be a subclass of class java.lang.Throwable.", show(p->t)); p->t = &t_err; }
            new_var(p); st(c->b); vars = v;
        }
        if (n->c) st(n->c);
        break;
    case N_CTOR: {
        if (!M || !M->ctor || M->body->a != n) { ERR(n->pos, "Only constructors can invoke constructors, as the first thing they do."); break; }
        Class *k = n->o ? C->super : C;
        still = 1; n->m = k ? choose(n, k, intern("<init>", 6), NULL) : NULL; still = 0; n->cls = k;
        if (!n->o) M->calls = n->m;
        break;
    }
    }
}

static int rank(int f) { return f & A_PUBLIC ? 3 : f & A_PROTECTED ? 2 : f & A_PRIVATE ? 0 : 1; }
static void overrides(Class *c, Method *m, Class *s, int depth) {   /* every method above with the same arguments */
    if (!s || depth > 200) return;
    members(s);
    for (Method *o = s->methods; o; o = o->next) {
        if (o->name != m->name || o->flags & A_PRIVATE || !same_args(o, m)) continue;
        if (!(o->flags & (A_PUBLIC | A_PROTECTED)) && !same_pkg(c, s)) continue;
        const char *on = dotted(s->name);
        if ((o->flags ^ m->flags) & A_STATIC) ERR(m->pos, "%s methods can't be overridden by %s methods. Method %s is %s in class %s.", o->flags & A_STATIC ? "Static" : "Instance", m->flags & A_STATIC ? "static" : "instance", sig(m), o->flags & A_STATIC ? "static" : "an instance method", on);
        else if (o->flags & A_FINAL) ERR(m->pos, "Final methods can't be overridden. Method %s is final in class %s.", sig(m), on);
        else if (o->ret != m->ret && o->ret->k != T_ERR && m->ret->k != T_ERR) ERR(m->pos, "Method redefined with different return type: %s %s was %s in class %s.", show(m->ret), sig(m), show(o->ret), on);
        else if (rank(m->flags) < rank(o->flags)) ERR(m->pos, "Methods can't be overridden to be more private. Method %s is %s in class %s.", sig(m), o->flags & A_PUBLIC ? "public" : o->flags & A_PROTECTED ? "protected" : "open to the package", on);
        else for (int i = 0; i < m->nex; i++) {
            int ok = !is_checked(m->ex[i]);
            for (int j = 0; j < o->nex; j++) ok |= subclass(m->ex[i], o->ex[j]);
            if (!ok) ERR(m->pos, "Invalid exception class %s in throws clause. Method %s in class %s does not throw it.", dotted(m->ex[i]->name), sig(m), on);
        }
    }
    overrides(c, m, s->super, depth + 1);
    for (int i = 0; i < s->nif; i++) overrides(c, m, s->ifs[i], depth + 1);
}
static Method *implements(Class *c, Method *a) {
    for (Class *k = c; k; k = k->super) {
        members(k);
        for (Method *m = k->methods; m; m = m->next) if (m->name == a->name && same_args(m, a) && !(m->flags & A_STATIC)) return m;
    }
    return NULL;
}
static int complete(Class *c, Class *s) {                 /* is every abstract method of s written in c? */
    if (!s) return 1;
    members(s);
    if (s->flags & A_ABSTRACT) for (Method *a = s->methods; a; a = a->next) if (a->flags & A_ABSTRACT) {
        Method *m = implements(c, a);
        if (!m || m->flags & A_ABSTRACT) { ERR(c->pos, "class %s must be declared abstract. It does not define %s from %s %s.", dotted(c->name), sig(a), s->flags & A_INTERFACE ? "interface" : "class", dotted(s->name)); return 0; }
        if (s->flags & A_INTERFACE && !(m->flags & A_PUBLIC)) { ERR(c->pos, "Method %s in class %s must be public: it is in interface %s.", sig(m), dotted(m->cls->name), dotted(s->name)); return 0; }
    }
    for (int i = 0; i < s->nif; i++) if (!complete(c, s->ifs[i])) return 0;
    return complete(c, s->super);
}
void check_class(Class *c) {
    members(c); C = c; M = NULL; vars = NULL; jumps = NULL; nvar = 0;
    for (Node *i = c->unit->imports; i; i = i->next) if (!lookup(c->unit, i->s)) ERR(i->pos, "Class %s not found in import.", i->s);
    if (!(c->flags & A_ABSTRACT)) complete(c, c);
    for (Method *m = c->methods; m; m = m->next) {
        for (Method *o = c->methods; o != m; o = o->next) if (o->name == m->name && same_args(o, m)) { ERR(m->pos, "Duplicate method declaration: %s", sig(m)); break; }
        if (!m->ctor && !(m->flags & A_PRIVATE)) { overrides(c, m, c->super, 0); for (int i = 0; i < c->nif; i++) overrides(c, m, c->ifs[i], 0); }
        if (m->flags & A_ABSTRACT && !(c->flags & A_ABSTRACT)) ERR(m->pos, "class %s must be declared abstract. It has the abstract method %s.", dotted(c->name), sig(m));
    }
    for (Node *n = c->inits; n; n = n->next) if (n->fld) {    /* int k = x  is  k = x  at the start of every constructor */
        Field *f = n->fld; Node *g = n->a;
        C = c; field_init(f);
        Node *l = mk(N_FIELD, f->pos); l->fld = f; l->t = f->t; l->cls = c;
        if (!(f->flags & A_STATIC)) l->a = this_node(f->pos);
        g->a = l; g->b = f->init; g->t = f->t;
    }
    for (Node *n = c->inits; n; n = n->next) if (!n->fld) { M = NULL; still = 1; vars = NULL; st(n); }
    for (Method *m = c->methods; m; m = m->next) if (m->body) {
        M = m; still = m->flags & A_STATIC; vars = NULL; jumps = NULL; nvar = 0;
        for (Node *p = m->params; p; p = p->next) new_var(p);
        if (m->ctor && c->super && !(m->body->a && m->body->a->op == N_CTOR)) {
            Node *n = mk(N_CTOR, m->pos); n->o = 1; n->cls = c->super;       /* super() goes without saying */
            n->next = m->body->a; m->body->a = n;
        }
        st(m->body); m->nvars = nvar;
    }
    for (Method *m = c->methods; m; m = m->next) {
        Method *k = m; int i = 0;
        while (k && (k = k->calls) && ++i < 1000) ;
        if (k) { ERR(m->pos, "Recursive constructor invocation: %s", sig(m)); break; }
    }
    M = NULL;
}
