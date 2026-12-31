/* HTML tokenizer and tree builder.
 *
 * HTML 3.2 allows many end tags to be omitted, and real pages omit the rest.
 * Two rules keep the tree sane:
 *   - a block never nests inside a text-level element: opening a block pops
 *     the text-level elements, which are re-opened (cloned) when text follows;
 *   - table cells are walls: formatting neither leaks in nor out.
 */
#include "wilbur.h"
#include <ctype.h>
#include <stdio.h>
#include <strings.h>

#define MAXDEPTH 200
#define MAXFMT 48

typedef struct {
    Doc *d; const char *s, *e;
    Node *st[MAXDEPTH]; int n;       /* open elements, st[0] is BODY */
    Node *fmt[MAXFMT]; int nf;       /* active text-level elements; NULL marks a cell */
    Node *form, *select;
    int body_seen, nest;             /* nest: scripts writing scripts */
} P;

/* ---------- entities ---------- */
static const char *latin1[96] = {
 "nbsp","iexcl","cent","pound","curren","yen","brvbar","sect","uml","copy","ordf","laquo","not","shy","reg","macr",
 "deg","plusmn","sup2","sup3","acute","micro","para","middot","cedil","sup1","ordm","raquo","frac14","frac12","frac34","iquest",
 "Agrave","Aacute","Acirc","Atilde","Auml","Aring","AElig","Ccedil","Egrave","Eacute","Ecirc","Euml","Igrave","Iacute","Icirc","Iuml",
 "ETH","Ntilde","Ograve","Oacute","Ocirc","Otilde","Ouml","times","Oslash","Ugrave","Uacute","Ucirc","Uuml","Yacute","THORN","szlig",
 "agrave","aacute","acirc","atilde","auml","aring","aelig","ccedil","egrave","eacute","ecirc","euml","igrave","iacute","icirc","iuml",
 "eth","ntilde","ograve","oacute","ocirc","otilde","ouml","divide","oslash","ugrave","uacute","ucirc","uuml","yacute","thorn","yuml" };
static const struct { const char *n; int c; } others[] = {
 {"amp",'&'},{"lt",'<'},{"gt",'>'},{"quot",'"'},
 /* later than 3.2, but common on today's pages */
 {"apos",'\''},{"ndash",0x2013},{"mdash",0x2014},{"lsquo",0x2018},{"rsquo",0x2019},{"ldquo",0x201C},{"rdquo",0x201D},
 {"bull",0x2022},{"hellip",0x2026},{"trade",0x2122},{"euro",0x20AC},{"larr",0x2190},{"rarr",0x2192},{"AMP",'&'},{"LT",'<'},{"GT",'>'},{"QUOT",'"'},{"COPY",0xA9},{"REG",0xAE} };
static const uint16_t cp1252[32] = {
 0x20AC,0x81,0x201A,0x0192,0x201E,0x2026,0x2020,0x2021,0x02C6,0x2030,0x0160,0x2039,0x0152,0x8D,0x017D,0x8F,
 0x90,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x02DC,0x2122,0x0161,0x203A,0x0153,0x9D,0x017E,0x0178 };

