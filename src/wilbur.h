/* Wilbur - an HTML 3.2 browser in C. Shared declarations. */
#ifndef WILBUR_H
#define WILBUR_H
#include "port.h"

/* ---------- document tree (dom.c, parse.c) ---------- */

enum { FL_VOID = 1, FL_FMT = 2, FL_BLOCK = 4 };

#define TAGS(X) \
 X(HTML,"html",0) X(HEAD,"head",0) X(BODY,"body",0) X(TITLE,"title",0) \
 X(BASE,"base",FL_VOID) X(META,"meta",FL_VOID) X(LINK,"link",FL_VOID) \
 X(STYLE,"style",0) X(SCRIPT,"script",0) X(ISINDEX,"isindex",FL_VOID|FL_BLOCK) \
 X(H1,"h1",FL_BLOCK) X(H2,"h2",FL_BLOCK) X(H3,"h3",FL_BLOCK) \
 X(H4,"h4",FL_BLOCK) X(H5,"h5",FL_BLOCK) X(H6,"h6",FL_BLOCK) \
 X(ADDRESS,"address",FL_BLOCK) X(P,"p",FL_BLOCK) X(UL,"ul",FL_BLOCK) \
 X(OL,"ol",FL_BLOCK) X(DIR,"dir",FL_BLOCK) X(MENU,"menu",FL_BLOCK) \
 X(LI,"li",FL_BLOCK) X(DL,"dl",FL_BLOCK) X(DT,"dt",FL_BLOCK) X(DD,"dd",FL_BLOCK) \
 X(PRE,"pre",FL_BLOCK) X(XMP,"xmp",FL_BLOCK) X(LISTING,"listing",FL_BLOCK) \
 X(PLAINTEXT,"plaintext",FL_BLOCK) X(DIV,"div",FL_BLOCK) X(CENTER,"center",FL_BLOCK) \
 X(BLOCKQUOTE,"blockquote",FL_BLOCK) X(FORM,"form",FL_BLOCK) \
 X(HR,"hr",FL_BLOCK|FL_VOID) X(TABLE,"table",FL_BLOCK) X(CAPTION,"caption",0) \
 X(TR,"tr",0) X(TD,"td",0) X(TH,"th",0) \
 X(TT,"tt",FL_FMT) X(I,"i",FL_FMT) X(B,"b",FL_FMT) X(U,"u",FL_FMT) \
 X(STRIKE,"strike",FL_FMT) X(S,"s",FL_FMT) X(BIG,"big",FL_FMT) X(SMALL,"small",FL_FMT) \
 X(SUB,"sub",FL_FMT) X(SUP,"sup",FL_FMT) X(EM,"em",FL_FMT) X(STRONG,"strong",FL_FMT) \
 X(DFN,"dfn",FL_FMT) X(CODE,"code",FL_FMT) X(SAMP,"samp",FL_FMT) X(KBD,"kbd",FL_FMT) \
 X(VAR,"var",FL_FMT) X(CITE,"cite",FL_FMT) X(A,"a",FL_FMT) X(FONT,"font",FL_FMT) \
 X(NOBR,"nobr",FL_FMT) \
 X(IMG,"img",FL_VOID) X(APPLET,"applet",0) X(PARAM,"param",FL_VOID) \
 X(BASEFONT,"basefont",FL_VOID) X(BR,"br",FL_VOID) X(MAP,"map",0) X(AREA,"area",FL_VOID) \
 X(INPUT,"input",FL_VOID) X(SELECT,"select",0) X(OPTION,"option",0) X(TEXTAREA,"textarea",0)

enum { T_NONE, T_TEXT,
#define X(a,b,c) T_##a,
TAGS(X)
#undef X
T_COUNT };

typedef struct Attr { char *name, *val; struct Attr *next; } Attr;

typedef struct Edit {            /* editable text, used by fields and the location bar */
    char *b; int len, cap, caret, anchor, max, multi;
    float sx, sy;
} Edit;

enum { C_TEXT, C_PASSWORD, C_CHECKBOX, C_RADIO, C_SUBMIT, C_IMAGE, C_RESET, C_FILE,
       C_HIDDEN, C_SELECT, C_LIST, C_TEXTAREA, C_ISINDEX, C_BUTTON };

typedef struct Node Node;
typedef struct Js Js;
typedef struct Ctl {
    int type, checked, sel, top, nopt;
    Node **opt; unsigned char *on;   /* SELECT options and which are chosen */
    Edit e;
} Ctl;

typedef struct ImgRes ImgRes;
struct Node {
    int tag;
    Attr *attrs;
    char *text; int len;             /* T_TEXT only, UTF-8 */
    Node *parent, *first, *last, *next, *prev;
    Node *form;                      /* owning FORM for controls */
    Ctl *ctl;
    ImgRes *img;
    int serial; float minw, maxw;    /* cached cell widths */
    void *js;                        /* its script object (js.c) */
    struct Applet *applet;           /* running Java applet (jvm.c) */
};

