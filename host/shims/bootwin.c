#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <SDL3/SDL.h>
#include "compat.h"

#include "bootwin.h"
#include "rt.h"

#define SHOW_AFTER_MS 350
#define FRAME_MS      30
#define WIN_W         520
#define WIN_H         120
#define EDGE          20
#define TEXT_SCALE    1.5f
#define TEXT_Y        24
#define BAR_Y         66
#define BAR_H         22
#define KB            1024

typedef struct {
    void (*work)(void *, boot_progress *);
    void *ctx;
    boot_progress *p;
    volatile LONG done;
} job;

static CRITICAL_SECTION text_lock;

void boot_text(boot_progress *p, const char *fmt, ...)
{
    char t[BOOT_TEXT];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(t, sizeof t, fmt, ap);
    va_end(ap);
    EnterCriticalSection(&text_lock);
    memcpy(p->text, t, sizeof t);
    LeaveCriticalSection(&text_lock);
    InterlockedIncrement(&p->text_seq);
}

void boot_steps(boot_progress *p, unsigned long long done, unsigned long long total)
{
    InterlockedExchange(&p->total_kb, (LONG)(total / KB));
    InterlockedExchange(&p->done_kb, (LONG)(done / KB));
}

static DWORD WINAPI worker(LPVOID arg)
{
    job *j = arg;
    j->work(j->ctx, j->p);
    InterlockedExchange(&j->done, 1);
    return 0;
}

static void draw(SDL_Window *w, SDL_Renderer *r, boot_progress *p)
{
    char t[BOOT_TEXT];
    EnterCriticalSection(&text_lock);
    memcpy(t, p->text, sizeof t);
    LeaveCriticalSection(&text_lock);
    float total = (float)p->total_kb, part = total > 0 ? (float)p->done_kb / total : 0;
    if (part > 1)
        part = 1;
    SDL_SetRenderDrawColor(r, 0x18, 0x1a, 0x20, 0xff);
    SDL_RenderClear(r);
    SDL_SetRenderScale(r, TEXT_SCALE, TEXT_SCALE);
    SDL_SetRenderDrawColor(r, 0xf0, 0xf0, 0xf0, 0xff);
    SDL_RenderDebugText(r, EDGE / TEXT_SCALE, TEXT_Y / TEXT_SCALE, t);
    SDL_SetRenderScale(r, 1, 1);
    SDL_FRect bar = {EDGE, BAR_Y, WIN_W - 2 * EDGE, BAR_H};
    SDL_SetRenderDrawColor(r, 0x3a, 0x3e, 0x48, 0xff);
    SDL_RenderFillRect(r, &bar);
    bar.w *= part;
    SDL_SetRenderDrawColor(r, 0xe8, 0xa0, 0x1e, 0xff);
    SDL_RenderFillRect(r, &bar);
    SDL_RenderPresent(r);
    SDL_UpdateWindowSurface(w);
}

static void show(const char *title, job *j)
{
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
        return;
    SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
    SDL_Window *w = SDL_CreateWindow(title, WIN_W, WIN_H, 0);
    SDL_Surface *s = w ? SDL_GetWindowSurface(w) : NULL;
    SDL_Renderer *r = s ? SDL_CreateSoftwareRenderer(s) : NULL;
    while (!j->done) {
        SDL_Event e;
        while (SDL_PollEvent(&e))
            if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
                InterlockedExchange(&j->p->cancel, 1);
        if (r)
            draw(w, r, j->p);
        SDL_Delay(FRAME_MS);
    }
    if (r)
        SDL_DestroyRenderer(r);
    if (w)
        SDL_DestroyWindow(w);
    SDL_ResetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

void boot_run(const char *title, void (*work)(void *, boot_progress *), void *ctx)
{
    boot_progress p;
    memset(&p, 0, sizeof p);
    job j = {work, ctx, &p, 0};
    InitializeCriticalSection(&text_lock);
    HANDLE t = CreateThread(NULL, 0, worker, &j, 0, NULL);
    if (!t) {
        work(ctx, &p);
    } else {
        if (WaitForSingleObject(t, SHOW_AFTER_MS) == WAIT_TIMEOUT)
            show(title, &j);
        WaitForSingleObject(t, INFINITE);
        CloseHandle(t);
    }
    DeleteCriticalSection(&text_lock);
}
