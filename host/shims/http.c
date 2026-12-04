#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"
#ifdef _WIN32
#include <winhttp.h>
#else
#include <dlfcn.h>
#endif

#include "http.h"

#define GROW_MIN 4096
#define READ_CHUNK 65536
#define URL_MAX 2048
#define HOST_MAX 256
#define MS_PER_S 1000
#define LOAD_WAIT_MS 1

static int cancelled(const http_body *b) { return b->cancel && *b->cancel; }

static int body_room(http_body *b, int want)
{
    if (b->max > b->cap && b->cap - 1 - b->len < want) {
        int cap = b->cap ? b->cap : GROW_MIN;
        while (cap < b->max && cap - 1 - b->len < want)
            cap = cap > b->max / 2 ? b->max : cap * 2;
        char *t = realloc(b->buf, (size_t)cap);
        if (t) {
            b->buf = t;
            b->cap = cap;
        }
    }
    return b->cap ? b->cap - 1 - b->len : 0;
}

static int deliver(http_body *b, const char *p, int n)
{
    if (cancelled(b))
        return 0;
    if (b->sink) {
        if (b->sink(b->sink_ctx, p, n))
            return 0;
        b->len += n;
    } else {
        int room = body_room(b, n);
        if (n > room)
            n = room;
        if (n <= 0 || !b->buf)
            return 0;
        memcpy(b->buf + b->len, p, (size_t)n);
        b->len += n;
        b->buf[b->len] = 0;
    }
    if (b->got)
        InterlockedExchange(b->got, b->len);
    return n;
}

static int is_local_host(const char *h, size_t n)
{
    return (n == 9 && !_strnicmp(h, "127.0.0.1", 9)) || (n == 9 && !_strnicmp(h, "localhost", 9)) ||
           (n == 5 && !strncmp(h, "[::1]", 5));
}

int http_url_ok(const char *url)
{
    const char *h;
    int secure;
    if (!url || strlen(url) >= URL_MAX)
        return 0;
    if (!_strnicmp(url, "https://", 8))
        secure = 1, h = url + 8;
    else if (!_strnicmp(url, "http://", 7))
        secure = 0, h = url + 7;
    else
        return 0;
    size_t hl = strcspn(h, "/?#");
    if (!hl || hl >= HOST_MAX || memchr(h, '@', hl) || strchr(h, '#'))
        return 0;
    for (const char *p = h; *p; p++)
        if ((unsigned char)*p <= ' ' || (unsigned char)*p >= 0x7f)
            return 0;
    const char *rb = h[0] == '[' ? strchr(h, ']') : NULL;
    size_t name = rb ? (size_t)(rb - h) + 1 : strcspn(h, ":/?#");
    return secure || is_local_host(h, name);
}

#ifdef _WIN32
const char *http_lib(void) { return "WinHTTP"; }

static void load_library(void) {}
static int transport_ok(void) { return 1; }

static void widen(wchar_t *d, size_t n, const char *s)
{
    size_t k = 0;
    for (; s && s[k] && k + 1 < n; k++)
        d[k] = (wchar_t)(unsigned char)s[k];
    d[k] = 0;
}

static HINTERNET session_open(const char *agent)
{
    wchar_t w[128];
    widen(w, sizeof w / sizeof *w, agent);
    HINTERNET s = WinHttpOpen(w, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s)
        s = WinHttpOpen(w, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (s) {
        DWORD tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
        if (!WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof tls)) {
            tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
            WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof tls);
        }
    }
    return s;
}