typedef struct Arena { struct Chunk *head; } Arena;
void *aalloc(Arena *, size_t);
char *astrdup(Arena *, const char *, size_t);
void  afree(Arena *);

typedef struct Doc {
    Arena a;
    Node *root, *body;
    char *title, *url, *base;
    char *refresh; int refresh_secs;
    int utf8;                        /* source encoding, reused for form submission */
    ImgRes *bg;
    Js *js;                          /* NULL when scripts are off */
    int java;                        /* applets are run */
} Doc;

const char *tag_name(int tag);
int   tag_flags(int tag);
const char *attr(const Node *, const char *name);
int   attr_int(const Node *, const char *name, int def);
int   ieq(const char *, const char *);
void  set_attr(Doc *, Node *, const char *name, const char *val);
Node *node_next(const Node *n, const Node *root);   /* pre-order traversal */
char *node_text(const Node *);                      /* malloc'd, whitespace collapsed */
int   u8_enc(uint32_t cp, char *out);
uint32_t u8_dec(const char **s, const char *e);
char *u8_to_1252(const char *s, int n, int *outn);

Doc  *doc_parse(const char *data, size_t n, const char *url, const char *ctype);
void  doc_free(Doc *);
void  ctl_init(Node *);                             /* (re)set to the initial value */
void  ctl_free(Ctl *);

/* ---------- JavaScript as of 1996 (js.c) ---------- */
extern int scripts_on;                              /* app.c: run scripts and applets */
Js   *js_new(Doc *);
void  js_free(Js *);
void  js_loaded(Js *);                              /* parsing is over */
int   js_busy(Js *);                                /* a script is running now */
int   js_waiting(Js *);                             /* timers are pending */
char *js_error(Js *);                               /* last error or NULL */
char *js_script(Js *, const char *src, int len);    /* returns written markup or NULL */
char *js_written(Js *);                             /* a page written after loading */
int   js_event(Js *, Node *, const char *name);     /* 0: the handler said no */
char *js_url(Js *, const char *code);
int   js_tick(Js *, double now);
/* what scripts ask of the browser (app.c) */
void  host_open(const char *url), host_go(int d), host_submit(Node *form);
void  host_alert(const char *), host_status(const char *), host_script_error(const char *);
int   host_confirm(const char *), host_history(void);
char *host_prompt(const char *msg, const char *def);
const char *host_get_status(void);
double host_now(void), host_time(void);            /* for timers; seconds since 1970 */
int   host_allowed(const char *url);
void  host_java_print(const char *), host_java_error(const char *);
void  host_scroll(int x, int y), host_focus(Node *, int select), host_click(Node *);
void  host_changed(int what);                       /* 0 repaint, 1 layout, 2 images */

/* ---- jvm.c: Java applets ---- */
typedef struct Applet Applet;
enum { AE_KEY = 401, AE_KEYUP, AE_ACTION, AE_ACTIONUP, AE_DOWN = 501, AE_UP, AE_MOVE, AE_ENTER, AE_EXIT, AE_DRAG,
       AE_FOCUS = 1004, AE_BLUR };                  /* numbers of java.awt.Event */
Applet *applet_new(Doc *, Node *, int w, int h);    /* NULL without CODE */
void  applet_free(Applet *);
int   applet_tick(Applet *);                        /* 1: draw it again */
void  applet_size(Applet *, float *w, float *h);
void  applet_paint(Applet *, float x, float y, float w, float h);
void  applet_event(Applet *, int id, float x, float y, int key, int mods, int clicks);

/* ---------- text editing (edit.c) ---------- */
void edit_set(Edit *, const char *, int n);
void edit_insert(Edit *, const char *, int n);
char *edit_selection(Edit *);                       /* malloc'd or NULL */
enum { K_LEFT = 1, K_RIGHT, K_UP, K_DOWN, K_HOME, K_END, K_PGUP, K_PGDN, K_BACK, K_DEL,
       K_RETURN, K_TAB, K_ESC, K_SELALL };
void edit_key(Edit *, int key, int shift);