static int entity(const char *s, const char *e, uint32_t *cp, int inattr) {
    const char *p = s + 1;
    if (p < e && *p == '#') {
        uint32_t v = 0; int hex = 0, dig = 0;
        p++;
        if (p < e && (*p == 'x' || *p == 'X')) { hex = 1; p++; }
        for (; p < e && (hex ? isxdigit((unsigned char)*p) : isdigit((unsigned char)*p)); p++, dig++) {
            int c = tolower((unsigned char)*p);
            if (v < 0x200000) v = v * (hex ? 16 : 10) + (uint32_t)(c > '9' ? c - 'a' + 10 : c - '0');
        }
        if (!dig) return 0;
        if (v >= 128 && v < 160) v = cp1252[v - 128];
        if (p < e && *p == ';') p++;
        *cp = v;
        return (int)(p - s);
    }
    while (p < e && isalnum((unsigned char)*p) && p - s < 12) p++;
    size_t n = (size_t)(p - s - 1);
    if (!n) return 0;
    int semi = p < e && *p == ';';
    if (inattr && !semi && p < e && *p == '=') return 0;      /* ?a=1&copy=2 */
    for (int i = 0; i < 96; i++)
        if (strlen(latin1[i]) == n && !memcmp(latin1[i], s + 1, n)) { *cp = 160 + (uint32_t)i; return (int)n + 1 + semi; }
    for (size_t i = 0; i < sizeof others / sizeof *others; i++)
        if (strlen(others[i].n) == n && !memcmp(others[i].n, s + 1, n)) { *cp = (uint32_t)others[i].c; return (int)n + 1 + semi; }
    return 0;
}
/* Copy with entities expanded. Expansion never grows: the shortest reference is 3 bytes. */
static char *decode(Arena *a, const char *s, const char *e, int inattr, int *len) {
    char *o = aalloc(a, (size_t)(e - s) * 2 + 8); int k = 0;
    while (s < e) {
        uint32_t c; int n;
        if (*s == '&' && (n = entity(s, e, &c, inattr))) { k += u8_enc(c, o + k); s += n; }
        else if (*s == '\r') { if (s + 1 >= e || s[1] != '\n') o[k++] = '\n'; s++; }
        else if (!*s) s++;
        else o[k++] = *s++;
    }
    o[k] = 0;
    if (len) *len = k;
    return o;
}

/* ---------- tree operations ---------- */
static Node *mknode(P *p, int tag) {
    Node *n = aalloc(&p->d->a, sizeof *n);
    n->tag = tag;
    return n;
}
static void link_before(Node *parent, Node *n, Node *ref) {
    n->parent = parent; n->next = ref;
    n->prev = ref ? ref->prev : parent->last;
    if (n->prev) n->prev->next = n; else parent->first = n;
    if (ref) ref->prev = n; else parent->last = n;
}
static Node *top(P *p) { return p->st[p->n - 1]; }
static int in_table_gap(P *p) { int t = top(p)->tag; return t == T_TABLE || t == T_TR; }

/* Stray content directly inside TABLE or TR is moved in front of the table. */
static void insert(P *p, Node *n) {
    if (in_table_gap(p) && n->tag != T_TR && n->tag != T_TD && n->tag != T_TH && n->tag != T_CAPTION && n->tag != T_FORM) {
        for (int i = p->n - 1; i > 0; i--)
            if (p->st[i]->tag == T_TABLE) { link_before(p->st[i]->parent, n, p->st[i]); return; }
    }
    link_before(top(p), n, NULL);
}
static void push(P *p, Node *n) { if (p->n < MAXDEPTH) p->st[p->n++] = n; }
static void fmt_drop(P *p, int i) { memmove(p->fmt + i, p->fmt + i + 1, sizeof *p->fmt * (size_t)(p->nf - i - 1)); p->nf--; }
static int is_cell(int t) { return t == T_TD || t == T_TH || t == T_CAPTION; }

static void pop(P *p) {
    if (p->n <= 1) return;
    Node *n = p->st[--p->n];
    if (n == p->select) p->select = NULL;
    if (is_cell(n->tag)) while (p->nf && p->fmt[--p->nf]) ;
}
static void pop_to(P *p, int idx) { while (p->n > idx) pop(p); }     /* leaves idx elements */
static int is_list(int t) { return t == T_UL || t == T_OL || t == T_DIR || t == T_MENU; }

static int find(P *p, int tag, int through_cells) {
    for (int i = p->n - 1; i > 0; i--) {
        int t = p->st[i]->tag;
        if (t == tag) return i;
        if (!through_cells && (is_cell(t) || t == T_TABLE)) return 0;
    }
    return 0;
}
static void pop_fmt(P *p) { while (p->n > 1 && (tag_flags(top(p)->tag) & FL_FMT)) pop(p); }

