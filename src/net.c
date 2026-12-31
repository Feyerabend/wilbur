/* URLs (RFC 1808 style resolution) and fetching via libcurl (WinHTTP on Windows) or the file system. */
#include "wilbur.h"
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <strings.h>
#include <sys/stat.h>
#ifndef _WIN32
#include <curl/curl.h>
#include <pthread.h>
#endif

#ifdef _WIN32
#define HOME "USERPROFILE"
#else
#define HOME "HOME"
#endif
#define MAXBODY (64u << 20)

static char *dupn(const char *s, size_t n) { char *p = malloc(n + 1); memcpy(p, s, n); p[n] = 0; return p; }

static size_t scheme_len(const char *s) {
    size_t i = 0;
    if (!isalpha((unsigned char)*s)) return 0;
    while (isalnum((unsigned char)s[i]) || s[i] == '+' || s[i] == '-' || s[i] == '.') i++;
    return s[i] == ':' ? i : 0;
}
int url_scheme_is(const char *u, const char *s) {
    size_t n = strlen(s);
    return u && !strncasecmp(u, s, n) && u[n] == ':';
}
static void remove_dots(char *path) {
    char *in = path, *out = path;                        /* path begins with '/' */
    while (*in) {
        size_t n = 1 + strcspn(in + 1, "/");
        if (n == 2 && in[1] == '.') { in += 2; if (!*in) *out++ = '/'; }
        else if (n == 3 && in[1] == '.' && in[2] == '.') {
            in += 3;
            while (out > path && *--out != '/') ;
            if (!*in) *out++ = '/';
        } else { memmove(out, in, n); out += n; in += n; }
    }
    *out = 0;
}
char *url_resolve(const char *base, const char *ref) {
    /* strip surrounding space and embedded line breaks */
    char *r = malloc(strlen(ref) * 3 + 1), *o = r;
    while (isspace((unsigned char)*ref)) ref++;
    for (const char *p = ref; *p; p++) {
        if (*p == '\n' || *p == '\r' || *p == '\t') continue;
        if (*p == ' ') { if (p[strspn(p, " \n\r\t")] == 0) break; memcpy(o, "%20", 3); o += 3; continue; }
        *o++ = *p;
    }
    *o = 0;
    if (scheme_len(r)) return r;
    size_t sl = base ? scheme_len(base) : 0;
    if (!sl) return r;
    const char *b = base + sl + 1, *path = b;
    if (b[0] == '/' && b[1] == '/') path = b + 2 + strcspn(b + 2, "/?#");
    size_t plen = strcspn(path, "?#"), full = strcspn(base, "#");
    char *out = malloc(strlen(base) + strlen(r) + 4);
    if (!*r) { memcpy(out, base, full); out[full] = 0; }
    else if (*r == '#') { memcpy(out, base, full); strcpy(out + full, r); }
    else if (r[0] == '/' && r[1] == '/') { memcpy(out, base, sl + 1); strcpy(out + sl + 1, r); }
    else {
        size_t root = (size_t)(path - base);
        memcpy(out, base, root);
        char *p = out + root;
        if (*r == '?') { memcpy(p, path, plen); if (!plen) *p = '/', plen = 1; strcpy(p + plen, r); }
        else {
            size_t rp = strcspn(r, "?#"), dir = 0;
            if (*r != '/') {
                for (size_t i = 0; i < plen; i++) if (path[i] == '/') dir = i + 1;
                memcpy(p, path, dir);
                if (!dir) p[dir++] = '/';
            }
            memcpy(p + dir, r, rp); p[dir + rp] = 0;
            remove_dots(p);
            strcat(out, r + rp);
        }
    }
    free(r);
    return out;
}
char *url_unescape(const char *s, size_t n) {
    char *o = malloc(n + 1); size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] == '%' && i + 2 < n + 0 && isxdigit((unsigned char)s[i+1]) && isxdigit((unsigned char)s[i+2])) {
            char h[3] = {s[i+1], s[i+2], 0};
            o[k++] = (char)strtol(h, NULL, 16); i += 2;
        } else o[k++] = s[i];
    }
    o[k] = 0;
    return o;
}
static char *escape_path(const char *p) {
    char *o = malloc(strlen(p) * 3 + 1), *q = o;
    for (; *p; p++) {
        if (isalnum((unsigned char)*p) || strchr("/-_.~!$&'()*+,;=:@", *p)) *q++ = *p;
        else q += snprintf(q, 4, "%%%02X", (unsigned char)*p);
    }
    *q = 0;
    return o;
}
char *url_from_input(const char *t) {
    while (isspace((unsigned char)*t)) t++;
    size_t n = strlen(t);
    while (n && isspace((unsigned char)t[n-1])) n--;
    char *s = dupn(t, n), *out;
#ifdef _WIN32
    if (isalpha((unsigned char)*s) && s[1] == ':' && (s[2] == '\\' || s[2] == '/')) {     /* C:\ */
        for (char *p = s; *p; p++) if (*p == '\\') *p = '/';
        char *e = escape_path(s);
        out = malloc(strlen(e) + 9); sprintf(out, "file:///%s", e);
        free(e); free(s);
        return out;
    }
#endif
    size_t sl = scheme_len(s);
    if (sl && !isdigit((unsigned char)s[sl + 1])) return s;      /* but host:8080 is a host */
    if (*s == '/' || *s == '~') {
        const char *home = *s == '~' ? getenv(HOME) : "";
        char *e = escape_path(s + (*s == '~'));
        size_t cap = strlen(home ? home : "") + strlen(e) + 8;
        out = malloc(cap);
        snprintf(out, cap, "file://%s%s", home ? home : "", e);
        free(e);
    } else { out = malloc(n + 9); snprintf(out, n + 9, "http://%s", s); }
    free(s);
    return out;
}

