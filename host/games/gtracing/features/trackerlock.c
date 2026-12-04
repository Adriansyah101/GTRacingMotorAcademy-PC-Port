#include "compat.h"

#include "rt.h"
#include "features.h"
#include "game.h"

#define WAIT_MS 3000
#define STEP_MS 1

void __real_F_3a2640(CPU *c);
void __real_F_3a4294(CPU *c);
void __real_F_3a4c54(CPU *c);

static volatile LONG owner;
static int depth;

static void enter(void)
{
    LONG me = (LONG)GetCurrentThreadId();
    if (owner == me) {
        depth++;
        return;
    }
    for (int waited = 0; waited < WAIT_MS; waited += STEP_MS) {
        if (!InterlockedCompareExchange(&owner, me, 0)) {
            depth = 1;
            return;
        }
        Sleep(STEP_MS);
    }
    rt_log("[tracker] the event file stayed busy for %d ms\n", WAIT_MS);
    InterlockedExchange(&owner, me);
    depth = 1;
}

static void leave(void)
{
    if (owner == (LONG)GetCurrentThreadId() && --depth <= 0) InterlockedExchange(&owner, 0);
}

static void locked(CPU *c, void (*fn)(CPU *))
{
    enter();
    fn(c);
    leave();
}

void __wrap_F_3a2640(CPU *c) { locked(c, __real_F_3a2640); }
void __wrap_F_3a4294(CPU *c) { locked(c, __real_F_3a4294); }
void __wrap_F_3a4c54(CPU *c) { locked(c, __real_F_3a4c54); }
