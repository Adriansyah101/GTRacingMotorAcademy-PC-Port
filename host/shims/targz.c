#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "miniz.h"

#include "targz.h"

#define BLOCK        512u
#define GZIP_HEADER  10
#define GZIP_TRAILER 8
#define FLAG_CRC     2
#define FLAG_EXTRA   4
#define FLAG_NAME    8
#define FLAG_COMMENT 16
#define PACKED_MAX   (128u << 20)
#define PLAIN_MAX    (256u << 20)
#define NAME_AT      0
#define NAME_LEN     100
#define MODE_AT      100
#define SIZE_AT      124
#define TYPE_AT      156
#define PREFIX_AT    345
#define PREFIX_LEN   155
#define ANY_EXECUTE  0111

static unsigned char *read_whole(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    unsigned char *d = NULL;
    if (f && !fseek(f, 0, SEEK_END)) {
        long size = ftell(f);
        if (size > GZIP_HEADER + GZIP_TRAILER && (unsigned long)size <= PACKED_MAX && !fseek(f, 0, SEEK_SET) &&
            (d = malloc((size_t)size)) && fread(d, 1, (size_t)size, f) != (size_t)size) {
            free(d);
            d = NULL;
        }
        *n = d ? (size_t)size : 0;
    }
    if (f)
        fclose(f);
    return d;
}

static size_t gzip_body(const unsigned char *d, size_t n)
{
    if (d[0] != 0x1f || d[1] != 0x8b || d[2] != 8)
        return 0;
    size_t at = GZIP_HEADER;
    if (d[3] & FLAG_EXTRA) {
        if (at + 2 > n)
            return 0;
        at += 2u + d[at] + ((size_t)d[at + 1] << 8);
    }
    for (int k = 0; k < 2; k++)
        if (d[3] & (k ? FLAG_COMMENT : FLAG_NAME)) {
            while (at < n && d[at])
                at++;
            at++;
        }
    if (d[3] & FLAG_CRC)
        at += 2;
    return at + GZIP_TRAILER < n ? at : 0;
}

static size_t octal(const unsigned char *p, int n)
{
    size_t v = 0;
    while (n && *p == ' ')
        p++, n--;
    for (; n && *p >= '0' && *p <= '7'; p++, n--)
        v = v << 3 | (size_t)(*p - '0');
    return v;
}

static int each(const unsigned char *d, size_t n, tar_file_fn fn, void *ctx)
{
    char name[PREFIX_LEN + NAME_LEN + 2];
    int files = 0;
    for (size_t at = 0; at + BLOCK <= n && d[at];) {
        const unsigned char *h = d + at;
        size_t size = octal(h + SIZE_AT, 12);
        at += BLOCK;
        if (size > n - at)
            return -1;
        if (h[TYPE_AT] == '0' || !h[TYPE_AT]) {
            snprintf(name, sizeof name, "%.*s%s%.*s", PREFIX_LEN, (const char *)h + PREFIX_AT, h[PREFIX_AT] ? "/" : "",
                     NAME_LEN, (const char *)h + NAME_AT);
            if (fn(ctx, name, d + at, size, (octal(h + MODE_AT, 8) & ANY_EXECUTE) != 0))
                return -1;
            files++;
        }
        size_t step = (size + BLOCK - 1) / BLOCK * BLOCK;
        if (step > n - at)
            break;
        at += step;
    }
    return files;
}

int targz_each(const char *path, tar_file_fn fn, void *ctx)
{
    size_t n = 0, plain_n = 0;
    unsigned char *d = read_whole(path, &n);
    size_t at = d ? gzip_body(d, n) : 0;
    int files = -1;
    if (at) {
        const unsigned char *t = d + n - GZIP_TRAILER;
        unsigned want_crc = t[0] | (unsigned)t[1] << 8 | (unsigned)t[2] << 16 | (unsigned)t[3] << 24;
        size_t want = t[4] | (size_t)t[5] << 8 | (size_t)t[6] << 16 | (size_t)t[7] << 24;
        unsigned char *plain = want <= PLAIN_MAX ? tinfl_decompress_mem_to_heap(d + at, n - at - GZIP_TRAILER, &plain_n, 0) : NULL;
        if (plain && plain_n == want && mz_crc32(MZ_CRC32_INIT, plain, plain_n) == want_crc)
            files = each(plain, plain_n, fn, ctx);
        mz_free(plain);
    }
    free(d);
    return files;
}
