#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "compat.h"

#if __has_include("addon_manifest.gen.h")
#include "addon_manifest.gen.h"
#else
#define ADDON_FILES 0
#endif

#include "bootwin.h"
#include "content.h"
#include "content_url.h"
#include "fetch.h"
#include "filecheck.h"
#include "game_hooks.h"
#include "http.h"
#include "patchbuild.h"
#include "rt.h"
#include "ziparc.h"

#define PART          "addon-pack.zip.part"
#define AGENT         "gtracing-pc"
#define ROOT_FOLDER   "add-on/"
#define SHIPPED_FOLDER "add-on/track/"
#define TITLE         "GT Racing: Motor Academy"
#define RETRY_S       (24 * 60 * 60)
#define SPARE_BYTES   (64ull << 20)

#if ADDON_FILES
#define PACK_URL GT_ADDON_PACK_URL
#else
#define ADDON_ROWS(X)
#define ADDON_ID "none"
#define PACK_URL ""
#endif

static const unsigned char ZIP_MAGIC[4] = {0x50, 0x4b, 0x03, 0x04};

typedef struct {
    const char *rel;
    unsigned long long size;
    const char *hex;
} row;

typedef struct {
    const char *rel;
    unsigned long long size;
    u8 sha[CRYPTO_SHA256_LEN];
    int missing;
} entry;

typedef struct {
    entry *e;
    int n, missing;
} table;

#define ROW(rel, size, sha) {rel, size, sha},
static const row ROWS[] = {ADDON_ROWS(ROW) {NULL, 0, NULL}};

static void table_free(table *t)
{
    free(t->e);
    memset(t, 0, sizeof *t);
}

static int row_read(const row *r, entry *e)
{
    e->rel = r->rel;
    e->size = r->size;
    e->missing = 0;
    return r->size && fc_unhex(r->hex, e->sha) && fc_path_ok(r->rel) &&
           !strncmp(r->rel, SHIPPED_FOLDER, strlen(SHIPPED_FOLDER));
}

static int table_load(table *t, const row *rows)
{
    int n = 0;
    memset(t, 0, sizeof *t);
    while (rows[n].rel)
        n++;
    if (!n || !(t->e = malloc((size_t)n * sizeof *t->e)))
        return 0;
    for (int i = 0; i < n; i++)
        t->n += row_read(&rows[i], &t->e[t->n]);
    return t->n;
}

static void count_missing(table *t, filecheck *fc, boot_progress *p)
{
    t->missing = 0;
    for (int i = 0; i < t->n && !p->cancel; i++) {
        boot_text(p, "Checking add-on files (%d of %d)", i + 1, t->n);
        boot_steps(p, (unsigned long long)i * 1024, (unsigned long long)t->n * 1024);
        t->e[i].missing = !fc_is(fc, t->e[i].rel, t->e[i].size, t->e[i].sha);
        t->missing += t->e[i].missing;
    }
}

static const char *pack_url(void)
{
    const char *dev = dev_getenv("GT_ADDON_URL");
    return dev && *dev ? dev : PACK_URL;
}

typedef struct {
    FILE *f;
    Sha256 h;
    unsigned long long n, max;
} out_file;

static int out_write(void *ctx, const void *p, size_t n)
{
    out_file *o = ctx;
    if (n > o->max - o->n || fwrite(p, 1, n, o->f) != n)
        return 1;
    crypto_sha256_update(&o->h, p, n);
    o->n += n;
    return 0;
}

static int pack_find(ziparc *z, const char *rel)
{
    int i = zip_find(z, rel);
    return i >= 0 ? i : zip_find(z, rel + strlen(ROOT_FOLDER));
}

