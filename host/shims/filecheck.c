#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "filecheck.h"
#include "rt.h"

#define STATE_FILE "content.state"
#define LINE_LEN 1024
#define READ_CHUNK (256 * 1024)
#define REL_MAX 200
#define TRIED '!'

typedef struct fc_item {
    char rel[REL_MAX + 1];
    unsigned long long size, when;
    u8 sha[CRYPTO_SHA256_LEN];
} fc_item;

void fc_hex(const u8 sha[CRYPTO_SHA256_LEN], char out[CRYPTO_SHA256_HEX])
{
    for (int i = 0; i < CRYPTO_SHA256_LEN; i++)
        snprintf(out + 2 * i, 3, "%02x", sha[i]);
}

static int nibble(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

int fc_unhex(const char *hex, u8 sha[CRYPTO_SHA256_LEN])
{
    for (int i = 0; i < CRYPTO_SHA256_LEN; i++) {
        int a = nibble(hex[2 * i]), b = a < 0 ? -1 : nibble(hex[2 * i + 1]);
        if (b < 0)
            return 0;
        sha[i] = (u8)(a << 4 | b);
    }
    return hex[2 * CRYPTO_SHA256_LEN] == 0;
}

static int reserved(const char *p, size_t n)
{
    static const char *const names[] = {"con", "prn", "aux", "nul", "com", "lpt"};
    size_t stem = strcspn(p, ".");
    if (stem > n)
        stem = n;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        int port = i >= 4;
        if (stem == (port ? 4u : 3u) && !_strnicmp(p, names[i], 3) && (!port || (p[3] >= '0' && p[3] <= '9')))
            return 1;
    }
    return 0;
}

int fc_path_ok(const char *rel)
{
    size_t len = strlen(rel);
    if (!len || len > REL_MAX)
        return 0;
    for (const char *p = rel; *p; p++)
        if ((unsigned char)*p < ' ' || (unsigned char)*p >= 0x7f || strchr("\\:*?\"<>|", *p))
            return 0;
    for (const char *p = rel;;) {
        size_t n = strcspn(p, "/");
        if (!n || p[0] == '.' || p[n - 1] == '.' || p[n - 1] == ' ' || reserved(p, n))
            return 0;
        if (!p[n])
            return 1;
        p += n + 1;
    }
}

void fc_full(const filecheck *f, const char *rel, char *out, size_t n)
{
    snprintf(out, n, "%s" GT_SEP "%s", f->dir, rel);
    for (char *p = out + strlen(f->dir); p < out + strlen(out); p++)
        if (*p == '/')
            *p = GT_SEPC;
}

