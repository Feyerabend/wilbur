/* X bitmaps were an original inline image format, but the systems no longer read them. */
#include "wilbur.h"

uint8_t *xbm_decode(const void *data, size_t n, int *pw, int *ph) {     /* malloc'd RGBA: black or clear */
    char *t = malloc(n + 1); memcpy(t, data, n); t[n] = 0;
    int w = 0, h = 0; uint8_t *px = NULL;
    char *p = strstr(t, "_width"), *q = strstr(t, "_height"), *d = strchr(t, '{');
    if (strstr(t, "#define") && p && q && d) { w = atoi(p + 6); h = atoi(q + 7); }
    if (w > 0 && h > 0 && w <= 4096 && h <= 4096) {
        px = calloc((size_t)w * (size_t)h, 4);
        int row = (w + 7) / 8;
        d++;
        for (int i = 0; i < row * h; i++) {
            char *e; long v = strtol(d, &e, 0);
            if (e == d) break;
            for (int b = 0; b < 8; b++) { int x = i % row * 8 + b; if (x < w && (v >> b & 1)) px[(i / row * w + x) * 4 + 3] = 255; }
            d = e + strspn(e, ", \t\r\n");
        }
        *pw = w; *ph = h;
    }
    free(t);
    return px;
}
