/* Layout: turns the tree into a flat list of positioned items.
 *
 * One engine does three jobs. In normal mode it emits items. In MIN and MAX
 * mode it emits nothing and only records how wide the content is when broken
 * at every opportunity (MIN) or never (MAX); tables use those two numbers to
 * size their columns, as RFC 1942 suggests. Cell widths are cached per pass,
 * so nested tables cost linear rather than exponential time.
 */
#include "wilbur.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <strings.h>

#define INDENT 40
#define HUGE_W 1000000.0f

enum { NORMAL, MIN, MAX };
enum { AL_LEFT, AL_CENTER, AL_RIGHT };

typedef struct {
    int size, fixed;                 /* FONT size: absolute if fixed, else offset from BASEFONT */
    unsigned char bold, ital, mono, under, strike, pre, nowrap;
    float shift;
    uint32_t color;
    int align;
    int list;                        /* nesting depth, picks the bullet */
    Node *link;
} Style;

enum { F_WORD, F_SPACE, F_OBJ };
enum { V_BASE, V_TOP, V_MIDDLE };
typedef struct {
    int kind, valign;
    const char *s; int n;
    Font *f; float w, asc, desc, shift;
    uint32_t color; int flags;
    Node *node, *link;
    float iw, ih, hs, vs; int bw;    /* object box inside its spacing */
} Frag;

typedef struct { float x, y, w, b; int right; } Float;
typedef struct { Node *n; Style st; } Pending;

typedef struct {
    float x0, x1, right;             /* content edges; right is the un-indented edge */
    float y, gap; int started;
    Frag *fr; int nf, cf, brk;
    float lw;
    Float *fl; int nfl, cfl;
    Pending *pend; int npend, cpend;
    int align, col;
    float ext;                       /* widest extent seen */
    int mark; char mtext[24]; Style mst;   /* list marker waiting for its first line */
    float lasty, lastw; int lines;   /* last line, for DL COMPACT */
} Flow;

Colors doc_colors;
float text_zoom = 1;
static Layout *L;
static Doc *D;
static int mode, basefont, serial;

static void walk(Flow *, Node *, Style);
static void table(Flow *, Node *, Style);

/* ---------- small helpers ---------- */
int parse_color(const char *s, uint32_t *out) {
    static const struct { const char *n; uint32_t c; } names[] = {
        {"black",0},{"silver",0xC0C0C0},{"gray",0x808080},{"white",0xFFFFFF},{"maroon",0x800000},{"red",0xFF0000},
        {"purple",0x800080},{"fuchsia",0xFF00FF},{"green",0x008000},{"lime",0x00FF00},{"olive",0x808000},
        {"yellow",0xFFFF00},{"navy",0x000080},{"blue",0x0000FF},{"teal",0x008080},{"aqua",0x00FFFF} };
    if (!s) return 0;
    while (isspace((unsigned char)*s)) s++;
    for (int i = 0; i < 16; i++) if (!strcasecmp(s, names[i].n)) { *out = names[i].c; return 1; }
    if (*s == '#') s++;
    size_t n = strspn(s, "0123456789abcdefABCDEF");
    if (n < 6) return 0;
    char h[7]; memcpy(h, s, 6); h[6] = 0;
    *out = (uint32_t)strtoul(h, NULL, 16);
    return 1;
}
static int get_align(Node *n, int def) {
    const char *a = attr(n, "align");
    return ieq(a, "center") || ieq(a, "middle") ? AL_CENTER : ieq(a, "right") ? AL_RIGHT : ieq(a, "left") ? AL_LEFT : def;
}
/* A length attribute: pixels, or negative for a percentage; 0 if absent. */
static float length(Node *n, const char *name) {
    const char *v = attr(n, name); char *e;
    if (!v) return 0;
    float x = strtof(v, &e);
    if (e == v || !(x > 0)) return 0;
    while (*e == ' ') e++;
    if (*e == '%') return -(x > 100 ? 100 : x);
    return x > 10000 ? 10000 : x;
}
static float resolve(float len, float avail) { return len < 0 ? floorf(-len * avail / 100) : len; }

static Font *font(const Style *s) {
    static const float px[8] = {0, 10, 13, 16, 18, 24, 32, 48};
    int z = s->fixed ? s->size : basefont + s->size;
    z = z < 1 ? 1 : z > 7 ? 7 : z;
    float p = px[z] * text_zoom;
    if (s->mono) p = roundf(p * 0.82f);
    return pf_font(p, (s->bold ? FO_BOLD : 0) | (s->ital ? FO_ITALIC : 0) | (s->mono ? FO_MONO : 0));
}
Font *ctl_font(const Node *n) {
    int t = n->ctl ? n->ctl->type : C_TEXT;
    int mono = t == C_TEXT || t == C_PASSWORD || t == C_TEXTAREA || t == C_FILE || t == C_ISINDEX;
    return pf_font(13 * text_zoom, mono ? FO_MONO : FO_SANS);
}
float list_row_h(void) { Font *f = pf_font(13 * text_zoom, FO_SANS); return ceilf(pf_ascent(f) + pf_descent(f)) + 2; }

static Item *emit(int type, float x, float y, float w, float h) {
    static Item dummy;
    if (mode != NORMAL) { memset(&dummy, 0, sizeof dummy); return &dummy; }
    if (L->n == L->cap) { L->cap = L->cap ? L->cap * 2 : 256; L->it = realloc(L->it, sizeof *L->it * (size_t)L->cap); }
    Item *i = &L->it[L->n++];
    memset(i, 0, sizeof *i);
    i->type = type; i->x = x; i->y = y; i->w = w; i->h = h;
    return i;
}
static void shift_items(int from, int to, float dx, float dy) {
    for (int i = from; i < to; i++) { L->it[i].x += dx; L->it[i].y += dy; }
}

