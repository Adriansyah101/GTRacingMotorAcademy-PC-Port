#ifndef GT_UPDATE_H
#define GT_UPDATE_H

#include <stddef.h>

#include "crypto.h"

#define UPDATE_TAG_MAX   32
#define UPDATE_NOTES_MAX 1200
#define UPDATE_NOTES_BUF (UPDATE_NOTES_MAX * 2)
#define UPDATE_URL_MAX   512

typedef struct {
    char tag[UPDATE_TAG_MAX];
    char notes[UPDATE_NOTES_BUF];
    char url[UPDATE_URL_MAX];
    long size;
    int has_sha;
    u8 sha[CRYPTO_SHA256_LEN];
} update_release;

int update_newer(const char *tag, const char *than);
void update_notes(const char *markdown, char *out, size_t n);
int update_parse(const char *json, const char *asset_suffix, update_release *r);
int update_file_wanted(const char *rel);

int update_unpack(const char *exe_dir, const char *archive);
int update_swap(const char *exe_dir);
void update_clean(const char *exe_dir);
int update_paths(const char *exe_dir, char *archive, size_t n);

int update_text_selftest(char *why, size_t len);

#endif
