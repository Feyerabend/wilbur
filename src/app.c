/* The browser: navigation, history, painting, input, forms. */
#include "wilbur.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <strings.h>
#include <sys/time.h>

#define TB 68                        /* toolbar + location row */
#define ST 20                        /* status line */
#define SB 15                        /* scroll bar thickness */
#define FACE 0xC6C6C6

typedef struct { int ref; Reply *r; } Body;          /* a fetched document, shared by history entries */
typedef struct { char *url; Body *b; float sx, sy; int post; } Entry;

static int W = 860, H = 720;
static Doc *doc; static Layout lay;
static float sx, sy;
static Entry *hist; static int nhist, cur = -1;
static int gen, loading, need_layout, images_on = 1, headless;
static char *want_frag;
static char status[1024];
static ImgRes *images; static int img_gen, pending_imgs;
static int animated; static double phase;

static Edit loc; static int loc_focus;
static Node *focus, *popup, *armed, *hot; static int armed_on;
static float popx, popy, popw, poph; static int poptop, pophot;
static int drag;                     /* 1 v-scroll 2 h-scroll 3 edit 4 selection 5 toolbar button */
static float drag_off, downx, downy;
static int btn_down = -1;
static int sel_a = -1, sel_b = -1;
static char **visited; static int nvisited;

/* scripts: what they asked for is done after they have finished, never under them */
int scripts_on = 1;
static int showing, own_status, js_nest, dialogs, muted, loading_ask;
static char *ask_url; static int ask_go, ask_going, ask_changed, ask_select, ask_focusing;
static Node *ask_form, *ask_focus, *ask_by;
static char *focus_text;             /* contents of the field when it got the focus */
static char old_status[1024]; static double vclock;

void app_open(const char *url);
static void js_after(void);
static int  busy_js(void) { return showing || (doc && js_busy(doc->js)); }
static int  event(Node *n, const char *name) { return doc ? js_event(doc->js, n, name) : 1; }
static void follow(const char *url);
static void do_layout(void);
static void say(const char *s) { snprintf(status, sizeof status, "%s", s ? s : ""); pf_invalidate(); }

/* ---------- visited links ---------- */
static size_t nofrag(const char *u) { return strcspn(u, "#"); }
static int same_page(const char *a, const char *b) { size_t n = nofrag(a); return n == nofrag(b) && !strncmp(a, b, n); }
static int was_visited(const char *u) { for (int i = 0; i < nvisited; i++) if (same_page(visited[i], u)) return 1; return 0; }
static void remember(const char *u) {
    if (was_visited(u) || nvisited > 5000) return;
    visited = realloc(visited, sizeof *visited * (size_t)(nvisited + 1));
    visited[nvisited++] = strdup(u);
}
int link_visited(const char *href) {
    if (*href == '#') return 0;
    char *u = url_resolve(doc->base, href);
    int v = was_visited(u);
    free(u);
    return v;
}
/* Pages from the network may not reach into the local disk. */
static int allowed(const char *u) { return !(url_scheme_is(u, "file") && doc && !url_scheme_is(doc->url, "file")); }

int host_allowed(const char *u) { return allowed(u) && (url_scheme_is(u, "http") || url_scheme_is(u, "https") || url_scheme_is(u, "file")); }

/* ---------- applets ---------- */
static Node *japp, *jover, *jgrab;   /* the applet with the keyboard, under the mouse, being dragged in */
static int measure(const char *s, int dflt) {
    int v = s ? atoi(s) : dflt;
    if (s && strchr(s, '%')) v = v * (W - 60) / 100;
    return v < 1 ? 1 : v > 1600 ? 1600 : v;
}
static void load_applets(void) {
    japp = jover = jgrab = NULL;
    int n = 0;
    if (doc->java) for (Node *x = doc->root; x; x = node_next(x, doc->root))
        if (x->tag == T_APPLET && n++ < 16) x->applet = applet_new(doc, x, measure(attr(x, "width"), 200), measure(attr(x, "height"), 200));
}
static void tick_applets(void) {
    if (doc && doc->java) for (Node *x = doc->root; x; x = node_next(x, doc->root))
        if (x->applet && applet_tick(x->applet)) pf_invalidate();
}
static void japp_leave(void) { if (japp) applet_event(japp->applet, AE_BLUR, 0, 0, 0, 0, 0); japp = NULL; }

/* ---------- images ---------- */
static void img_done(Reply *r, void *ud) {
    ImgRes *im = ud;
    if (!r->err && r->status < 400) im->im = pf_image_new(r->data, r->len);
    im->state = im->im ? IMG_OK : IMG_BAD;
    pending_imgs--;
    if (im->im && pf_image_animated(im->im)) animated = 1;
    need_layout = 1;
    reply_free(r);
}
static ImgRes *img_find(const char *u) {
    for (ImgRes *i = images; i; i = i->next) if (!strcmp(i->url, u)) return i;
    ImgRes *i = calloc(1, sizeof *i);
    i->url = strdup(u); i->state = IMG_LOADING; i->next = images; images = i;
    return i;
}
static ImgRes *img_get(const char *src) {
    char *u = url_resolve(doc->base, src);
    ImgRes *found = NULL;
    if (allowed(u)) {
        for (ImgRes *i = images; i && !found; i = i->next) if (!strcmp(i->url, u)) found = i;
        if (!found) { found = img_find(u); pending_imgs++; net_get(u, NULL, 0, NULL, img_done, found); }
        found->mark = img_gen;
        if (found->im && pf_image_animated(found->im)) animated = 1;
    }
    free(u);
    return found;
}
static void img_drop(int all) {      /* forget images the current page does not use */
    int n = 0;
    for (ImgRes *i = images; i; i = i->next) n++;
    for (ImgRes **p = &images; *p; ) {
        ImgRes *i = *p;
        if (i->state != IMG_LOADING && (all || (n > 200 && i->mark != img_gen))) {
            *p = i->next; pf_image_free(i->im); free(i->url); free(i);
        } else p = &i->next;
    }
}
static void load_images(void) {
    img_gen++; animated = 0;
    for (Node *n = doc->root; n; n = node_next(n, doc->root)) {
        n->img = NULL;
        const char *src = attr(n, "src");
        if (images_on && src && (n->tag == T_IMG || (n->tag == T_INPUT && n->ctl && n->ctl->type == C_IMAGE))) n->img = img_get(src);
    }
    const char *bg = attr(doc->body, "background");
    doc->bg = images_on && bg && *bg ? img_get(bg) : NULL;
    img_drop(0);
}

/* ---------- geometry ---------- */
static float vw(void) { return (float)W - SB; }
static int hbar(void) { return lay.w > vw() + 1; }
static float vh(void) { float h = (float)H - TB - ST - (hbar() ? SB : 0); return h > 10 ? h : 10; }
static void clamp(void) {
    float mx = lay.w - vw(), my = lay.h - vh();
    if (sx > mx) sx = mx;
    if (sy > my) sy = my;
    if (sx < 0) sx = 0;
    if (sy < 0) sy = 0;
}
static void go_frag(void) {
    if (!want_frag) return;
    char *u = url_unescape(want_frag, strlen(want_frag));
    if (!*u) sy = 0;
    for (int i = 0; i < lay.n; i++)
        if (lay.it[i].type == I_ANCHOR) {
            const char *n = attr(lay.it[i].node, "name");
            if (n && (!strcmp(n, want_frag) || !strcmp(n, u))) { sy = lay.it[i].y - 4; break; }
        }
    free(u);
}
static void do_layout(void) {
    int images_done = need_layout && !pending_imgs && !loading;
    need_layout = 0;
    if (!doc) return;
    if (images_done && !own_status) say("Document: Done");
    popup = NULL; sel_a = sel_b = -1;
    layout_doc(doc, vw(), &lay);
    go_frag();
    clamp();
    pf_invalidate();
}
void app_resize(int w, int h) { W = w; H = h; if (doc) do_layout(); }

/* ---------- documents and history ---------- */
static void body_unref(Body *b) { if (b && !--b->ref) { reply_free(b->r); free(b); } }

static void refresh_cb(void *p) {
    intptr_t g = (intptr_t)p;
    if (g == gen && doc && doc->refresh) { char *u = url_resolve(doc->base, doc->refresh); follow(u); free(u); }
}
static void ask_nothing(void) {
    free(ask_url); ask_url = NULL; ask_go = ask_going = ask_changed = ask_select = ask_focusing = loading_ask = 0;
    ask_form = ask_focus = ask_by = NULL;
}
static void show(Entry *e) {
    if (doc) event(doc->body, "onunload");
    ask_nothing();
    showing = 1; own_status = dialogs = muted = 0;
    Reply *r = e->b->r;
    const char *t = r->type;
    popup = focus = armed = hot = japp = jover = jgrab = NULL; loc_focus = 0; drag = 0; sel_a = sel_b = -1;
    layout_free(&lay);
    doc_free(doc); doc = NULL;
    if (!strncasecmp(t, "image/", 6)) {
        ImgRes *im = img_find(r->url);
        if (!im->im) { im->im = pf_image_new(r->data, r->len); im->state = im->im ? IMG_OK : IMG_BAD; }
        doc = doc_parse("<IMG>", 5, r->url, "text/html");
        Node *n = doc->body->first;
        Attr *a = aalloc(&doc->a, sizeof *a);
        a->name = "src"; a->val = astrdup(&doc->a, r->url, strlen(r->url));
        n->attrs = a;
    } else doc = doc_parse(r->data, r->len, e->url, t);
    remember(e->url);
    edit_set(&loc, e->url, (int)strlen(e->url));
    char title[600];
    snprintf(title, sizeof title, "Wilbur: %s", doc->title && doc->title[strspn(doc->title, " \r\n\t")] ? doc->title + strspn(doc->title, " \r\n\t") : e->url);
    for (char *c = title; *c; c++) if (*c == '\n') *c = ' ';
    pf_title(title);
    load_images();
    load_applets();
    free(want_frag);
    const char *h = strchr(e->url, '#');
    want_frag = h && e->sy == 0 ? strdup(h + 1) : NULL;
    sx = e->sx; sy = e->sy;
    { float kx = sx, ky = sy; need_layout = 0; layout_doc(doc, vw(), &lay); sx = kx; sy = ky; go_frag(); clamp(); }
    if (!own_status) say(pending_imgs ? "Loading images..." : "Document: Done");
    if (doc->refresh && !headless) pf_after(doc->refresh_secs < 1 ? 0.3 : doc->refresh_secs, refresh_cb, (void *)(intptr_t)gen);
    showing = 0;
    event(doc->body, "onload");
    loading_ask = 1;
    js_after();
}
static void save_scroll(void) { if (cur >= 0) { hist[cur].sx = sx; hist[cur].sy = sy; } }

