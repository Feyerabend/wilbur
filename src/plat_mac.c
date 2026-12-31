/* macOS platform layer, in plain C: CoreGraphics, CoreText and ImageIO have C
 * interfaces; AppKit is reached through the Objective-C runtime's C interface. */
#include "wilbur.h"
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#include <ImageIO/ImageIO.h>
#include <dispatch/dispatch.h>
#include <mach-o/dyld.h>
#include <mach/mach_time.h>
#include <math.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <limits.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>

static CGContextRef cg;

/* ---------- fonts ---------- */
#define WCACHE 4096
struct Font { float px; int flags; CTFontRef ct; float asc, desc; struct Font *next;
              struct { char *s; int n; float w; } wc[WCACHE]; };
static Font *fonts;

Font *pf_font(float px, int flags) {
    for (Font *f = fonts; f; f = f->next) if (f->px == px && f->flags == flags) return f;
    static const char *names[3][4] = {
        {"Times-Roman","Times-Bold","Times-Italic","Times-BoldItalic"},
        {"Courier","Courier-Bold","Courier-Oblique","Courier-BoldOblique"},
        {"Helvetica","Helvetica-Bold","Helvetica-Oblique","Helvetica-BoldOblique"} };
    Font *f = calloc(1, sizeof *f);
    CFStringRef n = CFStringCreateWithCString(NULL, names[flags & FO_MONO ? 1 : flags & FO_SANS ? 2 : 0][flags & 3], kCFStringEncodingUTF8);
    f->ct = CTFontCreateWithName(n, px, NULL);
    CFRelease(n);
    f->px = px; f->flags = flags;
    f->asc = (float)CTFontGetAscent(f->ct);
    f->desc = (float)(CTFontGetDescent(f->ct) + CTFontGetLeading(f->ct));
    if (f->asc + f->desc < px * 1.12f) f->desc = px * 1.12f - f->asc;
    f->next = fonts; fonts = f;
    return f;
}
float pf_ascent(Font *f) { return f->asc; }
float pf_descent(Font *f) { return f->desc; }

static CTLineRef line(Font *f, const char *s, int n) {
    CFStringRef str = CFStringCreateWithBytes(NULL, (const UInt8 *)s, n, kCFStringEncodingUTF8, false);
    if (!str) return NULL;
    const void *k[] = {kCTFontAttributeName, kCTForegroundColorFromContextAttributeName}, *v[] = {f->ct, kCFBooleanTrue};
    CFDictionaryRef d = CFDictionaryCreate(NULL, k, v, 2, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFAttributedStringRef a = CFAttributedStringCreate(NULL, str, d);
    CTLineRef l = CTLineCreateWithAttributedString(a);
    CFRelease(a); CFRelease(d); CFRelease(str);
    return l;
}
float pf_width(Font *f, const char *s, int n) {
    if (n <= 0) return 0;
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) h = (h ^ (unsigned char)s[i]) * 16777619u;
    int k = (int)(h % WCACHE);
    if (f->wc[k].s && f->wc[k].n == n && !memcmp(f->wc[k].s, s, (size_t)n)) return f->wc[k].w;
    CTLineRef l = line(f, s, n);
    float w = l ? (float)CTLineGetTypographicBounds(l, NULL, NULL, NULL) : 0;
    if (l) CFRelease(l);
    if (n < 256) {
        free(f->wc[k].s);
        f->wc[k].s = malloc((size_t)n); memcpy(f->wc[k].s, s, (size_t)n);
        f->wc[k].n = n; f->wc[k].w = w;
    }
    return w;
}

