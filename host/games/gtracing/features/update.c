#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#include "compat.h"

#include "bootwin.h"
#include "features.h"
#include "fetch.h"
#include "filecheck.h"
#include "game_hooks.h"
#include "http.h"
#include "rt.h"
#include "update.h"
#include "version.h"

#define GITHUB_API      "https://api.github.com/repos/" GT_REPO "/releases/latest"
#define DOWNLOAD_PREFIX "https://github.com/" GT_REPO "/releases/download/"
#define AGENT           "gtracing-pc/" GT_VERSION
#define TITLE           "GT Racing PC Port Update"
#ifdef _WIN32
#define ASSET_SUFFIX    "-Windows-x86.zip"
static const unsigned char MAGIC[] = {'P', 'K', 3, 4};
#else
#define ASSET_SUFFIX    "-Linux-x86.tar.gz"
static const unsigned char MAGIC[] = {0x1f, 0x8b};
#endif

#define CHECK_MS        4000
#define CHECK_BODY_MAX  (1 << 20)
#define TEXT_EXTRA      256
#define WHY_CAP         128

enum { BUTTON_LATER, BUTTON_NOW };

typedef struct {
    const char *dir;
    update_release release;
    char why[WHY_CAP];
    int found, ready, stopped;
} update_job;

static const char *check_url(void)
{
    return GT_DEV ? dev_getenv("GT_UPDATE_URL") : GITHUB_API;
}

static int trusted(const char *url)
{
    return GT_DEV || !strncmp(url, DOWNLOAD_PREFIX, strlen(DOWNLOAD_PREFIX));
}

static void check(void *ctx, boot_progress *p)
{
    update_job *u = ctx;
    const http_options o = {AGENT, NULL, CHECK_MS, CHECK_MS, 1};
    http_body b = {.max = CHECK_BODY_MAX, .cancel = &p->cancel};
    boot_text(p, "Checking for updates");
    int status = http_load() ? http_do("GET", check_url(), NULL, &b, &o) : HTTP_FAILED;
    if (status == HTTP_OK && b.buf)
        u->found = update_parse(b.buf, ASSET_SUFFIX, &u->release) && update_newer(u->release.tag, GT_VERSION) &&
                   trusted(u->release.url);
    free(b.buf);
    if (status == HTTP_OK)
        rt_log("[update] this is " GT_VERSION ", the latest release is %s: %s\n",
               u->release.tag[0] ? u->release.tag : "unknown", u->found ? "update offered" : "nothing to do");
    else
        rt_log("[update] no answer about the latest release (%d)\n", status);
}

static int wanted(const update_job *u)
{
    static const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, BUTTON_LATER, "Later"},
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, BUTTON_NOW, "Update Now"},
    };
    char text[UPDATE_NOTES_BUF + TEXT_EXTRA];
    int button = BUTTON_LATER;
    snprintf(text, sizeof text,
             "A newer version of this port is available.\n\n"
             "Current version: " GT_VERSION "\nNew version: %s\n\nWhat's New:\n%s\n\n"
             "Download and install the update now?", u->release.tag, u->release.notes);
    const char *answer = dev_getenv("GT_UPDATE_ANSWER");
    if (answer && *answer) {
        rt_log("[update] prompt, answered by the test:\n%s\n", text);
        return *answer == '1';
    }
    const SDL_MessageBoxData box = {SDL_MESSAGEBOX_INFORMATION, NULL, TITLE, text, sizeof buttons / sizeof *buttons,
                                    buttons, NULL};
    if (!SDL_ShowMessageBox(&box, &button))
        rt_log("[update] the message box could not be shown (%s)\n", SDL_GetError());
    rt_log("[update] %s\n", button == BUTTON_NOW ? "Update Now" : "Later");
    return button == BUTTON_NOW;
}

static int archive_ok(const update_release *r, const char *archive, long got)
{
    u8 sha[CRYPTO_SHA256_LEN];
    if (r->size > 0 && got != r->size)
        return 0;
    return !r->has_sha || (fc_hash_file(archive, sha) && !memcmp(sha, r->sha, sizeof sha));
}

static void install(void *ctx, boot_progress *p)
{
    update_job *u = ctx;
    char archive[MAX_PATH * 2], reason[64];
    fetch_job j = {.agent = AGENT, .magic = MAGIC, .magic_n = sizeof MAGIC, .got = &p->done_kb, .total = &p->total_kb,
                   .cancel = &p->cancel};
    boot_text(p, "Downloading version %s", u->release.tag);
    if (!update_paths(u->dir, archive, sizeof archive)) {
        snprintf(u->why, sizeof u->why, "the game's folder cannot be written to");
        return;
    }
    int r = fetch_file(u->release.url, archive, &j);
    long got = p->done_kb;
    rt_log("[update] download: %s, %ld of %ld bytes\n", fetch_why(&j, r, reason, sizeof reason), got, u->release.size);
    u->stopped = r == FETCH_CANCELLED;
    if (r != FETCH_OK) {
        snprintf(u->why, sizeof u->why, "the download failed (%s)", reason);
    } else if (!archive_ok(&u->release, archive, got)) {
        snprintf(u->why, sizeof u->why, "the downloaded file is damaged");
    } else {
        boot_text(p, "Installing version %s", u->release.tag);
        u->ready = update_unpack(u->dir, archive);
        if (!u->ready)
            snprintf(u->why, sizeof u->why, "the archive could not be unpacked");
    }
}

static void not_installed(update_job *u)
{
    char text[WHY_CAP + TEXT_EXTRA];
    update_clean(u->dir);
    if (u->stopped) {
        rt_log("[update] the player closed the download\n");
        return;
    }
    rt_log("[update] not installed: %s\n", u->why);
    snprintf(text, sizeof text, "The update was not installed: %s.\n\nThe game goes on with version " GT_VERSION ".", u->why);
    if (!dev_getenv("GT_UPDATE_ANSWER"))
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, TITLE, text, NULL);
}

void update_boot(const char *exe_dir, int restarted)
{
    static update_job u;
    char program[MAX_PATH];
    GetModuleFileNameA(NULL, program, sizeof program);
    update_clean(exe_dir);
    if (restarted || !check_url() || !*check_url())
        return;
    u.dir = exe_dir;
    boot_run(TITLE, check, &u);
    if (!u.found || !wanted(&u))
        return;
    boot_run(TITLE, install, &u);
    if (u.ready && !update_swap(exe_dir)) {
        u.ready = 0;
        snprintf(u.why, sizeof u.why, "the new files could not be put in place");
    }
    if (!u.ready) {
        not_installed(&u);
        return;
    }
    rt_log("[update] %s is in place: the game starts again\n", u.release.tag);
    gt_ini_forget_env();
    if (relaunch_game(program))
        exit(0);
}

int update_selftest(char *why, size_t len) { return update_text_selftest(why, len); }
