/* Windows platform layer: Win32 for the window, GDI+ for drawing and pictures, WinHTTP for the net. */
#define _WIN32_WINNT 0x0A00
#define WINVER 0x0A00
#define UNICODE
#include "wilbur.h"
#include <windows.h>
#include <commdlg.h>
#include <gdiplus/gdiplus.h>
#include <math.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <windowsx.h>
#include <winhttp.h>

static GpGraphics *cg;

static WCHAR *wide_n(const char *s, int n, int *pn) {
    int k = n ? MultiByteToWideChar(CP_UTF8, 0, s, n, NULL, 0) : 0;
    WCHAR *w = malloc(((size_t)k + 1) * sizeof *w);
    if (k) MultiByteToWideChar(CP_UTF8, 0, s, n, w, k);
    w[k] = 0;
    if (pn) *pn = k;
    return w;
}
static WCHAR *wide(const char *s) { return wide_n(s, (int)strlen(s), NULL); }
static char *utf8(const WCHAR *w) {
    int k = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = calloc((size_t)k + 1, 1);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s, k, NULL, NULL);
    return s;
}
static char *path_of(const WCHAR *w) { char *s = utf8(w); for (char *p = s; *p; p++) if (*p == '\\') *p = '/'; return s; }

__attribute__((constructor)) static void start(void) {
    GdiplusStartupInput in = {.GdiplusVersion = 1}; ULONG_PTR tok;
    GdiplusStartup(&tok, &in, NULL);
    /* A program with windows has no console of its own, but may have been started from one. */
    if (_fileno(stdout) < 0 && AttachConsole(ATTACH_PARENT_PROCESS)) { freopen("CONOUT$", "w", stdout); freopen("CONOUT$", "w", stderr); }
}
static void prepare(GpGraphics *g, float scale) {
    GdipSetSmoothingMode(g, SmoothingModeAntiAlias);
    GdipSetPixelOffsetMode(g, PixelOffsetModeHalf);      /* whole numbers are the edges of pixels */
    GdipSetInterpolationMode(g, InterpolationModeHighQualityBilinear);
    GdipSetTextRenderingHint(g, TextRenderingHintAntiAlias);
    GdipScaleWorldTransform(g, scale, scale, MatrixOrderPrepend);
}
static GpBitmap *bitmap(int w, int h) {
    GpBitmap *b = NULL;
    if (w <= 0 || h <= 0 || GdipCreateBitmapFromScan0(w, h, 0, PixelFormat32bppPARGB, NULL, &b) != Ok) return NULL;
    GdipBitmapSetResolution(b, 96, 96);
    return b;
}

/* ---------- fonts ---------- */
#define WCACHE 4096
struct Font { float px; int flags; GpFont *f; float up, asc, desc; struct Font *next;
              struct { char *s; int n; float w; } wc[WCACHE]; };
static Font *fonts;
static GpStringFormat *fmt;
static GpGraphics *ruler;

Font *pf_font(float px, int flags) {
    for (Font *f = fonts; f; f = f->next) if (f->px == px && f->flags == flags) return f;
    if (!fmt) {
        GpStringFormat *g;
        GdipStringFormatGetGenericTypographic(&g);
        GdipCloneStringFormat(g, &fmt);
        GdipSetStringFormatFlags(fmt, StringFormatFlagsNoWrap | StringFormatFlagsNoClip | StringFormatFlagsMeasureTrailingSpaces | StringFormatFlagsNoFitBlackBox);
        GdipGetImageGraphicsContext((GpImage *)bitmap(1, 1), &ruler);
        prepare(ruler, 1);
    }
    Font *f = calloc(1, sizeof *f);
    GpFontFamily *fam = NULL;
    INT style = (flags & FO_BOLD ? FontStyleBold : 0) | (flags & FO_ITALIC ? FontStyleItalic : 0);
    if (GdipCreateFontFamilyFromName(flags & FO_MONO ? L"Courier New" : flags & FO_SANS ? L"Arial" : L"Times New Roman", NULL, &fam) != Ok) {
        if (flags & FO_MONO) GdipGetGenericFontFamilyMonospace(&fam);
        else if (flags & FO_SANS) GdipGetGenericFontFamilySansSerif(&fam);
        else GdipGetGenericFontFamilySerif(&fam);
    }
    UINT16 em = 2048, up = 1825, down = 443;
    GdipGetEmHeight(fam, style, &em); GdipGetCellAscent(fam, style, &up); GdipGetCellDescent(fam, style, &down);
    GdipCreateFont(fam, px, style, UnitPixel, &f->f);
    GdipDeleteFontFamily(fam);
    f->px = px; f->flags = flags;
    f->up = f->asc = px * (float)up / (float)em; f->desc = px * (float)down / (float)em;
    if (f->asc + f->desc < px * 1.12f) f->desc = px * 1.12f - f->asc;
    f->next = fonts; fonts = f;
    return f;
}
float pf_ascent(Font *f) { return f->asc; }
float pf_descent(Font *f) { return f->desc; }
static WCHAR *line(const char *s, int n, int *k) {
    WCHAR *w = wide_n(s, n, k);
    for (int i = 0; i < *k; i++) if (w[i] < 32) w[i] = ' ';
    return w;
}
float pf_width(Font *f, const char *s, int n) {
    if (n <= 0) return 0;
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) h = (h ^ (unsigned char)s[i]) * 16777619u;
    int k = (int)(h % WCACHE), wn;
    if (f->wc[k].s && f->wc[k].n == n && !memcmp(f->wc[k].s, s, (size_t)n)) return f->wc[k].w;
    WCHAR *t = line(s, n, &wn);
    RectF in = {0, 0, 0, 0}, out = {0, 0, 0, 0};
    GdipMeasureString(ruler, t, wn, f->f, &in, fmt, &out, NULL, NULL);
    free(t);
    if (n < 256) {
        free(f->wc[k].s);
        f->wc[k].s = malloc((size_t)n); memcpy(f->wc[k].s, s, (size_t)n);
        f->wc[k].n = n; f->wc[k].w = out.Width;
    }
    return out.Width;
}