static void close_p(P *p) {
    for (int i = p->n - 1; i > 0; i--) {
        int t = p->st[i]->tag;
        if (t == T_P) { pop_to(p, i); return; }
        if (!(tag_flags(t) & FL_FMT)) return;
    }
}
static void reopen_fmt(P *p) {
    int from = p->nf;
    while (from > 0 && p->fmt[from - 1]) from--;
    for (int i = from; i < p->nf; i++) {
        int open = 0;
        for (int k = p->n - 1; k > 0 && !open; k--) open = p->st[k] == p->fmt[i];
        if (open) continue;
        Node *c = mknode(p, p->fmt[i]->tag);
        c->attrs = p->fmt[i]->attrs;
        insert(p, c);
        if (p->n < MAXDEPTH) { push(p, c); p->fmt[i] = c; }
    }
}
static void add_fmt(P *p, Node *n) {
    if (p->nf == MAXFMT) {               /* drop the oldest real entry of this cell */
        int i = p->nf - 1;
        while (i > 0 && p->fmt[i - 1]) i--;
        if (p->fmt[i]) fmt_drop(p, i); else return;
    }
    p->fmt[p->nf++] = n;
}
static void close_fmt(P *p, int tag) {
    for (int i = p->nf - 1; i >= 0 && p->fmt[i]; i--) if (p->fmt[i]->tag == tag) {
        Node *n = p->fmt[i];
        fmt_drop(p, i);
        for (int k = p->n - 1; k > 0; k--) {
            if (p->st[k] == n) { pop_to(p, k); break; }
            if (is_cell(p->st[k]->tag)) break;
        }
        return;
    }
}

static void add_text(P *p, const char *s, const char *e, int raw) {
    if (s >= e) return;
    int len; char *t = raw ? NULL : decode(&p->d->a, s, e, 0, &len);
    if (raw) { t = astrdup(&p->d->a, s, (size_t)(e - s)); len = (int)(e - s); }
    if (p->select && top(p)->tag != T_OPTION) return;
    int ws = 1;
    for (int i = 0; i < len && ws; i++) ws = isspace((unsigned char)t[i]) != 0;
    Node *tp = top(p);
    if (ws && (in_table_gap(p) || is_list(tp->tag) || tp->tag == T_DL)) return;
    if (tp->tag == T_PRE || tp->tag == T_LISTING || tp->tag == T_XMP)
        if (!tp->first && t[0] == '\n') { t++; len--; }
    if (!len) return;
    if (!p->select && !raw) reopen_fmt(p);
    Node *n = mknode(p, T_TEXT);
    n->text = t; n->len = len;
    insert(p, n);
}

/* ---------- raw-text elements ---------- */
static const char *find_close(P *p, const char *name) {
    size_t n = strlen(name);
    for (const char *q = p->s; q + n + 2 <= p->e; q++)
        if (q[0] == '<' && q[1] == '/' && !strncasecmp(q + 2, name, n) &&
            (q + 2 + n == p->e || !isalnum((unsigned char)q[2 + n]))) return q;
    return p->e;
}
static void skip_tag(P *p) {
    while (p->s < p->e && *p->s != '>') p->s++;
    if (p->s < p->e) p->s++;
}

/* ---------- start and end tags ---------- */
static Node *open_el(P *p, int tag, Attr *at) {
    Node *n = mknode(p, tag);
    n->attrs = at; n->form = p->form;
    insert(p, n);
    if (!(tag_flags(tag) & FL_VOID)) push(p, n);
    return n;
}
static void set_charset_meta(P *p, Node *m);
static void run(P *p);

