#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "fetch.h"
#include "http.h"
#include "rt.h"

#define IDLE_MS      15000
#define PAGE_MAX     (256 * 1024)
#define FILE_LIMIT   (1500 << 20)
#define DRIVE_HOST   "drive.google.com/"
#define DRIVE_FETCH  "https://drive.usercontent.google.com/download?id=%s&export=download&confirm=t"
#define DRIVE_ID_MAX 128
#define FIELD_MAX    512

typedef struct {
    FILE *f;
    const unsigned char *magic;
    size_t magic_n, head_n;
    unsigned char head[16];
    int decided, good, disk;
    long size;
    char *page;
    int page_n;
} sink_state;

static int put(sink_state *s, const void *p, size_t n)
{
    if (fwrite(p, 1, n, s->f) != n) {
        s->disk = 1;
        return 1;
    }
    return 0;
}

static int keep_page(sink_state *s, const char *p, size_t n)
{
    if (!s->page && !(s->page = malloc(PAGE_MAX + 1)))
        return 1;
    if (n > (size_t)(PAGE_MAX - s->page_n))
        n = (size_t)(PAGE_MAX - s->page_n);
    memcpy(s->page + s->page_n, p, n);
    s->page_n += (int)n;
    s->page[s->page_n] = 0;
    return s->page_n == PAGE_MAX;
}

static int sink(void *ctx, const char *p, int n)
{
    sink_state *s = ctx;
    if (n > FILE_LIMIT - s->size)
        return 1;
    s->size += n;
    if (!s->decided) {
        size_t take = s->magic_n - s->head_n < (size_t)n ? s->magic_n - s->head_n : (size_t)n;
        memcpy(s->head + s->head_n, p, take);
        s->head_n += take;
        p += take;
        n -= (int)take;
        if (s->head_n < s->magic_n)
            return 0;
        s->decided = 1;
        s->good = !memcmp(s->head, s->magic, s->magic_n);
        if (s->good ? put(s, s->head, s->head_n) : keep_page(s, (const char *)s->head, s->head_n))
            return 1;
    }
    return s->good ? put(s, p, (size_t)n) : keep_page(s, p, (size_t)n);
}

static int id_char(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_';
}

int fetch_drive_url(const char *url, char *out, size_t n)
{
    char id[DRIVE_ID_MAX];
    const char *h = strncmp(url, "https://", 8) ? NULL : url + 8;
    if (!h || strncmp(h, DRIVE_HOST, strlen(DRIVE_HOST)))
        return 0;
    const char *at = strstr(h, "/file/d/");
    if (at)
        at += 8;
    else if ((at = strstr(h, "?id=")) || (at = strstr(h, "&id=")))
        at += 4;
    size_t k = 0;
    while (at && id_char(at[k]) && k + 1 < sizeof id) {
        id[k] = at[k];
        k++;
    }
    id[k] = 0;
    return k && snprintf(out, n, DRIVE_FETCH, id) < (int)n;
}

static int attribute(const char *tag, const char *end, const char *name, char *out, size_t n)
{
    char key[32];
    snprintf(key, sizeof key, " %s=\"", name);
    const char *p = strstr(tag, key);
    if (!p || p >= end)
        return 0;
    p += strlen(key);
    size_t k = 0;
    while (p < end && *p != '"' && k + 1 < n) {
        if (!strncmp(p, "&amp;", 5)) {
            out[k++] = '&';
            p += 5;
        } else {
            out[k++] = *p++;
        }
    }
    out[k] = 0;
    return p < end && *p == '"';
}

static int add_field(char *out, size_t n, const char *name, const char *value)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t k = strlen(out);
    if (k + strlen(name) + 3 >= n)
        return 0;
    out[k++] = strchr(out, '?') ? '&' : '?';
    k += (size_t)snprintf(out + k, n - k, "%s=", name);
    for (const char *p = value; *p; p++) {
        if (k + 4 >= n)
            return 0;
        if (id_char(*p) || *p == '.') {
            out[k++] = *p;
        } else {
            out[k++] = '%';
            out[k++] = hex[(unsigned char)*p >> 4];
            out[k++] = hex[(unsigned char)*p & 15];
        }
    }
    out[k] = 0;
    return 1;
}