/* ---------- drawing (origin top left) ---------- */
static void color(uint32_t c, float a) {
    CGFloat r = (c >> 16 & 255) / 255.0, g = (c >> 8 & 255) / 255.0, b = (c & 255) / 255.0;
    CGContextSetRGBFillColor(cg, r, g, b, a);
    CGContextSetRGBStrokeColor(cg, r, g, b, a);
}
void pf_shade(float x, float y, float w, float h, uint32_t c, float a) { color(c, a); CGContextFillRect(cg, CGRectMake(x, y, w, h)); }
void pf_fill(float x, float y, float w, float h, uint32_t c) { pf_shade(x, y, w, h, c, 1); }
void pf_text(Font *f, float x, float base, const char *s, int n, uint32_t c) {
    if (n <= 0) return;
    CTLineRef l = line(f, s, n);
    if (!l) return;
    color(c, 1);
    CGContextSetTextMatrix(cg, CGAffineTransformMakeScale(1, -1));
    CGContextSetTextPosition(cg, x, base);
    CTLineDraw(l, cg);
    CFRelease(l);
}
void pf_ellipse(float x, float y, float w, float h, uint32_t c, int filled) {
    color(c, 1);
    if (filled) CGContextFillEllipseInRect(cg, CGRectMake(x, y, w, h));
    else { CGContextSetLineWidth(cg, 1); CGContextStrokeEllipseInRect(cg, CGRectMake(x + .5, y + .5, w - 1, h - 1)); }
}
void pf_poly(const float *p, int n, uint32_t c) {
    color(c, 1);
    CGContextBeginPath(cg);
    CGContextMoveToPoint(cg, p[0], p[1]);
    for (int i = 1; i < n; i++) CGContextAddLineToPoint(cg, p[2*i], p[2*i+1]);
    CGContextClosePath(cg);
    CGContextFillPath(cg);
}
/* Lines and arcs the way Java counts them: a line covers its end points. */
void pf_line(float x1, float y1, float x2, float y2, uint32_t c) {
    color(c, 1);
    if (x1 == x2 || y1 == y2) {
        CGContextFillRect(cg, CGRectMake(fminf(x1, x2), fminf(y1, y2), fabsf(x2 - x1) + 1, fabsf(y2 - y1) + 1));
        return;
    }
    CGContextSetLineWidth(cg, 1); CGContextSetLineCap(cg, kCGLineCapSquare);
    CGContextMoveToPoint(cg, x1 + .5, y1 + .5); CGContextAddLineToPoint(cg, x2 + .5, y2 + .5);
    CGContextStrokePath(cg);
    CGContextSetLineCap(cg, kCGLineCapButt);
}
void pf_arc(float x, float y, float w, float h, float start, float sweep, uint32_t c, int filled) {
    if (sweep >= 360 || sweep <= -360) {
        if (filled) { pf_ellipse(x, y, w, h, c, 1); return; }
        sweep = 360;
    }
    float o = filled ? 0 : .5f;
    int n = (int)fabsf(sweep) / 4 + 2;
    color(c, 1);
    if (filled) CGContextMoveToPoint(cg, x + w / 2, y + h / 2);
    for (int i = 0; i <= n; i++) {
        double a = (start + sweep * (float)i / (float)n) * M_PI / 180, px = x + o + w / 2 + cos(a) * w / 2, py = y + o + h / 2 - sin(a) * h / 2;
        if (i || filled) CGContextAddLineToPoint(cg, px, py); else CGContextMoveToPoint(cg, px, py);
    }
    if (filled) CGContextFillPath(cg);
    else { CGContextSetLineWidth(cg, 1); CGContextStrokePath(cg); }
}
/* Off-screen pictures, twice as fine as the page so that they stay sharp. */
static CGContextRef outer;
void *pf_canvas_new(int w, int h) {
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(NULL, (size_t)w * 2, (size_t)h * 2, 8, 0, cs, (uint32_t)kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(cs);
    if (!c) return NULL;
    CGContextSetRGBFillColor(c, 1, 1, 1, 1); CGContextFillRect(c, CGRectMake(0, 0, w * 2, h * 2));
    CGContextTranslateCTM(c, 0, h * 2);
    CGContextScaleCTM(c, 2, -2);
    return c;
}
void pf_canvas_free(void *c) { CGContextRelease(c); }
void pf_canvas_begin(void *c) { outer = cg; cg = c; }
void pf_canvas_end(void) { cg = outer; }
void pf_canvas_draw(void *c, float x, float y, float w, float h) {
    CGImageRef im = CGBitmapContextCreateImage(c);
    if (!im) return;
    CGContextSaveGState(cg);
    CGContextTranslateCTM(cg, x, y + h);
    CGContextScaleCTM(cg, 1, -1);
    CGContextDrawImage(cg, CGRectMake(0, 0, w, h), im);
    CGContextRestoreGState(cg);
    CGImageRelease(im);
}
void pf_clip(float x, float y, float w, float h) { CGContextSaveGState(cg); CGContextClipToRect(cg, CGRectMake(x, y, w, h)); }
void pf_unclip(void) { CGContextRestoreGState(cg); }

/* ---------- images ---------- */
struct Image { int w, h, n; CGImageRef *fr; double *delay, total; };

/* X bitmaps were an original inline image format, and ImageIO has dropped them. */
static CGImageRef xbm(const char *s, size_t n) {
    char *t = malloc(n + 1); memcpy(t, s, n); t[n] = 0;
    int w = 0, h = 0; CGImageRef im = NULL;
    char *p = strstr(t, "_width"), *q = strstr(t, "_height"), *d = strchr(t, '{');
    if (p) w = atoi(p + 6);
    if (q) h = atoi(q + 7);
    if (w > 0 && h > 0 && w <= 4096 && h <= 4096 && d) {
        uint8_t *px = calloc((size_t)w * (size_t)h, 4);
        int row = (w + 7) / 8;
        d++;
        for (int i = 0; i < row * h; i++) {
            char *e; long v = strtol(d, &e, 0);
            if (e == d) break;
            for (int b = 0; b < 8; b++) { int x = i % row * 8 + b; if (x < w && (v >> b & 1)) px[(i / row * w + x) * 4 + 3] = 255; }
            d = e + strspn(e, ", \t\r\n");
        }
        CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
        CGContextRef c = CGBitmapContextCreate(px, (size_t)w, (size_t)h, 8, (size_t)w * 4, cs, (uint32_t)kCGImageAlphaPremultipliedLast);
        im = CGBitmapContextCreateImage(c);
        CGContextRelease(c); CGColorSpaceRelease(cs); free(px);
    }
    free(t);
    return im;
}
static double gif_delay(CGImageSourceRef src, size_t i) {
    double d = 0.1;
    CFDictionaryRef p = CGImageSourceCopyPropertiesAtIndex(src, i, NULL), g;
    if (p && (g = CFDictionaryGetValue(p, kCGImagePropertyGIFDictionary))) {
        CFNumberRef x = CFDictionaryGetValue(g, kCGImagePropertyGIFUnclampedDelayTime);
        if (x) CFNumberGetValue(x, kCFNumberDoubleType, &d);
        if (d < 0.02) d = 0.1;
    }
    if (p) CFRelease(p);
    return d;
}
Image *pf_image_new(const void *data, size_t n) {
    if (n < 4) return NULL;
    Image *im = calloc(1, sizeof *im);
    CFDataRef d = CFDataCreate(NULL, data, (CFIndex)n);
    CGImageSourceRef src = CGImageSourceCreateWithData(d, NULL);
    size_t cnt = src ? CGImageSourceGetCount(src) : 0;
    if (cnt) {
        CFStringRef ty = CGImageSourceGetType(src);
        if (!ty || !CFEqual(ty, CFSTR("com.compuserve.gif"))) cnt = 1;
        if (cnt > 500) cnt = 500;
        im->fr = calloc(cnt, sizeof *im->fr); im->delay = calloc(cnt, sizeof *im->delay);
        for (size_t i = 0; i < cnt; i++) {
            CGImageRef f = CGImageSourceCreateImageAtIndex(src, i, NULL);
            if (!f) break;
            im->fr[im->n] = f;
            im->delay[im->n] = cnt > 1 ? gif_delay(src, i) : 1;
            im->total += im->delay[im->n++];
        }
    } else if (memmem(data, n < 2048 ? n : 2048, "#define", 7)) {
        CGImageRef f = xbm(data, n);
        if (f) { im->fr = calloc(1, sizeof *im->fr); im->fr[0] = f; im->n = 1; im->total = 1; im->delay = calloc(1, sizeof(double)); }
    }
    if (src) CFRelease(src);
    CFRelease(d);
    if (!im->n) { pf_image_free(im); return NULL; }
    im->w = (int)CGImageGetWidth(im->fr[0]); im->h = (int)CGImageGetHeight(im->fr[0]);
    return im;
}
void pf_image_free(Image *im) {
    if (!im) return;
    for (int i = 0; i < im->n; i++) CGImageRelease(im->fr[i]);
    free(im->fr); free(im->delay); free(im);
}
int pf_image_w(Image *im) { return im->w; }
int pf_image_h(Image *im) { return im->h; }
int pf_image_animated(Image *im) { return im->n > 1; }
void pf_image_draw(Image *im, double t, float x, float y, float w, float h) {
    int i = 0;
    if (im->n > 1) { t = fmod(t, im->total); while (i < im->n - 1 && t >= im->delay[i]) t -= im->delay[i++]; }
    CGContextSaveGState(cg);
    CGContextTranslateCTM(cg, x, y + h);
    CGContextScaleCTM(cg, 1, -1);
    CGContextDrawImage(cg, CGRectMake(0, 0, w, h), im->fr[i]);
    CGContextRestoreGState(cg);
}
void pf_image_tile(Image *im, float x, float y, float w, float h, float ox, float oy) {
    pf_clip(x, y, w, h);
    CGContextTranslateCTM(cg, 0, y + h);
    CGContextScaleCTM(cg, 1, -1);
    /* in the flipped space, a tile whose top is at screen y=oy has its bottom at (y+h)-(oy+im->h) */
    CGContextDrawTiledImage(cg, CGRectMake(ox, y + h - oy - (float)im->h, im->w, im->h), im->fr[0]);
    pf_unclip();
}
int pf_write_png(const char *path, int w, int h, int scale) {
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    cg = CGBitmapContextCreate(NULL, (size_t)(w * scale), (size_t)(h * scale), 8, 0, cs, (uint32_t)kCGImageAlphaPremultipliedLast);
    if (!cg) return 0;
    CGContextTranslateCTM(cg, 0, h * scale);
    CGContextScaleCTM(cg, scale, -scale);
    app_paint(w, h);
    CGImageRef im = CGBitmapContextCreateImage(cg);
    CFURLRef u = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), false);
    CGImageDestinationRef d = CGImageDestinationCreateWithURL(u, CFSTR("public.png"), 1, NULL);
    int ok = 0;
    if (d) { CGImageDestinationAddImage(d, im, NULL); ok = CGImageDestinationFinalize(d); CFRelease(d); }
    CFRelease(u); CGImageRelease(im); CGContextRelease(cg); CGColorSpaceRelease(cs);
    cg = NULL;
    return ok;
}