int fc_make_dirs(const char *exe_dir, const char *rel)
{
    char p[MAX_PATH * 2];
    size_t base = strlen(exe_dir) + 1;
    if (snprintf(p, sizeof p, "%s" GT_SEP "%s", exe_dir, rel) >= (int)sizeof p)
        return 0;
    for (char *s = p + base; *s; s++)
        if (*s == '/') {
            *s = 0;
            if (!CreateDirectoryA(p, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
                return 0;
            *s = GT_SEPC;
        }
    return 1;
}

int fc_hash_file(const char *path, u8 sha[CRYPTO_SHA256_LEN])
{
    FILE *f = fopen(path, "rb");
    u8 *buf = f ? malloc(READ_CHUNK) : NULL;
    int ok = 0;
    if (buf) {
        Sha256 h;
        size_t n;
        crypto_sha256_init(&h);
        while ((n = fread(buf, 1, READ_CHUNK, f)) > 0)
            crypto_sha256_update(&h, buf, n);
        ok = !ferror(f);
        crypto_sha256_final(&h, sha);
    }
    free(buf);
    if (f)
        fclose(f);
    return ok;
}

int fc_replace(const char *part, const char *dest)
{
    if (MoveFileExA(part, dest, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return 1;
    DeleteFileA(part);
    return 0;
}

static int stamp(const filecheck *f, const char *rel, unsigned long long *size, unsigned long long *when)
{
    char p[MAX_PATH * 2];
    WIN32_FILE_ATTRIBUTE_DATA a;
    fc_full(f, rel, p, sizeof p);
    if (!GetFileAttributesExA(p, GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return 0;
    *size = (unsigned long long)a.nFileSizeHigh << 32 | a.nFileSizeLow;
    *when = (unsigned long long)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
    return 1;
}

static fc_item *find(filecheck *f, const char *rel)
{
    for (int i = 0; i < f->n; i++)
        if (!strcmp(f->items[i].rel, rel))
            return &f->items[i];
    return NULL;
}

static fc_item *put(filecheck *f, const char *rel)
{
    fc_item *t = find(f, rel);
    if (t)
        return t;
    if (f->n == f->cap) {
        int cap = f->cap ? f->cap * 2 : 64;
        fc_item *g = realloc(f->items, (size_t)cap * sizeof *g);
        if (!g)
            return NULL;
        f->items = g;
        f->cap = cap;
    }
    t = &f->items[f->n++];
    memset(t, 0, sizeof *t);
    snprintf(t->rel, sizeof t->rel, "%s", rel);
    return t;
}

void fc_load(filecheck *f, const char *exe_dir)
{
    char p[MAX_PATH * 2], line[LINE_LEN], rel[REL_MAX + 1], hex[CRYPTO_SHA256_HEX];
    memset(f, 0, sizeof *f);
    f->dir = exe_dir;
    fc_full(f, STATE_FILE, p, sizeof p);
    FILE *fp = fopen(p, "r");
    if (!fp)
        return;
    while (fgets(line, sizeof line, fp)) {
        unsigned long long size, when;
        u8 sha[CRYPTO_SHA256_LEN];
        if (sscanf(line, "%200[^|]|%llu|%llu|%64s", rel, &size, &when, hex) != 4 || !fc_unhex(hex, sha))
            continue;
        fc_item *t = put(f, rel);
        if (!t)
            break;
        t->size = size;
        t->when = when;
        memcpy(t->sha, sha, sizeof sha);
    }
    fclose(fp);
}

void fc_save(filecheck *f)
{
    char p[MAX_PATH * 2], hex[CRYPTO_SHA256_HEX];
    if (f->dirty) {
        fc_full(f, STATE_FILE, p, sizeof p);
        FILE *fp = fopen(p, "w");
        if (fp) {
            for (int i = 0; i < f->n; i++) {
                fc_hex(f->items[i].sha, hex);
                fprintf(fp, "%s|%llu|%llu|%s\n", f->items[i].rel, f->items[i].size, f->items[i].when, hex);
            }
            fclose(fp);
        }
    }
    free(f->items);
    f->items = NULL;
    f->n = f->cap = f->dirty = 0;
}

void fc_note(filecheck *f, const char *rel, const u8 sha[CRYPTO_SHA256_LEN])
{
    unsigned long long size, when;
    fc_item *t = stamp(f, rel, &size, &when) ? put(f, rel) : NULL;
    if (!t)
        return;
    t->size = size;
    t->when = when;
    memcpy(t->sha, sha, CRYPTO_SHA256_LEN);
    f->dirty = 1;
}

int fc_is(filecheck *f, const char *rel, unsigned long long size, const u8 sha[CRYPTO_SHA256_LEN])
{
    char p[MAX_PATH * 2];
    unsigned long long have, when;
    u8 got[CRYPTO_SHA256_LEN];
    if (!stamp(f, rel, &have, &when) || have != size)
        return 0;
    fc_item *t = find(f, rel);
    if (t && t->size == have && t->when == when)
        return !memcmp(t->sha, sha, CRYPTO_SHA256_LEN);
    fc_full(f, rel, p, sizeof p);
    if (!fc_hash_file(p, got))
        return 0;
    if (memcmp(got, sha, CRYPTO_SHA256_LEN))
        return 0;
    fc_note(f, rel, got);
    return 1;
}

int fc_known(filecheck *f, const char *rel)
{
    unsigned long long size, when;
    fc_item *t = find(f, rel);
    return t && stamp(f, rel, &size, &when) && t->size == size && t->when == when;
}

long long fc_tried(filecheck *f, const char *key)
{
    char k[REL_MAX + 1];
    snprintf(k, sizeof k, "%c%s", TRIED, key);
    fc_item *t = find(f, k);
    return t ? (long long)t->when : 0;
}

void fc_set_tried(filecheck *f, const char *key, long long when)
{
    char k[REL_MAX + 1];
    snprintf(k, sizeof k, "%c%s", TRIED, key);
    fc_item *t = put(f, k);
    if (t) {
        t->when = (unsigned long long)when;
        f->dirty = 1;
    }
}