/* ---------- floats ---------- */
static void edges(Flow *f, float y, float *l, float *r) {
    *l = f->x0; *r = f->x1;
    for (int i = 0; i < f->nfl; i++) {
        Float *q = &f->fl[i];
        if (y < q->y || y >= q->b) continue;
        if (q->right) { if (q->x < *r) *r = q->x; }
        else if (q->x + q->w > *l) *l = q->x + q->w;
    }
}
static int next_float_bottom(Flow *f, float y, float *out) {
    float b = HUGE_W * 10;
    for (int i = 0; i < f->nfl; i++) if (f->fl[i].y <= y && f->fl[i].b > y && f->fl[i].b < b) b = f->fl[i].b;
    *out = b;
    return b < HUGE_W * 10;
}
static void place_float(Flow *f, float w, float h, int right, float *ox, float *oy) {
    float y = f->y + (f->started ? f->gap : 0), l, r, nb;
    if (mode == MIN) { *ox = f->x0; *oy = y; if (f->x0 + w + f->right - f->x1 > f->ext) f->ext = f->x0 + w + f->right - f->x1; return; }
    for (;;) {
        edges(f, y, &l, &r);
        if (w <= r - l || !next_float_bottom(f, y, &nb)) break;
        y = nb;
    }
    if (f->nfl == f->cfl) { f->cfl = f->cfl ? f->cfl * 2 : 8; f->fl = realloc(f->fl, sizeof *f->fl * (size_t)f->cfl); }
    float x = right ? r - w : l;
    if (right && x < l) x = l;
    f->fl[f->nfl++] = (Float){x, y, w, y + h, right};
    *ox = x; *oy = y;
    float e = right ? l + (f->right - x) : x + w + f->right - r;
    if (e > f->ext) f->ext = e;
}
static float floats_bottom(Flow *f, int left, int right) {
    float b = f->y;
    for (int i = 0; i < f->nfl; i++) if ((f->fl[i].right ? right : left) && f->fl[i].b > b) b = f->fl[i].b;
    return b;
}

/* ---------- objects: images and controls ---------- */
static float edit_w(Font *fo, int cols) { return ceilf(pf_width(fo, "0", 1) * (float)cols) + 10; }

static float list_width(Ctl *c) {
    Font *f = pf_font(13 * text_zoom, FO_SANS);
    float w = 20;
    for (int i = 0; i < c->nopt; i++) {
        char *t = node_text(c->opt[i]);
        float k = pf_width(f, t, (int)strlen(t));
        if (k > w) w = k;
        free(t);
    }
    return ceilf(w);
}
static void ctl_size(Node *n, float *w, float *h, float *asc) {
    Ctl *c = n->ctl; Font *f = ctl_font(n);
    float lh = ceilf(pf_ascent(f) + pf_descent(f));
    int size = attr_int(n, "size", 0);
    if (size > 500) size = 500;
    *h = lh + 8; *asc = 4 + pf_ascent(f);
    switch (c->type) {
    case C_CHECKBOX: case C_RADIO: *w = 13; *h = 13; *asc = 11; break;
    case C_SUBMIT: case C_RESET: case C_BUTTON: {
        const char *v = attr(n, "value");
        if (!v) v = c->type == C_SUBMIT ? "Submit Query" : c->type == C_RESET ? "Reset" : "";
        *w = ceilf(pf_width(f, v, (int)strlen(v))) + 22; break; }
    case C_SELECT: *w = list_width(c) + 34; break;
    case C_LIST: {
        int rows = size > 0 ? size : c->nopt < 4 ? 4 : c->nopt > 8 ? 8 : c->nopt;
        *w = list_width(c) + 28; *h = (float)rows * list_row_h() + 4; *asc = *h - 4; break; }
    case C_TEXTAREA: {
        int cols = attr_int(n, "cols", 40), rows = attr_int(n, "rows", 4);
        cols = cols < 1 ? 1 : cols > 500 ? 500 : cols; rows = rows < 1 ? 1 : rows > 500 ? 500 : rows;
        *w = edit_w(f, cols) + 14; *h = (float)rows * lh + 8; *asc = *h - 4; break; }
    case C_FILE: *w = edit_w(f, size > 0 ? size : 20) + 80; break;
    default: *w = edit_w(f, size > 0 ? size : c->type == C_ISINDEX ? 40 : 20);
    }
}
/* Fill in an object's box. Returns 1 if the image is missing and ALT should be used as text. */
static int image_size(Node *n, Style *s, Frag *g, float avail) {
    float w = length(n, "width"), h = length(n, "height");
    int ok = n->img && n->img->state == IMG_OK;
    if (n->applet) applet_size(n->applet, &w, &h);
    if (w < 0) w = mode == NORMAL ? resolve(w, avail) : 0;
    if (h < 0) h = 0;
    if (ok) {
        float nw = (float)pf_image_w(n->img->im), nh = (float)pf_image_h(n->img->im);
        if (!w && !h) { w = nw; h = nh; }
        else if (!w) w = roundf(nw * h / nh);
        else if (!h) h = roundf(nh * w / nw);
    } else if (!w || !h) {
        if (n->img && n->img->state == IMG_LOADING && !attr(n, "alt")) { if (!w) w = 24; if (!h) h = 24; }
        else return 1;
    }
    int linked = s->link || n->tag == T_INPUT;
    g->iw = w; g->ih = h;
    g->bw = attr_int(n, "border", linked && n->tag != T_INPUT ? 2 : 0);
    if (g->bw < 0) g->bw = 0;
    if (g->bw > 100) g->bw = 100;
    return 0;
}

/* ---------- lines ---------- */
static void start_content(Flow *f) {
    if (f->started) f->y += f->gap;
    f->gap = 0; f->started = 1;
}
static void flush_pending(Flow *f);
static void draw_marker(Flow *f, float base);

static void emit_frag(Frag *g, float x, float base, float top, float asc, float desc) {
    if (mode != NORMAL) return;
    uint32_t col = g->color;
    if (g->kind != F_OBJ) {
        if (g->kind == F_SPACE && !g->flags) {            /* still emitted: selection wants it */ }
        Item *i = emit(I_TEXT, x, base - g->shift - g->asc, g->w, g->asc + g->desc);
        i->s = g->s; i->n = g->n; i->f = g->f; i->color = col; i->flags = g->flags;
        i->base = g->asc; i->link = g->link; i->node = g->node;
        return;
    }
    float h = g->ih + 2 * (float)g->bw + 2 * g->vs, y;
    if (g->valign == V_TOP) y = top;
    else if (g->valign == V_MIDDLE) y = base - h / 2;
    else y = base - g->asc;
    (void)asc; (void)desc;
    Item *i = emit(g->node->ctl && g->node->ctl->type != C_IMAGE ? I_CTL : I_IMAGE,
                   x + g->hs, y + g->vs, g->iw + 2 * (float)g->bw, g->ih + 2 * (float)g->bw);
    i->bw = g->bw; i->node = g->node; i->link = g->link; i->color = col;
}

