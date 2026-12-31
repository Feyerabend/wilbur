/* Characters to words to a tree. A file is read into 16-bit characters first, with \uXXXX
 * replaced, so that everything after works on what Java calls characters. */
#include "jc.h"
#include <errno.h>
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int nerrors;
Type t_void = {T_VOID, 0, 0, 0}, t_bool = {T_BOOL, 0, 0, 0}, t_byte = {T_BYTE, 0, 0, 0}, t_char = {T_CHAR, 0, 0, 0},
     t_short = {T_SHORT, 0, 0, 0}, t_int = {T_INT, 0, 0, 0}, t_long = {T_LONG, 0, 0, 0}, t_float = {T_FLOAT, 0, 0, 0},
     t_double = {T_DOUBLE, 0, 0, 0}, t_null = {T_NULL, 0, 0, 0}, t_err = {T_ERR, 0, 0, 0};

/* ---- small things ---- */
void *alloc(size_t n) {                      /* never freed: the program is short-lived */
    static char *p; static size_t left;
    n = (n + 15) & ~(size_t)15;
    if (n > 65536) { void *q = calloc(1, n); if (!q) { fprintf(stderr, "out of memory\n"); exit(3); } return q; }
    if (n > left) { left = 1 << 20; if (!(p = calloc(1, left))) { fprintf(stderr, "out of memory\n"); exit(3); } }
    void *q = p; p += n; left -= n;
    return q;
}
char *intern(const char *s, size_t n) {
    typedef struct I { struct I *next; size_t n; char s[]; } I;
    static I *tab[4096];
    uint32_t h = 5381;
    for (size_t i = 0; i < n; i++) h = h * 33 ^ (uint8_t)s[i];
    for (I *i = tab[h & 4095]; i; i = i->next) if (i->n == n && !memcmp(i->s, s, n)) return i->s;
    I *i = alloc(sizeof *i + n + 1);
    memcpy(i->s, s, n); i->n = n; i->next = tab[h & 4095]; tab[h & 4095] = i;
    return i->s;
}
char *fmt(const char *f, ...) {
    va_list a; char *s = NULL;
    va_start(a, f); int n = vasprintf(&s, f, a); va_end(a);
    char *r = intern(s, (size_t)n); free(s);
    return r;
}
int line_of(Unit *u, int pos) {
    uint32_t o = u->off[pos < 0 ? 0 : pos > u->n ? u->n : pos]; int l = 1;
    for (uint32_t i = 0; i < o; i++) if (u->src[i] == '\n' || (u->src[i] == '\r' && u->src[i + 1] != '\n')) l++;
    return l;
}
void error(Unit *u, int pos, const char *f, ...) {
    static Unit *lu; static int lp = -1;
    if (u == lu && pos == lp) return;        /* one complaint about one place */
    lu = u; lp = pos;
    if (++nerrors > 100) { if (nerrors == 101) fprintf(stderr, "Too many errors.\n"); return; }
    if (pos > u->n) pos = u->n;
    va_list a; va_start(a, f);
    fprintf(stderr, "%s:%d: ", u->file, line_of(u, pos)); vfprintf(stderr, f, a); fputc('\n', stderr);
    va_end(a);
    size_t o = u->off[pos], b = o, e = o;
    while (b && u->src[b - 1] != '\n' && u->src[b - 1] != '\r') b--;
    while (e < u->nsrc && u->src[e] != '\n' && u->src[e] != '\r') e++;
    if (e - b > 300) return;
    fprintf(stderr, "%.*s\n", (int)(e - b), u->src + b);
    for (; b < o; b++) if ((u->src[b] & 0xc0) != 0x80) fputc(u->src[b] == '\t' ? '\t' : ' ', stderr);
    fprintf(stderr, "^\n");
}
Node *mk(int op, int pos) { Node *n = alloc(sizeof *n); n->op = op; n->pos = pos; return n; }

char *read_all(const char *file, size_t *n) {
    FILE *f = fopen(file, "rb");
    if (!f) return NULL;
    size_t cap = 65536, len = 0, k; char *b = malloc(cap + 1);
    while ((k = fread(b + len, 1, cap - len, f)) > 0) { len += k; if (len == cap) b = realloc(b, (cap *= 2) + 1); }
    int bad = ferror(f); fclose(f);
    if (bad || len > 50000000) { free(b); return NULL; }
    b[len] = 0; *n = len;
    return b;
}

/* ---- words ---- */
enum { K_EOF, K_ID, K_KEY, K_INT, K_LONG, K_FLOAT, K_DOUBLE, K_CHAR, K_STR, K_OP };
typedef struct Tok { int k, pos, end; char *s; int64_t i; double f; int big; } Tok;
static Unit *U; static Tok *tk; static int nt, ct, at, depth; static jmp_buf stop;

static _Noreturn void fail(int pos, const char *m) { error(U, pos, "%s", m); longjmp(stop, 1); }
static _Noreturn void later(int pos, const char *what, const char *when) {
    error(U, pos, "%s came with Java %s. This compiler knows Java 1.0.", what, when); longjmp(stop, 1);
}
static int hex(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 99; }

