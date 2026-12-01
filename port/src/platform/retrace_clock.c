/*
 * The retrace clock: raises the retraces in real time on a thread of its
 * own.
 */

#include "retrace_clock.h"

#include <SDL3/SDL_assert.h>
#include <SDL3/SDL_mutex.h>
#include <SDL3/SDL_thread.h>
#include <SDL3/SDL_timer.h>

static RetraceHooks f_Hooks;
static Uint64 f_PeriodNs;
static long f_RetraceLimit;
static long f_GameFrameLimit;
static SDL_Thread *f_Thread;

// The lock guards the rest, and the condition tells of each change to them
static SDL_Mutex *f_Lock;
static SDL_Condition *f_Changed;
static long f_RaisedCount;
static const void *f_Shown; // The newest retrace's framebuffer
static bool f_IsRaising; // Between deciding to raise a retrace and its end
static bool f_IsPaused;
static bool f_IsStopping;
static bool f_HasFinished;

Uint64 FindNextRetraceTime(Uint64 dueNs, Uint64 nowNs, Uint64 periodNs) {
    const Uint64 nextNs = dueNs + periodNs;

    if (nowNs > nextNs && nowNs - nextNs > periodNs * RETRACE_MAX_LATE_PERIODS) {
        return nowNs;
    }

    return nextNs;
}

// Whether the retraces raised, or the game's frame, have reached a limit
static bool HasReachedLimit(long raisedCount, long gameFrame) {
    return (f_RetraceLimit != 0 && raisedCount >= f_RetraceLimit) ||
        (f_GameFrameLimit != 0 && gameFrame >= f_GameFrameLimit);
}

// Waits, with the lock held, while the clock is paused and not stopping.
// Tells whether it waited, so that the clock's time starts afresh.
static bool WaitWhilePaused(void) {
    bool hasWaited = false;

    while (f_IsPaused && !f_IsStopping) {
        SDL_WaitCondition(f_Changed, f_Lock);
        hasWaited = true;
    }

    return hasWaited;
}

// Raises one retrace and makes it the newest, with the lock not held, and
// tells whether it reached a limit
static bool RaiseRetrace(StallWatch *watch, Uint64 *nowNs) {
    const void *shown = f_Hooks.raise();
    long gameFrame;
    long raisedCount;
    bool isLimit;

    *nowNs = SDL_GetTicksNS();
    gameFrame = f_Hooks.countGameFrames();
    SDL_LockMutex(f_Lock);
    f_Shown = shown;
    f_RaisedCount++;
    raisedCount = f_RaisedCount;
    isLimit = HasReachedLimit(raisedCount, gameFrame);
    f_HasFinished = isLimit;
    f_IsRaising = false;
    SDL_BroadcastCondition(f_Changed);
    SDL_UnlockMutex(f_Lock);

    f_Hooks.reportStalls(WatchRetrace(watch, *nowNs, gameFrame), raisedCount, gameFrame);
    return isLimit;
}

static int SDLCALL RunRetraceClock(void *unused) {
    StallWatch watch;
    Uint64 dueNs = 0;
    Uint64 nowNs;
    bool isAfresh = true;

    (void)unused;
    SDL_LockMutex(f_Lock);
    while (!f_IsStopping) {
        if (WaitWhilePaused()) {
            isAfresh = true;
            continue;
        }

        f_IsRaising = true;
        SDL_UnlockMutex(f_Lock);
        if (isAfresh) {
            dueNs = SDL_GetTicksNS();
            StartStallWatch(&watch, dueNs, f_Hooks.countGameFrames());
            isAfresh = false;
        }

        if (RaiseRetrace(&watch, &nowNs)) {
            SDL_LockMutex(f_Lock);
            break;
        }

        dueNs = FindNextRetraceTime(dueNs, nowNs, f_PeriodNs);
        if (nowNs < dueNs) {
            SDL_DelayPrecise(dueNs - nowNs);
        }

        SDL_LockMutex(f_Lock);
    }

    SDL_UnlockMutex(f_Lock);
    return 0;
}

bool StartRetraceClock(
    const RetraceHooks *hooks,
    Uint64 periodNs,
    long retraceLimit,
    long gameFrameLimit
) {
    SDL_assert(f_Thread == NULL && hooks != NULL && periodNs != 0);
    f_Hooks = *hooks;
    f_PeriodNs = periodNs;
    f_RetraceLimit = retraceLimit;
    f_GameFrameLimit = gameFrameLimit;
    f_RaisedCount = 0;
    f_Shown = NULL;
    f_IsRaising = false;
    f_IsPaused = false;
    f_IsStopping = false;
    f_HasFinished = false;
    f_Lock = SDL_CreateMutex();
    f_Changed = SDL_CreateCondition();
    if (f_Lock != NULL && f_Changed != NULL) {
        f_Thread = SDL_CreateThread(RunRetraceClock, "retraces", NULL);
    }

    if (f_Thread == NULL) {
        SDL_DestroyCondition(f_Changed);
        SDL_DestroyMutex(f_Lock);
        f_Changed = NULL;
        f_Lock = NULL;
        return false;
    }

    return true;
}

bool AwaitNewRetrace(long *seenCount, const void **shown, Uint64 timeoutNs) {
    const Uint64 deadlineNs = SDL_GetTicksNS() + timeoutNs;
    bool isNew;

    SDL_LockMutex(f_Lock);
    while (f_RaisedCount <= *seenCount && !f_IsStopping && !f_HasFinished) {
        const Uint64 nowNs = SDL_GetTicksNS();

        if (nowNs >= deadlineNs) {
            break;
        }

        (void)SDL_WaitConditionTimeout(
            f_Changed,
            f_Lock,
            (Sint32)SDL_NS_TO_MS(deadlineNs - nowNs + SDL_NS_PER_MS - 1)
        );
    }

    isNew = f_RaisedCount > *seenCount;
    if (isNew) {
        *seenCount = f_RaisedCount;
        *shown = f_Shown;
    }

    SDL_UnlockMutex(f_Lock);
    return isNew;
}

const void *ReadNewestRetraceFramebuffer(void) {
    const void *shown;

    SDL_LockMutex(f_Lock);
    shown = f_Shown;
    SDL_UnlockMutex(f_Lock);
    return shown;
}

void PauseRetraceClock(void) {
    SDL_LockMutex(f_Lock);
    f_IsPaused = true;
    while (f_IsRaising) {
        SDL_WaitCondition(f_Changed, f_Lock);
    }

    SDL_UnlockMutex(f_Lock);
}

void ResumeRetraceClock(void) {
    SDL_LockMutex(f_Lock);
    f_IsPaused = false;
    SDL_BroadcastCondition(f_Changed);
    SDL_UnlockMutex(f_Lock);
}

bool HasRetraceClockFinished(void) {
    bool hasFinished;

    SDL_LockMutex(f_Lock);
    hasFinished = f_HasFinished;
    SDL_UnlockMutex(f_Lock);
    return hasFinished;
}

long StopRetraceClock(const void **shown) {
    long raisedCount;

    SDL_assert(f_Thread != NULL);
    SDL_LockMutex(f_Lock);
    f_IsStopping = true;
    SDL_BroadcastCondition(f_Changed);
    SDL_UnlockMutex(f_Lock);
    SDL_WaitThread(f_Thread, NULL);
    f_Thread = NULL;

    raisedCount = f_RaisedCount;
    *shown = f_Shown;
    SDL_DestroyCondition(f_Changed);
    SDL_DestroyMutex(f_Lock);
    f_Changed = NULL;
    f_Lock = NULL;
    return raisedCount;
}
