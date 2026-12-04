#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "game_hooks.h"
#include "rt.h"

#define TRACK_EXT       ".ba2"
#define HIRES_PART      "HIK0TAEZUK"
#define TRACK_SECTIONS  39
#define TABLE_COUNT     2
#define TABLE_ENTRY     6
#define TABLE_BYTES     (TABLE_COUNT + TRACK_SECTIONS * TABLE_ENTRY)
#define LAST_INDEX      0xffffu
#define HEADER_BYTES    8
#define FILE_ALIGN      32
#define MAX_TRACKS      64
#define NAME_MAX_LEN    64
#define TRACK_NUMBER_MAX 0x7fffffffu

typedef struct {
    int number;
    char name[NAME_MAX_LEN];
} track_slot;

static const char *const PACK_EXT[] = {".ba4", ".ba5"};

static track_slot builtin[MAX_TRACKS], added[MAX_TRACKS];
static int builtin_n = -1, added_n;

static u32 le16(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8; }
static u32 le32(const u8 *p) { return le16(p) | le16(p + 2) << 16; }

static int has_ext(const char *name, const char *ext)
{
    size_t n = strlen(name), e = strlen(ext);
    return n > e && !_stricmp(name + n - e, ext);
}

static long long table_check(const u8 *t, unsigned long long size)
{
    if (size < TABLE_BYTES || size % FILE_ALIGN || le16(t) != TRACK_SECTIONS)
        return -1;
    unsigned long long body = size - TABLE_BYTES, prev = 0;
    for (u32 k = 0; k < TRACK_SECTIONS; k++) {
        const u8 *e = t + TABLE_COUNT + k * TABLE_ENTRY;
        unsigned long long off = le32(e);
        u32 index = le16(e + 4);
        if (off < prev || off > body || index != (k + 1 < TRACK_SECTIONS ? k : LAST_INDEX))
            return -1;
        prev = off;
    }
    unsigned long long head = le32(t + TABLE_COUNT), next = le32(t + TABLE_COUNT + TABLE_ENTRY);
    return next - head >= HEADER_BYTES ? (long long)(TABLE_BYTES + head) : -1;
}

static int header_number(const u8 *h)
{
    u32 number = le32(h), length = le32(h + 4);
    return length && number <= TRACK_NUMBER_MAX ? (int)number : -1;
}

static unsigned long long file_size(FILE *f)
{
    if (fseek(f, 0, SEEK_END))
        return 0;
    long n = ftell(f);
    return n > 0 && !fseek(f, 0, SEEK_SET) ? (unsigned long long)n : 0;
}

static int track_number(const char *path)
{
    u8 t[TABLE_BYTES], h[HEADER_BYTES];
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    unsigned long long size = file_size(f);
    int number = -1;
    if (fread(t, 1, sizeof t, f) == sizeof t) {
        long long at = table_check(t, size);
        if (at >= 0 && !fseek(f, (long)at, SEEK_SET) && fread(h, 1, sizeof h, f) == sizeof h)
            number = header_number(h);
    }
    fclose(f);
    return number;
}

static int pack_ok(const char *dir, const char *stem, const char *part, const char *ext)
{
    char path[MAX_PATH * 2];
    if (snprintf(path, sizeof path, "%s" GT_SEP "%s%s%s", dir, stem, part, ext) >= (int)sizeof path)
        return 0;
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    unsigned long long size = file_size(f);
    fclose(f);
    return size && !(size % FILE_ALIGN);
}

static void builtin_load(const char *bundle)
{
    char pat[MAX_PATH * 2], path[MAX_PATH * 2];
    builtin_n = 0;
    snprintf(pat, sizeof pat, "%s" GT_SEP "*" TRACK_EXT, bundle);
    WIN32_FIND_DATAA d;
    HANDLE h = FindFirstFileA(pat, &d);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        if ((d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !has_ext(d.cFileName, TRACK_EXT) ||
            strlen(d.cFileName) >= NAME_MAX_LEN || builtin_n >= MAX_TRACKS)
            continue;
        if (snprintf(path, sizeof path, "%s" GT_SEP "%s", bundle, d.cFileName) >= (int)sizeof path)
            continue;
        int number = track_number(path);
        if (number < 0)
            continue;
        builtin[builtin_n].number = number;
        snprintf(builtin[builtin_n].name, NAME_MAX_LEN, "%s", d.cFileName);
        builtin_n++;
    } while (FindNextFileA(h, &d));
    FindClose(h);
    rt_log("[addtrack] %d built-in tracks\n", builtin_n);
}

static const char *taken_by(int number, const char *name)
{
    for (int i = 0; i < builtin_n; i++)
        if (builtin[i].number == number && _stricmp(builtin[i].name, name))
            return builtin[i].name;
    for (int i = 0; i < added_n; i++)
        if (added[i].number == number)
            return added[i].name;
    return NULL;
}