/* ---------- AppKit through the runtime ---------- */
#define MSG(ret, ...) ((ret (*)(id, SEL, ##__VA_ARGS__))objc_msgSend)
#define SELN(s) sel_registerName(s)
#define CLS(s) ((id)objc_getClass(s))
static id m0(id o, const char *s) { return MSG(id)(o, SELN(s)); }
static id m1(id o, const char *s, id a) { return MSG(id, id)(o, SELN(s), a); }
static id str(const char *s) {
    id r = MSG(id, const char *)(CLS("NSString"), SELN("stringWithUTF8String:"), s);
    return r ? r : MSG(id, const char *)(CLS("NSString"), SELN("stringWithUTF8String:"), "");
}
static const char *utf8(id s) { return s ? MSG(const char *)(s, SELN("UTF8String")) : NULL; }
static CGRect rect_of(id o, const char *s) {
#ifdef __x86_64__
    CGRect r; ((void (*)(CGRect *, id, SEL))objc_msgSend_stret)(&r, o, SELN(s)); return r;
#else
    return MSG(CGRect)(o, SELN(s));
#endif
}
static id app, window, view;
static int cursor_kind = -1;

static CGPoint where(id ev) {
    CGPoint p = MSG(CGPoint)(ev, SELN("locationInWindow"));
    return MSG(CGPoint, CGPoint, id)(view, SELN("convertPoint:fromView:"), p, NULL);
}
static unsigned long mods(id ev) { return MSG(unsigned long)(ev, SELN("modifierFlags")); }