int http_do(const char *method, const char *url, const char *body, http_body *out, const http_options *opt)
{
    wchar_t wurl[URL_MAX], host[HOST_MAX], path[URL_MAX], verb[8], hdr[256];
    int status = HTTP_FAILED;
    out->err = 0;
    if (!http_url_ok(url) || !MultiByteToWideChar(CP_UTF8, 0, url, -1, wurl, URL_MAX))
        return HTTP_FAILED;
    URL_COMPONENTS c;
    memset(&c, 0, sizeof c);
    c.dwStructSize = sizeof c;
    c.dwSchemeLength = c.dwHostNameLength = c.dwUrlPathLength = c.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(wurl, 0, 0, &c) || !c.dwHostNameLength || c.dwHostNameLength >= HOST_MAX ||
        c.dwUrlPathLength + c.dwExtraInfoLength + 2 >= URL_MAX)
        return HTTP_FAILED;
    wcsncpy(host, c.lpszHostName, c.dwHostNameLength);
    host[c.dwHostNameLength] = 0;
    size_t pl = 0;
    if (!c.dwUrlPathLength)
        path[pl++] = L'/';
    wcsncpy(path + pl, c.lpszUrlPath, c.dwUrlPathLength);
    pl += c.dwUrlPathLength;
    wcsncpy(path + pl, c.lpszExtraInfo, c.dwExtraInfoLength);
    path[pl + c.dwExtraInfoLength] = 0;
    widen(verb, sizeof verb / sizeof *verb, method);
    char ahdr[sizeof hdr / sizeof *hdr];
    ahdr[0] = 0;
    if (body)
        strcat(ahdr, "Content-Type: application/json\r\n");
    if (opt->accept && strlen(opt->accept) < 96) {
        strcat(ahdr, "Accept: ");
        strcat(ahdr, opt->accept);
        strcat(ahdr, "\r\n");
    }
    widen(hdr, sizeof hdr / sizeof *hdr, ahdr);
    size_t hn = strlen(ahdr);
    HINTERNET s = session_open(opt->agent), con = NULL, req = NULL;
    if (s) {
        WinHttpSetTimeouts(s, opt->timeout_ms, opt->timeout_ms, opt->timeout_ms, opt->timeout_ms);
        con = WinHttpConnect(s, host, c.nPort, 0);
    }
    if (con)
        req = WinHttpOpenRequest(con, verb, path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 c.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    char *chunk = req ? malloc(READ_CHUNK) : NULL;
    if (chunk) {
        DWORD off = WINHTTP_DISABLE_COOKIES | (opt->redirects ? 0 : WINHTTP_DISABLE_REDIRECTS);
        WinHttpSetOption(req, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off);
        DWORD bl = body ? (DWORD)strlen(body) : 0;
        if (WinHttpSendRequest(req, hn ? hdr : WINHTTP_NO_ADDITIONAL_HEADERS, hn ? (DWORD)-1L : 0,
                               body ? (LPVOID)(ULONG_PTR)body : WINHTTP_NO_REQUEST_DATA, bl, bl, 0) &&
            WinHttpReceiveResponse(req, NULL)) {
            DWORD code = 0, cl = sizeof code, got = 0, t0 = GetTickCount();
            if (WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &code, &cl, WINHTTP_NO_HEADER_INDEX))
                status = (int)code;
            DWORD length = 0;
            cl = sizeof length;
            if (out->total && WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                                                  WINHTTP_HEADER_NAME_BY_INDEX, &length, &cl, WINHTTP_NO_HEADER_INDEX) &&
                length <= LONG_MAX)
                InterlockedExchange(out->total, (LONG)length);
            for (;;) {
                if (opt->total_ms && GetTickCount() - t0 > (DWORD)opt->total_ms) {
                    status = HTTP_FAILED;
                    break;
                }
                if (!WinHttpReadData(req, chunk, READ_CHUNK, &got)) {
                    status = HTTP_FAILED;
                    break;
                }
                if (!got)
                    break;
                if (deliver(out, chunk, (int)got) < (int)got) {
                    if (out->sink)
                        status = HTTP_FAILED;
                    break;
                }
            }
            if (cancelled(out))
                status = HTTP_FAILED;
        }
    }
    if (status < 0 && !out->err)
        out->err = GetLastError();
    free(chunk);
    if (req)
        WinHttpCloseHandle(req);
    if (con)
        WinHttpCloseHandle(con);
    if (s)
        WinHttpCloseHandle(s);
    return status;
}
#else
#define CURLOPT_WRITEDATA_ 10001
#define CURLOPT_URL_ 10002
#define CURLOPT_POSTFIELDS_ 10015
#define CURLOPT_USERAGENT_ 10018
#define CURLOPT_HTTPHEADER_ 10023
#define CURLOPT_CUSTOMREQUEST_ 10036
#define CURLOPT_REDIR_PROTOCOLS_STR_ 10319
#define CURLOPT_WRITEFUNCTION_ 20011
#define CURLOPT_LOW_SPEED_LIMIT_ 19
#define CURLOPT_LOW_SPEED_TIME_ 20
#define CURLOPT_SSLVERSION_ 32
#define CURLOPT_FOLLOWLOCATION_ 52
#define CURLOPT_POSTFIELDSIZE_ 60
#define CURLOPT_MAXREDIRS_ 68
#define CURLOPT_NOSIGNAL_ 99
#define CURLOPT_TIMEOUT_MS_ 155
#define CURLOPT_CONNECTTIMEOUT_MS_ 156
#define CURLOPT_REDIR_PROTOCOLS_ 182
#define CURLPROTO_HTTPS_ 2L
#define CURL_SSLVERSION_TLSv1_2_ 6L
#define CURLINFO_RESPONSE_CODE_ 0x200002
#define CURLINFO_CONTENT_LENGTH_ 0x60000f
#define CURL_GLOBAL_DEFAULT_ 3
#define REDIRECTS_MAX 5

static struct {
    int ok;
    int (*global_init)(long);
    void *(*init)(void);
    int (*setopt)(void *, int, ...);
    int (*perform)(void *);
    int (*getinfo)(void *, int, ...);
    void (*cleanup)(void *);
    void *(*slist_append)(void *, const char *);
    void (*slist_free)(void *);
} cu;

const char *http_lib(void) { return "curl"; }

