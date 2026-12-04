#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "miniz.h"

#include "ziparc.h"

#define NAME_MAX_LEN 512

struct ziparc {
    mz_zip_archive z;
    FILE *f;
};

static size_t zip_read(void *ctx, mz_uint64 at, void *buf, size_t n)
{
    ziparc *a = ctx;
    if (_fseeki64(a->f, (int64_t)at, SEEK_SET))
        return 0;
    return fread(buf, 1, n, a->f);
}

ziparc *zip_open(const char *path)
{
    ziparc *a = calloc(1, sizeof *a);
    if (!a)
        return NULL;
    a->f = fopen(path, "rb");
    if (a->f && !_fseeki64(a->f, 0, SEEK_END)) {
        int64_t size = _ftelli64(a->f);
        a->z.m_pRead = zip_read;
        a->z.m_pIO_opaque = a;
        if (size > 0 && mz_zip_reader_init(&a->z, (mz_uint64)size, 0))
            return a;
    }
    if (a->f)
        fclose(a->f);
    free(a);
    return NULL;
}

void zip_close(ziparc *a)
{
    if (!a)
        return;
    mz_zip_reader_end(&a->z);
    fclose(a->f);
    free(a);
}

int zip_count(ziparc *a) { return (int)mz_zip_reader_get_num_files(&a->z); }

int zip_name(ziparc *a, int i, char *out, size_t n)
{
    out[0] = 0;
    if (mz_zip_reader_is_file_a_directory(&a->z, (mz_uint)i))
        return 0;
    mz_uint need = mz_zip_reader_get_filename(&a->z, (mz_uint)i, NULL, 0);
    if (!need || need > n)
        return 0;
    mz_zip_reader_get_filename(&a->z, (mz_uint)i, out, (mz_uint)n);
    for (char *p = out; *p; p++)
        if (*p == '\\')
            *p = '/';
    return 1;
}

int zip_find(ziparc *a, const char *rel)
{
    char name[NAME_MAX_LEN];
    size_t rl = strlen(rel);
    int inside = -1;
    for (int i = 0; i < zip_count(a); i++) {
        if (!zip_name(a, i, name, sizeof name))
            continue;
        if (!strcmp(name, rel))
            return i;
        size_t nl = strlen(name);
        if (inside < 0 && nl > rl && name[nl - rl - 1] == '/' && !strcmp(name + nl - rl, rel))
            inside = i;
    }
    return inside;
}

uint64_t zip_size(ziparc *a, int i)
{
    mz_zip_archive_file_stat st;
    return mz_zip_reader_file_stat(&a->z, (mz_uint)i, &st) ? st.m_uncomp_size : 0;
}

typedef struct { zip_sink_fn sink; void *ctx; } sink_ctx;

static size_t zip_write(void *ctx, mz_uint64 at, const void *p, size_t n)
{
    sink_ctx *s = ctx;
    (void)at;
    return s->sink(s->ctx, p, n) ? 0 : n;
}

int zip_extract(ziparc *a, int i, zip_sink_fn sink, void *ctx)
{
    sink_ctx s = {sink, ctx};
    return mz_zip_reader_extract_to_callback(&a->z, (mz_uint)i, zip_write, &s, 0) != 0;
}

void *zip_inflate(const void *data, size_t n, size_t *out_n)
{
    return tinfl_decompress_mem_to_heap(data, n, out_n, TINFL_FLAG_PARSE_ZLIB_HEADER);
}