static int is_ctl(const Node *x) { return x->tag == T_INPUT || x->tag == T_SELECT || x->tag == T_TEXTAREA || x->tag == T_ISINDEX; }
static int old_script(const Node *n) {   /* a script of 1996, not a module or a later version */
    const char *l = attr(n, "language"), *t = attr(n, "type");
    if (l) return ieq(l, "javascript") || ieq(l, "livescript") || ieq(l, "javascript1.0") || ieq(l, "javascript1.1");
    return !t || strcasestr(t, "javascript") != NULL;
}
/* Runs a script where it stands; what it writes is parsed as if it stood there too. */
static void script(P *p, Node *n) {
    Doc *d = p->d;
    const char *b = p->s, *q = find_close(p, "script");
    p->s = q; skip_tag(p);
    if (!d->js || attr(n, "src") || !old_script(n)) return;
    for (Node *x = d->root; x; x = node_next(x, d->root)) if (is_ctl(x) && !x->ctl && x != p->select) ctl_init(x);
    char *out = js_script(d->js, b, (int)(q - b));
    if (out && p->nest < 8) {
        const char *s = p->s, *e = p->e;
        p->s = out; p->e = out + strlen(out);
        p->nest++; run(p); p->nest--;
        p->s = s; p->e = e;
    }
    free(out);
}

