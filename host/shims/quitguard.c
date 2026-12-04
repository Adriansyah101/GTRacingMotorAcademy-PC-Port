#include "compat.h"
#ifndef _WIN32
#include <semaphore.h>
#include <signal.h>
#include <unistd.h>
#endif

#include "rt.h"
#include "ui.h"
#include "p2pnet.h"

#ifdef _WIN32
static BOOL WINAPI console_ctrl(DWORD type)
{
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT) {
        rt_log("[exit] Ctrl+C in the console: the game closes\n");
        ui_quit = 1;
        return TRUE;
    }
    rt_log("[exit] the console is closing (event %lu): online room closed first\n", (unsigned long)type);
    p2p_shutdown();
    ui_quit = 1;
    return TRUE;
}

void quit_guard_install(void) { SetConsoleCtrlHandler(console_ctrl, TRUE); }
#else
static sem_t quit_sem;
static volatile sig_atomic_t quit_signals, quit_sig;

static void on_quit_signal(int sig)
{
    if (quit_signals++)
        _exit(128 + sig);
    quit_sig = sig;
    ui_quit = 1;
    sem_post(&quit_sem);
}

static void *quit_main(void *arg)
{
    (void)arg;
    while (sem_wait(&quit_sem) && errno == EINTR)
        ;
    rt_log("[exit] signal %d: online room closed first, then the game closes\n", (int)quit_sig);
    p2p_shutdown();
    return NULL;
}

void quit_guard_install(void)
{
    pthread_t t;
    if (sem_init(&quit_sem, 0, 0) || pthread_create(&t, NULL, quit_main, NULL))
        return;
    pthread_detach(t);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_quit_signal;
    sigemptyset(&sa.sa_mask);
    static const int sigs[] = {SIGINT, SIGTERM, SIGHUP};
    for (size_t i = 0; i < sizeof sigs / sizeof *sigs; i++)
        sigaction(sigs[i], &sa, NULL);
}
#endif
