/* Linux platform layer: GTK 3 for the window, Cairo and Pango for drawing, GdkPixbuf for pictures. */
#include "wilbur.h"
#include <gtk/gtk.h>
#include <limits.h>
#include <math.h>
#include <sys/stat.h>

static cairo_t *cg;

/* ---------- fonts ---------- */
#define WCACHE 4096
struct Font { float px; int flags; PangoFontDescription *fd; float asc, desc; struct Font *next;
              struct { char *s; int n; float w; } wc[WCACHE]; };
static Font *fonts;
static PangoContext *pc;

Font *pf_font(float px, int flags) {
    for (Font *f = fonts; f; f = f->next) if (f->px == px && f->flags == flags) return f;
    if (!pc) {
        pc = pango_font_map_create_context(pango_cairo_font_map_get_default());
        cairo_font_options_t *o = cairo_font_options_create();
        cairo_font_options_set_hint_metrics(o, CAIRO_HINT_METRICS_OFF);     /* the same widths at every size of screen */
        cairo_font_options_set_hint_style(o, CAIRO_HINT_STYLE_NONE);
        cairo_font_options_set_antialias(o, CAIRO_ANTIALIAS_GRAY);
        pango_cairo_context_set_font_options(pc, o);
        cairo_font_options_destroy(o);
        pango_context_set_round_glyph_positions(pc, FALSE);
    }
    Font *f = calloc(1, sizeof *f);
    f->fd = pango_font_description_new();
    pango_font_description_set_family_static(f->fd, flags & FO_MONO ? "Courier New,Liberation Mono,monospace"
        : flags & FO_SANS ? "Arial,Liberation Sans,Helvetica,sans-serif" : "Times New Roman,Liberation Serif,serif");
    pango_font_description_set_absolute_size(f->fd, (double)px * PANGO_SCALE);
    if (flags & FO_BOLD) pango_font_description_set_weight(f->fd, PANGO_WEIGHT_BOLD);
    if (flags & FO_ITALIC) pango_font_description_set_style(f->fd, PANGO_STYLE_ITALIC);
    f->px = px; f->flags = flags;
    PangoFontMetrics *m = pango_context_get_metrics(pc, f->fd, NULL);
    f->asc = (float)pango_font_metrics_get_ascent(m) / PANGO_SCALE;
    f->desc = (float)pango_font_metrics_get_descent(m) / PANGO_SCALE;
    pango_font_metrics_unref(m);
    if (f->asc + f->desc < px * 1.12f) f->desc = px * 1.12f - f->asc;
    f->next = fonts; fonts = f;
    return f;
}
float pf_ascent(Font *f) { return f->asc; }
float pf_descent(Font *f) { return f->desc; }

static PangoLayout *line(Font *f, const char *s, int n) {
    PangoLayout *l = pango_layout_new(pc);
    char *ok = g_utf8_validate(s, n, NULL) ? NULL : g_utf8_make_valid(s, n);
    pango_layout_set_single_paragraph_mode(l, TRUE);
    pango_layout_set_font_description(l, f->fd);
    pango_layout_set_text(l, ok ? ok : s, ok ? -1 : n);
    g_free(ok);
    return l;
}
float pf_width(Font *f, const char *s, int n) {
    if (n <= 0) return 0;
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) h = (h ^ (unsigned char)s[i]) * 16777619u;
    int k = (int)(h % WCACHE);
    if (f->wc[k].s && f->wc[k].n == n && !memcmp(f->wc[k].s, s, (size_t)n)) return f->wc[k].w;
    PangoLayout *l = line(f, s, n);
    int pw; pango_layout_get_size(l, &pw, NULL);
    float w = (float)pw / PANGO_SCALE;
    g_object_unref(l);
    if (n < 256) {
        free(f->wc[k].s);
        f->wc[k].s = malloc((size_t)n); memcpy(f->wc[k].s, s, (size_t)n);
        f->wc[k].n = n; f->wc[k].w = w;
    }
    return w;
}

