#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "patchbuild.h"
#include "rt.h"
#include "ziparc.h"

#define MAGIC        "GTPD"
#define VERSION      1u
#define HEADER       16
#define NAME_LEN     128
#define OP_BYTES     12
#define PACKED_MAX   (64u << 20)
#define FILE_MAX     (128u << 20)
#define SPARE_BYTES  (32ull << 20)

extern const unsigned char gt_patch_delta[];
extern const size_t gt_patch_delta_n;

typedef struct {
    char name[NAME_LEN];
    u32 src_n, dst_n, ops, literals_n;
    u8 src_sha[CRYPTO_SHA256_LEN], dst_sha[CRYPTO_SHA256_LEN];
    const u8 *op, *literals;
} entry;

static u32 le32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }

static const u8 *entry_read(const u8 *p, const u8 *end, entry *e)
{
    if (end - p < 2)
        return NULL;
    u32 n = (u32)p[0] | (u32)p[1] << 8;
    p += 2;
    if (!n || n >= NAME_LEN || (size_t)(end - p) < n + 16u + 2u * CRYPTO_SHA256_LEN)
        return NULL;
    memcpy(e->name, p, n);
    e->name[n] = 0;
    p += n;
    e->src_n = le32(p);
    memcpy(e->src_sha, p + 4, CRYPTO_SHA256_LEN);
    p += 4 + CRYPTO_SHA256_LEN;
    e->dst_n = le32(p);
    memcpy(e->dst_sha, p + 4, CRYPTO_SHA256_LEN);
    p += 4 + CRYPTO_SHA256_LEN;
    e->ops = le32(p);
    e->literals_n = le32(p + 4);
    p += 8;
    size_t left = (size_t)(end - p);
    if (e->src_n > FILE_MAX || e->dst_n > FILE_MAX || e->ops > left / OP_BYTES ||
        e->literals_n > left - (size_t)e->ops * OP_BYTES)
        return NULL;
    e->op = p;
    e->literals = p + (size_t)e->ops * OP_BYTES;
    return fc_path_ok(e->name) && !strchr(e->name, '/') ? e->literals + e->literals_n : NULL;
}

static int apply(const entry *e, const u8 *src, u8 *dst)
{
    u32 at = 0, lit_at = 0;
    for (u32 i = 0; i < e->ops; i++) {
        u32 lit = le32(e->op + i * OP_BYTES), from = le32(e->op + i * OP_BYTES + 4), n = le32(e->op + i * OP_BYTES + 8);
        if (lit > e->literals_n - lit_at || lit > e->dst_n - at)
            return 0;
        memcpy(dst + at, e->literals + lit_at, lit);
        at += lit;
        lit_at += lit;
        if (from > e->src_n || n > e->src_n - from || n > e->dst_n - at)
            return 0;
        memcpy(dst + at, src + from, n);
        at += n;
    }
    return at == e->dst_n && lit_at == e->literals_n;
}

static u8 *read_exact(const char *path, u32 n)
{
    FILE *f = fopen(path, "rb");
    u8 *d = f ? malloc((size_t)n + 1) : NULL;
    if (d && fread(d, 1, (size_t)n + 1, f) != n) {
        free(d);
        d = NULL;
    }
    if (f)
        fclose(f);
    return d;
}

static int write_all(const char *path, const u8 *d, u32 n)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return 0;
    int ok = fwrite(d, 1, n, f) == n;
    ok &= !fclose(f);
    if (!ok)
        DeleteFileA(path);
    return ok;
}

static const char *build_one(const entry *e, const char *src_path, const char *part)
{
    u8 sha[CRYPTO_SHA256_LEN];
    const char *why = NULL;
    u8 *src = read_exact(src_path, e->src_n), *dst = NULL;
    if (src)
        crypto_sha256(src, e->src_n, sha);
    if (!src || memcmp(sha, e->src_sha, sizeof sha))
        why = "the game's own file is not the version this port knows";
    else if (!(dst = malloc((size_t)e->dst_n + 1)) || !apply(e, src, dst))
        why = "the new file could not be put together";
    else {
        crypto_sha256(dst, e->dst_n, sha);
        if (memcmp(sha, e->dst_sha, sizeof sha))
            why = "the new file did not pass its check";
        else if (!write_all(part, dst, e->dst_n))
            why = "the new file could not be saved";
    }
    free(src);
    free(dst);
    return why;
}