int addtrack_accept(const char *bundle, const char *dir, const char *name)
{
    char path[MAX_PATH * 2], stem[NAME_MAX_LEN];
    if (!has_ext(name, TRACK_EXT))
        return 1;
    if (!rt_setting_int("GT_ADDON_TRACKS", 1, 0, 1)) {
        rt_log("[addtrack] %s: add-on tracks are off\n", name);
        return 0;
    }
    if (builtin_n < 0)
        builtin_load(bundle);
    size_t n = strlen(name) - strlen(TRACK_EXT);
    if (n >= sizeof stem || added_n >= MAX_TRACKS ||
        snprintf(path, sizeof path, "%s" GT_SEP "%s", dir, name) >= (int)sizeof path) {
        rt_log("[addtrack] %s: not used, the name is too long or there are too many tracks\n", name);
        return 0;
    }
    memcpy(stem, name, n);
    stem[n] = 0;
    int number = track_number(path);
    if (number < 0) {
        rt_log("[addtrack] %s: not used, not a whole track file\n", name);
        return 0;
    }
    for (size_t i = 0; i < sizeof PACK_EXT / sizeof *PACK_EXT; i++)
        if (!pack_ok(dir, stem, "", PACK_EXT[i]) || !pack_ok(dir, stem, HIRES_PART, PACK_EXT[i])) {
            rt_log("[addtrack] %s: not used, its %s packs are missing or cut\n", name, PACK_EXT[i]);
            return 0;
        }
    const char *other = taken_by(number, name);
    if (other) {
        rt_log("[addtrack] %s: not used, track number %d belongs to %s\n", name, number, other);
        return 0;
    }
    added[added_n].number = number;
    snprintf(added[added_n].name, NAME_MAX_LEN, "%s", name);
    added_n++;
    rt_log("[addtrack] %s: track number %d\n", name, number);
    return 1;
}

static void table_make(u8 *t, u32 count, u32 bad_index, u32 header_len)
{
    memset(t, 0, TABLE_BYTES);
    t[0] = (u8)count;
    t[1] = (u8)(count >> 8);
    for (u32 k = 0; k < TRACK_SECTIONS; k++) {
        u8 *e = t + TABLE_COUNT + k * TABLE_ENTRY;
        u32 off = k ? header_len + (k - 1) * FILE_ALIGN : 0;
        u32 index = k + 1 < TRACK_SECTIONS ? k : LAST_INDEX;
        if (k == bad_index)
            index ^= 1;
        for (int b = 0; b < 4; b++)
            e[b] = (u8)(off >> (8 * b));
        e[4] = (u8)index;
        e[5] = (u8)(index >> 8);
    }
}

int addtrack_selftest(char *why, size_t len)
{
    static const u8 head_ok[HEADER_BYTES] = {20, 0, 0, 0, 0xfd, 0x07, 0, 0};
    static const u8 head_empty[HEADER_BYTES] = {20, 0, 0, 0, 0, 0, 0, 0};
    u8 t[TABLE_BYTES];
    unsigned long long size = 64 * FILE_ALIGN * TRACK_SECTIONS;
    table_make(t, TRACK_SECTIONS, TRACK_SECTIONS, HEADER_BYTES * 4);
    if (table_check(t, size) != TABLE_BYTES || header_number(head_ok) != 20 || header_number(head_empty) >= 0) {
        snprintf(why, len, "a whole track file was refused");
        return 0;
    }
    if (table_check(t, size + 1) >= 0 || table_check(t, TABLE_BYTES - 1) >= 0) {
        snprintf(why, len, "a file whose size is not a multiple of %d bytes was taken", FILE_ALIGN);
        return 0;
    }
    table_make(t, TRACK_SECTIONS - 1, TRACK_SECTIONS, HEADER_BYTES * 4);
    if (table_check(t, size) >= 0) {
        snprintf(why, len, "a file with another section count was taken");
        return 0;
    }
    table_make(t, TRACK_SECTIONS, TRACK_SECTIONS - 1, HEADER_BYTES * 4);
    if (table_check(t, size) >= 0) {
        snprintf(why, len, "a file without the last-section mark was taken");
        return 0;
    }
    table_make(t, TRACK_SECTIONS, TRACK_SECTIONS, HEADER_BYTES / 2);
    if (table_check(t, size) >= 0) {
        snprintf(why, len, "a file with a short header was taken");
        return 0;
    }
    table_make(t, TRACK_SECTIONS, TRACK_SECTIONS, HEADER_BYTES * 4);
    t[TABLE_COUNT + 2 * TABLE_ENTRY] = 0xff;
    t[TABLE_COUNT + 2 * TABLE_ENTRY + 3] = 0x7f;
    if (table_check(t, size) >= 0) {
        snprintf(why, len, "a section past the end of the file was taken");
        return 0;
    }
    if (!has_ext("a.BA2", TRACK_EXT) || has_ext(".ba2x", TRACK_EXT) || has_ext(TRACK_EXT, TRACK_EXT)) {
        snprintf(why, len, "track file names were read wrongly");
        return 0;
    }
    return 1;
}