/* Emit the first n fragments as one line and keep the rest. */
static void emit_line(Flow *f, int n) {
    int m = n;
    while (m > 0 && f->fr[m-1].kind == F_SPACE) m--;
    float w = 0, asc = 0, desc = 0, l, r;
    for (int i = 0; i < m; i++) {
        Frag *g = &f->fr[i];
        w += g->w;
        if (g->kind == F_OBJ && g->valign == V_TOP) continue;
        float a = g->asc + g->shift, d = g->desc - g->shift;
        if (a > asc) asc = a;
        if (d > desc) desc = d;
    }
    for (int i = 0; i < m; i++) if (f->fr[i].kind == F_OBJ && f->fr[i].valign == V_TOP) {
        float h = f->fr[i].asc + f->fr[i].desc;
        if (h - asc > desc) desc = h - asc;
    }
    asc = ceilf(asc); desc = ceilf(desc);
    edges(f, f->y, &l, &r);
    float x = l;
    if (mode == NORMAL && w < r - l) {
        if (f->align == AL_CENTER) x = floorf(l + (r - l - w) / 2);
        else if (f->align == AL_RIGHT) x = floorf(r - w);
    }
    float e = l + w + f->right - (mode == MIN ? f->x1 : r);
    if (e > f->ext) f->ext = e;
    if (f->mark) draw_marker(f, f->y + asc);
    f->lasty = f->y; f->lastw = w; f->lines++;
    for (int i = 0; i < m; i++) {
        emit_frag(&f->fr[i], x, f->y + asc, f->y, asc, desc);
        x += f->fr[i].w;
    }
    f->y += asc + desc;
    memmove(f->fr, f->fr + n, sizeof *f->fr * (size_t)(f->nf - n));
    f->nf -= n; f->brk = 0; f->lw = 0; f->col = 0;
    for (int i = 0; i < f->nf; i++) f->lw += f->fr[i].w;
    flush_pending(f);
}
static void end_line(Flow *f) {
    if (f->nf) emit_line(f, f->nf);
    else flush_pending(f);
}
static void add_frag(Flow *f, Frag g, int nowrap) {
    if (!f->nf) start_content(f);
    while (g.kind != F_SPACE && mode != MAX) {
        float l, r, nb;
        edges(f, f->y, &l, &r);
        if (f->lw + g.w <= r - l + 0.01f) break;
        if (f->brk > 0) { emit_line(f, f->brk); continue; }
        if (mode == NORMAL && next_float_bottom(f, f->y, &nb)) { f->y = nb; continue; }
        break;
    }
    if (f->nf == f->cf) { f->cf = f->cf ? f->cf * 2 : 32; f->fr = realloc(f->fr, sizeof *f->fr * (size_t)f->cf); }
    if (g.kind == F_OBJ && !nowrap) f->brk = f->nf;
    f->fr[f->nf++] = g;
    f->lw += g.w;
    if ((g.kind == F_SPACE || g.kind == F_OBJ) && !nowrap) f->brk = f->nf;
}
static void blank_line(Flow *f, Style *s) {
    Font *fo = font(s);
    start_content(f);
    if (f->mark) draw_marker(f, f->y + ceilf(pf_ascent(fo)));
    f->y += ceilf(pf_ascent(fo)) + ceilf(pf_descent(fo));
}
static void line_break(Flow *f, Style *s) { if (f->nf) emit_line(f, f->nf); else blank_line(f, s); }

static void space_above(Flow *f, float g) { end_line(f); if (g > f->gap) f->gap = g; }

