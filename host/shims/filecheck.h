#ifndef GT_FILECHECK_H
#define GT_FILECHECK_H

#include "crypto.h"

typedef struct {
    const char *dir;
    struct fc_item *items;
    int n, cap, dirty;
} filecheck;

void fc_load(filecheck *f, const char *exe_dir);
void fc_save(filecheck *f);
int fc_is(filecheck *f, const char *rel, unsigned long long size, const u8 sha[CRYPTO_SHA256_LEN]);
int fc_known(filecheck *f, const char *rel);
void fc_note(filecheck *f, const char *rel, const u8 sha[CRYPTO_SHA256_LEN]);
long long fc_tried(filecheck *f, const char *key);
void fc_set_tried(filecheck *f, const char *key, long long when);

int fc_path_ok(const char *rel);
void fc_full(const filecheck *f, const char *rel, char *out, size_t n);
int fc_make_dirs(const char *exe_dir, const char *rel);
int fc_hash_file(const char *path, u8 sha[CRYPTO_SHA256_LEN]);
void fc_hex(const u8 sha[CRYPTO_SHA256_LEN], char out[CRYPTO_SHA256_HEX]);
int fc_unhex(const char *hex, u8 sha[CRYPTO_SHA256_LEN]);
int fc_replace(const char *part, const char *dest);

#endif
