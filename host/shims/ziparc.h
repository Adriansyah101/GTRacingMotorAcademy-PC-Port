#ifndef GT_ZIPARC_H
#define GT_ZIPARC_H

#include <stddef.h>
#include <stdint.h>

typedef struct ziparc ziparc;
typedef int (*zip_sink_fn)(void *ctx, const void *p, size_t n);

ziparc *zip_open(const char *path);
void zip_close(ziparc *z);
int zip_count(ziparc *z);
int zip_name(ziparc *z, int i, char *out, size_t n);
int zip_find(ziparc *z, const char *rel);
uint64_t zip_size(ziparc *z, int i);
int zip_extract(ziparc *z, int i, zip_sink_fn sink, void *ctx);

void *zip_inflate(const void *data, size_t n, size_t *out_n);

#endif