static void keep_foreign(filecheck *fc, const char *rel, const char *dest)
{
    char bak[MAX_PATH * 2];
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (fc_known(fc, rel) || !GetFileAttributesExA(dest, GetFileExInfoStandard, &a) || !(a.nFileSizeLow | a.nFileSizeHigh))
        return;
    if (snprintf(bak, sizeof bak, "%s.bak", dest) < (int)sizeof bak && MoveFileExA(dest, bak, MOVEFILE_REPLACE_EXISTING))
        rt_log("[patch] %s was not made by this version: kept as a .bak file\n", rel);
}

static int room_for(const char *dir, unsigned long long need)
{
    ULARGE_INTEGER avail;
    return !GetDiskFreeSpaceExA(dir, &avail, NULL, NULL) || avail.QuadPart > need + SPARE_BYTES;
}

void patch_build(filecheck *fc, const char *app_dir, boot_progress *p)
{
    if (!rt_setting_int("GT_PC_CONTROLS", 1, 0, 1))
        return;
    size_t n = 0;
    u32 count = gt_patch_delta_n > HEADER ? le32(gt_patch_delta + 8) : 0;
    if (!count || memcmp(gt_patch_delta, MAGIC, 4) || le32(gt_patch_delta + 4) != VERSION)
        return;
    u8 *d = zip_inflate(gt_patch_delta + HEADER, gt_patch_delta_n - HEADER, &n);
    if (!d || n != le32(gt_patch_delta + 12) || n > PACKED_MAX) {
        rt_log("[patch] the built-in menu changes cannot be read\n");
        free(d);
        return;
    }
    unsigned long long total = 0, done = 0;
    u32 bad = 0, fresh = 0, seen = 0;
    const u8 *at = d;
    entry e;
    for (u32 i = 0; i < count && (at = entry_read(at, d + n, &e)); i++, seen++)
        total += e.dst_n;
    if (seen != count) {
        rt_log("[patch] the built-in menu changes are damaged\n");
        free(d);
        return;
    }
    at = d;
    for (u32 i = 0; i < count && !p->cancel; i++) {
        char rel[NAME_LEN + 8], dest[MAX_PATH * 2], part[MAX_PATH * 2 + 8], src[MAX_PATH * 2];
        at = entry_read(at, d + n, &e);
        snprintf(rel, sizeof rel, "patch/%s", e.name);
        boot_text(p, "Preparing the PC menus (%u of %u)", i + 1, count);
        boot_steps(p, done, total);
        done += e.dst_n;
        if (fc_is(fc, rel, e.dst_n, e.dst_sha))
            continue;
        fc_full(fc, rel, dest, sizeof dest);
        snprintf(part, sizeof part, "%s.part", dest);
        if (snprintf(src, sizeof src, "%s" GT_SEP "%s", app_dir, e.name) >= (int)sizeof src)
            continue;
        const char *why = NULL;
        if (!fc_make_dirs(fc->dir, rel))
            why = "the patch folder cannot be made";
        else if (!room_for(fc->dir, e.dst_n))
            why = "the disk is full";
        else {
            why = build_one(&e, src, part);
            if (!why) {
                keep_foreign(fc, rel, dest);
                if (!fc_replace(part, dest))
                    why = "the new file could not be put in place";
            }
        }
        if (why) {
            rt_log("[patch] %s: not made, %s\n", rel, why);
            bad++;
            continue;
        }
        fc_note(fc, rel, e.dst_sha);
        fresh++;
    }
    boot_steps(p, total, total);
    free(d);
    if (fresh || bad)
        rt_log("[patch] PC menu files: %u made from this game, %u not made\n", fresh, bad);
}

int patch_selftest(char *why, size_t len)
{
    static const u8 src[] = "abcdefghij", want[] = "Xcdefab!";
    u8 op[2 * OP_BYTES] = {1, 0, 0, 0, 2, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0};
    u8 tail[3 * OP_BYTES], out[8];
    memcpy(tail, op, sizeof op);
    memset(tail + sizeof op, 0, OP_BYTES);
    tail[sizeof op] = 1;
    entry e = {.src_n = 10, .dst_n = 8, .ops = 3, .literals_n = 2, .op = tail, .literals = (const u8 *)"X!"};
    if (!apply(&e, src, out) || memcmp(out, want, sizeof out)) {
        snprintf(why, len, "a delta gave the wrong bytes");
        return 0;
    }
    tail[4] = 9;
    if (apply(&e, src, out)) {
        snprintf(why, len, "a copy past the end was accepted");
        return 0;
    }
    return 1;
}
