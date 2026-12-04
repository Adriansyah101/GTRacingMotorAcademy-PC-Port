#ifndef GT_TARGZ_H
#define GT_TARGZ_H

#include <stddef.h>

typedef int (*tar_file_fn)(void *ctx, const char *name, const void *data, size_t n, int executable);

int targz_each(const char *path, tar_file_fn fn, void *ctx);

#endif