static void add_entry(const char *url, Body *b, int post, int replace) {
    if (replace && cur >= 0) {
        if (replace == 2) hist[cur].sx = hist[cur].sy = 0;
        body_unref(hist[cur].b); free(hist[cur].url);
    } else {
        save_scroll();
        while (nhist > cur + 1) { nhist--; body_unref(hist[nhist].b); free(hist[nhist].url); }
        if (nhist >= 60) { body_unref(hist[0].b); free(hist[0].url); memmove(hist, hist + 1, sizeof *hist * (size_t)--nhist); cur--; }
        hist = realloc(hist, sizeof *hist * (size_t)(nhist + 1));
        nhist++; cur++;
        hist[cur].sx = hist[cur].sy = 0;
    }
    hist[cur].url = strdup(url); hist[cur].b = b; hist[cur].post = post;
    b->ref++;
}
static void html_esc(char **o, size_t *n, const char *s) {
    for (; *s; s++) {
        const char *e = *s == '<' ? "&lt;" : *s == '>' ? "&gt;" : *s == '&' ? "&amp;" : *s == '"' ? "&quot;" : NULL;
        char one[2] = {*s, 0}; if (!e) e = one;
        size_t k = strlen(e);
        *o = realloc(*o, *n + k + 1); memcpy(*o + *n, e, k + 1); *n += k;
    }
}
static void error_page(Reply *r, const char *what) {
    char *u = calloc(1, 1), *m = calloc(1, 1); size_t a = 0, b = 0;
    html_esc(&u, &a, r->url); html_esc(&m, &b, what);
    free(r->data); free(r->type);
    size_t cap = a + b + 400;
    r->data = malloc(cap);
    r->len = (size_t)snprintf(r->data, cap, "<TITLE>Not available</TITLE><H1>This page could not be shown</H1><HR>"
        "<P><TT>%s</TT><P>%s<P>Check the address, or press <B>Reload</B> to try again.", u, m);
    r->type = strdup("text/html; charset=utf-8");
    free(u); free(m);
}
typedef struct { int gen, replace, post; } Nav;

typedef struct { Reply *r; void *ud; } Late;         /* a page that came while a script had a dialog up */
static void page_done(Reply *r, void *ud);
static void page_late(void *p) { Late l = *(Late *)p; free(p); page_done(l.r, l.ud); }
static void page_done(Reply *r, void *ud) {
    Nav nav = *(Nav *)ud;
    if (busy_js()) { Late *l = malloc(sizeof *l); *l = (Late){r, ud}; pf_after(0.1, page_late, l); return; }
    free(ud);
    if (nav.gen != gen) { reply_free(r); return; }
    loading = 0;
    if (r->err) error_page(r, r->err);
    else if (!r->len && r->status >= 400) { char m[80]; snprintf(m, sizeof m, "The server answered with error %ld.", r->status); error_page(r, m); }
    else if (r->status == 204) { reply_free(r); say("Document: Done"); return; }
    const char *t = r->type;
    if (!*t) {                       /* HTTP/0.9 manners: guess */
        int bin = 0;
        for (size_t i = 0; i < r->len && i < 512; i++) if (!r->data[i]) bin = 1;
        free(r->type); r->type = strdup(bin ? "application/octet-stream" : "text/html"); t = r->type;
    }
    if (strncasecmp(t, "text/", 5) && strncasecmp(t, "image/", 6) && strncasecmp(t, "application/xhtml", 17)) {
        const char *q = strcspn(r->url, "?#") + r->url, *b = q;
        while (b > r->url && b[-1] != '/') b--;
        char *name = url_unescape(b, (size_t)(q - b)), *path = pf_save_name(*name ? name : "download");
        if (path) {
            FILE *f = fopen(path, "wb");
            int ok = f && fwrite(r->data, 1, r->len, f) == r->len;
            if (f && fclose(f)) ok = 0;
            say(ok ? "File saved." : "The file could not be saved.");
        } else say("Wilbur cannot display this type of file.");
        if (cur < 0 && !path) { error_page(r, "Wilbur cannot display this type of file."); }
        else { free(name); free(path); reply_free(r); return; }
        free(name); free(path);
    }
    if (!strncasecmp(r->type, "application/xhtml", 17)) { free(r->type); r->type = strdup("text/html; charset=utf-8"); }
    Body *b = calloc(1, sizeof *b);
    b->r = r;
    add_entry(r->url, b, nav.post, nav.replace);
    if (nav.replace == 1) { hist[cur].sx = sx; hist[cur].sy = sy; }
    show(&hist[cur]);
}
static void fetch(const char *url, const char *post, size_t plen, const char *ctype, int replace) {
    char m[600];
    Nav *n = malloc(sizeof *n);
    *n = (Nav){++gen, replace, post != NULL};
    loading = 1;
    snprintf(m, sizeof m, "Contacting: %s", url);
    say(m);
    net_get(url, post, plen, ctype, page_done, n);
}
void app_open(const char *url) {
    const char *h = strchr(url, '#');
    if (h && doc && cur >= 0 && same_page(url, hist[cur].url)) {     /* a jump within the page */
        add_entry(url, hist[cur].b, hist[cur].post, 0);
        edit_set(&loc, url, (int)strlen(url));
        free(want_frag); want_frag = strdup(h + 1);
        go_frag(); clamp();
        pf_invalidate();
        return;
    }
    fetch(url, NULL, 0, NULL, 0);
}
static void show_text(char *html) {                  /* a page a script wrote; takes the text */
    Reply *r = calloc(1, sizeof *r);
    r->url = strdup(cur >= 0 ? hist[cur].url : "about:blank"); r->type = strdup("text/html; charset=utf-8");
    r->data = html; r->len = strlen(html); r->status = 200;
    Body *b = calloc(1, sizeof *b); b->r = r;
    char *u = strndup(r->url, nofrag(r->url));
    gen++; loading = 0;
    add_entry(u, b, cur >= 0 && hist[cur].post, 0);
    free(u);
    show(&hist[cur]);
}
static void follow(const char *u) {
    if (url_scheme_is(u, "javascript") && doc && doc->js) {
        char *code = url_unescape(u + 11, strlen(u + 11)), *page = js_url(doc->js, code);
        free(code);
        if (page) show_text(page);
        return;
    }
    if (url_scheme_is(u, "mailto")) { pf_open_external(u); return; }
    if (!allowed(u)) { say("Blocked: a page from the network may not open local files."); return; }
    if (!url_scheme_is(u, "http") && !url_scheme_is(u, "https") && !url_scheme_is(u, "file")) { say("Wilbur does not know this kind of link."); return; }
    app_open(u);
}
static void go(int d) {
    if (cur + d < 0 || cur + d >= nhist) return;
    save_scroll();
    gen++; loading = 0;
    cur += d;
    show(&hist[cur]);
}
static void home(void) {
    char *d = pf_resource_dir(), t[1200];
    snprintf(t, sizeof t, "%s/index.html", d);
    char *u = url_from_input(t);
    app_open(u);
    free(u); free(d);
}