/* ---------- text ---------- */
static Frag text_frag(Style *s, Font *fo, const char *p, int n, int kind, Node *node) {
    Frag g = {0};
    g.kind = kind; g.s = p; g.n = n; g.f = fo;
    g.w = pf_width(fo, p, n); g.asc = pf_ascent(fo); g.desc = pf_descent(fo);
    g.shift = s->shift; g.color = s->color;
    g.flags = (s->under ? 1 : 0) | (s->strike ? 2 : 0);
    g.link = s->link; g.node = node;
    return g;
}
static int is_ws(char c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f'; }

static void text(Flow *f, Style *s, const char *p, int n, Node *node) {
    Font *fo = font(s);
    const char *e = p + n;
    if (s->pre) {
        while (p < e) {
            if (*p == '\n') { line_break(f, s); p++; continue; }
            if (*p == '\t') {
                int k = 8 - f->col % 8;
                add_frag(f, text_frag(s, fo, "        ", k, F_WORD, node), 1);
                f->col += k; p++; continue;
            }
            const char *b = p;
            while (p < e && *p != '\n' && *p != '\t') { f->col += (*p & 0xC0) != 0x80; p++; }
            int col = f->col;
            add_frag(f, text_frag(s, fo, b, (int)(p - b), F_WORD, node), 1);
            f->col = col;
        }
        return;
    }
    while (p < e) {
        if (is_ws(*p)) {
            while (p < e && is_ws(*p)) p++;
            if (f->nf && f->fr[f->nf-1].kind != F_SPACE) add_frag(f, text_frag(s, fo, " ", 1, F_SPACE, node), s->nowrap);
            continue;
        }
        const char *b = p;
        int cjk = 0;
        while (p < e && !is_ws(*p)) {
            if ((unsigned char)*p >= 0xE2) {              /* CJK may break between any two characters */
                const char *q = p; uint32_t c = u8_dec(&q, e);
                if (c >= 0x2E80 && c != 0xFFFFFFFF && c != 0xFFFD) { if (p == b) { p = q; cjk = 1; } break; }
                p = q;
            } else p++;
        }
        add_frag(f, text_frag(s, fo, b, (int)(p - b), F_WORD, node), s->nowrap);
        if (cjk && !s->nowrap) f->brk = f->nf;
    }
}
static void draw_marker(Flow *f, float base) {
    int k = f->mark;
    f->mark = 0;
    if (mode != NORMAL) return;
    Font *fo = font(&f->mst);
    if (k == 4) {
        int n = (int)strlen(f->mtext);
        float w = pf_width(fo, f->mtext, n);
        Item *i = emit(I_TEXT, f->x0 - w - 6, base - pf_ascent(fo), w, pf_ascent(fo) + pf_descent(fo));
        i->s = astrdup(&L->a, f->mtext, (size_t)n); i->n = n; i->f = fo; i->base = pf_ascent(fo); i->color = f->mst.color;
    } else {
        float d = roundf(pf_ascent(fo) * 0.4f);
        Item *i = emit(I_BULLET, f->x0 - d - 8, roundf(base - pf_ascent(fo) * 0.32f - d / 2), d, d);
        i->flags = k; i->color = f->mst.color;
    }
}

/* ---------- objects in flow ---------- */
static void float_image(Flow *f, Node *n, Style *s) {
    Frag g = {0}; float x, y;
    if (image_size(n, s, &g, f->x1 - f->x0)) return;
    float hs = (float)attr_int(n, "hspace", 3), vs = (float)attr_int(n, "vspace", 0);
    float w = g.iw + 2 * (float)g.bw, h = g.ih + 2 * (float)g.bw;
    place_float(f, w + 2 * hs, h + 2 * vs, ieq(attr(n, "align"), "right"), &x, &y);
    Item *i = emit(I_IMAGE, x + hs, y + vs, w, h);
    i->bw = g.bw; i->node = n; i->link = s->link; i->color = s->color;
}
static void flush_pending(Flow *f) {
    for (int i = 0; i < f->npend; i++) float_image(f, f->pend[i].n, &f->pend[i].st);
    f->npend = 0;
}
static void image(Flow *f, Node *n, Style *s) {
    Frag g = {0};
    const char *al = attr(n, "align");
    g.color = s->color;
    if (image_size(n, s, &g, f->x1 - f->x0)) {
        const char *alt = attr(n, "alt");
        if (!alt) alt = n->tag == T_INPUT ? (attr(n, "value") ? attr(n, "value") : "[Submit]") : "[IMAGE]";
        Style t = *s;
        if (n->tag == T_INPUT) { t.color = doc_colors.link; t.under = 1; }
        text(f, &t, alt, (int)strlen(alt), n);
        return;
    }
    if (ieq(al, "left") || ieq(al, "right")) {
        if (!f->nf) { float_image(f, n, s); f->started = 1; return; }
        if (f->npend == f->cpend) { f->cpend = f->cpend ? f->cpend * 2 : 4; f->pend = realloc(f->pend, sizeof *f->pend * (size_t)f->cpend); }
        f->pend[f->npend++] = (Pending){n, *s};
        return;
    }
    g.kind = F_OBJ; g.node = n; g.link = s->link;
    g.hs = (float)attr_int(n, "hspace", 0); g.vs = (float)attr_int(n, "vspace", 0);
    g.w = g.iw + 2 * (float)g.bw + 2 * g.hs;
    float h = g.ih + 2 * (float)g.bw + 2 * g.vs;
    if (ieq(al, "top")) { g.valign = V_TOP; g.asc = h; }
    else if (ieq(al, "middle") || ieq(al, "center")) { g.valign = V_MIDDLE; g.asc = g.desc = h / 2; }
    else g.asc = h;
    add_frag(f, g, s->nowrap);
}
static void control(Flow *f, Node *n, Style *s) {
    Frag g = {0};
    if (!n->ctl || n->ctl->type == C_HIDDEN) return;
    if (n->ctl->type == C_IMAGE) { image(f, n, s); return; }
    g.kind = F_OBJ; g.node = n; g.hs = 2; g.vs = 1; g.color = s->color;
    ctl_size(n, &g.iw, &g.ih, &g.asc);
    g.w = g.iw + 4; g.asc += g.vs; g.desc = g.ih + 2 * g.vs - g.asc;
    add_frag(f, g, s->nowrap);
}

/* ---------- blocks ---------- */
static void set_align(Flow *f, Style *s) { f->align = s->align; }

static void children(Flow *f, Node *n, Style s) {
    for (Node *c = n->first; c; c = c->next) walk(f, c, s);
}
static void block(Flow *f, Node *n, Style s, float gap, float in_l, float in_r) {
    int old = f->align;
    space_above(f, gap);
    f->x0 += in_l; f->x1 -= in_r;
    set_align(f, &s);
    children(f, n, s);
    space_above(f, gap);
    f->x0 -= in_l; f->x1 += in_r;
    f->align = old;
}
static void roman(int v, char *o) {
    static const struct { int v; const char *s; } r[] = {{1000,"m"},{900,"cm"},{500,"d"},{400,"cd"},{100,"c"},{90,"xc"},{50,"l"},{40,"xl"},{10,"x"},{9,"ix"},{5,"v"},{4,"iv"},{1,"i"}};
    *o = 0;
    for (int i = 0; i < 13; i++) while (v >= r[i].v) { strcat(o, r[i].s); v -= r[i].v; }
}
static void number(int v, char t, char *out) {
    char b[24] = "";
    if ((t == 'a' || t == 'A') && v > 0) {
        int k = 0; char r[12];
        for (int x = v; x > 0; x = (x - 1) / 26) r[k++] = (char)(t + (x - 1) % 26);
        for (int i = 0; i < k; i++) b[i] = r[k-1-i];
        b[k] = 0;
    } else if ((t == 'i' || t == 'I') && v > 0 && v < 4000) {
        roman(v, b);
        if (t == 'I') for (char *c = b; *c; c++) *c = (char)toupper((unsigned char)*c);
    } else snprintf(b, sizeof b, "%d", v);
    snprintf(out, 24, "%.22s.", b);
}
static int bullet_type(const char *t, int def) {
    return ieq(t, "disc") ? 1 : ieq(t, "circle") ? 2 : ieq(t, "square") ? 3 : def;
}
static void item(Flow *f, Node *c, Style s, int kind, const char *label) {
    if (f->mark) { Style t = f->mst; end_line(f); if (f->mark) blank_line(f, &t); }
    space_above(f, 0);
    f->mark = kind; f->mst = s;
    if (label) snprintf(f->mtext, sizeof f->mtext, "%s", label);
    set_align(f, &s);
    children(f, c, s);
    end_line(f);
    if (f->mark) blank_line(f, &s);
}
static void list(Flow *f, Node *n, Style s) {
    int ordered = n->tag == T_OL, num = attr_int(n, "start", 1);
    const char *ty = attr(n, "type");
    float gap = s.list || attr(n, "compact") ? 0 : 16 * text_zoom;
    int kind = bullet_type(ty, s.list % 3 + 1);
    int old = f->align;
    char ot = ordered && ty && strchr("1aAiI", *ty) && *ty ? *ty : '1';
    /* a list opening an item sits on a line of its own */
    end_line(f);
    space_above(f, gap);
    s.list++;
    f->x0 += INDENT;
    for (Node *c = n->first; c; c = c->next) {
        if (c->tag != T_LI) { walk(f, c, s); continue; }
        const char *it = attr(c, "type");
        if (ordered) {
            char b[24];
            if (it && *it && strchr("1aAiI", *it)) ot = *it;
            num = attr_int(c, "value", num);
            number(num++, ot, b);
            item(f, c, s, 4, b);
        } else { kind = bullet_type(it, kind); item(f, c, s, kind, NULL); }
    }
    space_above(f, gap);
    f->x0 -= INDENT;
    f->align = old;
}
static void deflist(Flow *f, Node *n, Style s) {
    int compact = attr(n, "compact") != NULL, old = f->align;
    float gap = s.list ? 0 : 16 * text_zoom, ty = 0, by = 0;
    int fits = 0;
    space_above(f, gap);
    s.list++;
    set_align(f, &s);
    for (Node *c = n->first; c; c = c->next) {
        if (c->tag == T_DT) {
            int before = f->lines;
            space_above(f, 0);
            children(f, c, s);
            end_line(f);
            fits = compact && f->lines == before + 1 && f->lastw <= INDENT - 4;
            ty = f->lasty; by = f->y;
        } else if (c->tag == T_DD) {
            space_above(f, 0);
            if (fits) f->y = ty;
            f->x0 += INDENT;
            children(f, c, s);
            end_line(f);
            f->x0 -= INDENT;
            if (fits && f->y < by) f->y = by;
            fits = 0;
        } else walk(f, c, s);
    }
    space_above(f, gap);
    f->align = old;
}
static void rule(Flow *f, Node *n, Style *s) {
    float l, r, w = length(n, "width"), h = (float)attr_int(n, "size", 2);
    space_above(f, 8);
    start_content(f);
    if (f->mark) blank_line(f, s);
    edges(f, f->y, &l, &r);
    if (h < 1) h = 1;
    if (h > 1000) h = 1000;
    float avail = r - l;
    if (mode == NORMAL) {
        w = w ? resolve(w, avail) : avail;
        int al = get_align(n, AL_CENTER);
        float x = al == AL_LEFT ? l : al == AL_RIGHT ? r - w : l + floorf((avail - w) / 2);
        if (x < l) x = l;
        Item *i = emit(I_HR, x, f->y, w, h);
        i->flags = attr(n, "noshade") != NULL;
    } else if (w > 0 && l + w > f->ext) f->ext = l + w;
    f->y += h;
    f->gap = 8;
}
static void isindex(Flow *f, Node *n, Style s) {
    Node hr = {0}; hr.tag = T_HR;
    const char *p = attr(n, "prompt");
    if (!p) p = "This is a searchable index. Enter search keywords: ";
    rule(f, &hr, &s);
    space_above(f, 8);
    text(f, &s, p, (int)strlen(p), n);
    control(f, n, &s);
    rule(f, &hr, &s);
}

static void walk(Flow *f, Node *n, Style s) {
    float em = 16 * text_zoom;
    switch (n->tag) {
    case T_TEXT: text(f, &s, n->text, n->len, n); return;
    case T_B: case T_STRONG: s.bold = 1; break;
    case T_I: case T_EM: case T_CITE: case T_VAR: case T_DFN: s.ital = 1; break;
    case T_U: s.under = 1; break;
    case T_STRIKE: case T_S: s.strike = 1; break;
    case T_TT: case T_CODE: case T_SAMP: case T_KBD: s.mono = 1; break;
    case T_BIG: s.size++; break;
    case T_SMALL: s.size--; break;
    case T_SUB: s.shift -= pf_ascent(font(&s)) * 0.2f; s.size--; break;
    case T_SUP: s.shift += pf_ascent(font(&s)) * 0.4f; s.size--; break;
    case T_NOBR: s.nowrap = 1; break;
    case T_FONT: {
        const char *z = attr(n, "size"); uint32_t c;
        if (z) {
            while (*z == ' ') z++;
            int v = atoi(z);
            if (*z == '+' || *z == '-') { s.fixed = 0; s.size = v; }
            else if (v) { s.fixed = 1; s.size = v; }
        }
        if (parse_color(attr(n, "color"), &c) && !s.link) s.color = c;
        else if (parse_color(attr(n, "color"), &c)) s.color = c;
        break; }
    case T_A:
        if (attr(n, "name")) {
            Item *i = emit(I_ANCHOR, f->x0, f->nf || !f->started ? f->y : f->y + f->gap, 0, 0);
            i->node = n;
        }
        if (attr(n, "href")) {
            s.link = n; s.under = 1;
            s.color = link_visited(attr(n, "href")) ? doc_colors.vlink : doc_colors.link;
        }
        break;
    case T_BASEFONT: {
        int v = attr_int(n, "size", 3);
        basefont = v < 1 ? 1 : v > 7 ? 7 : v;
        return; }
    case T_BR: {
        const char *c = attr(n, "clear");
        line_break(f, &s);
        if (c && !ieq(c, "none") && mode == NORMAL) {
            int both = ieq(c, "all") || ieq(c, "both");
            f->y = floats_bottom(f, both || ieq(c, "left"), both || ieq(c, "right"));
        }
        return; }
    case T_IMG: image(f, n, &s); return;
    case T_INPUT: case T_SELECT: case T_TEXTAREA: control(f, n, &s); return;
    case T_ISINDEX: isindex(f, n, s); return;
    case T_HR: rule(f, n, &s); return;
    case T_MAP: case T_PARAM: case T_AREA:
        if (n->tag != T_MAP) return;
        break;
    case T_APPLET:
        if (n->applet) { image(f, n, &s); return; }
        for (Node *c = n->first; c; c = c->next)
            if (c->tag != T_PARAM && !(c->tag == T_TEXT && strspn(c->text, " \t\r\n") == (size_t)c->len)) { children(f, n, s); return; }
        { const char *alt = attr(n, "alt"); if (!alt) alt = "[Java applet]"; text(f, &s, alt, (int)strlen(alt), n); }
        return;
    case T_H1: case T_H2: case T_H3: case T_H4: case T_H5: case T_H6: {
        static const int z[6] = {6, 5, 4, 3, 2, 1};
        s.bold = 1; s.fixed = 1; s.size = z[n->tag - T_H1];
        s.align = get_align(n, s.align);
        block(f, n, s, n->tag <= T_H2 ? em * 1.25f : em, 0, 0);
        return; }
    case T_P: s.align = get_align(n, s.align); block(f, n, s, em, 0, 0); return;
    case T_DIV: s.align = get_align(n, s.align); block(f, n, s, 0, 0, 0); return;
    case T_CENTER: s.align = AL_CENTER; block(f, n, s, 0, 0, 0); return;
    case T_ADDRESS: s.ital = 1; block(f, n, s, 0, 0, 0); return;
    case T_FORM: block(f, n, s, n->first ? em : 0, 0, 0); return;
    case T_BLOCKQUOTE: block(f, n, s, em, INDENT, INDENT); return;
    case T_PRE: case T_XMP: case T_LISTING: case T_PLAINTEXT:
        s.mono = 1; s.pre = 1; f->col = 0;
        if (n->tag == T_LISTING) s.size--;
        block(f, n, s, em, 0, 0);
        return;
    case T_UL: case T_OL: case T_DIR: case T_MENU: list(f, n, s); return;
    case T_LI: f->x0 += INDENT; item(f, n, s, 1, NULL); f->x0 -= INDENT; return;
    case T_DL: deflist(f, n, s); return;
    case T_DT: case T_DD: block(f, n, s, 0, n->tag == T_DD ? INDENT : 0, 0); return;
    case T_TABLE: table(f, n, s); return;
    }
    children(f, n, s);
}

/* ---------- tables ---------- */
typedef struct { Node *n; Style st; int r, c, rs, cs, va, from, to, empty, bgi; float min, max, h, fixed; } Cell;

static void flow_free(Flow *f) { free(f->fr); free(f->fl); free(f->pend); }

/* Lay out a cell's contents at the origin; returns the height. */
static float flow_run(Node *n, Style s, float w, float *ext) {
    Flow f = {0};
    f.x1 = f.right = w;
    f.align = s.align;
    children(&f, n, s);
    end_line(&f);
    if (f.mark) blank_line(&f, &s);
    float b = floats_bottom(&f, 1, 1);
    if (ext) *ext = f.ext;
    flow_free(&f);
    return b;
}
static void measure(Node *n, Style s, float *mn, float *mx) {
    if (n->serial != serial) {
        int om = mode, ob = basefont;
        mode = MIN; flow_run(n, s, 0, &n->minw);
        basefont = ob;
        mode = MAX; flow_run(n, s, HUGE_W, &n->maxw);
        mode = om; basefont = ob;
        n->minw = ceilf(n->minw); n->maxw = ceilf(n->maxw);
        if (n->maxw < n->minw) n->maxw = n->minw;
        n->serial = serial;
    }
    *mn = n->minw; *mx = n->maxw;
}
static int cell_empty(Node *c) {
    for (Node *n = c->first; n; n = n == c ? NULL : node_next(n, c)) {
        if (n == c) break;
        if (n->tag == T_TEXT) { for (int i = 0; i < n->len; i++) if (!is_ws(n->text[i])) return 0; }
        else if (n->tag == T_IMG || n->tag == T_HR || n->tag == T_INPUT || n->tag == T_SELECT || n->tag == T_TEXTAREA ||
                 n->tag == T_TABLE || n->tag == T_APPLET || n->tag == T_ISINDEX) return 0;
    }
    return 1;
}
static int valign(Node *n, int def) {
    const char *v = attr(n, "valign");
    return ieq(v, "top") || ieq(v, "baseline") ? 0 : ieq(v, "middle") || ieq(v, "center") ? 1 : ieq(v, "bottom") ? 2 : def;
}
/* Give columns [c, c+n) at least `need` in total, growing in proportion to `by`. */
static void widen(float *v, const float *by, int c, int n, float need) {
    float sum = 0, tot = 0;
    for (int i = c; i < c + n; i++) { sum += v[i]; tot += by[i]; }
    float extra = need - sum;
    if (extra <= 0) return;
    for (int i = c; i < c + n; i++) v[i] += tot > 0 ? extra * by[i] / tot : extra / (float)n;
}

#define MAXCOLS 1000
static void table(Flow *f, Node *t, Style s) {
    Cell *cells = NULL; int nc = 0, cc = 0, rows = 0, cols = 0;
    Node *caption = NULL;
    int *busy = calloc(MAXCOLS, sizeof *busy);           /* rows still covered from above */
    const char *ba = attr(t, "border");
    int border = !ba ? 0 : isdigit((unsigned char)*ba) ? atoi(ba) : 1;
    float sp = (float)attr_int(t, "cellspacing", 2), pad = (float)attr_int(t, "cellpadding", 1);
    if (border > 200) border = 200;
    if (sp < 0) sp = 0;
    if (pad < 0) pad = 0;
    float edge = border ? 1 : 0, inset = 2 * (pad + edge);
    const char *ta = attr(t, "align");
    int side = ieq(ta, "left") ? 1 : ieq(ta, "right") ? 2 : 0;
    int talign = ieq(ta, "center") ? AL_CENTER : s.align;

    if (f->nf) end_line(f);
    Style cs = s;                                        /* cells start afresh */
    cs.align = AL_LEFT; cs.list = 0; cs.pre = 0; cs.nowrap = 0; cs.link = NULL; cs.under = cs.strike = 0;
    cs.color = doc_colors.text; cs.shift = 0; cs.bold = cs.ital = cs.mono = 0; cs.size = 0; cs.fixed = 0;

    for (Node *r = t->first; r; r = r->next) {
        if (r->tag == T_CAPTION && !caption) caption = r;
        if (r->tag != T_TR) continue;
        int c = 0;
        for (Node *d = r->first; d; d = d->next) {
            if (d->tag != T_TD && d->tag != T_TH) continue;
            while (c < MAXCOLS && busy[c] > 0) c++;
            if (c >= MAXCOLS) break;
            int cspan = attr_int(d, "colspan", 1), rspan = attr_int(d, "rowspan", 1);
            if (cspan < 1) cspan = 1;
            if (cspan > MAXCOLS - c) cspan = MAXCOLS - c;
            if (rspan < 1) rspan = rspan == 0 ? 20000 : 1;
            if (nc == cc) { cc = cc ? cc * 2 : 16; cells = realloc(cells, sizeof *cells * (size_t)cc); }
            Cell *k = &cells[nc++];
            memset(k, 0, sizeof *k);
            k->n = d; k->r = rows; k->c = c; k->rs = rspan; k->cs = cspan;
            k->st = cs;
            if (d->tag == T_TH) k->st.bold = 1;
            k->st.align = get_align(d, get_align(r, d->tag == T_TH ? AL_CENTER : AL_LEFT));
            k->va = valign(d, valign(r, 1));
            float w = length(d, "width");
            k->st.nowrap = attr(d, "nowrap") != NULL;
            k->empty = cell_empty(d);
            measure(d, k->st, &k->min, &k->max);
            k->min += inset; k->max += inset;
            if (w > 0) { w += inset; if (w < k->min) w = k->min; k->max = w; if (cspan == 1) k->min = w; }
            k->fixed = w;
            for (int i = c; i < c + cspan; i++) busy[i] = rspan;
            c += cspan;
            if (c > cols) cols = c;
        }
        for (int i = 0; i < MAXCOLS; i++) if (busy[i] > 0) busy[i]--;
        rows++;
    }
    free(busy);
    size_t C = (size_t)cols + 1, R = (size_t)rows + 2;
    float *mn = calloc(C, 4), *mx = calloc(C, 4), *pc = calloc(C, 4), *fx = calloc(C, 4), *w = calloc(C, 4), *xs = calloc(C + 1, 4);
    float *rh = calloc(R, 4), *ys = calloc(R, 4);
    for (int i = 0; i < nc; i++) {
        Cell *k = &cells[i];
        if (k->rs > rows - k->r) k->rs = rows - k->r;
        if (k->cs != 1) continue;
        if (k->min > mn[k->c]) mn[k->c] = k->min;
        if (k->max > mx[k->c]) mx[k->c] = k->max;
        if (k->fixed > fx[k->c]) fx[k->c] = k->fixed;
        if (-k->fixed > pc[k->c]) pc[k->c] = -k->fixed;
    }
    for (int i = 0; i < cols; i++) if (fx[i] > 0) mx[i] = mn[i] > fx[i] ? mn[i] : fx[i];
    for (int span = 2; span <= cols; span++) {
        int more = 0;
        for (int i = 0; i < nc; i++) {
            Cell *k = &cells[i];
            if (k->cs > span) more = 1;
            if (k->cs != span) continue;
            float gaps = sp * (float)(span - 1);
            widen(mn, mx, k->c, span, k->min - gaps);
            widen(mx, mx, k->c, span, k->max - gaps);
        }
        if (!more) break;
    }
    float smin = 0, smax = 0, over = 2 * (float)border + sp * (float)(cols + 1);
    for (int i = 0; i < cols; i++) { if (mx[i] < mn[i]) mx[i] = mn[i]; smin += mn[i]; smax += mx[i]; }

    /* table width */
    float l, r, tw = length(t, "width"), W;
    float top_y = f->y + (f->started ? f->gap : 0);
    if (mode != NORMAL) {
        float want = mode == MIN ? smin + over : smax + over;
        if (tw > 0 && tw > (mode == MIN ? smin + over : 0)) want = tw > smin + over ? tw : smin + over;
        if (!cols && !caption) want = 0;
        if (side) { float x, y; place_float(f, want, 1, side == 2, &x, &y); }
        else {
            edges(f, top_y, &l, &r);
            float e = l + want + f->right - (mode == MIN ? f->x1 : r);
            if (e > f->ext) f->ext = e;
        }
        f->started = 1; f->gap = 0;
        goto out;
    }
    edges(f, top_y, &l, &r);
    if (tw) W = resolve(tw, tw < 0 ? f->x1 - f->x0 : 0) - over;
    else {
        float want = smax, rest = 0, pct = 0;            /* percentages imply a total */
        for (int i = 0; i < cols; i++) if (pc[i] > 0) { float q = mx[i] * 100 / pc[i]; if (q > want) want = q; pct += pc[i]; } else rest += mx[i];
        if (pct > 0 && pct < 100 && rest * 100 / (100 - pct) > want) want = rest * 100 / (100 - pct);
        W = r - l - over < want ? r - l - over : want;
        /* narrower than its minimum beside a float: drop below it */
    }
    if (W < smin) W = smin;
    W = floorf(W);
    if (!side && cols) {
        float nb;
        while (W + over > r - l && next_float_bottom(f, top_y, &nb)) { top_y = nb; edges(f, top_y, &l, &r); }
    }

    /* column widths */
    {
        float left = W, base = 0, stretch = 0;
        int flex = 0;
        for (int i = 0; i < cols; i++) base += mn[i];
        for (int i = 0; i < cols; i++) {
            w[i] = mn[i];
            if (pc[i] > 0) {
                float q = floorf(pc[i] * W / 100);
                if (q > mn[i]) { float room = W - base; float g = q - mn[i] < room ? q - mn[i] : room; w[i] += g; base += g; }
            } else { stretch += mx[i] - mn[i]; if (!(fx[i] > 0)) flex++; }
        }
        left = W - base;
        if (left > 0 && stretch > 0) {                   /* towards max, in proportion */
            float k = left < stretch ? left / stretch : 1;
            for (int i = 0; i < cols; i++) if (!(pc[i] > 0)) { float g = (mx[i] - mn[i]) * k; w[i] += g; left -= g; }
        }
        if (left > 0.5f) {                               /* surplus: flexible columns first */
            int npc = 0;
            float tot = 0;
            for (int i = 0; i < cols; i++) npc += pc[i] > 0;
            for (int i = 0; i < cols; i++) if (flex ? !(pc[i] > 0) && !(fx[i] > 0) : npc ? pc[i] > 0 : 1) tot += w[i] > 0 ? w[i] : 1;
            for (int i = 0; i < cols; i++) if (flex ? !(pc[i] > 0) && !(fx[i] > 0) : npc ? pc[i] > 0 : 1) w[i] += left * (w[i] > 0 ? w[i] : 1) / tot;
        }
        float acc = 0;                                   /* snap to whole pixels */
        xs[0] = (float)border + sp;
        for (int i = 0; i < cols; i++) {
            float a = roundf(acc); acc += w[i];
            xs[i] = (float)border + sp * (float)(i + 1) + a;
            w[i] = roundf(acc) - a;
        }
    }
    float full = cols ? W + over : 0;
    int first = L->n;
    float y = 0;
    float capw = full > 40 ? full : 200;

    int cap_bottom = caption && ieq(attr(caption, "align"), "bottom");
    Style caps = cs; caps.align = AL_CENTER;
    if (caption && !cap_bottom) y += flow_run(caption, caps, capw, NULL) + 2;
    float ty = y;
    int frame = L->n;
    if (cols) {
        uint32_t c;
        Item *i;
        int has = parse_color(attr(t, "bgcolor"), &c);
        i = emit(I_RECT, 0, ty, has ? full : 0, 0); i->color = c;
        i = emit(I_BEVEL, 0, ty, full, 0); i->bw = border;
    }
    for (int i = 0; i < nc; i++) {
        Cell *k = &cells[i];
        float cw = sp * (float)(k->cs - 1);
        for (int j = k->c; j < k->c + k->cs; j++) cw += w[j];
        uint32_t c;
        Node *row = k->n->parent;
        k->bgi = L->n;
        int has = parse_color(attr(k->n, "bgcolor"), &c) || parse_color(attr(row, "bgcolor"), &c);
        emit(I_RECT, 0, 0, has ? cw : 0, 0)->color = has ? c : 0;
        Item *b = emit(I_BEVEL, 0, 0, cw, 0); b->flags = 1; b->bw = border && !k->empty ? 1 : 0;
        k->from = L->n;
        k->h = flow_run(k->n, k->st, cw - inset > 0 ? cw - inset : 0, NULL);
        k->to = L->n;
        float h = k->h + inset, ah = length(k->n, "height");
        if (ah > h) h = ah;
        if (k->rs == 1 && h > rh[k->r]) rh[k->r] = h;
        k->fixed = h;
    }
    for (int i = 0; i < nc; i++) {
        Cell *k = &cells[i];
        if (k->rs < 2) continue;
        float have = sp * (float)(k->rs - 1);
        for (int j = k->r; j < k->r + k->rs; j++) have += rh[j];
        if (k->fixed > have) rh[k->r + k->rs - 1] += k->fixed - have;
    }
    ys[0] = ty + (float)border + sp;
    for (int i = 0; i < rows; i++) ys[i+1] = ys[i] + rh[i] + sp;
    for (int i = 0; i < nc; i++) {
        Cell *k = &cells[i];
        float ch = ys[k->r + k->rs] - ys[k->r] - sp, x = xs[k->c];
        float room = ch - inset - k->h, dy = k->va == 0 ? 0 : k->va == 1 ? floorf(room / 2) : room;
        for (int j = k->bgi; j < k->bgi + 2; j++) { L->it[j].x = x; L->it[j].y = ys[k->r]; L->it[j].h = ch; }
        shift_items(k->from, k->to, x + inset / 2, ys[k->r] + inset / 2 + dy);
    }
    if (cols) {
        y = ys[rows] + (float)border;
        L->it[frame].h = L->it[frame + 1].h = y - ty;
    }
    if (cap_bottom) {
        int a = L->n;
        float h = flow_run(caption, caps, capw, NULL);
        shift_items(a, L->n, 0, y + 2);
        y += h + 2;
    }
    if (caption && capw > full) full = capw;

    /* put the finished table in place */
    if (side) {
        float x, py;
        place_float(f, full + (side == 1 ? 4 : 4), y, side == 2, &x, &py);
        shift_items(first, L->n, x + (side == 2 ? 4 : 0), py);
        f->started = 1;
    } else {
        start_content(f);
        if (f->mark) draw_marker(f, top_y + 14);
        f->y = top_y;
        float x = talign == AL_CENTER ? l + floorf((r - l - full) / 2) : talign == AL_RIGHT ? r - full : l;
        if (x < l) x = l;
        shift_items(first, L->n, x, top_y);
        if (x + full > f->ext) f->ext = x + full;
        f->y = top_y + y;
    }
out:
    free(cells); free(mn); free(mx); free(pc); free(fx); free(w); free(xs); free(rh); free(ys);
}

/* ---------- entry points ---------- */
void layout_free(Layout *l) { free(l->it); afree(&l->a); memset(l, 0, sizeof *l); }

void layout_doc(Doc *d, float width, Layout *out) {
    layout_free(out);
    L = out; D = d; mode = NORMAL; basefont = 3; serial++;
    doc_colors = (Colors){0xC0C0C0, 0x000000, 0x0000EE, 0x551A8B, 0xFF0000};
    parse_color(attr(d->body, "bgcolor"), &doc_colors.bg);
    parse_color(attr(d->body, "text"), &doc_colors.text);
    parse_color(attr(d->body, "link"), &doc_colors.link);
    parse_color(attr(d->body, "vlink"), &doc_colors.vlink);
    parse_color(attr(d->body, "alink"), &doc_colors.alink);
    Style s = {0};
    s.color = doc_colors.text;
    Flow f = {0};
    f.x0 = 8; f.x1 = f.right = width - 8 > 50 ? width - 8 : 50; f.y = 8;
    children(&f, d->body, s);
    end_line(&f);
    if (f.mark) blank_line(&f, &s);
    float b = floats_bottom(&f, 1, 1);
    out->h = b + 8;
    out->w = f.ext + 8;
    flow_free(&f);
}