/* ---------- drawing (origin top left) ---------- */
static void color(uint32_t c, double a) { cairo_set_source_rgba(cg, (c >> 16 & 255) / 255.0, (c >> 8 & 255) / 255.0, (c & 255) / 255.0, a); }
void pf_shade(float x, float y, float w, float h, uint32_t c, float a) { color(c, a); cairo_rectangle(cg, x, y, w, h); cairo_fill(cg); }
void pf_fill(float x, float y, float w, float h, uint32_t c) { pf_shade(x, y, w, h, c, 1); }
void pf_text(Font *f, float x, float base, const char *s, int n, uint32_t c) {
    if (n <= 0) return;
    PangoLayout *l = line(f, s, n);
    color(c, 1);
    cairo_move_to(cg, x, base);
    pango_cairo_show_layout_line(cg, pango_layout_get_line_readonly(l, 0));
    cairo_new_path(cg);
    g_object_unref(l);
}
static void stroke(void) { cairo_set_line_width(cg, 1); cairo_stroke(cg); }
void pf_ellipse(float x, float y, float w, float h, uint32_t c, int filled) {
    float o = filled ? 0 : .5f;
    if (!filled) { w--; h--; }
    if (w <= 0 || h <= 0) return;
    color(c, 1);
    cairo_save(cg);
    cairo_translate(cg, x + o + w / 2, y + o + h / 2); cairo_scale(cg, w / 2, h / 2);
    cairo_new_path(cg); cairo_arc(cg, 0, 0, 1, 0, 2 * G_PI);
    cairo_restore(cg);
    if (filled) cairo_fill(cg); else stroke();
}
void pf_poly(const float *p, int n, uint32_t c) {
    color(c, 1);
    cairo_new_path(cg);
    for (int i = 0; i < n; i++) cairo_line_to(cg, p[2*i], p[2*i+1]);
    cairo_close_path(cg);
    cairo_fill(cg);
}
/* Lines and arcs the way Java counts them: a line covers its end points. */
void pf_line(float x1, float y1, float x2, float y2, uint32_t c) {
    if (x1 == x2 || y1 == y2) { pf_fill(fminf(x1, x2), fminf(y1, y2), fabsf(x2 - x1) + 1, fabsf(y2 - y1) + 1, c); return; }
    color(c, 1);
    cairo_set_line_cap(cg, CAIRO_LINE_CAP_SQUARE);
    cairo_new_path(cg); cairo_move_to(cg, x1 + .5, y1 + .5); cairo_line_to(cg, x2 + .5, y2 + .5);
    stroke();
    cairo_set_line_cap(cg, CAIRO_LINE_CAP_BUTT);
}
void pf_arc(float x, float y, float w, float h, float start, float sweep, uint32_t c, int filled) {
    if (sweep >= 360 || sweep <= -360) {
        if (filled) { pf_ellipse(x, y, w, h, c, 1); return; }
        sweep = 360;
    }
    float o = filled ? 0 : .5f;
    int n = (int)fabsf(sweep) / 4 + 2;
    color(c, 1);
    cairo_new_path(cg);
    if (filled) cairo_move_to(cg, x + w / 2, y + h / 2);
    for (int i = 0; i <= n; i++) {
        double a = (start + sweep * (float)i / (float)n) * G_PI / 180;
        cairo_line_to(cg, x + o + w / 2 + cos(a) * w / 2, y + o + h / 2 - sin(a) * h / 2);
    }
    if (filled) cairo_fill(cg); else stroke();
}
/* Off-screen pictures, twice as fine as the page so that they stay sharp. */
static cairo_t *outer;
void *pf_canvas_new(int w, int h) {
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w * 2, h * 2);
    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(s); return NULL; }
    cairo_t *c = cairo_create(s);
    cairo_surface_destroy(s);                            /* c keeps it */
    cairo_set_source_rgb(c, 1, 1, 1); cairo_paint(c);
    cairo_scale(c, 2, 2);
    return c;
}
void pf_canvas_free(void *c) { if (c) cairo_destroy(c); }
void pf_canvas_begin(void *c) { outer = cg; cg = c; }
void pf_canvas_end(void) { cg = outer; }
static void surface(cairo_surface_t *s, float x, float y, float w, float h) {
    int sw = cairo_image_surface_get_width(s), sh = cairo_image_surface_get_height(s);
    if (w <= 0 || h <= 0 || sw <= 0 || sh <= 0) return;
    cairo_save(cg);
    cairo_translate(cg, x, y); cairo_scale(cg, w / (float)sw, h / (float)sh);
    cairo_set_source_surface(cg, s, 0, 0);
    cairo_pattern_set_extend(cairo_get_source(cg), CAIRO_EXTEND_PAD);
    cairo_rectangle(cg, 0, 0, sw, sh); cairo_fill(cg);
    cairo_restore(cg);
}
void pf_canvas_draw(void *c, float x, float y, float w, float h) { surface(cairo_get_target(c), x, y, w, h); }
void pf_clip(float x, float y, float w, float h) { cairo_save(cg); cairo_new_path(cg); cairo_rectangle(cg, x, y, fmaxf(w, 0), fmaxf(h, 0)); cairo_clip(cg); }
void pf_unclip(void) { cairo_restore(cg); }

