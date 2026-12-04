#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compat.h"
#ifndef _WIN32
#include <spawn.h>
#endif

#include "features.h"
#include "rt.h"

#ifdef _WIN32
static int start(const char *exe)
{
    char cwd[MAX_PATH];
    STARTUPINFOA si = {.cb = sizeof si};
    PROCESS_INFORMATION pi;
    GetCurrentDirectoryA(sizeof cwd, cwd);
    char *cmd = _strdup(GetCommandLineA());
    int ok = cmd && CreateProcessA(exe, cmd, NULL, NULL, FALSE, 0, NULL, cwd, &si, &pi);
    if (ok) {
        rt_log("[restart] new run %lu, this one ends\n", pi.dwProcessId);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    } else {
        rt_log("[restart] CreateProcess failed (%lu)\n", GetLastError());
    }
    free(cmd);
    return ok;
}
#else
#define LINE_MAX_BYTES 8192
#define ARGS_MAX       64

extern char **environ;

static int start(const char *exe)
{
    static char line[LINE_MAX_BYTES];
    char *argv[ARGS_MAX];
    int argc = 0;
    FILE *f = fopen("/proc/self/cmdline", "rb");
    size_t n = f ? fread(line, 1, sizeof line - 1, f) : 0;
    if (f)
        fclose(f);
    line[n] = 0;
    for (size_t i = 0; i < n && argc < ARGS_MAX - 1; i += strlen(line + i) + 1)
        argv[argc++] = line + i;
    argv[argc] = NULL;
    pid_t child;
    int e = argc ? posix_spawn(&child, exe, NULL, NULL, argv, environ) : ENOENT;
    if (e)
        rt_log("[restart] posix_spawn failed (%d)\n", e);
    else
        rt_log("[restart] new run %d, this one ends\n", (int)child);
    return !e;
}
#endif

int relaunch_game(const char *exe)
{
    char pid[16];
    snprintf(pid, sizeof pid, "%lu", (unsigned long)GetCurrentProcessId());
    _putenv_s("GT_WAIT_PID", pid);
    int ok = start(exe);
    _putenv_s("GT_WAIT_PID", "");
    return ok;
}