static const char *unpack_one(ziparc *z, filecheck *fc, const entry *e)
{
    char dest[MAX_PATH * 2], part[MAX_PATH * 2 + 8];
    u8 sha[CRYPTO_SHA256_LEN];
    int i = pack_find(z, e->rel);
    if (i < 0)
        return "not in the archive";
    if (zip_size(z, i) != e->size)
        return "the archive's copy has another size";
    fc_full(fc, e->rel, dest, sizeof dest);
    snprintf(part, sizeof part, "%s.part", dest);
    out_file o = {.max = e->size};
    if (!fc_make_dirs(fc->dir, e->rel) || !(o.f = fopen(part, "wb")))
        return "it cannot be saved";
    crypto_sha256_init(&o.h);
    int ok = zip_extract(z, i, out_write, &o);
    ok &= !fclose(o.f);
    crypto_sha256_final(&o.h, sha);
    if (!ok || o.n != e->size || memcmp(sha, e->sha, sizeof sha)) {
        DeleteFileA(part);
        return "it did not pass its check";
    }
    if (!fc_replace(part, dest))
        return "it cannot be put in place";
    fc_note(fc, e->rel, sha);
    return NULL;
}

static int room_for(const char *dir, unsigned long long need)
{
    ULARGE_INTEGER avail;
    return !GetDiskFreeSpaceExA(dir, &avail, NULL, NULL) || avail.QuadPart > need + SPARE_BYTES;
}

static void unpack(filecheck *fc, table *t, ziparc *z, boot_progress *p)
{
    unsigned long long total = 0, done = 0;
    int fresh = 0, bad = 0;
    for (int i = 0; i < t->n; i++)
        total += t->e[i].missing ? t->e[i].size : 0;
    if (!room_for(fc->dir, total)) {
        rt_log("[content] the disk is too full for the add-on files\n");
        return;
    }
    for (int i = 0; i < t->n && !p->cancel; i++) {
        if (!t->e[i].missing)
            continue;
        boot_text(p, "Installing add-on files (%d of %d)", fresh + bad + 1, t->missing);
        boot_steps(p, done, total);
        done += t->e[i].size;
        const char *why = unpack_one(z, fc, &t->e[i]);
        if (why) {
            rt_log("[content] %s: not installed, %s\n", t->e[i].rel, why);
            bad++;
        } else {
            t->e[i].missing = 0;
            fresh++;
        }
    }
    t->missing = bad;
    rt_log("[content] add-on files: %d installed, %d not installed\n", fresh, bad);
}

typedef struct {
    boot_progress *p;
    volatile LONG got, total, stop;
} watch;

static DWORD WINAPI watch_thread(LPVOID arg)
{
    watch *w = arg;
    while (!w->stop) {
        boot_steps(w->p, (unsigned long long)w->got, (unsigned long long)w->total);
        Sleep(50);
    }
    return 0;
}

static int download(const char *url, const char *part, boot_progress *p)
{
    char why[96];
    watch w = {p, 0, 0, 0};
    fetch_job j = {.agent = AGENT, .magic = ZIP_MAGIC, .magic_n = sizeof ZIP_MAGIC,
                   .got = &w.got, .total = &w.total, .cancel = &p->cancel};
    boot_text(p, "Downloading add-on files");
    boot_steps(p, 0, 0);
    HANDLE t = CreateThread(NULL, 0, watch_thread, &w, 0, NULL);
    int r = fetch_file(url, part, &j);
    InterlockedExchange(&w.stop, 1);
    if (t) {
        WaitForSingleObject(t, INFINITE);
        CloseHandle(t);
    }
    if (r == FETCH_OK)
        rt_log("[content] add-on pack: %ld bytes\n", (long)w.got);
    else
        rt_log("[content] add-on pack not downloaded: %s; the game goes on without it\n",
               fetch_why(&j, r, why, sizeof why));
    return r;
}

static int install(filecheck *fc, table *t, const char *part, boot_progress *p)
{
    int r = download(pack_url(), part, p);
    if (r != FETCH_OK)
        return r;
    ziparc *z = zip_open(part);
    if (z)
        unpack(fc, t, z, p);
    else
        rt_log("[content] the add-on pack is not a usable zip file\n");
    zip_close(z);
    return r;
}

static void check_rows(filecheck *fc, const row *rows, const char *key, boot_progress *p)
{
    char part[MAX_PATH * 2];
    table t;
    fc_full(fc, PART, part, sizeof part);
    DeleteFileA(part);
    if (!table_load(&t, rows)) {
        table_free(&t);
        return;
    }
    count_missing(&t, fc, p);
    rt_log("[content] %d add-on files in this version, %d missing or changed\n", t.n, t.missing);
    long long now = (long long)time(NULL), before = fc_tried(fc, key);
    if (!p->cancel && t.missing && *pack_url()) {
        if (before && now >= before && now - before < RETRY_S) {
            rt_log("[content] tried less than a day ago: not tried again\n");
        } else {
            int r = install(fc, &t, part, p);
            if (r != FETCH_CONNECTION && (t.missing || p->cancel))
                fc_set_tried(fc, key, now);
            DeleteFileA(part);
        }
    }
    table_free(&t);
}