static int google_host(const char *url)
{
    static const char *const good[] = {".google.com", ".googleusercontent.com"};
    const char *h = strncmp(url, "https://", 8) ? NULL : url + 8;
    size_t n = h ? strcspn(h, "/?#:@") : 0;
    if (!n || h[n] == '@' || h[n] == ':')
        return 0;
    for (size_t i = 0; i < sizeof good / sizeof *good; i++) {
        size_t g = strlen(good[i]);
        if (n > g && !memcmp(h + n - g, good[i], g))
            return 1;
    }
    return 0;
}

int fetch_form_url(const char *html, char *out, size_t n)
{
    char name[FIELD_MAX], value[FIELD_MAX], type[32];
    const char *form = strstr(html, "<form"), *end = form ? strstr(form, "</form") : NULL;
    const char *close = form ? strchr(form, '>') : NULL;
    if (!end || !close || close > end || !attribute(form, close, "action", out, n) || !google_host(out))
        return 0;
    for (const char *p = close; (p = strstr(p, "<input")) && p < end; p = close) {
        if (!(close = strchr(p, '>')))
            return 0;
        if (!attribute(p, close, "type", type, sizeof type) || strcmp(type, "hidden") ||
            !attribute(p, close, "name", name, sizeof name))
            continue;
        for (const char *q = name; *q; q++)
            if (!id_char(*q))
                return 0;
        if (!attribute(p, close, "value", value, sizeof value) || !add_field(out, n, name, value))
            return 0;
    }
    return 1;
}

static int fetch_once(const char *url, const char *part, fetch_job *j, char *next, size_t next_n)
{
    const http_options o = {j->agent, NULL, IDLE_MS, 0, 1};
    sink_state s = {.magic = j->magic, .magic_n = j->magic_n};
    next[0] = 0;
    s.f = fopen(part, "wb");
    if (!s.f)
        return FETCH_DISK;
    http_body b = {.got = j->got, .total = j->total, .cancel = j->cancel, .sink = sink, .sink_ctx = &s};
    j->status = http_do("GET", url, NULL, &b, &o);
    j->err = b.err;
    int closed = !fclose(s.f);
    int r = j->cancel && *j->cancel ? FETCH_CANCELLED : s.disk || !closed ? FETCH_DISK :
            j->status == HTTP_FAILED ? FETCH_CONNECTION : j->status != HTTP_OK ? FETCH_HTTP :
            s.good ? FETCH_OK : FETCH_NOT_ARCHIVE;
    if (r == FETCH_OK && j->total && *j->total > 0 && s.size != *j->total)
        r = FETCH_CONNECTION;
    if (r == FETCH_NOT_ARCHIVE && s.page)
        fetch_form_url(s.page, next, next_n);
    free(s.page);
    if (r != FETCH_OK)
        DeleteFileA(part);
    return r;
}

int fetch_file(const char *url, const char *part, fetch_job *j)
{
    char first[FETCH_URL_MAX], next[FETCH_URL_MAX];
    if (!http_load()) {
        j->status = HTTP_FAILED;
        return FETCH_CONNECTION;
    }
    if (!fetch_drive_url(url, first, sizeof first))
        snprintf(first, sizeof first, "%s", url);
    int r = fetch_once(first, part, j, next, sizeof next);
    if (r == FETCH_NOT_ARCHIVE && next[0]) {
        if (j->got)
            InterlockedExchange(j->got, 0);
        if (j->total)
            InterlockedExchange(j->total, 0);
        r = fetch_once(next, part, j, first, sizeof first);
    }
    SecureZeroMemory(first, sizeof first);
    SecureZeroMemory(next, sizeof next);
    return r;
}

const char *fetch_why(const fetch_job *j, int result, char *out, size_t n)
{
    switch (result) {
    case FETCH_CANCELLED: snprintf(out, n, "stopped by the player"); break;
    case FETCH_CONNECTION:
        if (j->err)
            snprintf(out, n, "no connection (%lu)", j->err);
        else
            snprintf(out, n, "the download was cut short");
        break;
    case FETCH_HTTP: snprintf(out, n, "HTTP %d", j->status); break;
    case FETCH_NOT_ARCHIVE: snprintf(out, n, "the server sent something that is not the archive"); break;
    case FETCH_DISK: snprintf(out, n, "the file could not be saved"); break;
    default: snprintf(out, n, "done"); break;
    }
    return out;
}