static void start_tag(P *p, int tag, Attr *at) {
    Node tmp = {0}; tmp.attrs = at;
    Doc *d = p->d;

    if (tag == T_SCRIPT) { script(p, &tmp); return; }
    if (p->select) {                     /* only OPTION may appear in SELECT */
        if (tag == T_OPTION) {
            if (top(p)->tag == T_OPTION) pop(p);
            open_el(p, tag, at);
            return;
        }
        if (tag != T_SELECT && tag != T_INPUT && tag != T_TEXTAREA && tag != T_FORM &&
            tag != T_TR && tag != T_TD && tag != T_TH && tag != T_TABLE && tag != T_P) return;
        pop_to(p, find(p, T_SELECT, 1));
    }
    switch (tag) {
    case T_HTML: case T_HEAD: case T_OPTION: return;
    case T_BODY:
        if (!p->body_seen) { d->body->attrs = at; p->body_seen = 1; }
        return;
    case T_TITLE: {
        const char *q = find_close(p, "title");
        if (q == p->e) { q = p->s; while (q < p->e && *q != '<') q++; }
        if (!d->title) d->title = decode(&d->a, p->s, q, 0, NULL);
        p->s = q;
        if (q + 1 < p->e && q[1] == '/') skip_tag(p);
        return; }
    case T_STYLE:
        p->s = find_close(p, tag_name(tag)); skip_tag(p);
        return;
    case T_BASE:
        if (attr(&tmp, "href")) {
            char *u = url_resolve(d->url, attr(&tmp, "href"));
            d->base = astrdup(&d->a, u, strlen(u)); free(u);
        }
        return;
    case T_META: set_charset_meta(p, &tmp); return;
    case T_LINK: return;
    case T_TR: {
        int i = find(p, T_TABLE, 1);
        if (!i) return;
        pop_to(p, i + 1);
        open_el(p, tag, at);
        return; }
    case T_TD: case T_TH: {
        int i = p->n - 1;
        while (i > 0 && p->st[i]->tag != T_TR && p->st[i]->tag != T_TABLE) i--;
        if (!i) return;
        pop_to(p, i + 1);
        if (top(p)->tag == T_TABLE) open_el(p, T_TR, NULL);
        if (p->n >= MAXDEPTH || p->nf >= MAXFMT) return;
        open_el(p, tag, at);
        p->fmt[p->nf++] = NULL;
        return; }
    case T_CAPTION: {
        int i = find(p, T_TABLE, 1);
        if (!i || p->nf >= MAXFMT) return;
        pop_to(p, i + 1);
        if (p->n >= MAXDEPTH) return;
        open_el(p, tag, at);
        p->fmt[p->nf++] = NULL;
        return; }
    case T_FORM:
        if (p->form) { int i = find(p, T_FORM, 0); if (i) pop_to(p, i); }
        p->form = NULL;
        pop_fmt(p);
        if (in_table_gap(p)) {           /* <TABLE><FORM><TR>: remember it, don't nest */
            Node *n = mknode(p, tag);
            n->attrs = at; insert(p, n); p->form = n;
            return;
        }
        close_p(p);
        p->form = open_el(p, tag, at);
        return;
    case T_LI: case T_DT: case T_DD:
        for (int i = p->n - 1; i > 0; i--) {
            int t = p->st[i]->tag;
            if (tag == T_LI ? t == T_LI : (t == T_DT || t == T_DD)) { pop_to(p, i); break; }
            if (is_list(t) || t == T_DL || is_cell(t) || t == T_TABLE) break;
        }
        break;
    case T_SELECT:
        reopen_fmt(p);
        { Node *n = open_el(p, tag, at); if (top(p) == n) p->select = n; }
        return;
    case T_TEXTAREA: {
        const char *q = find_close(p, "textarea");
        reopen_fmt(p);
        Node *n = mknode(p, tag), *t = mknode(p, T_TEXT);
        n->attrs = at; n->form = p->form; insert(p, n);
        t->text = decode(&d->a, p->s, q, 0, &t->len);
        if (t->len && t->text[0] == '\n') { t->text++; t->len--; }
        link_before(n, t, NULL);
        p->s = q; skip_tag(p);
        return; }
    case T_XMP: case T_LISTING: case T_PLAINTEXT: {
        const char *q = tag == T_PLAINTEXT ? p->e : find_close(p, tag_name(tag));
        pop_fmt(p); close_p(p);
        if (p->n >= MAXDEPTH) return;
        open_el(p, tag, at);
        add_text(p, p->s, q, 1);
        pop(p);
        p->s = q; skip_tag(p);
        return; }
    case T_PARAM: case T_AREA: case T_BASEFONT:
        open_el(p, tag, at);
        return;
    case T_A: close_fmt(p, T_A); break;
    }
    int fl = tag_flags(tag);
    if (fl & FL_FMT) {
        reopen_fmt(p);
        Node *n = open_el(p, tag, at);
        if (top(p) == n) add_fmt(p, n);
    } else if (fl & FL_BLOCK) {
        pop_fmt(p);
        close_p(p);
        if (tag >= T_H1 && tag <= T_H6 && top(p)->tag >= T_H1 && top(p)->tag <= T_H6) pop(p);
        open_el(p, tag, at);
    } else {
        reopen_fmt(p);
        open_el(p, tag, at);
    }
}

static void end_tag(P *p, int tag) {
    int i;
    if (tag_flags(tag) & FL_FMT) { if (!p->select) close_fmt(p, tag); return; }
    switch (tag) {
    case T_HTML: case T_HEAD: case T_BODY: return;
    case T_BR: start_tag(p, tag, NULL); return;
    case T_FORM:
        i = find(p, T_FORM, 0);
        if (i) pop_to(p, i);
        p->form = NULL;
        return;
    case T_TABLE: i = find(p, tag, 1); break;
    case T_TR: case T_TD: case T_TH: case T_CAPTION:
        for (i = p->n - 1; i > 0 && p->st[i]->tag != tag; i--) if (p->st[i]->tag == T_TABLE) return;
        break;
    case T_H1: case T_H2: case T_H3: case T_H4: case T_H5: case T_H6:
        for (i = p->n - 1; i > 0; i--) {
            int t = p->st[i]->tag;
            if (t >= T_H1 && t <= T_H6) break;
            if (is_cell(t) || t == T_TABLE) return;
        }
        break;
    case T_LI:
        for (i = p->n - 1; i > 0 && p->st[i]->tag != tag; i--)
            if (is_list(p->st[i]->tag) || is_cell(p->st[i]->tag)) return;
        break;
    default: i = find(p, tag, 0);
    }
    if (i > 0) pop_to(p, i);
}