/* ---------- fetching ---------- */
typedef struct {
    char *url, *post, *ctype; size_t postlen;
    ReplyFn fn; void *ud; Reply *r;
    size_t cap; int toobig;
} Req;

static int sync_mode;
#ifndef _WIN32
static CURLSH *share;
static pthread_mutex_t locks[CURL_LOCK_DATA_LAST];
static void lock_cb(CURL *h, curl_lock_data d, curl_lock_access a, void *u) { (void)h; (void)a; (void)u; pthread_mutex_lock(&locks[d]); }
static void unlock_cb(CURL *h, curl_lock_data d, void *u) { (void)h; (void)u; pthread_mutex_unlock(&locks[d]); }
#endif
void net_init(int sync) {
    sync_mode = sync;
#ifndef _WIN32
    curl_global_init(CURL_GLOBAL_DEFAULT);
    for (int i = 0; i < CURL_LOCK_DATA_LAST; i++) pthread_mutex_init(&locks[i], NULL);
    share = curl_share_init();
    curl_share_setopt(share, CURLSHOPT_LOCKFUNC, lock_cb);
    curl_share_setopt(share, CURLSHOPT_UNLOCKFUNC, unlock_cb);
    curl_share_setopt(share, CURLSHOPT_SHARE, CURL_LOCK_DATA_COOKIE);
    curl_share_setopt(share, CURLSHOPT_SHARE, CURL_LOCK_DATA_DNS);
#endif
}
static void append(Req *q, const char *s, size_t n) {
    Reply *r = q->r;
    if (r->len + n + 1 > q->cap) { q->cap = (r->len + n + 1) * 2; r->data = realloc(r->data, q->cap); }
    memcpy(r->data + r->len, s, n);
    r->len += n; r->data[r->len] = 0;
}
static size_t on_data(char *p, size_t s, size_t n, void *u) {
    Req *q = u;
    if (q->r->len + s * n > MAXBODY) { q->toobig = 1; return 0; }
    append(q, p, s * n);
    return s * n;
}
static const char *guess_type(const char *path) {
    static const char *t[][2] = {{".html","text/html"},{".htm","text/html"},{".gif","image/gif"},{".jpg","image/jpeg"},
        {".jpeg","image/jpeg"},{".png","image/png"},{".xbm","image/x-xbitmap"},{".txt","text/plain"},{".c","text/plain"},
        {".h","text/plain"},{".md","text/plain"},{".css","text/plain"},{".js","text/plain"}};
    const char *dot = strrchr(path, '.');
    if (dot) for (size_t i = 0; i < sizeof t / sizeof *t; i++) if (!strcasecmp(dot, t[i][0])) return t[i][1];
    return NULL;
}
static int cmp(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
static void html_put(Req *q, const char *s) {
    for (; *s; s++) {
        const char *e = *s == '<' ? "&lt;" : *s == '&' ? "&amp;" : *s == '"' ? "&quot;" : NULL;
        if (e) append(q, e, strlen(e)); else append(q, s, 1);
    }
}
#define PUT(q, s) append(q, s, strlen(s))
static int is_dir(const char *path, const struct dirent *e) {
#ifdef _WIN32
    size_t n = strlen(path) + strlen(e->d_name) + 2; char *p = malloc(n); struct stat st;
    snprintf(p, n, "%s/%s", path, e->d_name);
    int d = !stat(p, &st) && S_ISDIR(st.st_mode);
    free(p);
    return d;
#else
    (void)path;
    return e->d_type == DT_DIR;
#endif
}
static void list_dir(Req *q, const char *path) {
    DIR *d = opendir(path);
    if (!d) { q->r->err = strdup("The folder could not be opened."); return; }
    char **names = NULL; size_t n = 0;
    for (struct dirent *e; (e = readdir(d)); ) {
        if (!strcmp(e->d_name, ".")) continue;
        names = realloc(names, sizeof *names * (n + 1));
        size_t cap = strlen(e->d_name) + 2;
        names[n] = malloc(cap);
        snprintf(names[n++], cap, "%s%s", e->d_name, is_dir(path, e) ? "/" : "");
    }
    closedir(d);
    if (n) qsort(names, n, sizeof *names, cmp);
    q->r->type = strdup("text/html; charset=utf-8");
    PUT(q, "<TITLE>Index of "); html_put(q, path); PUT(q, "</TITLE><H1>Index of "); html_put(q, path); PUT(q, "</H1><HR><PRE>");
    for (size_t i = 0; i < n; i++) {
        char *e = escape_path(names[i]);
        PUT(q, "<A HREF=\"./"); html_put(q, e); PUT(q, "\">"); html_put(q, names[i]); PUT(q, "</A>\n");
        free(e); free(names[i]);
    }
    free(names);
    PUT(q, "</PRE><HR>");
}
static void fetch_file(Req *q) {
    const char *p = q->url + 5;
    if (!strncmp(p, "//", 2)) { p += 2; p += strcspn(p, "/"); }
    char *full = url_unescape(p, strcspn(p, "?#")), *path = full;
#ifdef _WIN32
    while (strchr("/\\", *path) && *path && path[1] && strchr("/\\", path[1])) path++;        /* never another computer */
    if (path[0] == '/' && isalpha((unsigned char)path[1]) && path[2] == ':') path++;
#endif
    struct stat st;
    if (stat(path, &st)) q->r->err = strdup("The file does not exist.");
    else if (S_ISDIR(st.st_mode)) {
        size_t n = strlen(q->url);
        if (n && q->url[n-1] != '/' && !strpbrk(q->url, "?#")) {
            free(q->r->url); q->r->url = malloc(n + 2); snprintf(q->r->url, n + 2, "%s/", q->url);
        }
        list_dir(q, path);
    } else if (!S_ISREG(st.st_mode)) q->r->err = strdup("That is not an ordinary file.");
    else {
        FILE *f = fopen(path, "rb"); char buf[65536]; size_t n;
        if (!f) q->r->err = strdup("The file could not be opened.");
        else {
            while ((n = fread(buf, 1, sizeof buf, f)) > 0) if (!on_data(buf, 1, n, q)) break;
            fclose(f);
            const char *t = guess_type(path);
            q->r->type = strdup(t ? t : "application/octet-stream");
        }
    }
    q->r->status = 200;
    free(full);
}
static void landed(Req *q, const char *s) {             /* the address after redirects */
    Reply *r = q->r; const char *frag = strchr(q->url, '#');
    if (r->err || !s) return;                            /* a failed redirect keeps the old address */
    char *u = malloc(strlen(s) + (frag ? strlen(frag) : 0) + 1);
    strcpy(u, s);
    if (frag && !strchr(s, '#')) strcat(u, frag);
    free(r->url); r->url = u;
}
static void work(void *arg) {
    Req *q = arg; Reply *r = q->r;
    if (url_scheme_is(q->url, "file")) { fetch_file(q); goto done; }
    if (!url_scheme_is(q->url, "http") && !url_scheme_is(q->url, "https")) {
        r->err = strdup("Wilbur only speaks http, https and file."); goto done;
    }
    char *u = dupn(q->url, strcspn(q->url, "#"));
#ifdef _WIN32
    pf_http(r, u, q->post, q->postlen, q->ctype, on_data, q);
    if (q->toobig) { free(r->err); r->err = strdup("The document is too large."); }
    char *s = r->url; r->url = NULL;                     /* where pf_http ended */
    r->url = strdup(q->url); landed(q, s);
    free(s); free(u);
#else
    CURL *c = curl_easy_init();
    char eb[CURL_ERROR_SIZE] = "";
    struct curl_slist *h = NULL;
    curl_easy_setopt(c, CURLOPT_URL, u);
    curl_easy_setopt(c, CURLOPT_SHARE, share);
    curl_easy_setopt(c, CURLOPT_COOKIEFILE, "");
    curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 60L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(c, CURLOPT_USERAGENT, "Wilbur/1.0 (HTML 3.2)");
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, eb);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, q);
    if (q->post) {
        char *t = malloc(strlen(q->ctype) + 20);
        snprintf(t, strlen(q->ctype) + 16, "Content-Type: %s", q->ctype);
        h = curl_slist_append(h, t); free(t);
        curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)q->postlen);
        curl_easy_setopt(c, CURLOPT_POSTFIELDS, q->post);
    }
    h = curl_slist_append(h, "Accept: text/html, text/plain, image/gif, image/jpeg, image/png, image/x-xbitmap, */*;q=0.1");
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, h);
    CURLcode rc = curl_easy_perform(c);
    if (rc != CURLE_OK) r->err = strdup(q->toobig ? "The document is too large." : *eb ? eb : curl_easy_strerror(rc));
    char *s = NULL;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &r->status);
    if (curl_easy_getinfo(c, CURLINFO_CONTENT_TYPE, &s) == CURLE_OK && s) r->type = strdup(s);
    if (curl_easy_getinfo(c, CURLINFO_EFFECTIVE_URL, &s) == CURLE_OK) landed(q, s);
    curl_easy_cleanup(c); curl_slist_free_all(h); free(u);
#endif
done:
    if (!r->data) r->data = calloc(1, 1);
    if (!r->type) r->type = strdup("");
}
static void done(void *arg) {
    Req *q = arg;
    q->fn(q->r, q->ud);
    free(q->url); free(q->post); free(q->ctype); free(q);
}
void net_get(const char *url, const char *post, size_t postlen, const char *ctype, ReplyFn fn, void *ud) {
    Req *q = calloc(1, sizeof *q);
    q->url = strdup(url); q->fn = fn; q->ud = ud;
    if (post) { q->post = dupn(post, postlen); q->postlen = postlen; q->ctype = strdup(ctype); }
    q->r = calloc(1, sizeof *q->r);
    q->r->url = strdup(url);
    if (sync_mode) { work(q); done(q); }
    else pf_async(work, done, q);
}
void reply_free(Reply *r) { if (r) { free(r->url); free(r->type); free(r->data); free(r->err); free(r); } }