/* ---------- forms ---------- */
typedef struct { char *s; size_t n, cap; } Buf;
static void put(Buf *b, const char *s, size_t n) {
    if (b->n + n + 1 > b->cap) { b->cap = (b->n + n + 1) * 2; b->s = realloc(b->s, b->cap); }
    memcpy(b->s + b->n, s, n); b->n += n; b->s[b->n] = 0;
}
static void puts_(Buf *b, const char *s) { put(b, s, strlen(s)); }
static void put_enc(Buf *b, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i]; char h[4];
        if (isalnum(c) || (c && strchr("-_.*", c))) put(b, s + i, 1);
        else if (c == ' ') put(b, "+", 1);
        else { snprintf(h, sizeof h, "%%%02X", c); put(b, h, 3); }
    }
}
/* Text goes back in the encoding the page came in, with CR LF line ends. */
static char *outgoing(const char *s, int *n) {
    Buf b = {0}; put(&b, "", 0);
    for (; *s; s++) { if (*s == '\n') put(&b, "\r\n", 2); else put(&b, s, 1); }
    if (doc->utf8) { *n = (int)b.n; return b.s; }
    char *o = u8_to_1252(b.s, (int)b.n, n);
    free(b.s);
    return o;
}
#define BOUNDARY "----------WilburFormBoundary1997x0114"
static void pair(Buf *b, int multi, const char *name, const char *val, const char *file) {
    int nn, vn; char *n = outgoing(name, &nn), *v = outgoing(val, &vn);
    if (!multi) {
        if (b->n) put(b, "&", 1);
        put_enc(b, n, (size_t)nn); put(b, "=", 1); put_enc(b, v, (size_t)vn);
    } else {
        puts_(b, "--" BOUNDARY "\r\nContent-Disposition: form-data; name=\"");
        for (int i = 0; i < nn; i++) { if (n[i] == '"') puts_(b, "%22"); else if (n[i] != '\r' && n[i] != '\n') put(b, n + i, 1); }
        put(b, "\"", 1);
        if (file) {
            const char *base = strrchr(val, '/'); base = base ? base + 1 : val;
            puts_(b, "; filename=\"");
            for (; *base; base++) { if (*base == '"') puts_(b, "%22"); else put(b, base, 1); }
            puts_(b, "\"\r\nContent-Type: application/octet-stream");
        }
        puts_(b, "\r\n\r\n");
        if (!file) put(b, v, (size_t)vn);
        else if (*val) {
            FILE *f = fopen(val, "rb"); char t[65536]; size_t k;
            if (f) { while ((k = fread(t, 1, sizeof t, f)) > 0) put(b, t, k); fclose(f); }
        }
        puts_(b, "\r\n");
    }
    free(n); free(v);
}
static int by_script;
static void submit(Node *form, Node *by, int cx, int cy) {
    if (!form) return;
    int post = ieq(attr(form, "method"), "post"), multi = post && ieq(attr(form, "enctype"), "multipart/form-data");
    Buf b = {0}; put(&b, "", 0);
    for (Node *n = doc->root; n; n = node_next(n, doc->root)) {
        Ctl *c = n->ctl;
        const char *name = attr(n, "name"), *v = attr(n, "value");
        if (!c || n->form != form || n->tag == T_ISINDEX) continue;
        if (c->type == C_IMAGE && n == by) {
            char k[300], num[16];
            snprintf(k, sizeof k, "%s%sx", name ? name : "", name ? "." : ""); snprintf(num, sizeof num, "%d", cx); pair(&b, multi, k, num, NULL);
            snprintf(k, sizeof k, "%s%sy", name ? name : "", name ? "." : ""); snprintf(num, sizeof num, "%d", cy); pair(&b, multi, k, num, NULL);
            continue;
        }
        if (!name || !*name) continue;
        switch (c->type) {
        case C_CHECKBOX: case C_RADIO: if (c->checked) pair(&b, multi, name, v ? v : "on", NULL); break;
        case C_SUBMIT: if (n == by) pair(&b, multi, name, v ? v : "Submit Query", NULL); break;
        case C_RESET: case C_IMAGE: case C_BUTTON: break;
        case C_SELECT: case C_LIST:
            for (int i = 0; i < c->nopt; i++) if (c->on[i]) {
                const char *ov = attr(c->opt[i], "value");
                char *t = node_text(c->opt[i]);
                pair(&b, multi, name, ov ? ov : t, NULL);
                free(t);
            }
            break;
        case C_FILE: pair(&b, multi, name, c->e.b, multi ? "file" : NULL); break;
        default: pair(&b, multi, name, c->e.b, NULL);
        }
    }
    const char *act = attr(form, "action");
    char *u = act && *act ? url_resolve(doc->base, act) : strdup(doc->base);
    if (url_scheme_is(u, "javascript")) { follow(u); free(u); free(b.s); return; }
    if (by_script && url_scheme_is(u, "mailto")) { say("Blocked: only you can send mail from a form."); free(u); free(b.s); return; }
    if (url_scheme_is(u, "mailto")) {
        Buf m = {0}; puts_(&m, u); puts_(&m, strchr(u, '?') ? "&body=" : "?body=");
        for (size_t i = 0; i < b.n; i++) { char h[4]; snprintf(h, sizeof h, "%%%02X", (unsigned char)b.s[i]); puts_(&m, h); }
        pf_open_external(m.s); free(m.s);
    } else if (!allowed(u)) say("Blocked: a page from the network may not open local files.");
    else if (post) {
        if (multi) puts_(&b, "--" BOUNDARY "--\r\n");
        fetch(u, b.s, b.n, multi ? "multipart/form-data; boundary=" BOUNDARY : "application/x-www-form-urlencoded", 0);
    } else {
        Buf q = {0}; put(&q, u, strcspn(u, "?#")); put(&q, "?", 1); put(&q, b.s, b.n);
        follow(q.s); free(q.s);
    }
    free(u); free(b.s);
}
static void submit_isindex(Node *n) {
    int len; char *t = outgoing(n->ctl->e.b, &len);
    Buf q = {0}; put(&q, doc->base, strcspn(doc->base, "?#")); put(&q, "?", 1); put_enc(&q, t, (size_t)len);
    follow(q.s);
    free(q.s); free(t);
}
static void field_changed(void) {                    /* tell the page if the user has edited the field */
    if (!focus || !focus->ctl || !focus_text || !strcmp(focus_text, focus->ctl->e.b)) return;
    free(focus_text); focus_text = strdup(focus->ctl->e.b);
    event(focus, "onchange");
}
static void user_submit(Node *form, Node *by, int x, int y) {
    if (!form) return;
    field_changed();
    if (event(form, "onsubmit")) { ask_nothing(); submit(form, by, x, y); }
}
static void reset(Node *form) {
    for (Node *n = doc->root; n; n = node_next(n, doc->root)) if (n->ctl && n->form == form) ctl_init(n);
}

/* ---------- drawing helpers ---------- */
void bevel(float x, float y, float w, float h, int t, int sunken, uint32_t face) {
    int c[3] = {(int)(face >> 16 & 255), (int)(face >> 8 & 255), (int)(face & 255)};
    uint32_t hi = 0, lo = 0;
    for (int i = 0; i < 3; i++) { hi = hi << 8 | (uint32_t)(c[i] + (255 - c[i]) * 7 / 10); lo = lo << 8 | (uint32_t)(c[i] * 55 / 100); }
    if (face == 0xFFFFFF) hi = 0xDDDDDD;
    if ((c[0] + c[1] + c[2]) < 90) { hi = 0x808080; lo = 0x404040; }
    uint32_t a = sunken ? lo : hi, b = sunken ? hi : lo;
    float k = (float)t;
    if (t <= 0) return;
    pf_fill(x, y, w, k, a); pf_fill(x, y, k, h, a);
    for (int i = 0; i < t && i < 30; i++) { pf_fill(x + (float)i, y + h - (float)i - 1, w - (float)i, 1, b); pf_fill(x + w - (float)i - 1, y + (float)i, 1, h - (float)i, b); }
    if (t > 30) { pf_fill(x + k, y + h - k, w - k, k, b); pf_fill(x + w - k, y + k, k, h - k, b); }
}
static void box(float x, float y, float w, float h, int sunken) { pf_fill(x, y, w, h, FACE); bevel(x, y, w, h, 2, sunken, FACE); }
static void well(float x, float y, float w, float h) { pf_fill(x, y, w, h, 0xFFFFFF); bevel(x, y, w, h, 2, 1, FACE); }
static Font *ui(int bold) { return pf_font(12, FO_SANS | (bold ? FO_BOLD : 0)); }

/* ---------- edit boxes ---------- */
static int nchars(const char *s, int n) { int k = 0; for (int i = 0; i < n; i++) k += (s[i] & 0xC0) != 0x80; return k; }
static float edit_x(Edit *e, Font *f, int from, int to, int pw) {
    if (pw) return pf_width(f, "*", 1) * (float)nchars(e->b + from, to - from);
    return pf_width(f, e->b + from, to - from);
}
static float lineh(Font *f) { return ceilf(pf_ascent(f) + pf_descent(f)); }

static void edit_reveal(Edit *e, Font *f, float w, float h, int pw) {
    int b = e->caret, line = 0;
    while (b > 0 && e->b[b-1] != '\n') b--;
    for (int i = 0; i < b; i++) line += e->b[i] == '\n';
    float x = edit_x(e, f, b, e->caret, pw), lh = lineh(f), y = (float)line * lh;
    if (x - e->sx > w - 2) e->sx = x - w + 2;
    if (x < e->sx) e->sx = x;
    if (!e->multi) return;
    if (y + lh - e->sy > h) e->sy = y + lh - h;
    if (y < e->sy) e->sy = y;
}
static void edit_paint(Edit *e, Font *f, float x, float y, float w, float h, int pw, int active) {
    float lh = lineh(f), ly = y - e->sy;
    int a = e->caret < e->anchor ? e->caret : e->anchor, z = e->caret + e->anchor - a, i = 0;
    pf_clip(x - 1, y, w + 2, h);
    for (;;) {
        int j = i;
        while (j < e->len && e->b[j] != '\n') j++;
        if (ly + lh > y && ly < y + h) {
            if (active && z > a && a <= j && z >= i) {
                int s = a > i ? a : i, t = z < j ? z : j;
                pf_fill(x - e->sx + edit_x(e, f, i, s, pw), ly, edit_x(e, f, i, t, pw) - edit_x(e, f, i, s, pw), lh, 0xA8C4F0);
            }
            if (pw) { int n = nchars(e->b + i, j - i); char *s = malloc((size_t)n + 1); memset(s, '*', (size_t)n); pf_text(f, x - e->sx, ly + pf_ascent(f), s, n, 0); free(s); }
            else pf_text(f, x - e->sx, ly + pf_ascent(f), e->b + i, j - i, 0);
            if (active && e->caret >= i && e->caret <= j) pf_fill(roundf(x - e->sx + edit_x(e, f, i, e->caret, pw)), ly, 1, lh, 0);
        }
        ly += lh;
        if (j >= e->len) break;
        i = j + 1;
    }
    pf_unclip();
}
static int edit_hit(Edit *e, Font *f, float px, float py, int pw) {  /* relative to the text origin */
    int i = 0, line = e->multi ? (int)floorf((py + e->sy) / lineh(f)) : 0;
    while (line-- > 0) { int j = i; while (j < e->len && e->b[j] != '\n') j++; if (j >= e->len) break; i = j + 1; }
    int best = i; float bd = 1e9f;
    for (int j = i; ; ) {
        float d = fabsf(edit_x(e, f, i, j, pw) - e->sx - px);
        if (d < bd) { bd = d; best = j; } else break;
        if (j >= e->len || e->b[j] == '\n') break;
        j++; while (j < e->len && (e->b[j] & 0xC0) == 0x80) j++;
    }
    return best;
}