/* ---------- META ---------- */
static void set_charset_meta(P *p, Node *m) {
    const char *h = attr(m, "http-equiv"), *c = attr(m, "content");
    if (!ieq(h, "refresh") || !c || p->d->refresh) return;
    int secs = atoi(c);
    const char *u = NULL;
    for (const char *q = c; *q; q++) if (!strncasecmp(q, "url", 3)) {
        q += 3; while (*q == ' ') q++;
        if (*q == '=') { u = q + 1; break; }
        q--;
    }
    if (!u) return;
    while (*u == ' ' || *u == '\'' || *u == '"') u++;
    size_t n = strlen(u);
    while (n && (u[n-1] == '\'' || u[n-1] == '"' || u[n-1] == ' ')) n--;
    p->d->refresh = astrdup(&p->d->a, u, n);
    p->d->refresh_secs = secs < 0 ? 0 : secs > 86400 ? 86400 : secs;
}

/* ---------- tokenizer ---------- */
static int isname(int c) { return isalnum(c) || c == '-' || c == '_' || c == ':' || c == '.'; }

static Attr *read_attrs(P *p) {
    Attr *first = NULL, **tail = &first;
    for (;;) {
        while (p->s < p->e && (isspace((unsigned char)*p->s) || *p->s == '/')) p->s++;
        if (p->s >= p->e) return first;
        if (*p->s == '>') { p->s++; return first; }
        const char *b = p->s;
        while (p->s < p->e && isname((unsigned char)*p->s)) p->s++;
        if (p->s == b) { p->s++; continue; }              /* junk character */
        Attr *a = aalloc(&p->d->a, sizeof *a);
        a->name = astrdup(&p->d->a, b, (size_t)(p->s - b));
        for (char *c = a->name; *c; c++) *c = (char)tolower((unsigned char)*c);
        const char *save = p->s;
        while (p->s < p->e && isspace((unsigned char)*p->s)) p->s++;
        if (p->s < p->e && *p->s == '=') {
            p->s++;
            while (p->s < p->e && isspace((unsigned char)*p->s)) p->s++;
            if (p->s < p->e && (*p->s == '"' || *p->s == '\'')) {
                char q = *p->s++;
                const char *end = memchr(p->s, q, (size_t)(p->e - p->s));
                if (!end) {                               /* unterminated: stop at '>' */
                    end = memchr(p->s, '>', (size_t)(p->e - p->s));
                    if (!end) end = p->e;
                    a->val = decode(&p->d->a, p->s, end, 1, NULL);
                    p->s = end;
                } else { a->val = decode(&p->d->a, p->s, end, 1, NULL); p->s = end + 1; }
            } else {
                b = p->s;
                while (p->s < p->e && !isspace((unsigned char)*p->s) && *p->s != '>') p->s++;
                a->val = decode(&p->d->a, b, p->s, 1, NULL);
            }
        } else { p->s = save; a->val = a->name; }         /* minimised: NOSHADE = "noshade" */
        *tail = a; tail = &a->next;
    }
}
static int lookup(const char *s, size_t n) {
    for (int t = T_TEXT + 1; t < T_COUNT; t++)
        if (strlen(tag_name(t)) == n && !strncasecmp(tag_name(t), s, n)) return t;
    return T_NONE;
}
static void run(P *p) {
    const char *txt = p->s;
    while (p->s < p->e) {
        const char *lt = memchr(p->s, '<', (size_t)(p->e - p->s));
        if (!lt || lt + 1 >= p->e) break;
        char c = lt[1];
        if (!isalpha((unsigned char)c) && c != '/' && c != '!' && c != '?') { p->s = lt + 1; continue; }
        if (c == '/' && !(lt + 2 < p->e && isalpha((unsigned char)lt[2]))) { p->s = lt + 1; continue; }
        add_text(p, txt, lt, 0);
        p->s = lt + 1;
        if (c == '!' || c == '?') {
            if (p->e - p->s >= 3 && !memcmp(p->s, "!--", 3)) {
                const char *q = p->s + 3, *end = NULL;
                for (; q + 3 <= p->e; q++) if (!memcmp(q, "-->", 3)) { end = q + 3; break; }
                if (end) p->s = end; else skip_tag(p);
            } else skip_tag(p);
        } else {
            int close = c == '/';
            if (close) p->s++;
            const char *b = p->s;
            while (p->s < p->e && isname((unsigned char)*p->s)) p->s++;
            int tag = lookup(b, (size_t)(p->s - b));
            Attr *at = read_attrs(p);
            if (tag) { if (close) end_tag(p, tag); else start_tag(p, tag, at); }
        }
        txt = p->s;
    }
    add_text(p, txt, p->e, 0);
}