void content_check(filecheck *fc, boot_progress *p)
{
    const char *off = getenv("GT_ADDONS");
    if ((!off || *off != '0') && rt_setting_int("GT_ADDON_DOWNLOAD", 1, 0, 1))
        check_rows(fc, ROWS, ADDON_ID, p);
}

static void boot_work(void *ctx, boot_progress *p)
{
    const char *const *dirs = ctx;
    filecheck fc;
    fc_load(&fc, dirs[1]);
    patch_build(&fc, dirs[0], p);
    content_check(&fc, p);
    fc_save(&fc);
}

void content_boot(const char *app_dir, const char *exe_dir)
{
    const char *dirs[2] = {app_dir, exe_dir};
    boot_run(TITLE, boot_work, dirs);
}

int content_selftest(char *why, size_t len)
{
    static const char page[] =
        "<html><form id=\"download-form\" action=\"https://drive.usercontent.google.com/download\" method=\"get\">"
        "<input type=\"submit\" value=\"go\"/><input type=\"hidden\" name=\"id\" value=\"AB-c_1\">"
        "<input type=\"hidden\" name=\"confirm\" value=\"t\"><input type=\"hidden\" name=\"uuid\" value=\"a/b&amp;\">"
        "</form></html>";
    static const char evil[] =
        "<form action=\"https://evil.example/x.google.com\"><input type=\"hidden\" name=\"id\" value=\"1\"></form>";
    static const row rows[] = {
        {"add-on/track/a.bin", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
        {"add-on/../x.bin", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
        {"patch/x.bin", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
        {"add-on/x.bin", 0, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
        {"add-on/x.bin", 3, "ba78"},
        {"add-on/cars/x.bin", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
        {"add-on/track/../cars/x.bin", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
        {NULL, 0, NULL}};
    static const char *const bad[] = {"", "/a", "a/", "a//b", "../a", "a/../b", "a/./b", "a\\b", "c:a", "a/con", "a/COM1.txt",
                                      "a/b.", "a/b ", "a/\x01", ".a"};
    char url[FETCH_URL_MAX];
    table t;
    if (!patch_selftest(why, len))
        return 0;
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
        if (fc_path_ok(bad[i])) {
            snprintf(why, len, "unsafe path %u accepted", (unsigned)i);
            return 0;
        }
    if (!fc_path_ok("add-on/track/a.bin") || table_load(&t, rows) != 1 || t.e[0].size != 3 ||
        strcmp(t.e[0].rel, "add-on/track/a.bin")) {
        snprintf(why, len, "the list of files was read wrongly");
        return 0;
    }
    table_free(&t);
    if (table_load(&t, ROWS) != ADDON_FILES) {
        snprintf(why, len, "this version's add-on list has an unusable line");
        return 0;
    }
    table_free(&t);
    if (!fetch_drive_url("https://drive.google.com/file/d/AB-c_1/view?usp=drive_link", url, sizeof url) ||
        strcmp(url, "https://drive.usercontent.google.com/download?id=AB-c_1&export=download&confirm=t") ||
        !fetch_drive_url("https://drive.google.com/open?id=Z9", url, sizeof url) ||
        fetch_drive_url("https://example.com/file/d/AB/view", url, sizeof url)) {
        snprintf(why, len, "a share link was read wrongly");
        return 0;
    }
    if (!fetch_form_url(page, url, sizeof url) ||
        strcmp(url, "https://drive.usercontent.google.com/download?id=AB-c_1&confirm=t&uuid=a%2Fb%26") ||
        fetch_form_url(evil, url, sizeof url) || fetch_form_url("<html>", url, sizeof url)) {
        snprintf(why, len, "a confirm page was read wrongly");
        return 0;
    }
    return 1;
}