/* ---------- painting the page ---------- */
static int is_edit(Node *n) {
    if (!n || !n->ctl) return 0;
    int t = n->ctl->type;
    return t == C_TEXT || t == C_PASSWORD || t == C_TEXTAREA || t == C_ISINDEX;
}
static void paint_ctl(Item *i, float x, float y) {
    Node *n = i->node; Ctl *c = n->ctl; Font *f = ctl_font(n);
    float w = i->w, h = i->h;
    int down = armed == n && armed_on;
    switch (c->type) {
    case C_CHECKBOX:
        well(x, y, w, h);
        if (c->checked) { float p[] = {x+3,y+5.5f, x+5.5f,y+8, x+10,y+3, x+10,y+5.5f, x+5.5f,y+10.5f, x+3,y+8}; pf_poly(p, 6, 0); }
        break;
    case C_RADIO:
        pf_ellipse(x, y, w, h, 0x6A6A6A, 1); pf_ellipse(x + 1.5f, y + 1.5f, w - 2, h - 2, 0xF0F0F0, 1); pf_ellipse(x + 1.5f, y + 1.5f, w - 3, h - 3, 0xFFFFFF, 1);
        if (c->checked) pf_ellipse(x + 4, y + 4, w - 8, h - 8, 0, 1);
        break;
    case C_SUBMIT: case C_RESET: case C_BUTTON: {
        const char *v = attr(n, "value");
        if (!v) v = c->type == C_SUBMIT ? "Submit Query" : c->type == C_RESET ? "Reset" : "";
        box(x, y, w, h, down);
        pf_text(f, x + 11 + (float)down, y + 4 + pf_ascent(f) + (float)down, v, (int)strlen(v), 0);
        break; }
    case C_SELECT: {
        box(x, y, w, h, 0);
        char *t = c->sel >= 0 ? node_text(c->opt[c->sel]) : strdup("");
        pf_text(f, x + 8, y + 4 + pf_ascent(f), t, (int)strlen(t), 0);
        free(t);
        box(x + w - 19, y + h / 2 - 4, 12, 8, 0);
        break; }
    case C_LIST: {
        float rh = list_row_h(); int rows = (int)((h - 4) / rh);
        well(x, y, w, h);
        pf_clip(x + 2, y + 2, w - 4, h - 4);
        for (int k = 0; k < rows && k + c->top < c->nopt; k++) {
            int o = k + c->top; float ry = y + 2 + (float)k * rh;
            if (c->on[o]) pf_fill(x + 2, ry, w - SB - 4, rh, 0x000080);
            char *t = node_text(c->opt[o]);
            pf_text(f, x + 6, ry + 1 + pf_ascent(f), t, (int)strlen(t), c->on[o] ? 0xFFFFFF : 0);
            free(t);
        }
        float bx = x + w - SB - 2, th = h - 4;
        pf_fill(bx, y + 2, SB, th, 0xAAAAAA);
        if (c->nopt > rows) { float k = th * (float)rows / (float)c->nopt; if (k < 12) k = 12; box(bx, y + 2 + (th - k) * (float)c->top / (float)(c->nopt - rows), SB, k, 0); }
        else box(bx, y + 2, SB, th, 0);
        pf_unclip();
        break; }
    case C_FILE:
        well(x, y, w - 76, h);
        pf_clip(x + 2, y + 2, w - 80, h - 4);
        { const char *b = strrchr(c->e.b, '/'); b = b ? b + 1 : c->e.b; pf_text(f, x + 5, y + 4 + pf_ascent(f), b, (int)strlen(b), 0); }
        pf_unclip();
        box(x + w - 72, y, 72, h, down);
        { Font *u = pf_font(12 * text_zoom, FO_SANS); float bw = pf_width(u, "Browse...", 9); pf_text(u, x + w - 36 - bw / 2, y + h / 2 + 4, "Browse...", 9, 0); }
        break;
    default:
        well(x, y, w, h);
        edit_paint(&c->e, f, x + 5, y + 4, w - 10, h - 8, c->type == C_PASSWORD, focus == n);
    }
    if (focus == n && !is_edit(n)) {
        float o = c->type == C_CHECKBOX || c->type == C_RADIO ? -2 : 4;
        for (float k = x + o; k < x + w - o; k += 2) { pf_fill(k, y + o, 1, 1, 0x505050); pf_fill(k, y + h - o - 1, 1, 1, 0x505050); }
        for (float k = y + o; k < y + h - o; k += 2) { pf_fill(x + o, k, 1, 1, 0x505050); pf_fill(x + w - o - 1, k, 1, 1, 0x505050); }
    }
}
static void paint_page(void) {
    float X = -sx, Y = (float)TB - sy, h = vh(), w = vw();
    pf_clip(0, TB, w, h);
    pf_fill(0, TB, w, h, doc ? doc_colors.bg : 0xC0C0C0);
    if (doc && doc->bg && doc->bg->im) pf_image_tile(doc->bg->im, 0, TB, w, h, X, Y);
    int a = sel_a < sel_b ? sel_a : sel_b, z = sel_a < sel_b ? sel_b : sel_a;
    double now = headless ? 0 : pf_now();
    for (int k = 0; k < lay.n; k++) {
        Item *i = &lay.it[k];
        float x = i->x + X, y = i->y + Y;
        if (y > TB + h || y + i->h < TB - 2 || x > w || x + i->w < 0) continue;
        uint32_t c = i->link && i->link == armed && armed_on ? doc_colors.alink : i->color;
        switch (i->type) {
        case I_TEXT:
            if (a >= 0 && k >= a && k <= z) pf_fill(x, y, i->w, i->h, 0xA8C4F0);
            pf_text(i->f, x, y + i->base, i->s, i->n, c);
            if (i->flags & 1) pf_fill(x, roundf(y + i->base + 1), i->w, 1, c);
            if (i->flags & 2) pf_fill(x, roundf(y + i->base * 0.68f), i->w, 1, c);
            break;
        case I_RECT: if (i->w > 0) pf_fill(x, y, i->w, i->h, c); break;
        case I_BEVEL: bevel(x, y, i->w, i->h, i->bw, i->flags, doc->bg && doc->bg->im ? 0xC0C0C0 : doc_colors.bg); break;
        case I_HR:
            if (i->flags) pf_fill(x, y, i->w, i->h, 0x808080);
            else if (i->h < 2) pf_fill(x, y, i->w, 1, 0x808080);
            else bevel(x, y, i->w, i->h, 1, 1, doc->bg && doc->bg->im ? 0xC0C0C0 : doc_colors.bg);
            break;
        case I_BULLET:
            if (i->flags == 3) { pf_fill(x, y, i->w, i->h, c); pf_fill(x + 1, y + 1, i->w - 2, i->h - 2, doc_colors.bg); }
            else pf_ellipse(x, y, i->w, i->h, c, i->flags == 1);
            break;
        case I_CTL: paint_ctl(i, x, y); break;
        case I_IMAGE: {
            if (i->node->applet) { applet_paint(i->node->applet, x + (float)i->bw, y + (float)i->bw, i->w - 2 * (float)i->bw, i->h - 2 * (float)i->bw); break; }
            float b = (float)i->bw, iw = i->w - 2 * b, ih = i->h - 2 * b;
            if (b > 0) { pf_fill(x, y, i->w, b, c); pf_fill(x, y + i->h - b, i->w, b, c); pf_fill(x, y + b, b, ih, c); pf_fill(x + i->w - b, y + b, b, ih, c); }
            if (i->node->img && i->node->img->im) pf_image_draw(i->node->img->im, now, x + b, y + b, iw, ih);
            else if (iw > 3 && ih > 3) {
                const char *alt = attr(i->node, "alt"); Font *f = pf_font(12, FO_SANS);
                bevel(x + b, y + b, iw, ih, 1, 1, doc_colors.bg);
                if (alt && ih > 12) { pf_clip(x + b + 2, y + b + 1, iw - 4, ih - 2); pf_text(f, x + b + 4, y + b + 3 + pf_ascent(f), alt, (int)strlen(alt), doc_colors.text); pf_unclip(); }
            }
            break; }
        }
    }
    pf_unclip();
}
/* ---------- painting the window ---------- */
static const char *btn[] = {"Back", "Forward", "Home", "Reload", "Images", "Open", "Stop"};
#define NBTN 7
static float btn_x(int i) { return 6 + (float)i * 66; }
static int btn_enabled(int i) { return i == 0 ? cur > 0 : i == 1 ? cur < nhist - 1 : i == 4 ? !images_on : i == 6 ? loading || pending_imgs : 1; }