/* ---------- character sets ---------- */
char *u8_to_1252(const char *s, int n, int *outn) {
    char *o = malloc((size_t)n + 1); int k = 0;
    const char *e = s + n;
    while (s < e) {
        uint32_t c = u8_dec(&s, e);
        if (c < 128 || (c >= 160 && c < 256)) { o[k++] = (char)c; continue; }
        int i = 0;
        while (i < 32 && cp1252[i] != c) i++;
        o[k++] = i < 32 ? (char)(128 + i) : '?';
    }
    o[k] = 0; *outn = k;
    return o;
}
static const char *imem(const char *s, size_t n, const char *needle) {
    size_t k = strlen(needle);
    for (size_t i = 0; i + k <= n; i++) if (!strncasecmp(s + i, needle, k)) return s + i;
    return NULL;
}
static int is_utf8(const char *s, size_t n, const char *ctype) {
    if (n >= 3 && !memcmp(s, "\xEF\xBB\xBF", 3)) return 1;
    const char *c = ctype ? imem(ctype, strlen(ctype), "charset=") : NULL;
    size_t left = c ? strlen(c) : 0;
    if (!c) { size_t m = n < 4096 ? n : 4096; c = imem(s, m, "charset="); left = c ? (size_t)(s + m - c) : 0; }
    if (c) {
        c += 8; left -= 8;
        if (left && (*c == '"' || *c == '\'')) { c++; left--; }
        if (left >= 5 && !strncasecmp(c, "utf-8", 5)) return 1;
        if (left >= 5 && (!strncasecmp(c, "iso-8", 5) || !strncasecmp(c, "windo", 5) || !strncasecmp(c, "us-as", 5))) return 0;
    }
    int multi = 0;                                        /* undeclared: sniff */
    for (const char *p = s, *e = s + n; p < e; ) {
        uint32_t u = u8_dec(&p, e);
        if (u == 0xFFFFFFFF) return 0;
        if (u > 127) multi = 1;
    }
    return multi;
}
static char *to_utf8(const char *s, size_t n, int utf8, size_t *out) {
    if (n >= 3 && !memcmp(s, "\xEF\xBB\xBF", 3)) { s += 3; n -= 3; }
    char *o = malloc(n * 3 + 1); size_t k = 0;
    const char *e = s + n;
    while (s < e) {
        uint32_t c;
        if (utf8) { c = u8_dec(&s, e); if (c == 0xFFFFFFFF) c = 0xFFFD; }
        else { c = (unsigned char)*s++; if (c >= 128 && c < 160) c = cp1252[c - 128]; }
        if (c) k += (size_t)u8_enc(c, o + k);
    }
    o[k] = 0; *out = k;
    return o;
}

/* ---------- controls ---------- */
void ctl_free(Ctl *c) { if (c) { free(c->e.b); free(c->opt); free(c->on); free(c); } }