/* ---------- images ---------- */
struct Image { int w, h; cairo_surface_t *s; GdkPixbufAnimation *an; GdkPixbufAnimationIter *it; };

static cairo_surface_t *still(GdkPixbuf *p) {             /* the GDK function for this needs a screen */
    int w = gdk_pixbuf_get_width(p), h = gdk_pixbuf_get_height(p), ch = gdk_pixbuf_get_n_channels(p), row = gdk_pixbuf_get_rowstride(p);
    const guchar *px = gdk_pixbuf_read_pixels(p);
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    if (!px || cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(s); return NULL; }
    for (int y = 0; y < h; y++) {
        const guchar *f = px + (size_t)y * row;
        uint32_t *t = (uint32_t *)(cairo_image_surface_get_data(s) + (size_t)y * cairo_image_surface_get_stride(s));
        for (int x = 0; x < w; x++, f += ch) {
            uint32_t a = ch == 4 ? f[3] : 255;
            t[x] = a << 24 | (f[0] * a + 127) / 255 << 16 | (f[1] * a + 127) / 255 << 8 | (f[2] * a + 127) / 255;
        }
    }
    cairo_surface_mark_dirty(s);
    return s;
}
G_GNUC_BEGIN_IGNORE_DEPRECATIONS                         /* newer versions want other libraries for moving pictures */
static GdkPixbuf *at_time(Image *im, double t) {
    GTimeVal tv = {(glong)t, (glong)((t - floor(t)) * 1e6)};
    if (!im->it) im->it = gdk_pixbuf_animation_get_iter(im->an, &tv);
    else gdk_pixbuf_animation_iter_advance(im->it, &tv);
    return gdk_pixbuf_animation_iter_get_pixbuf(im->it);
}
Image *pf_image_new(const void *data, size_t n) {
    if (n < 4) return NULL;
    Image *im = calloc(1, sizeof *im);
    uint8_t *px = xbm_decode(data, n, &im->w, &im->h);    /* first: GdkPixbuf paints the clear parts white */
    if (px) {
        im->s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, im->w, im->h);
        for (int y = 0; y < im->h; y++) memcpy(cairo_image_surface_get_data(im->s) + y * cairo_image_surface_get_stride(im->s), px + y * im->w * 4, (size_t)im->w * 4);
        cairo_surface_mark_dirty(im->s);
        free(px);
        return im;
    }
    GdkPixbufLoader *l = gdk_pixbuf_loader_new();
    int ok = gdk_pixbuf_loader_write(l, data, n, NULL);
    ok = gdk_pixbuf_loader_close(l, NULL) && ok;
    GdkPixbufAnimation *an = gdk_pixbuf_loader_get_animation(l);    /* also what a broken file had before the break */
    GdkPixbuf *p = an ? gdk_pixbuf_animation_get_static_image(an) : NULL;
    if (p && ok && !gdk_pixbuf_animation_is_static_image(an)) im->an = g_object_ref(an);
    if (p) im->s = still(p);
    if (im->s) { im->w = gdk_pixbuf_get_width(p); im->h = gdk_pixbuf_get_height(p); }
    g_object_unref(l);
    if (!im->s) { pf_image_free(im); return NULL; }
    return im;
}
G_GNUC_END_IGNORE_DEPRECATIONS
void pf_image_free(Image *im) {
    if (!im) return;
    if (im->it) g_object_unref(im->it);
    if (im->an) g_object_unref(im->an);
    if (im->s) cairo_surface_destroy(im->s);
    free(im);
}
int pf_image_w(Image *im) { return im->w; }
int pf_image_h(Image *im) { return im->h; }
int pf_image_animated(Image *im) { return im->an != NULL; }
void pf_image_draw(Image *im, double t, float x, float y, float w, float h) {
    cairo_surface_t *s = im->an ? still(at_time(im, t)) : NULL;
    surface(s ? s : im->s, x, y, w, h);
    if (s) cairo_surface_destroy(s);
}
void pf_image_tile(Image *im, float x, float y, float w, float h, float ox, float oy) {
    cairo_set_source_surface(cg, im->s, ox, oy);
    cairo_pattern_set_extend(cairo_get_source(cg), CAIRO_EXTEND_REPEAT);
    cairo_rectangle(cg, x, y, w, h); cairo_fill(cg);
}
int pf_write_png(const char *path, int w, int h, int scale) {
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w * scale, h * scale);
    cg = cairo_create(s);
    cairo_scale(cg, scale, scale);
    app_paint(w, h);
    int ok = cairo_status(cg) == CAIRO_STATUS_SUCCESS && cairo_surface_write_to_png(s, path) == CAIRO_STATUS_SUCCESS;
    cairo_destroy(cg); cairo_surface_destroy(s);
    cg = NULL;
    return ok;
}