static void v_draw(id self, SEL c, CGRect r) {
    (void)c; (void)r;
    cg = MSG(CGContextRef)(m0(CLS("NSGraphicsContext"), "currentContext"), SELN("CGContext"));
    CGRect b = rect_of(self, "bounds");
    app_paint((int)b.size.width, (int)b.size.height);
    cg = NULL;
}
static BOOL v_yes(id self, SEL c) { (void)self; (void)c; return YES; }
static BOOL v_yes1(id self, SEL c, id a) { (void)self; (void)c; (void)a; return YES; }
static void mouse(id ev, int kind) {
    CGPoint p = where(ev);
    int clicks = kind == M_DOWN ? (int)MSG(long)(ev, SELN("clickCount")) : 0;
    app_mouse(kind, (float)p.x, (float)p.y, (mods(ev) >> 17 & 1) != 0, clicks);
}
static void v_down(id s, SEL c, id e) { (void)s; (void)c; mouse(e, M_DOWN); }
static void v_up(id s, SEL c, id e) { (void)s; (void)c; mouse(e, M_UP); }
static void v_drag(id s, SEL c, id e) { (void)s; (void)c; mouse(e, M_DRAG); }
static void v_move(id s, SEL c, id e) { (void)s; (void)c; mouse(e, M_MOVE); }
static void v_wheel(id s, SEL c, id e) {
    (void)s; (void)c;
    CGPoint p = where(e);
    float k = MSG(BOOL)(e, SELN("hasPreciseScrollingDeltas")) ? 1 : 16;
    app_scroll((float)p.x, (float)p.y, (float)MSG(CGFloat)(e, SELN("scrollingDeltaX")) * k, (float)MSG(CGFloat)(e, SELN("scrollingDeltaY")) * k);
}
static void v_key(id s, SEL c, id e) {
    (void)c;
    int shift = (mods(e) >> 17 & 1) != 0, k = 0;
    switch (MSG(unsigned short)(e, SELN("keyCode"))) {
    case 123: k = K_LEFT; break; case 124: k = K_RIGHT; break; case 125: k = K_DOWN; break; case 126: k = K_UP; break;
    case 115: k = K_HOME; break; case 119: k = K_END; break; case 116: k = K_PGUP; break; case 121: k = K_PGDN; break;
    case 51: k = K_BACK; break; case 117: k = K_DEL; break; case 36: case 76: k = K_RETURN; break;
    case 48: k = K_TAB; break; case 53: k = K_ESC; break;
    }
    if (k) { app_key(k, NULL, shift); return; }
    /* everything else goes through the input system, which answers with insertText: */
    m1(s, "interpretKeyEvents:", m1(CLS("NSArray"), "arrayWithObject:", e));
}
static void v_insert(id s, SEL c, id t) {
    (void)s; (void)c;
    if (MSG(BOOL, id)(t, SELN("isKindOfClass:"), CLS("NSAttributedString"))) t = m0(t, "string");
    const char *u = utf8(t);
    if (u && (unsigned char)*u >= 32 && *u != 127) app_key(0, u, 0);
}
static void v_nocmd(id s, SEL c, SEL a) { (void)s; (void)c; (void)a; }
static void v_size(id self, SEL c, CGSize z) {
    struct objc_super sup = {self, objc_getClass("NSView")};
    ((void (*)(struct objc_super *, SEL, CGSize))objc_msgSendSuper)(&sup, c, z);
    app_resize((int)z.width, (int)z.height);
}
static void v_menu(id s, SEL c, id item) { (void)s; (void)c; app_command((int)MSG(long)(item, SELN("tag"))); }
static void v_tick(id s, SEL c, id t) { (void)s; (void)c; (void)t; app_tick(); }
static BOOL d_openfile(id s, SEL c, id a, id file) {
    (void)s; (void)c; (void)a;
    char *u = url_from_input(utf8(file));
    extern void app_open(const char *);
    app_open(u); free(u);
    return YES;
}