static void globe(float x, float y, float d) {
    pf_fill(x, y, d, d, 0x000040);
    bevel(x, y, d, d, 2, 1, FACE);
    static const float stars[][2] = {{.18f,.2f},{.82f,.16f},{.88f,.8f},{.14f,.82f},{.5f,.1f}};
    for (int i = 0; i < 5; i++) pf_fill(x + stars[i][0] * d, y + stars[i][1] * d, 1, 1, 0xFFFFFF);
    float r = d * 0.68f, ox = x + (d - r) / 2, oy = y + (d - r) / 2;
    pf_ellipse(ox, oy, r, r, 0x2A6FBF, 1);
    for (int i = 0; i < 3; i++) {
        float k = fabsf(cosf((float)phase + (float)i * 1.0472f)) * r;
        if (k > 2) pf_ellipse(ox + (r - k) / 2, oy, k, r, 0xCFE6FF, 0);
    }
    pf_fill(ox, oy + r / 2, r, 1, 0xCFE6FF);
    pf_fill(ox + r * .08f, oy + r * .25f, r * .84f, 1, 0xCFE6FF);
    pf_fill(ox + r * .08f, oy + r * .75f, r * .84f, 1, 0xCFE6FF);
}
static void vthumb(float *y, float *h) {
    float t = vh(), k = lay.h > t ? t * t / lay.h : t;
    if (k < 24) k = 24;
    *h = k; *y = TB + (lay.h > t ? (t - k) * sy / (lay.h - t) : 0);
}
static void hthumb(float *x, float *w) {
    float t = vw(), k = t * t / lay.w;
    if (k < 24) k = 24;
    *w = k; *x = (t - k) * sx / (lay.w - t);
}
void app_paint(int w, int h) {
    if (need_layout) { W = w; H = h; do_layout(); }
    W = w; H = h;
    float fw = (float)w, fh = (float)h, a, b;
    pf_fill(0, 0, fw, fh, FACE);
    paint_page();
    bevel(0, 0, fw, TB, 1, 0, FACE);
    Font *f = ui(0);
    for (int i = 0; i < NBTN; i++) {
        int dn = btn_down == i && drag == 5 && armed_on; uint32_t c = btn_enabled(i) ? 0 : 0x8A8A8A;
        box(btn_x(i), 6, 62, 26, dn);
        pf_text(f, btn_x(i) + 31 - pf_width(f, btn[i], (int)strlen(btn[i])) / 2 + (float)dn, 23 + (float)dn, btn[i], (int)strlen(btn[i]), c);
    }
    globe(fw - 62, 6, 56);
    pf_text(f, 8, 54, "Location:", 9, 0);
    well(66, 38, fw - 66 - 70, 23);
    edit_reveal(&loc, f, fw - 66 - 80, 16, 0);
    if (loc.b) edit_paint(&loc, f, 71, 42, fw - 66 - 80, 16, 0, loc_focus);
    /* scroll bars */
    pf_fill(vw(), TB, SB, vh(), 0xAAAAAA);
    vthumb(&a, &b); box(vw(), a, SB, b, 0);
    if (hbar()) { pf_fill(0, TB + vh(), vw(), SB, 0xAAAAAA); hthumb(&a, &b); box(a, TB + vh(), b, SB, 0); }
    /* status */
    pf_fill(0, fh - ST, fw, ST, FACE);
    bevel(2, fh - ST + 1, fw - 4, ST - 3, 1, 1, FACE);
    pf_clip(6, fh - ST, fw - 12, ST);
    pf_text(f, 8, fh - 6, status, (int)strlen(status), 0);
    pf_unclip();
    if (popup) {
        Ctl *c = popup->ctl; float rh = list_row_h(); Font *o = pf_font(13 * text_zoom, FO_SANS);
        box(popx, popy, popw, poph, 0);
        pf_clip(popx, popy + 2, popw, poph - 4);
        for (int i = poptop; i < c->nopt && 2 + (float)(i - poptop) * rh < poph; i++) {
            float y = popy + 2 + (float)(i - poptop) * rh;
            if (i == pophot) pf_fill(popx + 2, y, popw - 4, rh, 0x000080);
            char *t = node_text(c->opt[i]);
            pf_text(o, popx + 8, y + 1 + pf_ascent(o), t, (int)strlen(t), i == pophot ? 0xFFFFFF : 0);
            free(t);
        }
        pf_unclip();
    }
}

/* ---------- hit testing ---------- */
static Item *hit(float px, float py) {               /* window coordinates */
    if (py < TB || py >= TB + vh() || px >= vw() || !doc) return NULL;
    float x = px + sx, y = py - TB + sy;
    for (int k = lay.n - 1; k >= 0; k--) {
        Item *i = &lay.it[k];
        if (i->type != I_CTL && i->type != I_IMAGE && !(i->type == I_TEXT && (i->link || (i->node && i->node->tag == T_INPUT)))) continue;
        if (x >= i->x && x < i->x + i->w && y >= i->y && y < i->y + i->h) return i;
    }
    return NULL;
}
static Item *ctl_item(Node *n) { for (int k = 0; k < lay.n; k++) if (lay.it[k].node == n && lay.it[k].type == I_CTL) return &lay.it[k]; return NULL; }
static int nearest_text(float px, float py) {
    float x = px + sx, y = py - TB + sy, best = 1e18f; int b = -1;
    for (int k = 0; k < lay.n; k++) {
        Item *i = &lay.it[k];
        if (i->type != I_TEXT) continue;
        float dy = y < i->y ? i->y - y : y > i->y + i->h ? y - i->y - i->h : 0;
        float dx = x < i->x ? i->x - x : x > i->x + i->w ? x - i->x - i->w : 0;
        float d = dy * 1000 + dx;
        if (d < best) { best = d; b = k; }
    }
    return b;
}
static int in_area(Node *a, float x, float y, float w, float h) {
    const char *shape = attr(a, "shape"), *c = attr(a, "coords");
    float v[200]; int n = 0;
    if (ieq(shape, "default")) return 1;
    while (c && *c && n < 200) {
        char *e; float k = strtof(c, &e);
        if (e == c) { c++; continue; }
        if (*e == '%') { k = k * (n % 2 ? h : w) / 100; e++; }
        v[n++] = k; c = e;
    }
    if (ieq(shape, "circle") || ieq(shape, "circ")) return n >= 3 && (x - v[0]) * (x - v[0]) + (y - v[1]) * (y - v[1]) <= v[2] * v[2];
    if (ieq(shape, "poly") || ieq(shape, "polygon")) {
        int in = 0; n /= 2;
        for (int i = 0, j = n - 1; i < n; j = i++)
            if ((v[2*i+1] > y) != (v[2*j+1] > y) && x < (v[2*j] - v[2*i]) * (y - v[2*i+1]) / (v[2*j+1] - v[2*i+1]) + v[2*i]) in = !in;
        return in;
    }
    return n >= 4 && x >= v[0] && x <= v[2] && y >= v[1] && y <= v[3];
}
static Node *over;                   /* the A or AREA that target() found */
/* The URL under a point, allowing for client-side and server-side image maps. */
static char *target(Item *i, float px, float py) {
    over = NULL;
    if (!i) return NULL;
    float x = px + sx - i->x - (float)i->bw, y = py - TB + sy - i->y - (float)i->bw;
    const char *um = i->type == I_IMAGE ? attr(i->node, "usemap") : NULL;
    if (um) {
        const char *h = strchr(um, '#');
        const char *name = h ? h + 1 : um;
        for (Node *m = doc->root; m; m = node_next(m, doc->root)) {
            if (m->tag != T_MAP || !attr(m, "name") || strcmp(attr(m, "name"), name)) continue;
            for (Node *a = m->first; a; a = node_next(a, m))
                if (a->tag == T_AREA && in_area(a, x, y, i->w - 2 * (float)i->bw, i->h - 2 * (float)i->bw) && (over = a))
                    return attr(a, "nohref") || !attr(a, "href") ? NULL : url_resolve(doc->base, attr(a, "href"));
            return NULL;
        }
    }
    if (!(over = i->link)) return NULL;
    char *u = url_resolve(doc->base, attr(i->link, "href"));
    if (i->type == I_IMAGE && attr(i->node, "ismap")) {
        size_t tn = strlen(u) + 40; char *t = malloc(tn);
        snprintf(t, tn, "%s?%d,%d", u, (int)x < 0 ? 0 : (int)x, (int)y < 0 ? 0 : (int)y);
        free(u); u = t;
    }
    return u;
}

/* ---------- controls: actions ---------- */
static void set_focus(Node *n) {
    japp_leave();
    if (focus != n) {
        if (is_edit(focus)) focus->ctl->e.anchor = focus->ctl->e.caret;
        if (focus) { field_changed(); event(focus, "onblur"); }
        free(focus_text); focus_text = is_edit(n) ? strdup(n->ctl->e.b) : NULL;
        focus = n;
        if (n) event(n, "onfocus");
    }
    loc_focus = 0;
    pf_invalidate();
}
static void reveal(Node *n) {
    Item *i = ctl_item(n);
    if (!i) return;
    if (is_edit(n)) edit_reveal(&n->ctl->e, ctl_font(n), i->w - 10, i->h - 8, n->ctl->type == C_PASSWORD);
    if (i->y < sy) sy = i->y - 10;
    if (i->y + i->h > sy + vh()) sy = i->y + i->h - vh() + 10;
    clamp();
}
static void pick(Node *n, int i) {
    Ctl *c = n->ctl;
    if (i < 0 || i >= c->nopt) return;
    int same = c->on[i] && !attr(n, "multiple");
    if (attr(n, "multiple")) c->on[i] = !c->on[i];
    else { memset(c->on, 0, (size_t)c->nopt); c->on[i] = 1; }
    c->sel = i;
    if (!same) event(n, "onchange");
}
static void check(Node *n) {
    if (n->ctl->type == C_CHECKBOX) { n->ctl->checked = !n->ctl->checked; return; }
    for (Node *o = doc->root; o; o = node_next(o, doc->root))
        if (o->ctl && o->ctl->type == C_RADIO && o->form == n->form && attr(o, "name") && attr(n, "name") && !strcmp(attr(o, "name"), attr(n, "name"))) o->ctl->checked = 0;
    n->ctl->checked = 1;
}
static void activate(Node *n, float x, float y) {
    Ctl *c = n->ctl;
    switch (c->type) {
    case C_CHECKBOX: case C_RADIO: check(n); event(n, "onclick"); break;
    case C_SUBMIT: if (event(n, "onclick")) user_submit(n->form, n, 0, 0); return;
    case C_IMAGE: if (event(n, "onclick")) user_submit(n->form, n, (int)x, (int)y); return;
    case C_RESET: if (event(n, "onclick") && event(n->form, "onreset")) reset(n->form); break;
    case C_BUTTON: event(n, "onclick"); break;
    case C_FILE: { char *p = pf_choose_file(); if (p) { edit_set(&c->e, p, (int)strlen(p)); free(p); } break; }
    }
    pf_invalidate();
}
static void open_popup(Item *i) {
    Ctl *c = i->node->ctl; float rh = list_row_h(), room;
    popup = i->node; popw = i->w; poph = (float)c->nopt * rh + 4;
    popx = i->x - sx; popy = i->y - sy + TB + i->h;
    room = (float)H - ST - popy;
    if (poph > room) {
        float above = popy - i->h - TB;
        if (above > room) { if (poph > above) poph = floorf((above - 4) / rh) * rh + 4; popy -= i->h + poph; }
        else poph = floorf((room - 4) / rh) * rh + 4;
    }
    if (poph < rh + 4) poph = rh + 4;
    int vis = (int)((poph - 4) / rh);
    pophot = c->sel; poptop = c->sel - vis + 1;
    if (poptop < 0) poptop = 0;
}

/* ---------- mouse ---------- */
static void scroll_to(float nx, float ny) { sx = nx; sy = ny; free(want_frag); want_frag = NULL; clamp(); pf_invalidate(); }