void ctl_init(Node *n) {
    ctl_free(n->ctl);
    Ctl *c = n->ctl = calloc(1, sizeof *c);
    const char *v = attr(n, "value");
    c->e.max = 0; c->sel = -1;
    if (n->tag == T_ISINDEX) { c->type = C_ISINDEX; edit_set(&c->e, "", 0); return; }
    if (n->tag == T_TEXTAREA) {
        c->type = C_TEXTAREA; c->e.multi = 1;
        edit_set(&c->e, n->first ? n->first->text : "", n->first ? n->first->len : 0);
        return;
    }
    if (n->tag == T_SELECT) {
        int multi = attr(n, "multiple") != NULL, k = 0;
        c->type = multi || attr_int(n, "size", 1) > 1 ? C_LIST : C_SELECT;
        for (Node *o = n->first; o; o = o->next) if (o->tag == T_OPTION) c->nopt++;
        c->opt = calloc((size_t)c->nopt + 1, sizeof *c->opt);
        c->on = calloc((size_t)c->nopt + 1, 1);
        for (Node *o = n->first; o; o = o->next) if (o->tag == T_OPTION) {
            c->opt[k] = o;
            if (attr(o, "selected")) { if (!multi) memset(c->on, 0, (size_t)c->nopt); c->on[k] = 1; c->sel = k; }
            k++;
        }
        if (c->type == C_SELECT && c->sel < 0 && c->nopt) { c->sel = 0; c->on[0] = 1; }
        return;
    }
    static const struct { const char *n; int t; } types[] = {
        {"password",C_PASSWORD},{"checkbox",C_CHECKBOX},{"radio",C_RADIO},{"submit",C_SUBMIT},{"image",C_IMAGE},
        {"reset",C_RESET},{"file",C_FILE},{"hidden",C_HIDDEN},
        {"button",C_BUTTON} };
    c->type = C_TEXT;
    for (size_t i = 0; i < sizeof types / sizeof *types; i++) if (ieq(attr(n, "type"), types[i].n)) c->type = types[i].t;
    c->checked = attr(n, "checked") != NULL;
    if (c->type == C_TEXT || c->type == C_PASSWORD) c->e.max = attr_int(n, "maxlength", 0);
    if (c->type == C_FILE) v = "";                        /* never let a page pick the file */
    edit_set(&c->e, v ? v : "", v ? (int)strlen(v) : 0);
}

/* ---------- entry points ---------- */
Doc *doc_parse(const char *data, size_t n, const char *url, const char *ctype) {
    Doc *d = calloc(1, sizeof *d);
    P *p = calloc(1, sizeof *p);
    p->d = d;
    d->url = astrdup(&d->a, url, strlen(url));
    d->base = d->url;
    d->utf8 = is_utf8(data, n, ctype);
    size_t len; char *src = to_utf8(data, n, d->utf8, &len);
    d->root = mknode(p, T_HTML);
    d->body = mknode(p, T_BODY);
    link_before(d->root, d->body, NULL);
    p->st[p->n++] = d->body;
    p->s = src; p->e = src + len;
    if (ctype && !strncasecmp(ctype, "text/", 5) && strncasecmp(ctype, "text/html", 9)) {
        open_el(p, T_PRE, NULL);
        add_text(p, src, src + len, 1);
    } else {
        if (scripts_on) { d->js = js_new(d); d->java = 1; }
        run(p);
    }
    free(src); free(p);
    for (Node *x = d->root; x; x = node_next(x, d->root))
        if (is_ctl(x) && !x->ctl) ctl_init(x);
    js_loaded(d->js);
    return d;
}
void doc_free(Doc *d) {
    if (!d) return;
    js_free(d->js);
    for (Node *x = d->root; x; x = node_next(x, d->root)) { ctl_free(x->ctl); applet_free(x->applet); }
    afree(&d->a);
    free(d);
}
