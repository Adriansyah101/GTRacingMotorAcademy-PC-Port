#ifndef GT_HTTP_H
#define GT_HTTP_H

#define HTTP_OK 200
#define HTTP_NOT_FOUND 404
#define HTTP_CONFLICT 409
#define HTTP_FAILED (-1)

typedef int (*http_sink_fn)(void *ctx, const char *p, int n);

typedef struct {
    char *buf;
    int len, cap, max;
    volatile long *got, *total, *cancel;
    http_sink_fn sink;
    void *sink_ctx;
    unsigned long err;
} http_body;

typedef struct {
    const char *agent;
    const char *accept;
    int timeout_ms, total_ms;
    int redirects;
} http_options;

int http_load(void);
const char *http_lib(void);
int http_url_ok(const char *url);
int http_do(const char *method, const char *url, const char *body, http_body *out, const http_options *opt);

#endif