static void load_library(void)
{
    void *m = dlopen("libcurl.so.4", RTLD_NOW | RTLD_LOCAL);
    if (!m)
        m = dlopen("libcurl-gnutls.so.4", RTLD_NOW | RTLD_LOCAL);
    if (!m)
        return;
    *(void **)&cu.global_init = dlsym(m, "curl_global_init");
    *(void **)&cu.init = dlsym(m, "curl_easy_init");
    *(void **)&cu.setopt = dlsym(m, "curl_easy_setopt");
    *(void **)&cu.perform = dlsym(m, "curl_easy_perform");
    *(void **)&cu.getinfo = dlsym(m, "curl_easy_getinfo");
    *(void **)&cu.cleanup = dlsym(m, "curl_easy_cleanup");
    *(void **)&cu.slist_append = dlsym(m, "curl_slist_append");
    *(void **)&cu.slist_free = dlsym(m, "curl_slist_free_all");
    cu.ok = cu.global_init && cu.init && cu.setopt && cu.perform && cu.getinfo && cu.cleanup && cu.slist_append &&
            cu.slist_free && !cu.global_init(CURL_GLOBAL_DEFAULT_);
    if (!cu.ok)
        dlclose(m);
}

static int transport_ok(void) { return cu.ok; }

typedef struct { http_body *b; void *h; int full; } curl_ctx;

static size_t curl_write(char *p, size_t size, size_t n, void *arg)
{
    curl_ctx *x = arg;
    int k = (int)(size * n);
    int64_t length = 0;
    if (x->b->total && !*x->b->total && !cu.getinfo(x->h, CURLINFO_CONTENT_LENGTH_, &length) && length > 0 &&
        length <= LONG_MAX)
        InterlockedExchange(x->b->total, (LONG)length);
    if (deliver(x->b, p, k) == k)
        return size * n;
    if (!x->b->sink && !cancelled(x->b))
        x->full = 1;
    return 0;
}

int http_do(const char *method, const char *url, const char *body, http_body *out, const http_options *opt)
{
    out->err = 0;
    if (!http_url_ok(url) || !cu.ok)
        return HTTP_FAILED;
    void *h = cu.init();
    if (!h)
        return HTTP_FAILED;
    void *hdr = NULL;
    char accept[128];
    curl_ctx x = {out, h, 0};
    cu.setopt(h, CURLOPT_URL_, url);
    cu.setopt(h, CURLOPT_USERAGENT_, opt->agent);
    cu.setopt(h, CURLOPT_NOSIGNAL_, 1L);
    cu.setopt(h, CURLOPT_SSLVERSION_, CURL_SSLVERSION_TLSv1_2_);
    if (opt->total_ms)
        cu.setopt(h, CURLOPT_TIMEOUT_MS_, (long)opt->total_ms);
    cu.setopt(h, CURLOPT_CONNECTTIMEOUT_MS_, (long)opt->timeout_ms);
    cu.setopt(h, CURLOPT_LOW_SPEED_LIMIT_, 1L);
    cu.setopt(h, CURLOPT_LOW_SPEED_TIME_, (long)(opt->timeout_ms + MS_PER_S - 1) / MS_PER_S);
    cu.setopt(h, CURLOPT_WRITEFUNCTION_, curl_write);
    cu.setopt(h, CURLOPT_WRITEDATA_, &x);
    if (opt->redirects) {
        cu.setopt(h, CURLOPT_FOLLOWLOCATION_, 1L);
        cu.setopt(h, CURLOPT_MAXREDIRS_, (long)REDIRECTS_MAX);
        if (cu.setopt(h, CURLOPT_REDIR_PROTOCOLS_STR_, "https"))
            cu.setopt(h, CURLOPT_REDIR_PROTOCOLS_, CURLPROTO_HTTPS_);
    } else {
        cu.setopt(h, CURLOPT_FOLLOWLOCATION_, 0L);
    }
    if (body) {
        hdr = cu.slist_append(hdr, "Content-Type: application/json");
        cu.setopt(h, CURLOPT_POSTFIELDS_, body);
        cu.setopt(h, CURLOPT_POSTFIELDSIZE_, (long)strlen(body));
    }
    if (opt->accept && strlen(opt->accept) < 96) {
        snprintf(accept, sizeof accept, "Accept: %s", opt->accept);
        hdr = cu.slist_append(hdr, accept);
    }
    if (hdr)
        cu.setopt(h, CURLOPT_HTTPHEADER_, hdr);
    cu.setopt(h, CURLOPT_CUSTOMREQUEST_, method);
    long code = HTTP_FAILED;
    int rc = cu.perform(h);
    if ((!rc || x.full) && !cancelled(out))
        cu.getinfo(h, CURLINFO_RESPONSE_CODE_, &code);
    else
        out->err = (unsigned long)rc;
    if (code <= 0)
        code = HTTP_FAILED;
    if (hdr)
        cu.slist_free(hdr);
    cu.cleanup(h);
    return (int)code;
}
#endif

int http_load(void)
{
    static volatile LONG state;
    enum { UNTRIED, LOADING, LOADED };
    if (InterlockedCompareExchange(&state, LOADING, UNTRIED) == UNTRIED) {
        load_library();
        InterlockedExchange(&state, LOADED);
    }
    while (state != LOADED)
        Sleep(LOAD_WAIT_MS);
    return transport_ok();
}