static void hover(float x, float y) {
    Item *i = hit(x, y);
    char *u = target(i, x, y);
    int text = (i && is_edit(i->node)) || (y >= 38 && y < 61 && x > 66 && x < (float)W - 70);
    pf_cursor(u || (i && i->node->ctl && i->node->ctl->type == C_IMAGE) ? 1 : text ? 2 : 0);
    Node *n = u ? over ? over : i->node : NULL;
    static int mine;                 /* the page has put its own text in the status line */
    if (n != hot) {
        if (hot) { event(hot, "onmouseout"); if (!mine) say(old_status); }
        else snprintf(old_status, sizeof old_status, "%s", status);
        hot = n;
        mine = n && !event(n, "onmouseover");
        if (n && !mine) say(u);
    }
    free(u);
}
/* Mouse events over an applet belong to it, and so does a drag that began there. */
static int applet_mouse(int ev, float x, float y, int shift, int clicks) {
    Item *i = popup || (ev == M_DRAG && !jgrab) ? NULL : hit(x, y);
    Node *n = jgrab ? jgrab : i && i->node && i->node->applet ? i->node : NULL;
    if (jover && jover != n) { applet_event(jover->applet, AE_EXIT, 0, 0, 0, 0, 0); jover = NULL; }
    if (!n || (ev == M_UP && !jgrab)) return 0;
    for (int k = 0; !(i && i->node == n) && k < lay.n; k++) if (lay.it[k].type == I_IMAGE && lay.it[k].node == n) i = &lay.it[k];
    if (!i) return 0;
    if (ev == M_DOWN) {
        if (japp != n) { set_focus(NULL); japp = n; applet_event(n->applet, AE_FOCUS, 0, 0, 0, 0, 0); }
        jgrab = n; drag = 0; armed = NULL; sel_a = sel_b = -1;
    }
    if (ev == M_UP) jgrab = NULL;
    if (ev == M_MOVE) { hover(-1, -1); jover = n; }
    applet_event(n->applet, ev == M_DOWN ? AE_DOWN : ev == M_UP ? AE_UP : ev == M_DRAG ? AE_DRAG : AE_MOVE,
                 x + sx - i->x - (float)i->bw, y - TB + sy - i->y - (float)i->bw, 0, shift ? 1 : 0, clicks);
    return 1;
}
static void applet_key(int key, const char *t, int shift) {
    static const int k[] = {[K_LEFT] = 1006, [K_RIGHT] = 1007, [K_UP] = 1004, [K_DOWN] = 1005, [K_HOME] = 1000, [K_END] = 1001,
                            [K_PGUP] = 1002, [K_PGDN] = 1003, [K_BACK] = 8, [K_DEL] = 127, [K_RETURN] = 10};
    int c = !t && key > 0 && key < (int)(sizeof k / sizeof *k) ? k[key] : 0, act = c >= 1000;
    const char *e = t ? t + strlen(t) : NULL;
    do {
        if (t) c = (int)u8_dec(&t, e);
        if (!c || c > 0xffff) continue;
        applet_event(japp->applet, act ? AE_ACTION : AE_KEY, 0, 0, c, shift ? 1 : 0, 0);
        applet_event(japp->applet, act ? AE_ACTIONUP : AE_KEYUP, 0, 0, c, shift ? 1 : 0, 0);
    } while (t && t < e);
}
static void mouse(int ev, float x, float y, int shift, int clicks) {
    if (popup && ev != M_UP) {
        Ctl *c = popup->ctl; int in = x >= popx && x < popx + popw && y >= popy + 2 && y < popy + poph - 2;
        int k = in ? poptop + (int)((y - popy - 2) / list_row_h()) : -1;
        if (ev == M_DOWN) { if (in && k < c->nopt) pick(popup, k); popup = NULL; }
        else if (in && k < c->nopt) pophot = k;
        pf_invalidate();
        return;
    }
    float a, b;
    if (ev == M_MOVE) { hover(x, y); return; }
    if (ev == M_DOWN) {
        downx = x; downy = y; drag = 0; armed = NULL; armed_on = 0;
        if (y < TB) {
            for (int i = 0; i < NBTN; i++) if (x >= btn_x(i) && x < btn_x(i) + 62 && y >= 6 && y < 32 && btn_enabled(i)) { btn_down = i; drag = 5; armed_on = 1; }
            if (y >= 38 && x > 66 && x < (float)W - 70) {
                int was = loc_focus;
                set_focus(NULL); loc_focus = 1; drag = 3;
                loc.caret = edit_hit(&loc, ui(0), x - 71, 0, 0);
                if (!shift) loc.anchor = loc.caret;
                if (!was || clicks > 1) { edit_key(&loc, K_SELALL, 0); drag = 0; }
            }
        } else if (x >= vw() && y < TB + vh()) {
            vthumb(&a, &b);
            if (y >= a && y < a + b) { drag = 1; drag_off = y - a; } else scroll_to(sx, sy + (y < a ? -1 : 1) * (vh() - 30));
        } else if (hbar() && y >= TB + vh() && y < TB + vh() + SB) {
            hthumb(&a, &b);
            if (x >= a && x < a + b) { drag = 2; drag_off = x - a; } else scroll_to(sx + (x < a ? -1 : 1) * (vw() - 30), sy);
        } else {
            Item *i = hit(x, y);
            sel_a = sel_b = -1;
            Node *n = i ? i->node : NULL;
            if (n && n->ctl) {
                Ctl *c = n->ctl; float ix = x + sx - i->x, iy = y - TB + sy - i->y;
                set_focus(n);
                if (is_edit(n)) {
                    c->e.caret = edit_hit(&c->e, ctl_font(n), ix - 5, iy - 4, c->type == C_PASSWORD);
                    if (!shift) c->e.anchor = c->e.caret;
                    if (clicks > 1) edit_key(&c->e, K_SELALL, 0); else drag = 3;
                } else if (c->type == C_SELECT) open_popup(i);
                else if (c->type == C_LIST) {
                    int rows = (int)((i->h - 4) / list_row_h());
                    if (ix > i->w - SB - 2) { c->top += iy < i->h / 2 ? -rows : rows; if (c->top > c->nopt - rows) c->top = c->nopt - rows; if (c->top < 0) c->top = 0; }
                    else pick(n, c->top + (int)((iy - 2) / list_row_h()));
                } else { armed = n; armed_on = 1; }
            } else {
                set_focus(NULL);
                char *u = target(i, x, y);
                if (u) { armed = i->link ? i->link : i->node; armed_on = 1; free(u); }
                else drag = 4;
            }
        }
        pf_invalidate();
        return;
    }
    if (ev == M_DRAG) {
        if (drag == 1) { vthumb(&a, &b); scroll_to(sx, (y - drag_off - TB) * (lay.h - vh()) / (vh() - b)); }
        else if (drag == 2) { hthumb(&a, &b); scroll_to((x - drag_off) * (lay.w - vw()) / (vw() - b), sy); }
        else if (drag == 3) {
            if (loc_focus) loc.caret = edit_hit(&loc, ui(0), x - 71, 0, 0);
            else if (focus) { Item *i = ctl_item(focus); if (i) focus->ctl->e.caret = edit_hit(&focus->ctl->e, ctl_font(focus), x + sx - i->x - 5, y - TB + sy - i->y - 4, focus->ctl->type == C_PASSWORD); reveal(focus); }
        } else if (drag == 4) {
            if (fabsf(x - downx) + fabsf(y - downy) > 4 || sel_a >= 0) {
                if (sel_a < 0) sel_a = nearest_text(downx, downy);
                if (y < TB) scroll_to(sx, sy - 20);
                if (y > TB + vh()) scroll_to(sx, sy + 20);
                sel_b = nearest_text(x, y);
            }
        } else if (drag == 5) armed_on = btn_down >= 0 && x >= btn_x(btn_down) && x < btn_x(btn_down) + 62 && y >= 6 && y < 32;
        else if (armed) { Item *i = hit(x, y); armed_on = i && (i->node == armed || i->link == armed); }
        pf_invalidate();
        return;
    }
    /* M_UP */
    if (drag == 5 && armed_on) {
        static const int cmd[] = {CMD_BACK, CMD_FWD, CMD_HOME, CMD_RELOAD, CMD_IMAGES, CMD_OPENFILE, CMD_STOP};
        app_command(cmd[btn_down]);
    } else if (armed) {
        Item *i = hit(x, y);
        Node *n = armed; int on = i && (i->node == n || i->link == n);
        armed = NULL;
        if (on) {
            if (n->ctl) activate(n, x + sx - i->x, y - TB + sy - i->y);
            else { char *u = target(i, x, y); if (u && (!over || event(over, "onclick"))) { ask_nothing(); follow(u); } free(u); }
        }
    }
    drag = 0; btn_down = -1; armed = NULL; armed_on = 0;
    pf_invalidate();
}
void app_mouse(int ev, float x, float y, int shift, int clicks) {
    if (busy_js()) return;
    if (!applet_mouse(ev, x, y, shift, clicks)) mouse(ev, x, y, shift, clicks);
    js_after();
}
void app_scroll(float x, float y, float dx, float dy) {
    if (busy_js()) return;
    if (popup) {
        int vis = (int)((poph - 4) / list_row_h());
        poptop -= (int)(dy / 8) ? (int)(dy / 8) : dy > 0 ? 1 : dy < 0 ? -1 : 0;
        if (poptop > popup->ctl->nopt - vis) poptop = popup->ctl->nopt - vis;
        if (poptop < 0) poptop = 0;
        pf_invalidate(); return;
    }
    Item *i = hit(x, y);
    if (i && i->type == I_CTL && focus == i->node && i->node->ctl->type == C_TEXTAREA) {
        Edit *e = &i->node->ctl->e; int lines = 1;
        for (int k = 0; k < e->len; k++) lines += e->b[k] == '\n';
        float mx = (float)lines * lineh(ctl_font(i->node)) - (i->h - 8);
        e->sy -= dy;
        if (e->sy > mx) e->sy = mx;
        if (e->sy < 0) e->sy = 0;
        pf_invalidate(); return;
    }
    if (i && i->type == I_CTL && i->node->ctl->type == C_LIST) {
        Ctl *c = i->node->ctl; int rows = (int)((i->h - 4) / list_row_h());
        if (c->nopt > rows) {
            c->top -= dy > 0 ? 1 : dy < 0 ? -1 : 0;
            if (c->top > c->nopt - rows) c->top = c->nopt - rows;
            if (c->top < 0) c->top = 0;
            pf_invalidate(); return;
        }
    }
    scroll_to(sx - dx, sy - dy);
}