static void decode(Unit *u) {
    const uint8_t *s = (const uint8_t *)u->src; size_t n = u->nsrc; int utf = 1;
    for (size_t i = 0; i < n && utf; i++) if (s[i] >= 0x80) {
        int k = s[i] >= 0xf0 && s[i] < 0xf5 ? 3 : s[i] >= 0xe0 && s[i] < 0xf0 ? 2 : s[i] >= 0xc2 && s[i] < 0xe0 ? 1 : 0;
        if (!k) utf = 0;
        while (k--) if ((s[++i] & 0xc0) != 0x80) { utf = 0; break; }
    }
    u->ch = malloc((n + 2) * 2 * sizeof *u->ch); u->off = malloc((n + 2) * 2 * sizeof *u->off);
    int slash = 0;
    for (size_t i = 0; i < n; ) {
        uint32_t c = s[i]; size_t o = i++;
        if (c == '\\' && !slash && s[i] == 'u') {
            size_t j = i; while (s[j] == 'u') j++;
            uint32_t v = 0; int k = 0;
            while (k < 4 && hex(s[j + (size_t)k]) < 16) v = v * 16 + (uint32_t)hex(s[j + (size_t)k++]);
            if (k == 4) { c = v; i = j + 4; }
            else { u->ch[u->n] = 0; u->off[u->n] = (uint32_t)o; error(u, u->n, "Malformed \\u escape."); }
            slash = 0;
        } else {
            slash = c == '\\' && !slash;
            if (c >= 0x80 && utf) {
                int k = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
                c &= 0x3fu >> k;
                while (k--) c = c << 6 | (s[i++] & 0x3f);
            }
        }
        if (c >= 0x10000) { c -= 0x10000; u->ch[u->n] = (uint16_t)(0xd800 | c >> 10); u->off[u->n++] = (uint32_t)o; c = 0xdc00 | (c & 1023); }
        u->ch[u->n] = (uint16_t)c; u->off[u->n++] = (uint32_t)o;
    }
    u->ch[u->n] = 0; u->off[u->n] = (uint32_t)n;
}
/* class files keep text in a UTF-8 of their own: 0 as two bytes, each half of a pair apart */
static int put(char *b, uint32_t c) {
    if (c && c < 0x80) { b[0] = (char)c; return 1; }
    if (c < 0x800) { b[0] = (char)(0xc0 | c >> 6); b[1] = (char)(0x80 | (c & 63)); return 2; }
    b[0] = (char)(0xe0 | c >> 12); b[1] = (char)(0x80 | (c >> 6 & 63)); b[2] = (char)(0x80 | (c & 63));
    return 3;
}
static Tok *add(int k, int pos, int end) {
    if (nt == ct) tk = realloc(tk, sizeof *tk * (size_t)(ct = ct ? ct * 2 : 1024));
    Tok *t = &tk[nt++]; memset(t, 0, sizeof *t); t->k = k; t->pos = pos; t->end = end; t->s = (char *)"";
    return t;
}
static int letter(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$' || c >= 0xc0; }
static int digit(int c) { return c >= '0' && c <= '9'; }
static int escape(const uint16_t *c, int *i, int e) {     /* after a backslash */
    int k = *i < e ? c[(*i)++] : 0;
    switch (k) {
    case 'n': return '\n'; case 't': return '\t'; case 'b': return '\b'; case 'r': return '\r'; case 'f': return '\f';
    case '\\': case '\'': case '"': return k;
    }
    if (k < '0' || k > '7') fail(*i - 1, "Invalid escape character.");
    int v = k - '0', max = k <= '3' ? 2 : 1;
    while (max-- && *i < e && c[*i] >= '0' && c[*i] <= '7') v = v * 8 + c[(*i)++] - '0';
    return v;
}
static void number(const uint16_t *c, int *pi, int e) {
    int p = *pi, i = p, real = 0; char b[512]; int n = 0;
    if (c[i] == '0' && i + 1 < e && (c[i + 1] | 32) == 'x') {
        uint64_t v = 0; int d = 0, over = 0;
        for (i += 2; i < e && hex(c[i]) < 16; i++, d++) { if (v >> 60) over = 1; v = v << 4 | (uint64_t)hex(c[i]); }
        if (!d) fail(p, "Hex numbers must contain at least one digit.");
        int l = i < e && (c[i] | 32) == 'l';
        if (over || (!l && v >> 32)) fail(p, "Numeric overflow.");
        Tok *t = add(l ? K_LONG : K_INT, p, i + l); t->i = l ? (int64_t)v : (int32_t)v; *pi = i + l;
    } else {
        int j = i; while (j < e && digit(c[j])) j++;
        if (j < e && (c[j] == '.' || (c[j] | 32) == 'e' || (c[j] | 32) == 'f' || (c[j] | 32) == 'd')) real = 1;
        if (real) {
            while (i < e && n < 500 && (digit(c[i]) || c[i] == '.' || (c[i] | 32) == 'e' || ((c[i] == '+' || c[i] == '-') && (c[i - 1] | 32) == 'e'))) {
                if (c[i] == '.' && memchr(b, '.', (size_t)n)) break;
                b[n++] = (char)c[i++];
            }
            b[n] = 0;
            char *end; int f = i < e && (c[i] | 32) == 'f', suf = f || (i < e && (c[i] | 32) == 'd');
            double v = f ? (double)strtof(b, &end) : strtod(b, &end);
            if (*end) fail(p, "Malformed floating point literal.");
            int nz = 0; for (char *q = b; *q && (*q | 32) != 'e'; q++) if (*q >= '1' && *q <= '9') nz = 1;
            if (isinf(v) || (v == 0 && nz)) fail(p, "Numeric overflow.");
            add(f ? K_FLOAT : K_DOUBLE, p, i + suf)->f = v; *pi = i + suf;
        } else {
            unsigned base = c[i] == '0' && j > i + 1 ? 8 : 10; uint64_t v = 0; int over = 0;
            for (; i < j; i++) {
                unsigned d = (unsigned)c[i] - '0';
                if (d >= base) fail(p, "Invalid octal number.");
                if (v > (UINT64_MAX - d) / base) over = 1;
                v = v * base + d;
            }
            int l = i < e && (c[i] | 32) == 'l';
            uint64_t max = l ? (base == 8 ? UINT64_MAX : (uint64_t)1 << 63) : base == 8 ? 0xffffffffu : 0x80000000u;
            if (over || v > max) fail(p, "Numeric overflow.");
            Tok *t = add(l ? K_LONG : K_INT, p, i + l);
            t->big = base == 10 && v == max; t->i = l ? (int64_t)v : (int32_t)(uint32_t)v; *pi = i + l;
        }
    }
    if (*pi < e && (letter(c[*pi]) || digit(c[*pi]))) fail(*pi, "Invalid character in number.");
}
static const char *keys[] = {"abstract","boolean","break","byte","case","catch","char","class","const","continue","default","do",
    "double","else","extends","false","final","finally","float","for","goto","if","implements","import","instanceof","int",
    "interface","long","native","new","null","package","private","protected","public","return","short","static","super",
    "switch","synchronized","this","throw","throws","transient","true","try","void","volatile","while",0};
static const char *ops[] = {">>>=","<<=",">>=",">>>","==","<=",">=","!=","&&","||","++","--","+=","-=","*=","/=","&=","|=","^=","%=","<<",">>",0};
static void words(void) {
    const uint16_t *c = U->ch; int e = U->n, i = 0;
    if (e && c[0] == 0xfeff) i++;
    while (i < e) {
        int p = i, k = c[i];
        if (k == ' ' || k == '\t' || k == '\n' || k == '\r' || k == '\f' || (k == 26 && i == e - 1)) { i++; continue; }
        if (k == '/' && i + 1 < e && c[i + 1] == '/') { while (i < e && c[i] != '\n' && c[i] != '\r') i++; continue; }
        if (k == '/' && i + 1 < e && c[i + 1] == '*') {
            for (i += 2; i + 1 < e && !(c[i] == '*' && c[i + 1] == '/'); ) i++;
            if (i + 1 >= e) fail(p, "Comment not terminated at end of input.");
            i += 2; continue;
        }
        if (letter(k)) {
            char b[1600]; int n = 0;
            while (i < e && (letter(c[i]) || digit(c[i]))) { if (n > 1500) fail(p, "Name too long."); n += put(b + n, c[i++]); }
            b[n] = 0;
            int key = 0; for (const char **q = keys; *q; q++) if (!strcmp(*q, b)) key = 1;
            add(key ? K_KEY : K_ID, p, i)->s = intern(b, (size_t)n);
        } else if (digit(k) || (k == '.' && i + 1 < e && digit(c[i + 1]))) number(c, &i, e);
        else if (k == '"') {
            size_t cap = 256, n = 0; char *b = malloc(cap);
            if (i + 2 < e && c[i + 1] == '"' && c[i + 2] == '"') later(p, "Text blocks", "15 (2020)");
            for (i++; ; ) {
                if (i >= e || c[i] == '\n' || c[i] == '\r') fail(p, "String not terminated at end of line.");
                int x = c[i++];
                if (x == '"') break;
                if (x == '\\') x = escape(c, &i, e);
                if (n + 4 > cap) b = realloc(b, cap *= 2);
                n += (size_t)put(b + n, (uint32_t)x);
            }
            if (n > 65535) fail(p, "String literal too long.");
            add(K_STR, p, i)->s = intern(b, n); free(b);
        } else if (k == '\'') {
            i++;
            int x = i < e ? c[i++] : 0;
            if (x == '\'' || x == '\n' || x == '\r') fail(p, "Invalid character constant.");
            if (x == '\\') x = escape(c, &i, e);
            if (i >= e || c[i++] != '\'') fail(p, "Invalid character constant.");
            add(K_CHAR, p, i)->i = x;
        } else {
            const char **q; size_t n = 1;
            if (k == '@') later(p, "Annotations", "5 (2004)");
            if (k == '-' && i + 1 < e && c[i + 1] == '>') later(p, "Arrows (->)", "8 (2014)");
            if (k == ':' && i + 1 < e && c[i + 1] == ':') later(p, "Method references (::)", "8 (2014)");
            for (q = ops; *q; q++) {
                n = strlen(*q); size_t j = 0;
                while (j < n && i + (int)j < e && c[i + (int)j] == (uint8_t)(*q)[j]) j++;
                if (j == n) break;
            }
            if (*q) { add(K_OP, p, i + (int)n)->s = intern(*q, n); i += (int)n; }
            else {
                char o = (char)k;
                if (k > 126 || !strchr("(){}[];,.=<>!~?:+-*/&|^%", k)) fail(p, "Invalid character in input.");
                add(K_OP, p, ++i)->s = intern(&o, 1);
            }
        }
    }
    for (int j = 0; j < 8; j++) add(K_EOF, e, e);          /* room to look ahead */
}

/* ---- the tree ---- */
static Tok *T(void) { return &tk[at]; }
static int isat(int i, const char *s) { return (tk[i].k == K_OP || tk[i].k == K_KEY) && !strcmp(tk[i].s, s); }
static int is(const char *s) { return isat(at, s); }
static int eat(const char *s) { if (!is(s)) return 0; at++; return 1; }
static void need(const char *s) {
    if (eat(s)) return;
    char b[40]; snprintf(b, sizeof b, "'%s' expected.", s);
    int e = at ? tk[at - 1].end : 0;                      /* point just after what came before */
    fail(*s == ';' || *s == ')' || *s == ']' ? (e ? e - 1 : 0) : T()->pos, b);
}
static char *ident(void) { if (T()->k != K_ID) fail(T()->pos, "Identifier expected."); return tk[at++].s; }
static void deeper(void) { if (++depth > 400) fail(T()->pos, "Too deeply nested."); }

static Type *prim_at(int i) {
    static const struct { const char *s; Type *t; } p[] = {{"boolean",&t_bool},{"byte",&t_byte},{"char",&t_char},{"short",&t_short},
        {"int",&t_int},{"long",&t_long},{"float",&t_float},{"double",&t_double}};
    if (tk[i].k == K_KEY) for (int k = 0; k < 8; k++) if (!strcmp(p[k].s, tk[i].s)) return p[k].t;
    return NULL;
}
static char *name(void) {
    char *s = ident();
    while (is(".") && tk[at + 1].k == K_ID) { at++; s = fmt("%s.%s", s, tk[at++].s); }
    return s;
}
static int dims(void) { int d = 0; while (is("[") && isat(at + 1, "]")) { at += 2; if (++d > 255) fail(T()->pos, "Too many dimensions."); } return d; }
static Node *type(int arrays) {
    Node *n = mk(N_TYPEREF, T()->pos);
    if ((n->t = prim_at(at))) at++; else n->s = name();
    if (is("<")) later(T()->pos, "Generic types", "5 (2004)");
    if (arrays) n->dims = dims();
    return n;
}
static Node *expr(void), *unary(void), *block(void), *statement(void);

static Node *arrinit(void) {
    Node *n = mk(N_ARRINIT, T()->pos), **e = &n->a;
    deeper(); need("{");
    while (!is("}")) {
        *e = is("{") ? arrinit() : expr();
        e = &(*e)->next;
        if (!eat(",")) break;
    }
    need("}"); depth--;
    return n;
}
static Node *args(void) {
    Node *l = NULL, **e = &l; int n = 0;
    need("(");
    if (!is(")")) do { *e = expr(); e = &(*e)->next; if (++n > 254) fail(T()->pos, "Too many arguments."); } while (eat(","));
    need(")");
    return l;
}
static Node *primary(void) {
    Tok *t = T(); Node *n = mk(N_LIT, t->pos);
    switch (t->k) {
    case K_INT: case K_LONG:
        if (t->big) fail(t->pos, "Numeric overflow.");
        n->t = t->k == K_INT ? &t_int : &t_long; n->i = t->i; n->con = 1; at++; break;
    case K_FLOAT: case K_DOUBLE: n->t = t->k == K_FLOAT ? &t_float : &t_double; n->f = t->f; n->con = 1; at++; break;
    case K_CHAR: n->t = &t_char; n->i = t->i; n->con = 1; at++; break;
    case K_STR: n->s = t->s; n->con = 1; at++; break;             /* the type is filled in by check.c */
    case K_ID:
        at++;
        if (is("(")) { n->op = N_CALL; n->s = t->s; n->b = args(); }
        else { n->op = N_NAME; n->s = t->s; }
        break;
    case K_KEY:
        if (eat("true") || eat("false")) { n->t = &t_bool; n->i = *t->s == 't'; n->con = 1; }
        else if (eat("null")) n->t = &t_null;
        else if (eat("this")) n->op = N_THIS;
        else if (eat("super")) { n->op = N_SUPER; if (!is(".")) fail(T()->pos, "'.' expected."); }
        else if (eat("new")) {
            n->a = type(0);
            if (is("(")) {
                if (n->a->t) fail(n->a->pos, "'[' expected.");
                n->op = N_NEW; n->b = args();
                if (is("{")) later(T()->pos, "Anonymous classes", "1.1 (1997)");
            } else {
                Node **e = &n->b;
                n->op = N_NEWARR;
                if (!is("[")) fail(T()->pos, "'(' or '[' expected.");
                if (isat(at + 1, "]")) {
                    dims();
                    if (is("{")) later(T()->pos, "Arrays with values after new", "1.1 (1997)");
                    fail(T()->pos, "Array dimension missing.");
                }
                while (is("[") && !isat(at + 1, "]")) { at++; *e = expr(); e = &(*e)->next; need("]"); n->a->dims++; }
                n->a->dims += dims();
                if (n->a->dims > 255) fail(n->pos, "Too many dimensions.");
                return n;                                 /* new int[3][0] is one thing, not an element */
            }
        } else if (prim_at(at) || is("void")) {
            int j = at + 1; while (isat(j, "[") && isat(j + 1, "]")) j += 2;
            if (isat(j, ".") && isat(j + 1, "class")) later(t->pos, "Class literals", "1.1 (1997)");
            fail(t->pos, "Invalid expression.");
        } else fail(t->pos, "Invalid expression.");
        break;
    default:
        if (!eat("(")) fail(t->pos, t->k == K_EOF ? "Unexpected end of input." : "Invalid expression.");
        deeper(); n = expr(); need(")"); depth--;
        n->flag |= 1;                                     /* had parentheses: (a) = 1 is fine, a.b as a name is not */
    }
    return n;
}
static Node *postfix(void) {
    Node *n = primary();
    for (int links = 0; ; ) {
        Node *m; int p = T()->pos;
        if (is("[") && isat(at + 1, "]") && (n->op == N_NAME || n->op == N_DOT)) {
            int j = at; while (isat(j, "[") && isat(j + 1, "]")) j += 2;
            if (isat(j, ".") && isat(j + 1, "class")) later(p, "Class literals", "1.1 (1997)");
        }
        if (is("[") && n->op != N_NEWARR) { at++; m = mk(N_INDEX, p); m->a = n; m->b = expr(); need("]"); }
        else if (eat(".")) {
            if (is("class")) later(T()->pos, "Class literals", "1.1 (1997)");
            if (is("new") || is("this") || is("super")) later(T()->pos, "Inner classes", "1.1 (1997)");
            p = T()->pos;
            char *s = ident();
            if (is("(")) { m = mk(N_CALL, p); m->a = n; m->s = s; m->b = args(); }
            else { m = mk(N_DOT, p); m->a = n; m->s = s; }
        } else if (is("++") || is("--")) { m = mk(N_INC, p); m->a = n; m->i = is("++") ? 1 : -1; m->dims = 1; at++; }
        else return n;
        if (++links > 1000) fail(p, "Too deeply nested.");
        n = m;
    }
}
static int is_cast(void) {                                /* at "(" */
    int i = at + 1;
    if (prim_at(i)) { for (i++; isat(i, "[") && isat(i + 1, "]"); ) i += 2; return isat(i, ")"); }
    if (tk[i].k != K_ID) return 0;
    for (i++; isat(i, ".") && tk[i + 1].k == K_ID; ) i += 2;
    int arr = 0; while (isat(i, "[") && isat(i + 1, "]")) i += 2, arr = 1;
    if (!isat(i, ")")) return 0;
    i++;
    return arr || tk[i].k == K_ID || (tk[i].k >= K_INT && tk[i].k <= K_STR) || isat(i, "(") || isat(i, "!") || isat(i, "~") ||
        isat(i, "this") || isat(i, "super") || isat(i, "new") || isat(i, "null") || isat(i, "true") || isat(i, "false");
}
static Node *unary(void) {
    Node *n; Tok *t = T(); int p = t->pos;
    deeper();
    if (is("++") || is("--")) { n = mk(N_INC, p); n->i = is("++") ? 1 : -1; at++; n->a = unary(); }
    else if (is("-") && (tk[at + 1].k == K_INT || tk[at + 1].k == K_LONG) && tk[at + 1].big) {   /* the smallest number */
        n = mk(N_LIT, p); n->con = 1; n->i = tk[at + 1].i; n->t = tk[at + 1].k == K_INT ? &t_int : &t_long; at += 2;
    }
    else if (is("-") || is("+") || is("!") || is("~")) {
        n = mk(N_UN, p); n->o = is("-") ? O_NEG : is("+") ? O_POS : is("!") ? O_NOT : O_COM; at++; n->a = unary();
    }
    else if (is("(") && is_cast()) { at++; n = mk(N_CAST, p); n->a = type(1); need(")"); n->b = unary(); }
    else n = postfix();
    depth--;
    return n;
}
static int binop(int *o) {
    static const struct { const char *s; int o, p; } b[] = {{"*",O_MUL,10},{"/",O_DIV,10},{"%",O_REM,10},{"+",O_ADD,9},{"-",O_SUB,9},
        {"<<",O_SHL,8},{">>",O_SHR,8},{">>>",O_USHR,8},{"<",O_LT,7},{">",O_GT,7},{"<=",O_LE,7},{">=",O_GE,7},{"instanceof",-1,7},
        {"==",O_EQ,6},{"!=",O_NE,6},{"&",O_AND,5},{"^",O_XOR,4},{"|",O_OR,3},{"&&",O_LAND,2},{"||",O_LOR,1}};
    if (T()->k == K_OP || T()->k == K_KEY) for (int i = 0; i < 20; i++) if (!strcmp(b[i].s, T()->s)) { *o = b[i].o; return b[i].p; }
    return 0;
}
static Node *binary(int min) {
    Node *n = unary(); int o, p, count = 0;
    while ((p = binop(&o)) >= min && p) {
        Node *m = mk(o < 0 ? N_INSTOF : N_BIN, T()->pos); at++;
        m->a = n; m->o = o;
        if (o < 0) { m->b = type(1); if (T()->k == K_ID) later(T()->pos, "Naming the result of instanceof", "16 (2021)"); }
        else m->b = binary(p + 1);
        n = m;
        if (++count > 3000) fail(n->pos, "Expression too long.");
    }
    return n;
}
static Node *expr(void) {
    static const char *as[] = {"*=","/=","%=","+=","-=","<<=",">>=",">>>=","&=","^=","|="};
    static const int ao[] = {O_MUL,O_DIV,O_REM,O_ADD,O_SUB,O_SHL,O_SHR,O_USHR,O_AND,O_XOR,O_OR};
    deeper();
    Node *n = binary(1), *m; int p = T()->pos;
    if (eat("?")) { m = mk(N_COND, p); m->a = n; m->b = expr(); need(":"); m->c = expr(); n = m; }
    else if (eat("=")) { m = mk(N_ASSIGN, p); m->a = n; m->b = expr(); n = m; }
    else if (T()->k == K_OP) for (int i = 0; i < 11; i++) if (eat(as[i])) { m = mk(N_OPASSIGN, p); m->o = ao[i]; m->a = n; m->b = expr(); n = m; break; }
    if (n->op == N_COND && (is("=") )) fail(T()->pos, "Invalid left hand side of assignment.");
    depth--;
    return n;
}

/* ---- statements ---- */
static int is_decl(void) {
    int i = at;
    if (prim_at(i)) return !isat(i + 1, ".") && !(isat(i + 1, "[") && isat(i + 2, "]") && isat(i + 3, "."));
    if (tk[i].k != K_ID) return 0;
    for (i++; isat(i, ".") && tk[i + 1].k == K_ID; ) i += 2;
    if (isat(i, "<")) {                                   /* Vector<String> v */
        int d = 0, j = i;
        for (; tk[j].k == K_ID || isat(j, "<") || isat(j, ">") || isat(j, ">>") || isat(j, ",") || isat(j, ".") || isat(j, "?") || isat(j, "[") || isat(j, "]") || isat(j, "extends"); j++) {
            d += isat(j, "<") - isat(j, ">") - 2 * isat(j, ">>");
            if (d <= 0) { if (tk[j + 1].k == K_ID) later(tk[i].pos, "Generic types", "5 (2004)"); break; }
        }
    }
    while (isat(i, "[") && isat(i + 1, "]")) i += 2;
    return tk[i].k == K_ID;
}
static Node *vars(void) {                                 /* int a = 1, b[] */
    Node *ty = type(1), *l = NULL, **e = &l;
    do {
        Node *v = mk(N_VAR, T()->pos);
        v->s = ident(); v->a = ty; v->dims = dims();
        if (is(":")) later(T()->pos, "The for loop over a collection", "5 (2004)");
        if (eat("=")) v->b = is("{") ? arrinit() : expr();
        *e = v; e = &v->next;
    } while (eat(","));
    return l;
}
static Node *statexpr(void) {
    int p = T()->pos;
    Node *n = mk(N_EXPR, p); n->a = expr();
    int o = n->a->op;
    if ((n->a->flag & 1) || (o != N_ASSIGN && o != N_OPASSIGN && o != N_INC && o != N_CALL && o != N_NEW)) {
        if (n->a->op == N_NAME && T()->k == K_ID) fail(T()->pos, "';' expected.");
        error(U, p, "Invalid expression statement.");
        longjmp(stop, 1);
    }
    return n;
}
static Node *paren(void) { need("("); Node *n = expr(); need(")"); return n; }
static Node *body(void) {
    if (is_decl()) fail(T()->pos, "Invalid declaration.");
    return statement();
}
static Node *statement(void) {
    Tok *t = T(); Node *n = mk(N_EMPTY, t->pos);
    if (is("{")) return block();
    if (eat(";")) return n;
    deeper();
    if (t->k == K_ID && isat(at + 1, ":")) { at += 2; n->op = N_LABEL; n->s = t->s; n->a = body(); }
    else if (eat("if")) { n->op = N_IF; n->a = paren(); n->b = body(); if (eat("else")) n->c = body(); }
    else if (eat("while")) { n->op = N_WHILE; n->a = paren(); n->b = body(); }
    else if (eat("do")) { n->op = N_DO; n->b = body(); need("while"); n->a = paren(); need(";"); }
    else if (eat("for")) {
        Node **e; n->op = N_FOR; need("(");
        if (is("final")) later(T()->pos, "Final variables", "1.1 (1997)");
        if (!is(";")) { if (is_decl()) n->a = vars(); else { e = &n->a; do { *e = statexpr(); e = &(*e)->next; } while (eat(",")); } }
        need(";"); if (!is(";")) n->b = expr();
        need(";"); if (!is(")")) { e = &n->c; do { *e = statexpr(); e = &(*e)->next; } while (eat(",")); }
        need(")"); n->d = body();
    }
    else if (eat("switch")) {
        Node **e = &n->b, **s = NULL; n->op = N_SWITCH; n->a = paren(); need("{");
        while (!eat("}")) {
            Node *c = mk(N_CASE, T()->pos);
            if (eat("case")) { c->a = expr(); if (is(",")) later(T()->pos, "Several values after case", "14 (2020)"); need(":"); }
            else if (eat("default")) need(":");
            else c = NULL;
            if (c) { *e = c; e = &c->next; s = &c->b; continue; }
            if (!s) fail(T()->pos, "'case' or 'default' expected.");
            if (T()->k == K_EOF) fail(T()->pos, "'}' expected.");
            if (is_decl()) { *s = vars(); need(";"); } else *s = statement();
            while (*s) s = &(*s)->next;
        }
    }
    else if (eat("break") || eat("continue")) { n->op = *t->s == 'b' ? N_BREAK : N_CONT; if (T()->k == K_ID) n->s = ident(); need(";"); }
    else if (eat("return")) { n->op = N_RETURN; if (!is(";")) n->a = expr(); need(";"); }
    else if (eat("throw")) { n->op = N_THROW; n->a = expr(); need(";"); }
    else if (eat("synchronized")) { n->op = N_SYNC; n->a = paren(); n->b = block(); }
    else if (eat("try")) {
        Node **e = &n->b; n->op = N_TRY;
        if (is("(")) later(T()->pos, "Try with resources", "7 (2011)");
        n->a = block();
        while (is("catch")) {
            Node *c = mk(N_CATCH, T()->pos), *v; at++; need("(");
            if (is("final")) later(T()->pos, "Final variables", "1.1 (1997)");
            Node *ty = type(1);
            if (is("|")) later(T()->pos, "Catching several types", "7 (2011)");
            v = mk(N_VAR, T()->pos); v->a = ty; v->s = ident();
            need(")"); c->a = v; c->b = block(); *e = c; e = &c->next;
        }
        if (eat("finally")) n->c = block();
        if (!n->b && !n->c) fail(t->pos, "'try' without 'catch' or 'finally'.");
    }
    else if (is("case") || is("default")) fail(t->pos, "'case' or 'default' outside of switch.");
    else if (t->k == K_ID && !strcmp(t->s, "assert") && (tk[at + 1].k != K_OP || isat(at + 1, "!"))) later(t->pos, "Assertions", "1.4 (2002)");
    else if (is("else")) fail(t->pos, "'else' without 'if'.");
    else if (is("catch") || is("finally")) fail(t->pos, "'catch' or 'finally' without 'try'.");
    else if ((is("this") || is("super")) && isat(at + 1, "(")) { n->op = N_CTOR; n->o = is("super"); at++; n->b = args(); need(";"); }
    else { n = statexpr(); need(";"); }
    depth--;
    return n;
}
static Node *block(void) {
    Node *n = mk(N_BLOCK, T()->pos), **e = &n->a;
    deeper(); need("{");
    while (!is("}")) {
        if (T()->k == K_EOF) fail(T()->pos, "'}' expected.");
        if (is("class") || is("interface") || is("abstract") || (is("final") && isat(at + 1, "class"))) later(T()->pos, "Classes inside methods", "1.1 (1997)");
        if (is("final")) later(T()->pos, "Final variables", "1.1 (1997)");
        if (is_decl()) { *e = vars(); need(";"); } else *e = statement();
        while (*e) e = &(*e)->next;
    }
    n->i = T()->pos; at++; depth--;
    return n;
}

/* ---- classes ---- */
static int modifiers(void) {
    static const char *w[] = {"public","private","protected","static","final","synchronized","volatile","transient","native",0,"abstract"};
    int f = 0;
    for (;;) {
        int i; for (i = 0; i < 11; i++) if (w[i] && is(w[i])) break;
        if (i == 11) break;
        if (f & 1 << i) fail(T()->pos, "Repeated modifier.");
        f |= 1 << i; at++;
    }
    int a = f & (A_PUBLIC | A_PRIVATE | A_PROTECTED);
    if (a & (a - 1)) fail(tk[at - 1].pos, "Only one of public, private and protected may be used.");
    return f;
}
static void only(int f, int allowed, int pos) { if (f & ~allowed) fail(pos, "This declaration cannot have that modifier."); }

static void member(Class *c) {
    static Class *of; static Node **ie;
    if (of != c) { of = c; ie = &c->inits; }
    int start = T()->pos, face = c->flags & A_INTERFACE;
    if (eat(";")) return;
    if (is("{")) later(start, "Initializer blocks that are not static", "1.1 (1997)");
    if (is("static") && isat(at + 1, "{")) {
        if (face) fail(start, "An interface cannot have a static block.");
        at++; Node *b = block(); *ie = b; ie = &b->next; b->flag |= 2; return;
    }
    int f = modifiers(), p = T()->pos;
    if (is("class") || is("interface")) later(p, "Classes inside classes", "1.1 (1997)");
    if (T()->k == K_ID && !strcmp(T()->s, "enum") && tk[at + 1].k == K_ID && (isat(at + 2, "{") || isat(at + 2, "implements"))) later(p, "Enumerations", "5 (2004)");
    if (is("<")) later(p, "Generic methods", "5 (2004)");
    if (is("default")) later(p, "Methods with a body in interfaces", "8 (2014)");
    Method *m = alloc(sizeof *m); m->cls = c; m->pos = p;
    char *cn = strrchr(c->name, '/'); cn = cn ? cn + 1 : c->name;
    if (T()->k == K_ID && isat(at + 1, "(")) {
        if (strcmp(T()->s, cn)) fail(p, "Invalid method declaration; return type required.");
        if (face) fail(p, "An interface cannot have a constructor.");
        only(f, A_PUBLIC | A_PRIVATE | A_PROTECTED, start);
        m->name = intern("<init>", 6); m->ctor = 1; at++;
    } else {
        Node *ty;
        if (is("void")) { ty = mk(N_TYPEREF, p); ty->t = &t_void; at++; } else ty = type(1);
        if (!is(",") && !(T()->k == K_ID && isat(at + 1, "("))) {           /* fields */
            if (ty->t == &t_void) fail(p, "A field cannot be void.");
            only(f, face ? A_PUBLIC | A_STATIC | A_FINAL : A_PUBLIC | A_PRIVATE | A_PROTECTED | A_STATIC | A_FINAL | A_TRANSIENT | A_VOLATILE, start);
            if (face) f |= A_PUBLIC | A_STATIC | A_FINAL;
            do {
                Field *d = alloc(sizeof *d), **q; d->cls = c; d->flags = f; d->pos = T()->pos; d->name = ident();
                Node *t2 = mk(N_TYPEREF, ty->pos); *t2 = *ty; t2->dims += dims(); d->type = t2;
                for (q = &c->fields; *q; q = &(*q)->next) if ((*q)->name == d->name) error(U, d->pos, "Duplicate variable declaration: %s was defined already.", d->name);
                *q = d;
                if (eat("=")) {
                    d->init = is("{") ? arrinit() : expr();
                    Node *s = mk(N_EXPR, d->pos), *g = mk(N_ASSIGN, d->pos); s->fld = d; s->a = g; s->flag |= f & A_STATIC ? 2 : 0; *ie = s; ie = &s->next;
                } else if (f & A_FINAL) { error(U, d->pos, "Final variables must be initialized: %s. Setting them later came with Java 1.1 (1997).", d->name); }
            } while (eat(","));
            need(";");
            return;
        }
        m->type = ty; m->name = ident();
        only(f, face ? A_PUBLIC | A_ABSTRACT : A_PUBLIC | A_PRIVATE | A_PROTECTED | A_STATIC | A_FINAL | A_SYNC | A_NATIVE | A_ABSTRACT, start);
        if (face) f |= A_PUBLIC | A_ABSTRACT;
        if (f & A_ABSTRACT && f & (A_PRIVATE | A_STATIC | A_FINAL | A_NATIVE | A_SYNC)) fail(start, "Abstract methods cannot be private, static, final, native or synchronized.");
    }
    m->flags = f; m->pos = m->ctor ? p : tk[at - 1].pos;
    Node **e = &m->params;
    need("(");
    if (!is(")")) do {
        if (is("final")) later(T()->pos, "Final parameters", "1.1 (1997)");
        Node *ty = type(1), *v;
        if (is(".")) later(T()->pos, "A variable number of arguments", "5 (2004)");
        v = mk(N_VAR, T()->pos); v->a = ty; v->s = ident(); v->dims = dims(); *e = v; e = &v->next;
        if (++m->np > 254) fail(T()->pos, "Too many parameters.");
    } while (eat(","));
    need(")");
    if (m->type) { int d = dims(); if (d) { Node *t2 = mk(N_TYPEREF, m->type->pos); *t2 = *m->type; t2->dims += d; m->type = t2; } }
    if (eat("throws")) { e = &m->throws_; do { *e = type(0); e = &(*e)->next; } while (eat(",")); }
    if (is("{")) {
        if (f & (A_ABSTRACT | A_NATIVE)) fail(T()->pos, face ? "Interface methods can't have a body." : "Abstract and native methods can't have a body.");
        m->body = block(); m->end = tk[at - 1].pos;
    } else {
        need(";");
        if (!(f & (A_ABSTRACT | A_NATIVE))) fail(m->pos, "Method body required.");
    }
    Method **q; for (q = &c->methods; *q; q = &(*q)->next) ;
    *q = m;
}

Unit *parse(const char *file) {
    Unit *u = alloc(sizeof *u);
    if (!(u->src = read_all(file, &u->nsrc))) { fprintf(stderr, "error: Can't read: %s\n", file); nerrors++; return NULL; }
    u->file = intern(file, strlen(file)); u->pkg = (char *)"";
    decode(u);
    Unit *ou = U; Tok *ot = tk; int on = nt, oc = ct, oa = at, od = depth; jmp_buf os;    /* one file may ask for another */
    memcpy(&os, &stop, sizeof os);
    U = u; tk = NULL; nt = ct = at = depth = 0;
    if (!setjmp(stop)) {
        words();
        if (eat("package")) {
            char *p = name(), *q; need(";");
            u->pkg = strdup(p); for (q = u->pkg; *q; q++) if (*q == '.') *q = '/';
        }
        Node **ie = &u->imports, **se = &u->stars;
        while (is("import")) {
            at++;
            if (is("static")) later(T()->pos, "Static import", "5 (2004)");
            Node *n = mk(N_NAME, T()->pos); n->s = name();
            if (eat(".")) { need("*"); *se = n; se = &n->next; } else { *ie = n; ie = &n->next; }
            need(";");
        }
        while (T()->k != K_EOF) {
            if (eat(";")) continue;
            int s = T()->pos, f = modifiers();
            if (T()->k == K_ID && !strcmp(T()->s, "enum")) later(T()->pos, "Enumerations", "5 (2004)");
            if (T()->k == K_ID && !strcmp(T()->s, "record") && tk[at + 1].k == K_ID) later(T()->pos, "Records", "16 (2021)");
            if (!is("class") && !is("interface")) fail(T()->pos, "Class or interface declaration expected.");
            if (is("interface")) { only(f, A_PUBLIC | A_ABSTRACT, s); f |= A_INTERFACE | A_ABSTRACT; }
            else only(f, A_PUBLIC | A_ABSTRACT | A_FINAL, s);
            if ((f & (A_ABSTRACT | A_FINAL)) == (A_ABSTRACT | A_FINAL)) fail(s, "A class cannot be both abstract and final.");
            at++;
            int p = T()->pos; char *nm = ident();
            if (is("<")) later(T()->pos, "Generic types", "5 (2004)");
            Class *c = get_class(*u->pkg ? fmt("%s/%s", u->pkg, nm) : nm);
            if (c->unit) { error(u, p, "Duplicate class: %s was defined already.", nm); longjmp(stop, 1); }
            c->flags = f; c->pos = p;
            Node **e = &c->ifn;
            if (f & A_INTERFACE) { if (eat("extends")) do { *e = type(0); e = &(*e)->next; } while (eat(",")); }
            else {
                if (eat("extends")) c->supern = type(0);
                if (eat("implements")) do { *e = type(0); e = &(*e)->next; } while (eat(","));
            }
            declare(u, c);
            need("{");
            while (!is("}")) { if (T()->k == K_EOF) fail(T()->pos, "'}' expected."); member(c); }
            at++;
        }
    }
    free(tk);
    U = ou; tk = ot; nt = on; ct = oc; at = oa; depth = od; memcpy(&stop, &os, sizeof os);
    return u;
}