/* ---------- drawing (origin top left) ---------- */
static GpBrush *brush(uint32_t c, float a) {
    static GpSolidFill *b;
    ARGB v = (ARGB)(fminf(fmaxf(a, 0), 1) * 255 + .5f) << 24 | (c & 0xFFFFFF);
    if (!b) GdipCreateSolidFill(v, &b); else GdipSetSolidFillColor(b, v);
    return (GpBrush *)b;
}
static GpPen *pen(uint32_t c, int cap) {
    static GpPen *p;
    if (!p) GdipCreatePen1(0, 1, UnitWorld, &p);
    GdipSetPenColor(p, 0xFF000000 | (c & 0xFFFFFF));
    GdipSetPenLineCap197819(p, (GpLineCap)cap, (GpLineCap)cap, DashCapFlat);
    return p;
}
void pf_shade(float x, float y, float w, float h, uint32_t c, float a) { if (w > 0 && h > 0) GdipFillRectangle(cg, brush(c, a), x, y, w, h); }
void pf_fill(float x, float y, float w, float h, uint32_t c) { pf_shade(x, y, w, h, c, 1); }
void pf_text(Font *f, float x, float base, const char *s, int n, uint32_t c) {
    if (n <= 0) return;
    int k; WCHAR *t = line(s, n, &k);
    RectF r = {x, base - f->up, 0, 0};
    GdipDrawString(cg, t, k, f->f, &r, fmt, brush(c, 1));
    free(t);
}
void pf_ellipse(float x, float y, float w, float h, uint32_t c, int filled) {
    if (!filled) { w--; h--; }
    if (w <= 0 || h <= 0) return;
    if (filled) GdipFillEllipse(cg, brush(c, 1), x, y, w, h);
    else GdipDrawEllipse(cg, pen(c, LineCapFlat), x + .5f, y + .5f, w, h);
}
void pf_poly(const float *p, int n, uint32_t c) {
    if (n < 3) return;
    PointF *q = malloc(sizeof *q * (size_t)n);
    for (int i = 0; i < n; i++) { q[i].X = p[2*i]; q[i].Y = p[2*i+1]; }
    GdipFillPolygon(cg, brush(c, 1), q, n, FillModeWinding);
    free(q);
}
/* Lines and arcs the way Java counts them: a line covers its end points. */
void pf_line(float x1, float y1, float x2, float y2, uint32_t c) {
    if (x1 == x2 || y1 == y2) { pf_fill(fminf(x1, x2), fminf(y1, y2), fabsf(x2 - x1) + 1, fabsf(y2 - y1) + 1, c); return; }
    GdipDrawLine(cg, pen(c, LineCapSquare), x1 + .5f, y1 + .5f, x2 + .5f, y2 + .5f);
}
void pf_arc(float x, float y, float w, float h, float start, float sweep, uint32_t c, int filled) {
    if (sweep >= 360 || sweep <= -360) {
        if (filled) { pf_ellipse(x, y, w, h, c, 1); return; }
        sweep = 360;
    }
    float o = filled ? 0 : .5f;
    int n = (int)fabsf(sweep) / 4 + 2, k = 0;
    PointF q[96];
    if (filled) { q[k].X = x + w / 2; q[k++].Y = y + h / 2; }
    for (int i = 0; i <= n; i++) {
        double a = (start + sweep * (float)i / (float)n) * 3.14159265358979 / 180;
        q[k].X = x + o + w / 2 + (float)cos(a) * w / 2; q[k++].Y = y + o + h / 2 - (float)sin(a) * h / 2;
    }
    if (filled) GdipFillPolygon(cg, brush(c, 1), q, k, FillModeWinding);
    else GdipDrawLines(cg, pen(c, LineCapFlat), q, k);
}
static void picture(GpImage *b, float x, float y, float w, float h) {
    static GpImageAttributes *at;
    UINT sw = 0, sh = 0;
    GdipGetImageWidth(b, &sw); GdipGetImageHeight(b, &sh);
    if (w <= 0 || h <= 0 || !sw || !sh) return;
    if (!at) { GdipCreateImageAttributes(&at); GdipSetImageAttributesWrapMode(at, WrapModeTileFlipXY, 0, FALSE); }    /* no pale edges */
    GdipDrawImageRectRect(cg, b, x, y, w, h, 0, 0, (float)sw, (float)sh, UnitPixel, at, NULL, NULL);
}
/* Off-screen pictures, twice as fine as the page so that they stay sharp. */
typedef struct { GpBitmap *b; GpGraphics *g; } Canvas;
static GpGraphics *outer;
void *pf_canvas_new(int w, int h) {
    Canvas c = {bitmap(w * 2, h * 2), NULL}, *p;
    if (!c.b) return NULL;
    if (GdipGetImageGraphicsContext((GpImage *)c.b, &c.g) != Ok) { GdipDisposeImage((GpImage *)c.b); return NULL; }
    GdipGraphicsClear(c.g, 0xFFFFFFFF);
    prepare(c.g, 2);
    p = malloc(sizeof *p); *p = c;
    return p;
}
void pf_canvas_free(void *p) { Canvas *c = p; if (c) { GdipDeleteGraphics(c->g); GdipDisposeImage((GpImage *)c->b); free(c); } }
void pf_canvas_begin(void *p) { outer = cg; cg = ((Canvas *)p)->g; }
void pf_canvas_end(void) { cg = outer; }
void pf_canvas_draw(void *p, float x, float y, float w, float h) { picture((GpImage *)((Canvas *)p)->b, x, y, w, h); }
static GraphicsState *clips; static int nclip, capclip;
void pf_clip(float x, float y, float w, float h) {
    if (nclip == capclip) clips = realloc(clips, sizeof *clips * (size_t)(capclip = capclip * 2 + 16));
    GdipSaveGraphics(cg, &clips[nclip++]);
    GdipSetClipRect(cg, x, y, fmaxf(w, 0), fmaxf(h, 0), CombineModeIntersect);
}
void pf_unclip(void) { if (nclip) GdipRestoreGraphics(cg, clips[--nclip]); }