/* ---------- keyboard ---------- */
static void tab(int back) {
    int at = -1, n = 0, want;
    for (int k = 0; k < lay.n; k++) if (lay.it[k].type == I_CTL) { if (lay.it[k].node == focus) at = n; n++; }
    if (!n) return;
    want = at < 0 ? (back ? n - 1 : 0) : (at + (back ? n - 1 : 1)) % n;
    for (int k = 0; k < lay.n; k++) if (lay.it[k].type == I_CTL && want-- == 0) {
        set_focus(lay.it[k].node);
        if (is_edit(focus) && !focus->ctl->e.multi) edit_key(&focus->ctl->e, K_SELALL, 0);
        reveal(focus);
        return;
    }
}
static void press(int key, const char *t, int shift) {
    if (popup) {
        if (key == K_ESC) popup = NULL;
        else if (key == K_RETURN) { pick(popup, pophot); popup = NULL; }
        else if (key == K_UP && pophot > 0) pophot--;
        else if (key == K_DOWN && pophot < popup->ctl->nopt - 1) pophot++;
        if (popup) { int vis = (int)((poph - 4) / list_row_h()); if (pophot < poptop) poptop = pophot; if (pophot >= poptop + vis) poptop = pophot - vis + 1; }
        pf_invalidate(); return;
    }
    if (loc_focus) {
        if (key == K_RETURN) { char *u = url_from_input(loc.b); loc_focus = 0; if (url_scheme_is(u, "mailto")) pf_open_external(u); else app_open(u); free(u); }
        else if (key == K_ESC) { loc_focus = 0; if (cur >= 0) edit_set(&loc, hist[cur].url, (int)strlen(hist[cur].url)); }
        else if (key == K_TAB) { loc_focus = 0; tab(shift); }
        else if (t) edit_insert(&loc, t, (int)strlen(t));
        else edit_key(&loc, key, shift);
        pf_invalidate(); return;
    }
    if (key == K_TAB) { tab(shift); return; }
    if (key == K_ESC) { if (loading) app_command(CMD_STOP); set_focus(NULL); return; }
    if (japp) { applet_key(key, t, shift); return; }
    if (focus) {
        Ctl *c = focus->ctl;
        if (is_edit(focus)) {
            if (key == K_RETURN && c->type == C_ISINDEX) { submit_isindex(focus); return; }
            if (key == K_RETURN && c->type != C_TEXTAREA) { user_submit(focus->form, NULL, 0, 0); return; }
            if (key == K_RETURN) edit_insert(&c->e, "\n", 1);
            else if (t) edit_insert(&c->e, t, (int)strlen(t));
            else edit_key(&c->e, key, shift);
            reveal(focus); pf_invalidate(); return;
        }
        if ((c->type == C_SELECT || c->type == C_LIST) && (key == K_UP || key == K_DOWN)) {
            int k = c->sel + (key == K_UP ? -1 : 1);
            if (k >= 0 && k < c->nopt && !attr(focus, "multiple")) {
                pick(focus, k);
                Item *i = ctl_item(focus); int rows = i ? (int)((i->h - 4) / list_row_h()) : 1;
                if (c->type == C_LIST) { if (k < c->top) c->top = k; if (k >= c->top + rows) c->top = k - rows + 1; }
            }
            pf_invalidate(); return;
        }
        if (c->type == C_SELECT && t && *t == ' ') { Item *i = ctl_item(focus); if (i) open_popup(i); pf_invalidate(); return; }
        if ((t && *t == ' ') || (key == K_RETURN && c->type != C_CHECKBOX && c->type != C_RADIO)) { activate(focus, 0, 0); return; }
    }
    float pg = vh() - 30;
    switch (key) {
    case K_UP: scroll_to(sx, sy - 40); break;     case K_DOWN: scroll_to(sx, sy + 40); break;
    case K_LEFT: scroll_to(sx - 40, sy); break;   case K_RIGHT: scroll_to(sx + 40, sy); break;
    case K_PGUP: scroll_to(sx, sy - pg); break;   case K_PGDN: scroll_to(sx, sy + pg); break;
    case K_HOME: scroll_to(sx, 0); break;         case K_END: scroll_to(sx, lay.h); break;
    case K_BACK: go(-1); break;
    default: if (t && *t == ' ') scroll_to(sx, sy + (shift ? -pg : pg));
    }
}

void app_key(int key, const char *t, int shift) {
    if (busy_js()) return;
    press(key, t, shift);
    js_after();
}

/* ---------- commands ---------- */
static char *selected_text(void) {
    if (sel_a < 0 || sel_b < 0) return NULL;
    int a = sel_a < sel_b ? sel_a : sel_b, z = sel_a < sel_b ? sel_b : sel_a;
    Buf b = {0}; put(&b, "", 0);
    Item *last = NULL;
    for (int k = a; k <= z && k < lay.n; k++) {
        Item *i = &lay.it[k];
        if (i->type != I_TEXT) continue;
        if (last && (i->y > last->y + last->h - 2 || i->x < last->x)) put(&b, "\n", 1);
        else if (last && i->x > last->x + last->w + 1) put(&b, "\t", 1);
        put(&b, i->s, (size_t)i->n);
        last = i;
    }
    return b.s;
}
static void view_source(void) {
    if (cur < 0) return;
    Reply *o = hist[cur].b->r;
    if (strncasecmp(o->type, "text/", 5) || !strncmp(hist[cur].url, "view-source:", 12)) return;
    size_t un = strlen(hist[cur].url) + 16; char *u = malloc(un);
    snprintf(u, un, "view-source:%s", hist[cur].url);
    Reply *r = calloc(1, sizeof *r);
    r->url = strdup(u); r->type = strdup(doc->utf8 ? "text/plain; charset=utf-8" : "text/plain; charset=iso-8859-1");
    r->data = malloc(o->len + 1); memcpy(r->data, o->data, o->len); r->data[o->len] = 0; r->len = o->len; r->status = 200;
    Body *b = calloc(1, sizeof *b); b->r = r;
    add_entry(u, b, 0, 0);
    show(&hist[cur]);
    free(u);
}
void app_command(int c) {
    Edit *e = loc_focus ? &loc : is_edit(focus) ? &focus->ctl->e : NULL;
    int secret = focus && focus->ctl->type == C_PASSWORD;
    char *t;
    if (busy_js()) return;
    switch (c) {
    case CMD_OPEN: set_focus(NULL); loc_focus = 1; edit_key(&loc, K_SELALL, 0); break;
    case CMD_OPENFILE: if ((t = pf_choose_file())) { char *u = url_from_input(t); app_open(u); free(u); free(t); } break;
    case CMD_BACK: go(-1); break;
    case CMD_FWD: go(1); break;
    case CMD_HOME: home(); break;
    case CMD_STOP: if (loading) { gen++; loading = 0; } say("Transfer interrupted!"); break;
    case CMD_RELOAD:
        if (cur < 0 || !strncmp(hist[cur].url, "view-source:", 12)) break;
        if (hist[cur].post) { say("This page came from a form; submit the form again to refresh it."); break; }
        if (doc) for (Node *n = doc->root; n; n = node_next(n, doc->root)) n->img = NULL;
        if (doc) doc->bg = NULL;
        img_drop(1); fetch(hist[cur].url, NULL, 0, NULL, 1); break;
    case CMD_SOURCE: view_source(); break;
    case CMD_IMAGES: images_on = !images_on; if (doc) { load_images(); do_layout(); } say(images_on ? "Images on" : "Images off"); break;
    case CMD_SCRIPTS: scripts_on = !scripts_on; if (cur >= 0) { save_scroll(); show(&hist[cur]); } say(scripts_on ? "Scripts and Java on" : "Scripts and Java off"); break;
    case CMD_COPY: case CMD_CUT:
        if (e && secret) break;
        if ((t = e ? edit_selection(e) : selected_text())) { pf_copy(t); free(t); if (c == CMD_CUT && e) edit_insert(e, "", 0); }
        break;
    case CMD_PASTE: if (e && (t = pf_paste())) { edit_insert(e, t, (int)strlen(t)); free(t); if (focus) reveal(focus); } break;
    case CMD_SELALL:
        if (e) edit_key(e, K_SELALL, 0);
        else for (int k = 0; k < lay.n; k++) if (lay.it[k].type == I_TEXT) { if (sel_a < 0) sel_a = k; sel_b = k; }
        break;
    case CMD_BIGGER: if (text_zoom < 3) text_zoom *= 1.15f; do_layout(); break;
    case CMD_SMALLER: if (text_zoom > 0.5f) text_zoom /= 1.15f; do_layout(); break;
    case CMD_NORMAL: text_zoom = 1; do_layout(); break;
    }
    js_after();
    pf_invalidate();
}
void app_tick(void) {
    static int was;
    int busy = loading || pending_imgs;
    if (need_layout) do_layout();
    if (busy) phase += 0.18;
    if (busy || was || animated) pf_invalidate();
    was = busy;
    if (doc && doc->java && !busy_js()) { tick_applets(); js_after(); }
    if (doc && !busy_js() && js_waiting(doc->js) && js_tick(doc->js, host_now())) js_after();
}

