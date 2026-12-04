#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"

#include "filecheck.h"
#include "layout.h"
#include "rt.h"
#include "targz.h"
#include "update.h"
#include "ziparc.h"

#define DIR_TEMP    "update.tmp"
#define DIR_NEW     DIR_TEMP "/new"
#define DIR_OLD     DIR_TEMP "/old"
#define ARCHIVE     DIR_TEMP "/update.part"
#define PATH_CAP    (MAX_PATH * 2)
#define FILES_MAX   128
#define REL_CAP     208
#define FILE_LIMIT  (256ull << 20)
#define DEPTH_MAX   8

#ifdef _WIN32
#define PROGRAM     "gtracing.exe"
#else
#define PROGRAM     "gtracing"
#define PROGRAM_MODE 0755
#endif

static char files[FILES_MAX][REL_CAP];
static int n_files;

static void full(const char *exe_dir, const char *folder, const char *rel, char *out, size_t n)
{
    snprintf(out, n, "%s" GT_SEP "%s/%s", exe_dir, folder, rel);
    for (char *p = out + strlen(exe_dir); *p; p++)
        if (*p == '/')
            *p = GT_SEPC;
}

static void home(const char *exe_dir, const char *rel, char *out, size_t n)
{
    filecheck f = {.dir = exe_dir};
    fc_full(&f, rel, out, n);
}

static void remove_tree(const char *dir, int depth)
{
    char p[PATH_CAP + MAX_PATH];
    WIN32_FIND_DATAA d;
    snprintf(p, sizeof p, "%s" GT_SEP "*", dir);
    HANDLE h = depth < DEPTH_MAX ? FindFirstFileA(p, &d) : INVALID_HANDLE_VALUE;
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!strcmp(d.cFileName, ".") || !strcmp(d.cFileName, ".."))
                continue;
            if (snprintf(p, sizeof p, "%s" GT_SEP "%s", dir, d.cFileName) >= (int)sizeof p)
                continue;
            if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                remove_tree(p, depth + 1);
            else
                DeleteFileA(p);
        } while (FindNextFileA(h, &d));
        FindClose(h);
    }
    RemoveDirectoryA(dir);
}

void update_clean(const char *exe_dir)
{
    char p[PATH_CAP];
    home(exe_dir, DIR_TEMP, p, sizeof p);
    if (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES)
        remove_tree(p, 0);
}

int update_paths(const char *exe_dir, char *archive, size_t n)
{
    update_clean(exe_dir);
    home(exe_dir, ARCHIVE, archive, n);
    return fc_make_dirs(exe_dir, ARCHIVE);
}

static const char *inside(const char *name)
{
    const char *rel = strchr(name, '/');
    return rel && rel[1] && rel[strlen(rel) - 1] != '/' ? rel + 1 : NULL;
}

static FILE *begin(const char *exe_dir, const char *rel)
{
    char sub[REL_CAP + 32], p[PATH_CAP];
    if (n_files == FILES_MAX || strlen(rel) >= REL_CAP)
        return NULL;
    snprintf(sub, sizeof sub, DIR_NEW "/%s", rel);
    if (!fc_make_dirs(exe_dir, sub))
        return NULL;
    full(exe_dir, DIR_NEW, rel, p, sizeof p);
    FILE *f = fopen(p, "wb");
    if (f)
        snprintf(files[n_files++], REL_CAP, "%s", rel);
    return f;
}

#ifdef _WIN32
static int to_file(void *ctx, const void *p, size_t n) { return fwrite(p, 1, n, ctx) != n; }

static int unpack_all(const char *exe_dir, const char *archive)
{
    char name[REL_CAP + 64];
    ziparc *z = zip_open(archive);
    int ok = z != NULL;
    for (int i = 0; ok && i < zip_count(z); i++) {
        const char *rel = zip_name(z, i, name, sizeof name) ? inside(name) : NULL;
        if (!rel || !update_file_wanted(rel))
            continue;
        FILE *f = zip_size(z, i) <= FILE_LIMIT ? begin(exe_dir, rel) : NULL;
        ok = f && zip_extract(z, i, to_file, f);
        if (f && fclose(f))
            ok = 0;
    }
    if (z)
        zip_close(z);
    return ok;
}

static void make_program(const char *path) { (void)path; }
#else
static int tar_one(void *ctx, const char *name, const void *data, size_t n, int executable)
{
    const char *rel = inside(name), *exe_dir = ctx;
    (void)executable;
    if (!rel || !update_file_wanted(rel))
        return 0;
    FILE *f = n <= FILE_LIMIT ? begin(exe_dir, rel) : NULL;
    int bad = !f || fwrite(data, 1, n, f) != n;
    if (f && fclose(f))
        bad = 1;
    return bad;
}

static int unpack_all(const char *exe_dir, const char *archive)
{
    return targz_each(archive, tar_one, (void *)exe_dir) > 0;
}

static void make_program(const char *path) { chmod(path, PROGRAM_MODE); }
#endif

static int program_last(void)
{
    for (int i = 0; i < n_files; i++)
        if (!strcmp(files[i], PROGRAM)) {
            char t[REL_CAP];
            memcpy(t, files[i], REL_CAP);
            memcpy(files[i], files[n_files - 1], REL_CAP);
            memcpy(files[n_files - 1], t, REL_CAP);
            return 1;
        }
    return 0;
}

int update_unpack(const char *exe_dir, const char *archive)
{
    n_files = 0;
    int ok = unpack_all(exe_dir, archive) && program_last();
    DeleteFileA(archive);
    rt_log("[update] %d files unpacked%s\n", n_files, ok ? "" : ", but the archive is not complete");
    return ok;
}

static int move_in(const char *exe_dir, const char *rel)
{
    char now[PATH_CAP], old[PATH_CAP], fresh[PATH_CAP], sub[REL_CAP + 32];
    snprintf(sub, sizeof sub, DIR_OLD "/%s", rel);
    home(exe_dir, rel, now, sizeof now);
    full(exe_dir, DIR_OLD, rel, old, sizeof old);
    full(exe_dir, DIR_NEW, rel, fresh, sizeof fresh);
    int had = GetFileAttributesA(now) != INVALID_FILE_ATTRIBUTES;
    if (!fc_make_dirs(exe_dir, rel) || !fc_make_dirs(exe_dir, sub) || (had && !MoveFileExA(now, old, 0)))
        return 0;
    if (!strcmp(rel, PROGRAM))
        make_program(fresh);
    if (MoveFileExA(fresh, now, MOVEFILE_WRITE_THROUGH))
        return 1;
    if (had)
        MoveFileExA(old, now, 0);
    return 0;
}

static void move_back(const char *exe_dir, const char *rel)
{
    char now[PATH_CAP], old[PATH_CAP];
    home(exe_dir, rel, now, sizeof now);
    full(exe_dir, DIR_OLD, rel, old, sizeof old);
    DeleteFileA(now);
    if (GetFileAttributesA(old) != INVALID_FILE_ATTRIBUTES)
        MoveFileExA(old, now, MOVEFILE_REPLACE_EXISTING);
}

int update_swap(const char *exe_dir)
{
    for (int i = 0; i < n_files; i++)
        if (!move_in(exe_dir, files[i])) {
            rt_log("[update] %s could not be replaced (%lu): the old files are put back\n", files[i],
                   (unsigned long)GetLastError());
            while (i--)
                move_back(exe_dir, files[i]);
            return 0;
        }
    rt_log("[update] %d files replaced\n", n_files);
    return n_files > 0;
}