/* ---------- images ---------- */
struct Image { int w, h, n; GpBitmap *still; GpImage *an; IStream *st; double *delay, total; };     /* an, st: only if it moves */

static GpBitmap *copy_of(GpImage *src, int w, int h) {
    GpBitmap *b = bitmap(w, h); GpGraphics *was = cg;
    if (!b) return NULL;
    GdipGetImageGraphicsContext((GpImage *)b, &cg);
    prepare(cg, 1);
    GdipSetInterpolationMode(cg, InterpolationModeNearestNeighbor);
    picture(src, 0, 0, (float)w, (float)h);
    GdipDeleteGraphics(cg);
    cg = was;
    return b;
}
static void delays(Image *im) {
    UINT sz = 0; PropertyItem *p = NULL;
    im->delay = malloc(sizeof(double) * (size_t)im->n);
    if (GdipGetPropertyItemSize(im->an, 0x5100, &sz) == Ok && sz && (p = malloc(sz)) && GdipGetPropertyItem(im->an, 0x5100, sz, p) != Ok) { free(p); p = NULL; }
    for (int i = 0; i < im->n; i++) {
        double d = p && (ULONG)i < p->length / 4 ? (double)((ULONG *)p->value)[i] / 100 : .1;
        im->total += im->delay[i] = d < .02 ? .1 : d;
    }
    free(p);
}
Image *pf_image_new(const void *data, size_t n) {
    const unsigned char *d = data;
    if (n < 4 || n > 0x7FFFFFFF) return NULL;
    Image *im = calloc(1, sizeof *im);
    /* Only pictures of the Web: GDI+ would also read metafiles, which are little programs. */
    if (!memcmp(d, "GIF8", 4) || !memcmp(d, "\x89PNG", 4) || (d[0] == 0xFF && d[1] == 0xD8) || !memcmp(d, "BM", 2)) {
        UINT w = 0, h = 0, cnt = 1;
        im->st = SHCreateMemStream(data, (UINT)n);
        if (im->st && GdipLoadImageFromStream(im->st, &im->an) == Ok) {
            GdipGetImageWidth(im->an, &w); GdipGetImageHeight(im->an, &h);
            if (*d == 'G' && GdipImageGetFrameCount(im->an, &FrameDimensionTime, &cnt) != Ok) cnt = 1;
            im->w = (int)w; im->h = (int)h; im->n = (int)(cnt > 500 ? 500 : cnt);
            im->still = copy_of(im->an, im->w, im->h);
        }
        if (im->still && im->n > 1) delays(im);
        else {
            if (im->an) GdipDisposeImage(im->an);
            if (im->st) im->st->lpVtbl->Release(im->st);
            im->an = NULL; im->st = NULL; im->n = 1;
        }
    } else {
        uint8_t *px = xbm_decode(data, n, &im->w, &im->h); GpBitmap *b = NULL;
        if (px && GdipCreateBitmapFromScan0(im->w, im->h, im->w * 4, PixelFormat32bppPARGB, px, &b) == Ok) {
            im->still = copy_of((GpImage *)b, im->w, im->h);
            GdipDisposeImage((GpImage *)b);
        }
        free(px);
    }
    if (!im->still) { pf_image_free(im); return NULL; }
    return im;
}
void pf_image_free(Image *im) {
    if (!im) return;
    if (im->still) GdipDisposeImage((GpImage *)im->still);
    if (im->an) GdipDisposeImage(im->an);
    if (im->st) im->st->lpVtbl->Release(im->st);
    free(im->delay); free(im);
}
int pf_image_w(Image *im) { return im->w; }
int pf_image_h(Image *im) { return im->h; }
int pf_image_animated(Image *im) { return im->an != NULL; }
void pf_image_draw(Image *im, double t, float x, float y, float w, float h) {
    int i = 0;
    if (im->an) {
        t = fmod(t, im->total);
        while (i < im->n - 1 && t >= im->delay[i]) t -= im->delay[i++];
        if (GdipImageSelectActiveFrame(im->an, &FrameDimensionTime, (UINT)i) == Ok) { picture(im->an, x, y, w, h); return; }
    }
    picture((GpImage *)im->still, x, y, w, h);
}
void pf_image_tile(Image *im, float x, float y, float w, float h, float ox, float oy) {
    GpTexture *t = NULL;
    if (w <= 0 || h <= 0 || GdipCreateTexture((GpImage *)im->still, WrapModeTile, &t) != Ok) return;
    GdipTranslateTextureTransform(t, ox, oy, MatrixOrderPrepend);
    GdipFillRectangle(cg, (GpBrush *)t, x, y, w, h);
    GdipDeleteBrush((GpBrush *)t);
}
int pf_write_png(const char *path, int w, int h, int scale) {
    static const CLSID png = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0, 0, 0xf8, 0x1e, 0xf3, 0x2e}};
    GpBitmap *b = bitmap(w * scale, h * scale);
    if (!b) return 0;
    GdipGetImageGraphicsContext((GpImage *)b, &cg);
    prepare(cg, (float)scale);
    app_paint(w, h);
    GdipDeleteGraphics(cg); cg = NULL;
    WCHAR *p = wide(path);
    int ok = GdipSaveImageToFile((GpImage *)b, p, &png, NULL) == Ok;
    free(p); GdipDisposeImage((GpImage *)b);
    return ok;
}