static void menu_item(id menu, const char *title, int cmd, const char *key, const char *sel) {
    id it = MSG(id, id, SEL, id)(menu, SELN("addItemWithTitle:action:keyEquivalent:"), str(title), SELN(sel ? sel : "wilburCommand:"), str(key));
    if (!sel) { m1(it, "setTarget:", view); MSG(void, long)(it, SELN("setTag:"), cmd); }
}
static id menu(id bar, const char *title) {
    id it = m0(m0(CLS("NSMenuItem"), "alloc"), "init");
    id mn = m1(m0(CLS("NSMenu"), "alloc"), "initWithTitle:", str(title));
    m1(bar, "addItem:", it); m1(it, "setSubmenu:", mn);
    return mn;
}
void pf_run(int w, int h) {
    m0(m0(CLS("NSAutoreleasePool"), "alloc"), "init");
    app = m0(CLS("NSApplication"), "sharedApplication");
    MSG(BOOL, long)(app, SELN("setActivationPolicy:"), 0);

    Class V = objc_allocateClassPair(objc_getClass("NSView"), "WilburView", 0);
    static const struct { const char *s; IMP f; const char *t; } meth[] = {
        {"drawRect:", (IMP)v_draw, "v@:{CGRect={CGPoint=dd}{CGSize=dd}}"}, {"isFlipped", (IMP)v_yes, "c@:"},
        {"acceptsFirstResponder", (IMP)v_yes, "c@:"}, {"acceptsFirstMouse:", (IMP)v_yes1, "c@:@"},
        {"mouseDown:", (IMP)v_down, "v@:@"}, {"mouseUp:", (IMP)v_up, "v@:@"}, {"mouseDragged:", (IMP)v_drag, "v@:@"},
        {"mouseMoved:", (IMP)v_move, "v@:@"}, {"scrollWheel:", (IMP)v_wheel, "v@:@"}, {"keyDown:", (IMP)v_key, "v@:@"},
        {"insertText:", (IMP)v_insert, "v@:@"}, {"doCommandBySelector:", (IMP)v_nocmd, "v@::"},
        {"setFrameSize:", (IMP)v_size, "v@:{CGSize=dd}"}, {"wilburCommand:", (IMP)v_menu, "v@:@"}, {"wilburTick:", (IMP)v_tick, "v@:@"} };
    for (size_t i = 0; i < sizeof meth / sizeof *meth; i++) class_addMethod(V, SELN(meth[i].s), meth[i].f, meth[i].t);
    objc_registerClassPair(V);
    Class Dl = objc_allocateClassPair(objc_getClass("NSObject"), "WilburDelegate", 0);
    class_addMethod(Dl, SELN("applicationShouldTerminateAfterLastWindowClosed:"), (IMP)v_yes1, "c@:@");
    class_addMethod(Dl, SELN("application:openFile:"), (IMP)d_openfile, "c@:@@");
    objc_registerClassPair(Dl);

    CGRect r = CGRectMake(0, 0, w, h);
    window = MSG(id, CGRect, unsigned long, unsigned long, BOOL)(m0(CLS("NSWindow"), "alloc"),
        SELN("initWithContentRect:styleMask:backing:defer:"), r, 15, 2, NO);
    view = MSG(id, CGRect)(m0((id)V, "alloc"), SELN("initWithFrame:"), r);
    m1(window, "setContentView:", view);
    MSG(void, BOOL)(window, SELN("setAcceptsMouseMovedEvents:"), YES);
    MSG(void, CGSize)(window, SELN("setContentMinSize:"), CGSizeMake(420, 260));
    m1(window, "makeFirstResponder:", view);
    m1(app, "setDelegate:", m0(m0((id)Dl, "alloc"), "init"));

    id bar = m0(m0(CLS("NSMenu"), "alloc"), "init"), mn;
    m1(app, "setMainMenu:", bar);
    mn = menu(bar, "Wilbur");
    menu_item(mn, "Hide Wilbur", 0, "h", "hide:"); menu_item(mn, "Quit Wilbur", 0, "q", "terminate:");
    mn = menu(bar, "File");
    menu_item(mn, "Open Location", CMD_OPEN, "l", NULL); menu_item(mn, "Open File\xE2\x80\xA6", CMD_OPENFILE, "o", NULL);
    menu_item(mn, "Close Window", 0, "w", "performClose:");
    mn = menu(bar, "Edit");
    menu_item(mn, "Cut", CMD_CUT, "x", NULL); menu_item(mn, "Copy", CMD_COPY, "c", NULL);
    menu_item(mn, "Paste", CMD_PASTE, "v", NULL); menu_item(mn, "Select All", CMD_SELALL, "a", NULL);
    mn = menu(bar, "View");
    menu_item(mn, "Reload", CMD_RELOAD, "r", NULL); menu_item(mn, "Stop", CMD_STOP, ".", NULL);
    menu_item(mn, "Load Images", CMD_IMAGES, "i", NULL); menu_item(mn, "Document Source", CMD_SOURCE, "u", NULL);
    menu_item(mn, "Run Scripts and Java On/Off", CMD_SCRIPTS, "j", NULL);
    menu_item(mn, "Bigger Text", CMD_BIGGER, "+", NULL); menu_item(mn, "Smaller Text", CMD_SMALLER, "-", NULL);
    menu_item(mn, "Normal Text", CMD_NORMAL, "0", NULL);
    mn = menu(bar, "Go");
    menu_item(mn, "Back", CMD_BACK, "[", NULL); menu_item(mn, "Forward", CMD_FWD, "]", NULL); menu_item(mn, "Home", CMD_HOME, "H", NULL);

    MSG(id, double, id, SEL, id, BOOL)(CLS("NSTimer"), SELN("scheduledTimerWithTimeInterval:target:selector:userInfo:repeats:"),
        0.05, view, SELN("wilburTick:"), NULL, YES);
    m0(window, "center");
    m1(window, "makeKeyAndOrderFront:", NULL);
    MSG(void, BOOL)(app, SELN("activateIgnoringOtherApps:"), YES);
    m0(app, "run");
}
void pf_invalidate(void) { if (view) MSG(void, BOOL)(view, SELN("setNeedsDisplay:"), YES); }
void pf_title(const char *s) { if (window) m1(window, "setTitle:", str(s)); }
void pf_cursor(int k) {
    if (!view || k == cursor_kind) return;
    cursor_kind = k;
    m0(m0(CLS("NSCursor"), k == 1 ? "pointingHandCursor" : k == 2 ? "IBeamCursor" : "arrowCursor"), "set");
}
char *pf_paste(void) {
    const char *s = utf8(m1(m0(CLS("NSPasteboard"), "generalPasteboard"), "stringForType:", str("public.utf8-plain-text")));
    return s ? strdup(s) : NULL;
}
void pf_copy(const char *s) {
    if (!view) { printf("copied: %s\n", s); return; }
    id p = m0(CLS("NSPasteboard"), "generalPasteboard");
    MSG(long)(p, SELN("clearContents"));
    MSG(BOOL, id, id)(p, SELN("setString:forType:"), str(s), str("public.utf8-plain-text"));
}
static char *panel(const char *cls, const char *ctor, const char *name) {
    if (!view) return NULL;
    id p = m0(CLS(cls), ctor);
    if (name) m1(p, "setNameFieldStringValue:", str(name));
    if (MSG(long)(p, SELN("runModal")) != 1) return NULL;
    const char *s = utf8(m0(m0(p, "URL"), "path"));
    return s ? strdup(s) : NULL;
}
char *pf_choose_file(void) { return panel("NSOpenPanel", "openPanel", NULL); }
char *pf_save_name(const char *n) { return panel("NSSavePanel", "savePanel", n); }
/* Dialogs opened by a script say so, so that a page cannot pass for the system. */
static id ask(const char *title, const char *msg, const char *b1, const char *b2) {
    id a = m0(m0(CLS("NSAlert"), "alloc"), "init");
    id m = str(msg);
    m1(a, "setMessageText:", str(title)); m1(a, "setInformativeText:", m ? m : str(""));
    m1(a, "addButtonWithTitle:", str(b1)); if (b2) m1(a, "addButtonWithTitle:", str(b2));
    return a;
}
int pf_alert(const char *s, int stop) {
    if (!view) { printf("alert: %s\n", s); return 1; }
    id a = ask("JavaScript Alert", s, "OK", stop ? "No More Alerts" : NULL);
    long k = MSG(long)(a, SELN("runModal")); m0(a, "release");
    return k == 1000;
}
int pf_confirm(const char *s) {
    if (!view) { printf("confirm: %s\n", s); return 1; }
    id a = ask("JavaScript Confirm", s, "OK", "Cancel");
    long k = MSG(long)(a, SELN("runModal")); m0(a, "release");
    return k == 1000;
}
char *pf_prompt(const char *s, const char *def) {
    if (!view) { printf("prompt: %s\n", s); return strdup(def); }
    id a = ask("JavaScript Prompt", s, "OK", "Cancel");
    id f = MSG(id, CGRect)(m0(CLS("NSTextField"), "alloc"), SELN("initWithFrame:"), CGRectMake(0, 0, 280, 24));
    m1(f, "setStringValue:", str(def)); m1(a, "setAccessoryView:", f);
    m1(m0(a, "window"), "setInitialFirstResponder:", f);
    char *r = MSG(long)(a, SELN("runModal")) == 1000 ? strdup(utf8(m0(f, "stringValue"))) : NULL;
    m0(f, "release"); m0(a, "release");
    return r;
}
void pf_open_external(const char *u) {
    if (!view) { printf("external: %s\n", u); return; }
    id url = m1(CLS("NSURL"), "URLWithString:", str(u));
    if (url) MSG(BOOL, id)(m0(CLS("NSWorkspace"), "sharedWorkspace"), SELN("openURL:"), url);
}
/* www/ sits in the bundle's Resources, or next to the plain executable. */
char *pf_resource_dir(void) {
    char p[PATH_MAX], real[PATH_MAX], t[PATH_MAX + 32]; uint32_t n = sizeof p; struct stat st;
    if (_NSGetExecutablePath(p, &n) || !realpath(p, real)) return strdup(".");
    char *s = strrchr(real, '/'); if (s) *s = 0;
    snprintf(t, sizeof t, "%s/../Resources/www", real);
    if (!stat(t, &st) && realpath(t, p)) return strdup(p);
    snprintf(t, sizeof t, "%s/www", real);
    return strdup(t);
}
double pf_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }

typedef struct { void (*work)(void *), (*done)(void *); void *arg; } Job;
static void job_done(void *p) { Job *j = p; j->done(j->arg); free(j); }
static void job_run(void *p) { Job *j = p; j->work(j->arg); dispatch_async_f(dispatch_get_main_queue(), j, job_done); }
void pf_async(void (*w)(void *), void (*d)(void *), void *arg) {
    Job *j = malloc(sizeof *j); *j = (Job){w, d, arg};
    dispatch_async_f(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), j, job_run);
}
void pf_after(double s, void (*fn)(void *), void *arg) {
    dispatch_after_f(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(s * 1e9)), dispatch_get_main_queue(), arg, fn);
}