/* ---------- platform (plat_mac.c, plat_linux.c, plat_win.c) ---------- */
typedef struct Font Font;
typedef struct Image Image;
enum { FO_BOLD = 1, FO_ITALIC = 2, FO_MONO = 4, FO_SANS = 8 };
Font *pf_font(float px, int flags);
float pf_width(Font *, const char *, int n);
float pf_ascent(Font *);
float pf_descent(Font *);
void  pf_fill(float x, float y, float w, float h, uint32_t rgb);
void  pf_shade(float x, float y, float w, float h, uint32_t rgb, float alpha);
void  pf_text(Font *, float x, float base, const char *, int n, uint32_t rgb);
void  pf_line(float x1, float y1, float x2, float y2, uint32_t rgb);
void  pf_arc(float x, float y, float w, float h, float start, float sweep, uint32_t rgb, int filled);   /* degrees */
void *pf_canvas_new(int w, int h);                  /* an off-screen picture */
void  pf_canvas_free(void *), pf_canvas_begin(void *), pf_canvas_end(void);
void  pf_canvas_draw(void *, float x, float y, float w, float h);
void  pf_ellipse(float x, float y, float w, float h, uint32_t rgb, int filled);
void  pf_poly(const float *xy, int n, uint32_t rgb);
void  pf_clip(float x, float y, float w, float h);  /* pushes; undo with pf_unclip */
void  pf_unclip(void);
Image *pf_image_new(const void *data, size_t n);
void  pf_image_free(Image *);
int   pf_image_w(Image *), pf_image_h(Image *);
int   pf_image_animated(Image *);
void  pf_image_draw(Image *, double t, float x, float y, float w, float h);
void  pf_image_tile(Image *, float x, float y, float w, float h, float ox, float oy);
int   pf_write_png(const char *path, int w, int h, int scale);  /* paints via app_paint */

void  pf_run(int w, int h);
void  pf_invalidate(void);
void  pf_title(const char *);
void  pf_cursor(int kind);                          /* 0 arrow, 1 hand, 2 text */
char *pf_paste(void);
void  pf_copy(const char *);
char *pf_choose_file(void);
char *pf_save_name(const char *suggested);
int   pf_alert(const char *, int stop);             /* 0: the user wants no more of them */
int   pf_confirm(const char *);
char *pf_prompt(const char *msg, const char *def);  /* malloc'd or NULL */
void  pf_open_external(const char *url);
char *pf_resource_dir(void);
double pf_now(void);
void  pf_async(void (*work)(void *), void (*done)(void *), void *arg);
void  pf_after(double secs, void (*fn)(void *), void *arg);

/* callbacks the platform makes into app.c */
enum { M_DOWN, M_UP, M_DRAG, M_MOVE };
enum { CMD_OPEN = 1, CMD_BACK, CMD_FWD, CMD_RELOAD, CMD_HOME, CMD_SOURCE, CMD_COPY, CMD_CUT,
       CMD_PASTE, CMD_SELALL, CMD_BIGGER, CMD_SMALLER, CMD_NORMAL, CMD_STOP, CMD_OPENFILE,
       CMD_IMAGES, CMD_SCRIPTS };
void app_paint(int w, int h);
void app_resize(int w, int h);
void app_mouse(int ev, float x, float y, int shift, int clicks);
void app_scroll(float x, float y, float dx, float dy);
void app_key(int key, const char *utf8, int shift);
void app_command(int cmd);
void app_tick(void);

/* ---------- network and URLs (net.c) ---------- */
typedef struct Reply {
    char *url;                       /* final URL after redirects */
    char *type; char *data; size_t len;
    long status; char *err;
} Reply;
#ifdef _WIN32                        /* plat_win.c; elsewhere libcurl does this */
void  pf_http(Reply *, const char *url, const char *post, size_t n, const char *ctype,
              size_t (*put)(char *, size_t, size_t, void *), void *ud);
#endif
typedef void (*ReplyFn)(Reply *, void *ud);         /* callee owns the reply */
void  net_init(int sync);
void  net_get(const char *url, const char *post, size_t postlen, const char *ctype,
              ReplyFn fn, void *ud);
void  reply_free(Reply *);
char *url_resolve(const char *base, const char *ref);
char *url_from_input(const char *typed);
int   url_scheme_is(const char *url, const char *scheme);
char *url_unescape(const char *s, size_t n);

uint8_t *xbm_decode(const void *, size_t, int *w, int *h);    /* xbm.c */

/* ---------- images (app.c) ---------- */
struct ImgRes { char *url; int state; Image *im; int mark; ImgRes *next; };
enum { IMG_LOADING, IMG_OK, IMG_BAD };

/* ---------- layout (layout.c) ---------- */
enum { I_TEXT, I_RECT, I_BEVEL, I_IMAGE, I_CTL, I_ANCHOR, I_BULLET, I_HR };
typedef struct Item {
    int type;
    float x, y, w, h, base;          /* base: ascent, for text */
    const char *s; int n;
    Font *f; uint32_t color;
    int flags;                       /* underline 1, strike 2; bevel: sunken 1; bullet kind */
    int bw;                          /* border width */
    Node *node, *link;
} Item;
typedef struct Layout { Item *it; int n, cap; float w, h; Arena a; } Layout;

typedef struct Colors { uint32_t bg, text, link, vlink, alink; } Colors;
extern Colors doc_colors;            /* set by layout_doc from BODY */
extern float text_zoom;
int   parse_color(const char *, uint32_t *);
void  layout_doc(Doc *, float width, Layout *);
void  layout_free(Layout *);
Font *ctl_font(const Node *);
float list_row_h(void);
int   link_visited(const char *href);               /* app.c */
void  bevel(float x, float y, float w, float h, int t, int sunken, uint32_t face);
#endif