/* ---------- the window ---------- */
static HWND window;
static float dpi = 1;                                    /* screen pixels for one of ours */
static int cursor_kind, modal;                           /* modal: a dialog is open */

static void paint(HWND w) {
    PAINTSTRUCT ps; RECT r;
    HDC to = BeginPaint(w, &ps), dc = CreateCompatibleDC(to);
    GetClientRect(w, &r);
    HBITMAP bm = CreateCompatibleBitmap(to, r.right > 0 ? r.right : 1, r.bottom > 0 ? r.bottom : 1);
    HGDIOBJ was = SelectObject(dc, bm);
    if (GdipCreateFromHDC(dc, &cg) == Ok) {
        GdipSetPageUnit(cg, UnitPixel);
        prepare(cg, dpi);
        app_paint((int)ceilf((float)r.right / dpi), (int)ceilf((float)r.bottom / dpi));
        GdipDeleteGraphics(cg);
    }
    cg = NULL;
    BitBlt(to, 0, 0, r.right, r.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, was); DeleteObject(bm); DeleteDC(dc);
    EndPaint(w, &ps);
}
static int shift(void) { return GetKeyState(VK_SHIFT) < 0; }
static void mouse(int kind, LPARAM l) {
    static DWORD last; static int lx, ly, clicks;
    int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
    if (kind == M_DOWN) {
        DWORD t = (DWORD)GetMessageTime();
        clicks = t - last < GetDoubleClickTime() && abs(x - lx) < 5 && abs(y - ly) < 5 ? clicks + 1 : 1;
        last = t; lx = x; ly = y;
    }
    app_mouse(kind, (float)x / dpi, (float)y / dpi, shift(), kind == M_DOWN ? clicks : 0);
}
static void wheel(HWND w, WPARAM wp, LPARAM l, int across) {
    POINT p = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    float d = (float)GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA * 48;
    ScreenToClient(w, &p);
    app_scroll((float)p.x / dpi, (float)p.y / dpi, across ? -d : 0, across ? 0 : d);
}
static int key(WPARAM v) {
    switch (v) {
    case VK_LEFT: return K_LEFT;   case VK_RIGHT: return K_RIGHT;  case VK_UP: return K_UP;      case VK_DOWN: return K_DOWN;
    case VK_HOME: return K_HOME;   case VK_END: return K_END;      case VK_PRIOR: return K_PGUP; case VK_NEXT: return K_PGDN;
    case VK_BACK: return K_BACK;   case VK_DELETE: return K_DEL;   case VK_RETURN: return K_RETURN;
    case VK_TAB: return K_TAB;     case VK_ESCAPE: return K_ESC;
    }
    return 0;
}
static void typed(WCHAR c) {
    static WCHAR high;                                   /* the first half of a character beyond 16 bits */
    WCHAR t[3] = {c, 0, 0};
    if (c < 32 || c == 127) return;
    if (c >= 0xD800 && c < 0xDC00) { high = c; return; }
    if (c >= 0xDC00 && c < 0xE000) { if (!high) return; t[0] = high; t[1] = c; }
    high = 0;
    char *s = utf8(t);
    app_key(0, s, 0);
    free(s);
}
static LRESULT CALLBACK on_window(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    int k;
    switch (m) {
    case WM_PAINT: paint(w); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: if (wp != SIZE_MINIMIZED) app_resize((int)(LOWORD(lp) / dpi), (int)(HIWORD(lp) / dpi)); return 0;
    case WM_DPICHANGED: {
        RECT *r = (RECT *)lp;
        dpi = (float)LOWORD(wp) / 96;
        SetWindowPos(w, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0; }
    case WM_GETMINMAXINFO: ((MINMAXINFO *)lp)->ptMinTrackSize = (POINT){(LONG)(440 * dpi), (LONG)(320 * dpi)}; return 0;
    case WM_LBUTTONDOWN: SetFocus(w); SetCapture(w); mouse(M_DOWN, lp); return 0;
    case WM_LBUTTONUP: ReleaseCapture(); mouse(M_UP, lp); return 0;
    case WM_MOUSEMOVE: mouse(wp & MK_LBUTTON ? M_DRAG : M_MOVE, lp); return 0;
    case WM_MOUSEWHEEL: wheel(w, wp, lp, 0); return 0;
    case WM_MOUSEHWHEEL: wheel(w, wp, lp, 1); return 0;
    case WM_SETCURSOR:
        if (LOWORD(lp) != HTCLIENT) break;
        SetCursor(LoadCursor(NULL, cursor_kind == 1 ? IDC_HAND : cursor_kind == 2 ? IDC_IBEAM : IDC_ARROW));
        return 1;
    case WM_KEYDOWN: if ((k = key(wp))) { app_key(k, NULL, shift()); return 0; } break;
    case WM_CHAR: typed((WCHAR)wp); return 0;
    case WM_COMMAND: if (LOWORD(wp) == 999) DestroyWindow(w); else app_command(LOWORD(wp)); return 0;
    case WM_TIMER: if (!modal) app_tick(); return 0;
    case WM_DESTROY: window = NULL; PostQuitMessage(0); return 0;
    }
    return DefWindowProc(w, m, wp, lp);
}
static HMENU menu(HMENU bar, const WCHAR *title) { HMENU m = CreatePopupMenu(); AppendMenu(bar, MF_POPUP, (UINT_PTR)m, title); return m; }
static void item(HMENU m, const WCHAR *title, int cmd) { AppendMenu(m, MF_STRING, (UINT_PTR)cmd, title); }

void pf_run(int width, int height) {
    static ACCEL keys[] = {
        {FCONTROL|FVIRTKEY, 'L', CMD_OPEN}, {FCONTROL|FVIRTKEY, 'O', CMD_OPENFILE}, {FCONTROL|FVIRTKEY, 'W', 999},
        {FCONTROL|FVIRTKEY, 'X', CMD_CUT}, {FCONTROL|FVIRTKEY, 'C', CMD_COPY}, {FCONTROL|FVIRTKEY, 'V', CMD_PASTE}, {FCONTROL|FVIRTKEY, 'A', CMD_SELALL},
        {FCONTROL|FVIRTKEY, 'R', CMD_RELOAD}, {FCONTROL|FVIRTKEY, VK_OEM_PERIOD, CMD_STOP}, {FCONTROL|FVIRTKEY, 'I', CMD_IMAGES},
        {FCONTROL|FVIRTKEY, 'U', CMD_SOURCE}, {FCONTROL|FVIRTKEY, 'J', CMD_SCRIPTS},
        {FCONTROL|FVIRTKEY, VK_OEM_PLUS, CMD_BIGGER}, {FCONTROL|FSHIFT|FVIRTKEY, VK_OEM_PLUS, CMD_BIGGER}, {FCONTROL|FVIRTKEY, VK_ADD, CMD_BIGGER},
        {FCONTROL|FVIRTKEY, VK_OEM_MINUS, CMD_SMALLER}, {FCONTROL|FVIRTKEY, VK_SUBTRACT, CMD_SMALLER}, {FCONTROL|FVIRTKEY, '0', CMD_NORMAL},
        {FALT|FVIRTKEY, VK_LEFT, CMD_BACK}, {FALT|FVIRTKEY, VK_RIGHT, CMD_FWD}, {FALT|FVIRTKEY, VK_HOME, CMD_HOME} };
    HMENU bar = CreateMenu(), m;
    m = menu(bar, L"&File");
    item(m, L"Open &Location\tCtrl+L", CMD_OPEN); item(m, L"&Open File\x2026\tCtrl+O", CMD_OPENFILE); item(m, L"E&xit\tCtrl+W", 999);
    m = menu(bar, L"&Edit");
    item(m, L"Cu&t\tCtrl+X", CMD_CUT); item(m, L"&Copy\tCtrl+C", CMD_COPY); item(m, L"&Paste\tCtrl+V", CMD_PASTE); item(m, L"Select &All\tCtrl+A", CMD_SELALL);
    m = menu(bar, L"&View");
    item(m, L"&Reload\tCtrl+R", CMD_RELOAD); item(m, L"&Stop\tCtrl+.", CMD_STOP);
    item(m, L"Load &Images\tCtrl+I", CMD_IMAGES); item(m, L"&Document Source\tCtrl+U", CMD_SOURCE);
    item(m, L"Run Scripts and &Java On/Off\tCtrl+J", CMD_SCRIPTS);
    item(m, L"&Bigger Text\tCtrl++", CMD_BIGGER); item(m, L"S&maller Text\tCtrl+-", CMD_SMALLER); item(m, L"&Normal Text\tCtrl+0", CMD_NORMAL);
    m = menu(bar, L"&Go");
    item(m, L"&Back\tAlt+Left", CMD_BACK); item(m, L"&Forward\tAlt+Right", CMD_FWD); item(m, L"&Home\tAlt+Home", CMD_HOME);

    WNDCLASS c = {.lpfnWndProc = on_window, .hInstance = GetModuleHandle(NULL), .lpszClassName = L"Wilbur", .hIcon = LoadIcon(NULL, IDI_APPLICATION)};
    RegisterClass(&c);
    UINT d = GetDpiForSystem();
    dpi = (float)d / 96;
    RECT r = {0, 0, (LONG)((float)width * dpi), (LONG)((float)height * dpi)};
    AdjustWindowRectExForDpi(&r, WS_OVERLAPPEDWINDOW, TRUE, 0, d);
    window = CreateWindow(L"Wilbur", L"Wilbur", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, bar, c.hInstance, NULL);
    if (!window) { fprintf(stderr, "wilbur: the window could not be opened\n"); exit(1); }
    MONITORINFO mi = {.cbSize = sizeof mi};                 /* all of it on the screen, clear of the taskbar */
    if (GetWindowRect(window, &r) && GetMonitorInfo(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi)) {
        RECT s = mi.rcWork;
        int w = min(r.right - r.left, s.right - s.left), h = min(r.bottom - r.top, s.bottom - s.top);
        SetWindowPos(window, NULL, max(s.left, min(r.left, s.right - w)), max(s.top, min(r.top, s.bottom - h)), w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    ShowWindow(window, SW_SHOWDEFAULT);
    SetTimer(window, 1, 50, NULL);
    HACCEL acc = CreateAcceleratorTable(keys, sizeof keys / sizeof *keys);
    for (MSG e; GetMessage(&e, NULL, 0, 0) > 0; ) {
        if (window && TranslateAccelerator(window, acc, &e)) continue;
        TranslateMessage(&e); DispatchMessage(&e);
    }
}
void pf_invalidate(void) { if (window) InvalidateRect(window, NULL, FALSE); }
void pf_title(const char *s) { if (window) { WCHAR *w = wide(s); SetWindowText(window, w); free(w); } }
void pf_cursor(int k) { if (window && k != cursor_kind) { cursor_kind = k; SetCursor(LoadCursor(NULL, k == 1 ? IDC_HAND : k == 2 ? IDC_IBEAM : IDC_ARROW)); } }

/* The clipboard, where lines end with \r\n */
char *pf_paste(void) {
    char *s = NULL;
    if (!window || !OpenClipboard(window)) return NULL;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    WCHAR *w = h ? GlobalLock(h) : NULL;
    if (w) {
        s = utf8(w); GlobalUnlock(h);
        char *q = s;
        for (char *p = s; *p; p++) if (*p != '\r' || p[1] != '\n') *q++ = *p;
        *q = 0;
    }
    CloseClipboard();
    return s;
}
void pf_copy(const char *s) {
    if (!window) { printf("copied: %s\n", s); return; }
    int n; WCHAR *w = wide_n(s, (int)strlen(s), &n);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, ((size_t)n * 2 + 1) * sizeof *w);
    WCHAR *q = h ? GlobalLock(h) : NULL;
    if (q) {
        for (int i = 0; i < n; i++) { if (w[i] == '\n' && (!i || w[i-1] != '\r')) *q++ = '\r'; *q++ = w[i]; }
        *q = 0;
        GlobalUnlock(h);
        if (OpenClipboard(window)) { EmptyClipboard(); if (SetClipboardData(CF_UNICODETEXT, h)) h = NULL; CloseClipboard(); }
    }
    if (h) GlobalFree(h);
    free(w);
}
static char *panel(int save, const char *name) {
    static WCHAR t[32768];
    if (!window) return NULL;
    WCHAR *w = wide(name);
    lstrcpyn(t, w, MAX_PATH); free(w);
    for (WCHAR *p = t; *p; p++) if (*p < 32 || wcschr(L"\\/:*?\"<>|", *p)) *p = '_';
    OPENFILENAME o = {.lStructSize = sizeof o, .hwndOwner = window, .lpstrFile = t, .nMaxFile = 32768,
        .lpstrFilter = L"All files\0*.*\0", .Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_HIDEREADONLY | (save ? OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST : OFN_FILEMUSTEXIST)};
    modal++;
    int ok = save ? GetSaveFileName(&o) : GetOpenFileName(&o);
    modal--;
    return ok ? path_of(t) : NULL;
}
char *pf_choose_file(void) { return panel(0, ""); }
char *pf_save_name(const char *n) { return panel(1, n); }
/* Dialogs opened by a script say so, so that a page cannot pass for the system. */
static int box(const WCHAR *title, const char *s, const char *more, UINT kind) {
    size_t n = strlen(s) > 2000 ? 2000 : strlen(s);
    char *t = malloc(n + strlen(more) + 1);
    memcpy(t, s, n); strcpy(t + n, more);
    WCHAR *w = wide(t);
    modal++; int r = MessageBox(window, w, title, kind); modal--;
    free(w); free(t);
    return r == IDOK;
}
int pf_alert(const char *s, int stop) {
    if (!window) { printf("alert: %s\n", s); return 1; }
    return stop ? box(L"JavaScript Alert", s, "\n\n(Cancel: no more alerts from this page)", MB_OKCANCEL) : (box(L"JavaScript Alert", s, "", MB_OK), 1);
}
int pf_confirm(const char *s) {
    if (!window) { printf("confirm: %s\n", s); return 1; }
    return box(L"JavaScript Confirm", s, "", MB_OKCANCEL);
}
typedef struct { const char *msg, *def; char *out; } Prompt;
static INT_PTR CALLBACK on_prompt(HWND d, UINT m, WPARAM wp, LPARAM lp) {
    Prompt *p = (Prompt *)GetWindowLongPtr(d, GWLP_USERDATA);
    if (m == WM_INITDIALOG) {
        SetWindowLongPtr(d, GWLP_USERDATA, lp); p = (Prompt *)lp;
        WCHAR *a = wide(p->msg), *b = wide(p->def);
        SetDlgItemText(d, 100, a); SetDlgItemText(d, 101, b);
        free(a); free(b);
        return TRUE;
    }
    if (m != WM_COMMAND || (LOWORD(wp) != IDOK && LOWORD(wp) != IDCANCEL)) return FALSE;
    if (LOWORD(wp) == IDOK) {
        HWND e = GetDlgItem(d, 101); int n = GetWindowTextLength(e) + 1;
        WCHAR *w = calloc((size_t)n, sizeof *w);
        GetWindowText(e, w, n);
        p->out = utf8(w); free(w);
    }
    EndDialog(d, 0);
    return TRUE;
}
char *pf_prompt(const char *s, const char *def) {
    if (!window) { printf("prompt: %s\n", s); return strdup(def); }
    Prompt p = {s, def, NULL};
    modal++; DialogBoxParam(GetModuleHandle(NULL), MAKEINTRESOURCE(1), window, on_prompt, (LPARAM)&p); modal--;
    return p.out;
}
void pf_open_external(const char *u) {
    static const char *ok[] = {"mailto:", "http:", "https:", "ftp:", "news:", "gopher:", "telnet:"};
    if (!window) { printf("external: %s\n", u); return; }
    for (size_t i = 0; i < sizeof ok / sizeof *ok; i++)  /* the shell would also start programs */
        if (!strncasecmp(u, ok[i], strlen(ok[i]))) { WCHAR *w = wide(u); ShellExecute(window, L"open", w, NULL, NULL, SW_SHOWNORMAL); free(w); return; }
}
/* www/ sits next to the program. */
char *pf_resource_dir(void) {
    static WCHAR w[32768];
    GetModuleFileName(NULL, w, 32768);
    char *p = path_of(w), *s = strrchr(p, '/');
    if (s) *s = 0;
    char *t = malloc(strlen(p) + 5);
    sprintf(t, "%s/www", p); free(p);
    return t;
}
double pf_now(void) {
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t);
    return (double)t.QuadPart / (double)f.QuadPart;
}

/* Work beside the window: a hidden window on the main thread hears when it is done. */
typedef struct { void (*work)(void *), (*done)(void *); void *arg; } Job;
static LRESULT CALLBACK on_job(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    Job *j = m == WM_APP ? (Job *)lp : m == WM_TIMER ? (Job *)wp : NULL;
    if (!j) return DefWindowProc(w, m, wp, lp);
    if (m == WM_TIMER) KillTimer(w, wp);
    j->done(j->arg); free(j);
    return 0;
}
static HWND ear(void) {
    static HWND w;
    if (!w) {
        WNDCLASS c = {.lpfnWndProc = on_job, .hInstance = GetModuleHandle(NULL), .lpszClassName = L"WilburJobs"};
        RegisterClass(&c);
        w = CreateWindow(L"WilburJobs", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, c.hInstance, NULL);
    }
    return w;
}
static HWND job_ear;
static DWORD WINAPI job_run(void *p) { Job *j = p; j->work(j->arg); PostMessage(job_ear, WM_APP, 0, (LPARAM)j); return 0; }
void pf_async(void (*w)(void *), void (*d)(void *), void *arg) {
    Job *j = malloc(sizeof *j); *j = (Job){w, d, arg};
    job_ear = ear();
    if (!QueueUserWorkItem(job_run, j, WT_EXECUTELONGFUNCTION)) job_run(j);
}
void pf_after(double s, void (*fn)(void *), void *arg) {
    Job *j = malloc(sizeof *j); *j = (Job){NULL, fn, arg};
    SetTimer(ear(), (UINT_PTR)j, (UINT)(fmin(s, 1e6) * 1000), NULL);
}

/* ---------- HTTP ---------- */
static HINTERNET session;
static BOOL CALLBACK open_session(PINIT_ONCE o, void *a, void **c) {
    DWORD ten = 10, always = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS, gz = WINHTTP_DECOMPRESSION_FLAG_ALL;
    (void)o; (void)a; (void)c;
    session = WinHttpOpen(L"Wilbur/1.0 (HTML 3.2)", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0);
    WinHttpSetTimeouts(session, 20000, 20000, 60000, 60000);
    WinHttpSetOption(session, WINHTTP_OPTION_MAX_HTTP_AUTOMATIC_REDIRECTS, &ten, sizeof ten);
    WinHttpSetOption(session, WINHTTP_OPTION_REDIRECT_POLICY, &always, sizeof always);
    WinHttpSetOption(session, WINHTTP_OPTION_DECOMPRESSION, &gz, sizeof gz);
    return TRUE;
}
static char *http_error(void) {
    DWORD e = GetLastError(); WCHAR *w = NULL; char t[80];
    FormatMessage(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                  GetModuleHandle(L"winhttp.dll"), e, 0, (WCHAR *)&w, 0, NULL);
    snprintf(t, sizeof t, "The connection failed (Windows error %lu).", (unsigned long)e);
    char *s = w ? utf8(w) : strdup(t);
    s[strcspn(s, "\r\n")] = 0;
    LocalFree(w);
    return s;
}
/* Fetches url into r, handing the body to put; r->url becomes the address after redirects. */
void pf_http(Reply *r, const char *url, const char *post, size_t n, const char *ctype,
             size_t (*put)(char *, size_t, size_t, void *), void *ud) {
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    InitOnceExecuteOnce(&once, open_session, NULL, NULL);
    WCHAR *w = wide(url), *host = NULL, *user = NULL, *pass = NULL, *path = NULL, *head = NULL;
    HINTERNET con = NULL, req = NULL;
    URL_COMPONENTS u = {.dwStructSize = sizeof u, .dwHostNameLength = 1, .dwUserNameLength = 1, .dwPasswordLength = 1, .dwUrlPathLength = 1, .dwExtraInfoLength = 1};
    DWORD high = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH, st = 0, sz = sizeof st, got;
    if (!WinHttpCrackUrl(w, 0, 0, &u)) goto fail;
    host = _wcsdup(u.lpszHostName); host[u.dwHostNameLength] = 0;
    path = malloc(((size_t)u.dwUrlPathLength + u.dwExtraInfoLength + 2) * sizeof *path);
    swprintf(path, (size_t)u.dwUrlPathLength + u.dwExtraInfoLength + 2, L"%ls%.*ls%.*ls", u.dwUrlPathLength ? L"" : L"/",
             (int)u.dwUrlPathLength, u.lpszUrlPath, (int)u.dwExtraInfoLength, u.lpszExtraInfo);
    con = WinHttpConnect(session, host, u.nPort, 0);
    if (con) req = WinHttpOpenRequest(con, post ? L"POST" : L"GET", path, NULL, NULL, NULL,
                                      WINHTTP_FLAG_ESCAPE_DISABLE | (u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0));
    if (!req) goto fail;
    WinHttpSetOption(req, WINHTTP_OPTION_AUTOLOGON_POLICY, &high, sizeof high);      /* never the user's Windows password */
    if (u.dwUserNameLength) {
        user = _wcsdup(u.lpszUserName); user[u.dwUserNameLength] = 0;
        pass = _wcsdup(u.lpszPassword ? u.lpszPassword : L""); pass[u.dwPasswordLength] = 0;
        WinHttpSetCredentials(req, WINHTTP_AUTH_TARGET_SERVER, WINHTTP_AUTH_SCHEME_BASIC, user, pass, NULL);
    }
    WinHttpAddRequestHeaders(req, L"Accept: text/html, text/plain, image/gif, image/jpeg, image/png, image/x-xbitmap, */*;q=0.1", (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);
    if (post) {
        char *t = malloc(strlen(ctype) + 15);
        sprintf(t, "Content-Type: %s", ctype);
        head = wide(t); free(t);
        WinHttpAddRequestHeaders(req, head, (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD);
    }
    if (!WinHttpSendRequest(req, NULL, 0, post ? (void *)post : NULL, post ? (DWORD)n : 0, post ? (DWORD)n : 0, 0) || !WinHttpReceiveResponse(req, NULL)) goto fail;
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &st, &sz, NULL);
    r->status = (long)st;
    WCHAR type[512]; sz = sizeof type;
    if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_TYPE, NULL, type, &sz, NULL)) r->type = utf8(type);
    sz = 0; WinHttpQueryOption(req, WINHTTP_OPTION_URL, NULL, &sz);
    if (sz) {
        WCHAR *end = calloc(1, (size_t)sz + sizeof *end);
        if (WinHttpQueryOption(req, WINHTTP_OPTION_URL, end, &sz)) { free(r->url); r->url = utf8(end); }
        free(end);
    }
    char buf[32768];
    for (;;) {
        if (!WinHttpReadData(req, buf, sizeof buf, &got)) goto fail;
        if (!got || !put(buf, 1, got, ud)) break;
    }
    goto done;
fail:
    r->err = http_error();
done:
    if (req) WinHttpCloseHandle(req);
    if (con) WinHttpCloseHandle(con);
    free(w); free(host); free(user); free(pass); free(path); free(head);
}