/* ---------- the window ---------- */
static GtkWidget *window, *view;
static GtkIMContext *im;
static int cursor_kind = -1, modal;                      /* modal: a dialog is open */

static gboolean v_draw(GtkWidget *w, cairo_t *c, gpointer u) {
    (void)u;
    cg = c;
    app_paint(gtk_widget_get_allocated_width(w), gtk_widget_get_allocated_height(w));
    cg = NULL;
    return TRUE;
}
static void v_size(GtkWidget *w, GdkRectangle *r, gpointer u) { (void)w; (void)u; app_resize(r->width, r->height); }
static gboolean v_button(GtkWidget *w, GdkEventButton *e, gpointer u) {
    static guint32 last; static double lx, ly; static int clicks;
    (void)u;
    int shift = (e->state & GDK_SHIFT_MASK) != 0;
    if (e->button != 1) return FALSE;
    if (e->type == GDK_BUTTON_RELEASE) app_mouse(M_UP, (float)e->x, (float)e->y, shift, 0);
    else if (e->type == GDK_BUTTON_PRESS) {
        gtk_widget_grab_focus(w);
        clicks = e->time - last < 400 && fabs(e->x - lx) < 5 && fabs(e->y - ly) < 5 ? clicks + 1 : 1;
        last = e->time; lx = e->x; ly = e->y;
        app_mouse(M_DOWN, (float)e->x, (float)e->y, shift, clicks);
    }
    return TRUE;
}
static gboolean v_motion(GtkWidget *w, GdkEventMotion *e, gpointer u) {
    (void)w; (void)u;
    app_mouse(e->state & GDK_BUTTON1_MASK ? M_DRAG : M_MOVE, (float)e->x, (float)e->y, (e->state & GDK_SHIFT_MASK) != 0, 0);
    return TRUE;
}
static gboolean v_scroll(GtkWidget *w, GdkEventScroll *e, gpointer u) {
    double dx = 0, dy = 0;
    (void)w; (void)u;
    switch (e->direction) {
    case GDK_SCROLL_UP: dy = -1; break;    case GDK_SCROLL_DOWN: dy = 1; break;
    case GDK_SCROLL_LEFT: dx = -1; break;  case GDK_SCROLL_RIGHT: dx = 1; break;
    default: gdk_event_get_scroll_deltas((GdkEvent *)e, &dx, &dy);
    }
    app_scroll((float)e->x, (float)e->y, (float)(-dx * 48), (float)(-dy * 48));
    return TRUE;
}
static gboolean v_key(GtkWidget *w, GdkEventKey *e, gpointer u) {
    int k = 0;
    (void)w; (void)u;
    switch (e->keyval) {
    case GDK_KEY_Left: case GDK_KEY_KP_Left: k = K_LEFT; break;          case GDK_KEY_Right: case GDK_KEY_KP_Right: k = K_RIGHT; break;
    case GDK_KEY_Up: case GDK_KEY_KP_Up: k = K_UP; break;                case GDK_KEY_Down: case GDK_KEY_KP_Down: k = K_DOWN; break;
    case GDK_KEY_Home: case GDK_KEY_KP_Home: k = K_HOME; break;          case GDK_KEY_End: case GDK_KEY_KP_End: k = K_END; break;
    case GDK_KEY_Page_Up: case GDK_KEY_KP_Page_Up: k = K_PGUP; break;    case GDK_KEY_Page_Down: case GDK_KEY_KP_Page_Down: k = K_PGDN; break;
    case GDK_KEY_Delete: case GDK_KEY_KP_Delete: k = K_DEL; break;       case GDK_KEY_BackSpace: k = K_BACK; break;
    case GDK_KEY_Return: case GDK_KEY_KP_Enter: k = K_RETURN; break;     case GDK_KEY_Escape: k = K_ESC; break;
    case GDK_KEY_Tab: case GDK_KEY_ISO_Left_Tab: k = K_TAB; break;
    }
    if (k) { app_key(k, NULL, (e->state & GDK_SHIFT_MASK) != 0); return TRUE; }
    return gtk_im_context_filter_keypress(im, e);
}
static void v_insert(GtkIMContext *c, const char *s, gpointer u) {
    (void)c; (void)u;
    if ((unsigned char)*s >= 32 && *s != 127) app_key(0, s, 0);
}
static gboolean v_focus(GtkWidget *w, GdkEventFocus *e, gpointer u) {
    (void)w; (void)u;
    if (e->in) gtk_im_context_focus_in(im); else gtk_im_context_focus_out(im);
    return FALSE;
}
static gboolean v_tick(gpointer u) { (void)u; if (!modal) app_tick(); return TRUE; }
static void v_menu(GtkMenuItem *i, gpointer cmd) { (void)i; app_command(GPOINTER_TO_INT(cmd)); }

