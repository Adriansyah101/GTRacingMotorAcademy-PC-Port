#ifndef GT_FETCH_H
#define GT_FETCH_H

#include <stddef.h>

#define FETCH_URL_MAX 2048

enum { FETCH_OK, FETCH_CANCELLED, FETCH_CONNECTION, FETCH_HTTP, FETCH_NOT_ARCHIVE, FETCH_DISK };

typedef struct {
    const char *agent;
    const unsigned char *magic;
    size_t magic_n;
    volatile long *got, *total, *cancel;
    int status;
    unsigned long err;
} fetch_job;

int fetch_file(const char *url, const char *part, fetch_job *j);
const char *fetch_why(const fetch_job *j, int result, char *out, size_t n);
int fetch_drive_url(const char *url, char *out, size_t n);
int fetch_form_url(const char *html, char *out, size_t n);

#endif