/* ---------- what scripts can ask for ---------- */
void host_open(const char *u) { free(ask_url); ask_url = strdup(u); }
void host_go(int d) { ask_go = d; ask_going = 1; }
void host_submit(Node *f) { ask_form = f; ask_by = NULL; }
void host_focus(Node *n, int select) { if (n != ask_focus || !select) ask_select = 0; ask_focus = n; ask_focusing = 1; ask_select |= select; }
void host_click(Node *n) {
    if (!n->ctl) return;
    if (n->ctl->type == C_SUBMIT) { ask_form = n->form; ask_by = n; }
    else if (n->ctl->type == C_RESET) {
        Node *top = n;
        while (top->parent) top = top->parent;
        for (Node *k = top; k; k = node_next(k, top)) if (k->ctl && k->form == n->form) ctl_init(k);
        host_changed(0);
    }
    else if (n->ctl->type == C_CHECKBOX || (n->ctl->type == C_RADIO && doc)) { check(n); host_changed(0); }
}
void host_changed(int what) { if (what > ask_changed) ask_changed = what; pf_invalidate(); }
void host_status(const char *s) { own_status = 1; say(s); }
const char *host_get_status(void) { return status; }
void host_script_error(const char *s) { host_status(s); if (headless) fprintf(stderr, "%s\n", s); }
void host_java_print(const char *s) { if (headless) fputs(s, stdout); }
void host_java_error(const char *s) { say(s); if (headless) fprintf(stderr, "%s\n", s); }
double host_time(void) { struct timeval t; gettimeofday(&t, NULL); return (double)t.tv_sec + t.tv_usec / 1e6 + vclock; }
double host_now(void) { return headless ? vclock : pf_now(); }
int  host_history(void) { return nhist + (showing && !nhist); }
void host_scroll(int x, int y) { if (doc) scroll_to((float)x, (float)y); }
static int quiet(void) { return muted || (headless && ++dialogs > 50); }
void host_alert(const char *s) { if (!quiet()) muted = !pf_alert(s, ++dialogs > 3); }
int  host_confirm(const char *s) { return !quiet() && pf_confirm(s); }
char *host_prompt(const char *m, const char *d) { return quiet() ? NULL : pf_prompt(m, d); }

static void js_after(void) {
    if (!doc || !doc->js || busy_js()) return;
    if (js_nest > 8) { ask_nothing(); free(js_written(doc->js)); say("Stopped: this page keeps opening pages by script."); return; }
    int first = loading_ask;
    loading_ask = 0;
    js_nest++;
    for (int k = 0; k < 4 && ask_focusing; k++) {
        Node *n = ask_focus; int all = ask_select;
        ask_focusing = ask_select = 0; ask_focus = NULL;
        if (n && !n->ctl) continue;
        set_focus(n);
        if (all && is_edit(n)) edit_key(&n->ctl->e, K_SELALL, 0);
        if (n) reveal(n);
    }
    ask_focusing = 0;
    if (ask_changed) {
        float kx = sx, ky = sy; Node *p = popup;
        if (ask_changed == 2) load_images();
        ask_changed = 0;
        do_layout();
        popup = p; sx = kx; sy = ky; clamp();
    }
    char *page = js_written(doc->js), *u = ask_url;
    Node *form = ask_form, *by = ask_by; int d = ask_go, going = ask_going;
    ask_url = NULL; ask_form = ask_by = NULL; ask_going = 0;
    if (page) show_text(page);
    else if (form) { by_script = 1; submit(form, by, 0, 0); by_script = 0; }
    else if (u) {
        if (url_scheme_is(u, "mailto")) say("Blocked: only you can start a letter.");
        else if (first && !url_scheme_is(u, "javascript") && allowed(u) && !strchr(u, '#') && (url_scheme_is(u, "http") || url_scheme_is(u, "https") || url_scheme_is(u, "file"))) fetch(u, NULL, 0, NULL, 2);
        else follow(u);
    } else if (going) { if (d) go(d); else app_command(CMD_RELOAD); }
    free(u);
    js_nest--;
}

/* ---------- headless driver, used by the tests ---------- */
static void dump(Node *n, int d) {
    if (n->tag == T_TEXT) {
        printf("%*s\"", d * 2, "");
        for (int i = 0; i < n->len; i++) { if (n->text[i] == '\n') fputs("\\n", stdout); else putchar(n->text[i]); }
        puts("\"");
    } else {
        printf("%*s%s", d * 2, "", tag_name(n->tag));
        for (Attr *a = n->attrs; a; a = a->next) printf(" %s=%s", a->name, a->val);
        putchar('\n');
    }
    for (Node *c = n->first; c; c = c->next) dump(c, d + 1);
}
static void click(float x, float y) { app_mouse(M_MOVE, x, y, 0, 0); app_mouse(M_DOWN, x, y, 0, 1); app_mouse(M_UP, x, y, 0, 0); }
static void script(char *s) {
    char *save = NULL;
    for (char *c = strtok_r(s, ";", &save); c; c = strtok_r(NULL, ";", &save)) {
        while (*c == ' ') c++;
        float x, y, x2, y2; int n;
        if (need_layout) do_layout();
        if (sscanf(c, "click %f %f", &x, &y) == 2) click(x, y);
        else if (sscanf(c, "move %f %f", &x, &y) == 2) app_mouse(M_MOVE, x, y, 0, 0);
        else if (sscanf(c, "wait %f", &x) == 1) { for (int k = 0; k < (int)(x * 20 + 0.5f) && k < 20000; k++) { vclock += 0.05; app_tick(); } }
        else if (!strncmp(c, "link ", 5)) {           /* click the first linked text item beginning with ... */
            int k; for (k = 0; k < lay.n; k++) if (lay.it[k].type == I_TEXT && lay.it[k].link && !strncmp(lay.it[k].s, c + 5, strlen(c + 5))) break;
            if (k == lay.n) { printf("no link: %s\n", c + 5); continue; }
            sy = lay.it[k].y - 50; clamp(); click(lay.it[k].x + 2 - sx, lay.it[k].y + 4 - sy + TB);
        } else if (sscanf(c, "ctl %d", &n) == 1) {    /* click the n-th control */
            int k; for (k = 0; k < lay.n; k++) if ((lay.it[k].type == I_CTL || (lay.it[k].type == I_IMAGE && lay.it[k].node->ctl)) && n-- == 0) break;
            if (k == lay.n) { printf("no control\n"); continue; }
            sy = lay.it[k].y - 50; clamp(); click(lay.it[k].x + 5 - sx, lay.it[k].y + 6 - sy + TB);
        } else if (sscanf(c, "img %d %f %f", &n, &x, &y) == 3) {
            int k; for (k = 0; k < lay.n; k++) if (lay.it[k].type == I_IMAGE && n-- == 0) break;
            if (k == lay.n) { printf("no image\n"); continue; }
            sy = lay.it[k].y - 50; clamp(); click(lay.it[k].x + (float)lay.it[k].bw + x - sx, lay.it[k].y + (float)lay.it[k].bw + y - sy + TB);
        } else if (sscanf(c, "drag %d %f %f %f %f", &n, &x, &y, &x2, &y2) == 5) {     /* over the n-th picture */
            int k; for (k = 0; k < lay.n; k++) if (lay.it[k].type == I_IMAGE && n-- == 0) break;
            if (k == lay.n) { printf("no image\n"); continue; }
            sy = lay.it[k].y - 50; clamp();
            float ox = lay.it[k].x + (float)lay.it[k].bw - sx, oy = lay.it[k].y + (float)lay.it[k].bw - sy + TB;
            app_mouse(M_DOWN, ox + x, oy + y, 0, 1);
            for (n = 1; n <= 10; n++) app_mouse(M_DRAG, ox + x + (x2 - x) * (float)n / 10, oy + y + (y2 - y) * (float)n / 10, 0, 0);
            app_mouse(M_UP, ox + x2, oy + y2, 0, 1);
        } else if (!strncmp(c, "type ", 5)) app_key(0, c + 5, 0);
        else if (sscanf(c, "key %d", &n) == 1) app_key(n, NULL, 0);
        else if (sscanf(c, "cmd %d", &n) == 1) app_command(n);
        else if (sscanf(c, "scroll %f", &y) == 1) scroll_to(sx, y);
        else if (!strncmp(c, "url", 3)) printf("%s\n", cur >= 0 ? hist[cur].url : "");
        else if (!strncmp(c, "status", 6)) printf("%s\n", status);
        else if (!strncmp(c, "size", 4)) printf("%g x %g, scrolled %g\n", lay.w, lay.h, sy);
        else if (!strncmp(c, "text", 4)) { app_command(CMD_SELALL); char *t = selected_text(); printf("%s\n", t ? t : ""); free(t); sel_a = sel_b = -1; }
        else printf("unknown: %s\n", c);
    }
}
int main(int argc, char **argv) {
    const char *shot = NULL, *url = NULL; char *todo = NULL; int full = 0, tree = 0, scale = 1;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--shot") && i + 1 < argc) shot = argv[++i], headless = 1;
        else if (!strcmp(argv[i], "--do") && i + 1 < argc) todo = argv[++i], headless = 1;
        else if (!strcmp(argv[i], "--tree")) tree = headless = 1;
        else if (!strcmp(argv[i], "--full")) full = 1;
        else if (!strcmp(argv[i], "--scale") && i + 1 < argc) scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-w") && i + 1 < argc) W = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-h") && i + 1 < argc) H = atoi(argv[++i]);
        else if (*argv[i] != '-') url = argv[i];
        else if (strncmp(argv[i], "-NS", 3) && strncmp(argv[i], "-psn", 4)) {
            fprintf(stderr, "usage: wilbur [url]\n       wilbur [--tree] [--do script] [--shot file.png [--full] [--scale n]] [-w W] [-h H] url\n");
            return 2;
        }
    }
    port_start(0, NULL);
    net_init(headless);
    edit_set(&loc, "", 0);
    if (url) {
        char *u;
        char *p = realpath(url, NULL);               /* an existing file wins over a host name */
        u = url_from_input(p ? p : url); free(p);
        app_open(u); free(u);
    } else home();
    if (!headless) { pf_run(W, H); return 0; }
    if (tree && doc) dump(doc->root, 0);
    for (int k = 0; k < 5; k++) app_tick();      /* lets applets paint */
    if (todo) { char *s = strdup(todo); script(s); free(s); }
    if (need_layout) do_layout();
    if (full) { H = (int)lay.h + TB + ST; if (H > 16000) H = 16000; do_layout(); }
    if (shot && !pf_write_png(shot, W, H, scale < 1 ? 1 : scale > 4 ? 4 : scale)) { fprintf(stderr, "could not write %s\n", shot); return 1; }
    return 0;
}