static GtkWidget *menu(GtkWidget *bar, const char *title) {
    GtkWidget *it = gtk_menu_item_new_with_mnemonic(title), *mn = gtk_menu_new();
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(it), mn);
    gtk_menu_shell_append(GTK_MENU_SHELL(bar), it);
    return mn;
}
static void item(GtkWidget *mn, GtkAccelGroup *ag, const char *title, int cmd, const char *key) {
    GtkWidget *it = gtk_menu_item_new_with_label(title);
    guint k; GdkModifierType m;
    if (cmd) g_signal_connect(it, "activate", G_CALLBACK(v_menu), GINT_TO_POINTER(cmd));
    else g_signal_connect_swapped(it, "activate", G_CALLBACK(gtk_widget_destroy), window);
    gtk_accelerator_parse(key, &k, &m);
    if (k) gtk_widget_add_accelerator(it, "activate", ag, k, m, GTK_ACCEL_VISIBLE);
    gtk_menu_shell_append(GTK_MENU_SHELL(mn), it);
}
void pf_run(int w, int h) {
    gtk_disable_setlocale();                             /* numbers in pages have a point, not a comma */
    if (!gtk_init_check(NULL, NULL)) { fprintf(stderr, "wilbur: there is no screen to open a window on\n"); exit(1); }
    window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(window), "Wilbur");
    g_signal_connect(window, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    GtkAccelGroup *ag = gtk_accel_group_new();
    gtk_window_add_accel_group(GTK_WINDOW(window), ag);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *bar = gtk_menu_bar_new(), *mn;
    gtk_container_add(GTK_CONTAINER(window), box);
    gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
    mn = menu(bar, "_File");
    item(mn, ag, "Open Location", CMD_OPEN, "<Control>l"); item(mn, ag, "Open File\xE2\x80\xA6", CMD_OPENFILE, "<Control>o");
    item(mn, ag, "Quit", 0, "<Control>q");
    mn = menu(bar, "_Edit");
    item(mn, ag, "Cut", CMD_CUT, "<Control>x"); item(mn, ag, "Copy", CMD_COPY, "<Control>c");
    item(mn, ag, "Paste", CMD_PASTE, "<Control>v"); item(mn, ag, "Select All", CMD_SELALL, "<Control>a");
    mn = menu(bar, "_View");
    item(mn, ag, "Reload", CMD_RELOAD, "<Control>r"); item(mn, ag, "Stop", CMD_STOP, "<Control>period");
    item(mn, ag, "Load Images", CMD_IMAGES, "<Control>i"); item(mn, ag, "Document Source", CMD_SOURCE, "<Control>u");
    item(mn, ag, "Run Scripts and Java On/Off", CMD_SCRIPTS, "<Control>j");
    item(mn, ag, "Bigger Text", CMD_BIGGER, "<Control>plus"); item(mn, ag, "Smaller Text", CMD_SMALLER, "<Control>minus");
    item(mn, ag, "Normal Text", CMD_NORMAL, "<Control>0");
    mn = menu(bar, "_Go");
    item(mn, ag, "Back", CMD_BACK, "<Alt>Left"); item(mn, ag, "Forward", CMD_FWD, "<Alt>Right"); item(mn, ag, "Home", CMD_HOME, "<Alt>Home");

    view = gtk_drawing_area_new();
    gtk_widget_set_can_focus(view, TRUE);
    gtk_widget_set_size_request(view, 420, 260);
    gtk_widget_add_events(view, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK | GDK_SCROLL_MASK | GDK_SMOOTH_SCROLL_MASK | GDK_KEY_PRESS_MASK | GDK_FOCUS_CHANGE_MASK);
    gtk_box_pack_start(GTK_BOX(box), view, TRUE, TRUE, 0);
    g_signal_connect(view, "draw", G_CALLBACK(v_draw), NULL);
    g_signal_connect(view, "size-allocate", G_CALLBACK(v_size), NULL);
    g_signal_connect(view, "button-press-event", G_CALLBACK(v_button), NULL);
    g_signal_connect(view, "button-release-event", G_CALLBACK(v_button), NULL);
    g_signal_connect(view, "motion-notify-event", G_CALLBACK(v_motion), NULL);
    g_signal_connect(view, "scroll-event", G_CALLBACK(v_scroll), NULL);
    g_signal_connect(view, "key-press-event", G_CALLBACK(v_key), NULL);
    g_signal_connect(view, "focus-in-event", G_CALLBACK(v_focus), NULL);
    g_signal_connect(view, "focus-out-event", G_CALLBACK(v_focus), NULL);
    im = gtk_im_multicontext_new();
    g_signal_connect(im, "commit", G_CALLBACK(v_insert), NULL);
    gtk_window_set_default_size(GTK_WINDOW(window), w, h);
    gtk_widget_show_all(window);
    gtk_im_context_set_client_window(im, gtk_widget_get_window(view));
    gtk_widget_grab_focus(view);
    g_timeout_add(50, v_tick, NULL);
    gtk_main();
}
void pf_invalidate(void) { if (view) gtk_widget_queue_draw(view); }
void pf_title(const char *s) { if (window) gtk_window_set_title(GTK_WINDOW(window), s); }
void pf_cursor(int k) {
    if (!view || k == cursor_kind) return;
    cursor_kind = k;
    GdkCursor *c = gdk_cursor_new_from_name(gtk_widget_get_display(view), k == 1 ? "pointer" : k == 2 ? "text" : "default");
    gdk_window_set_cursor(gtk_widget_get_window(view), c);
    if (c) g_object_unref(c);
}
static char *own(char *g) { char *s = g ? strdup(g) : NULL; g_free(g); return s; }
char *pf_paste(void) { return view ? own(gtk_clipboard_wait_for_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD))) : NULL; }
void pf_copy(const char *s) {
    if (!view) { printf("copied: %s\n", s); return; }
    gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), s, -1);
}
static int answer(GtkWidget *d) { modal++; int r = gtk_dialog_run(GTK_DIALOG(d)); modal--; return r; }
static char *panel(const char *title, GtkFileChooserAction a, const char *yes, const char *name) {
    if (!view) return NULL;
    GtkWidget *d = gtk_file_chooser_dialog_new(title, GTK_WINDOW(window), a, "_Cancel", GTK_RESPONSE_CANCEL, yes, GTK_RESPONSE_ACCEPT, NULL);
    if (name) {
        gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(d), TRUE);
        gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(d), name);
    }
    char *s = answer(d) == GTK_RESPONSE_ACCEPT ? own(gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d))) : NULL;
    gtk_widget_destroy(d);
    return s;
}
char *pf_choose_file(void) { return panel("Open File", GTK_FILE_CHOOSER_ACTION_OPEN, "_Open", NULL); }
char *pf_save_name(const char *n) { return panel("Save File", GTK_FILE_CHOOSER_ACTION_SAVE, "_Save", n); }
/* Dialogs opened by a script say so, so that a page cannot pass for the system. */
static GtkWidget *ask(const char *title, const char *msg, const char *no) {
    GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(window), GTK_DIALOG_MODAL, GTK_MESSAGE_OTHER, GTK_BUTTONS_NONE, "%s", title);
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d), "%s", msg);
    if (no) gtk_dialog_add_button(GTK_DIALOG(d), no, GTK_RESPONSE_REJECT);
    gtk_dialog_add_button(GTK_DIALOG(d), "OK", GTK_RESPONSE_OK);
    gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_OK);
    return d;
}
int pf_alert(const char *s, int stop) {
    if (!view) { printf("alert: %s\n", s); return 1; }
    GtkWidget *d = ask("JavaScript Alert", s, stop ? "No More Alerts" : NULL);
    int r = answer(d); gtk_widget_destroy(d);
    return r != GTK_RESPONSE_REJECT;
}
int pf_confirm(const char *s) {
    if (!view) { printf("confirm: %s\n", s); return 1; }
    GtkWidget *d = ask("JavaScript Confirm", s, "Cancel");
    int r = answer(d); gtk_widget_destroy(d);
    return r == GTK_RESPONSE_OK;
}
char *pf_prompt(const char *s, const char *def) {
    if (!view) { printf("prompt: %s\n", s); return strdup(def); }
    GtkWidget *d = ask("JavaScript Prompt", s, "Cancel"), *e = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(e), def);
    gtk_entry_set_activates_default(GTK_ENTRY(e), TRUE);
    gtk_container_add(GTK_CONTAINER(gtk_message_dialog_get_message_area(GTK_MESSAGE_DIALOG(d))), e);
    gtk_widget_show(e); gtk_widget_grab_focus(e);
    char *r = answer(d) == GTK_RESPONSE_OK ? strdup(gtk_entry_get_text(GTK_ENTRY(e))) : NULL;
    gtk_widget_destroy(d);
    return r;
}
void pf_open_external(const char *u) {
    if (!view) { printf("external: %s\n", u); return; }
    gtk_show_uri_on_window(GTK_WINDOW(window), u, GDK_CURRENT_TIME, NULL);
}
/* www/ sits next to the program, or in share/wilbur if it is installed. */
char *pf_resource_dir(void) {
    char p[PATH_MAX], t[PATH_MAX + 32]; struct stat st;
    ssize_t n = readlink("/proc/self/exe", p, sizeof p - 1);
    if (n <= 0) return strdup("www");
    p[n] = 0;
    char *s = strrchr(p, '/'); if (s) *s = 0;
    snprintf(t, sizeof t, "%s/../share/wilbur/www", p);
    if (stat(t, &st)) snprintf(t, sizeof t, "%s/www", p);
    return strdup(t);
}
double pf_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }

typedef struct { void (*work)(void *), (*done)(void *); void *arg; } Job;
static gboolean job_done(gpointer p) { Job *j = p; j->done(j->arg); free(j); return FALSE; }
static void job_run(gpointer p, gpointer u) { Job *j = p; (void)u; j->work(j->arg); g_idle_add(job_done, j); }
void pf_async(void (*w)(void *), void (*d)(void *), void *arg) {
    static GThreadPool *pool;
    if (!pool) pool = g_thread_pool_new(job_run, NULL, 16, FALSE, NULL);
    Job *j = malloc(sizeof *j); *j = (Job){w, d, arg};
    g_thread_pool_push(pool, j, NULL);
}
static gboolean job_after(gpointer p) { Job *j = p; j->done(j->arg); free(j); return FALSE; }
void pf_after(double s, void (*fn)(void *), void *arg) {
    Job *j = malloc(sizeof *j); *j = (Job){NULL, fn, arg};
    g_timeout_add((guint)(fmin(s, 1e6) * 1000), job_after, j);
}
