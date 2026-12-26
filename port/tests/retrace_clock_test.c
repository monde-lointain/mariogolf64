/*
 * Tests of the retrace clock, which raises the retraces on a thread of its
 * own, so that the window's thread can wait for the display without
 * holding them up. A fake retrace counts itself and shows one of a few
 * framebuffers in turn; the game's frame is every other retrace.
 *
 * The clock runs in real time, with a period short enough for the tests to
 * be quick, so the counts it reaches are checked against bounds well clear
 * of what a loaded host could take.
 */

#include <SDL3/SDL.h>

#include "retrace_clock.h"
#include "test_support.h"

#define PERIOD_NS (2 * SDL_NS_PER_MS)
// How long the window's thread waits, as for a drawable, in a test
#define WAIT_MS 200
// The fewest retraces that WAIT_MS must see: a quarter of its periods
#define WAIT_RETRACES_MIN ((WAIT_MS * SDL_NS_PER_MS / PERIOD_NS) / 4)
// How long a test waits for what should come at once
#define PROMPT_NS (2 * SDL_NS_PER_SECOND)
#define FRAMEBUFFER_COUNT 3

static int f_Framebuffers[FRAMEBUFFER_COUNT];
static SDL_AtomicInt f_RaisedCount;
static SDL_AtomicInt f_StallReportCount;
static SDL_AtomicInt f_SlowRetrace; // The retrace that takes a stall, or 0
static SDL_AtomicInt f_HeldRetrace; // The retrace held until let go, or 0
static SDL_AtomicInt f_IsHolding; // Whether the held retrace has begun
static SDL_Semaphore *f_HeldRetraceGo;
static SDL_AtomicInt f_HasPaused;

static void *RaiseFakeRetrace(void) {
    int count = SDL_GetAtomicInt(&f_RaisedCount) + 1;

    if (count == SDL_GetAtomicInt(&f_HeldRetrace)) {
        SDL_SetAtomicInt(&f_IsHolding, 1);
        SDL_WaitSemaphore(f_HeldRetraceGo);
    }

    SDL_SetAtomicInt(&f_RaisedCount, count);

    if (count == SDL_GetAtomicInt(&f_SlowRetrace)) {
        SDL_Delay((Uint32)(2 * STALL_THRESHOLD_NS / SDL_NS_PER_MS));
    }

    return &f_Framebuffers[count % FRAMEBUFFER_COUNT];
}

static long CountFakeGameFrames(void) {
    return SDL_GetAtomicInt(&f_RaisedCount) / 2;
}

static void CountStallReports(Stalls stalls, long retraceCount, long gameFrame) {
    (void)retraceCount;
    (void)gameFrame;
    if (stalls.hostNs != 0) {
        SDL_AddAtomicInt(&f_StallReportCount, 1);
    }
}

static const RetraceHooks f_Hooks = {RaiseFakeRetrace, CountFakeGameFrames, CountStallReports};

static bool StartFakeClock(long retraceLimit, long gameFrameLimit) {
    SDL_SetAtomicInt(&f_RaisedCount, 0);
    SDL_SetAtomicInt(&f_StallReportCount, 0);
    SDL_SetAtomicInt(&f_SlowRetrace, 0);
    SDL_SetAtomicInt(&f_HeldRetrace, 0);
    SDL_SetAtomicInt(&f_IsHolding, 0);
    return StartRetraceClock(&f_Hooks, PERIOD_NS, retraceLimit, gameFrameLimit);
}

// Waits up to PROMPT_NS for the clock to finish, telling whether it did
static bool AwaitFinish(void) {
    Uint64 start = SDL_GetTicksNS();

    while (!HasRetraceClockFinished() && SDL_GetTicksNS() - start < PROMPT_NS) {
        SDL_Delay(1);
    }

    return HasRetraceClockFinished();
}

// The next retrace is due a period after the last, even where the clock is
// already past it by up to the limit, so that the clock catches up; past
// it by more, the clock starts afresh from now
static void TestNextRetraceTime(void) {
    const Uint64 due = 1000 * SDL_NS_PER_SECOND;
    const Uint64 next = due + PERIOD_NS;
    const Uint64 lateMax = RETRACE_MAX_LATE_PERIODS * PERIOD_NS;

    EXPECT(FindNextRetraceTime(due, due, PERIOD_NS) == next);
    EXPECT(FindNextRetraceTime(due, next, PERIOD_NS) == next);
    EXPECT(FindNextRetraceTime(due, next + lateMax, PERIOD_NS) == next);
    EXPECT(FindNextRetraceTime(due, next + lateMax + 1, PERIOD_NS) == next + lateMax + 1);
}

// While the window's thread waits, as for a drawable, the retraces carry on
// at their pace, and its next wait gives the newest of them
static void TestRetracesGoOnWhileWindowWaits(void) {
    const void *shown = NULL;
    long seen = 0;
    long raised;

    EXPECT(StartFakeClock(0, 0));
    SDL_Delay(WAIT_MS);
    EXPECT(AwaitNewRetrace(&seen, &shown, PROMPT_NS));
    raised = SDL_GetAtomicInt(&f_RaisedCount);
    EXPECT(seen >= WAIT_RETRACES_MIN);
    EXPECT(seen <= raised);
    EXPECT(shown == &f_Framebuffers[seen % FRAMEBUFFER_COUNT]);
    (void)StopRetraceClock(&shown);
}

// Each wait gives a retrace after the last one seen, never the same twice
static void TestEachWaitGivesNewerRetrace(void) {
    const void *shown = NULL;
    long seen = 0;
    long last = 0;
    int i;

    EXPECT(StartFakeClock(0, 0));
    for (i = 0; i < 10; i++) {
        EXPECT(AwaitNewRetrace(&seen, &shown, PROMPT_NS));
        EXPECT(seen > last);
        last = seen;
    }

    (void)StopRetraceClock(&shown);
}

// A paused clock raises nothing, so a wait times out; resumed, it goes on
static void TestPauseHoldsRetraces(void) {
    const void *shown = NULL;
    long seen = 0;
    long paused;
    Uint64 start;

    EXPECT(StartFakeClock(0, 0));
    EXPECT(AwaitNewRetrace(&seen, &shown, PROMPT_NS));
    PauseRetraceClock();
    paused = SDL_GetAtomicInt(&f_RaisedCount);
    seen = paused;
    start = SDL_GetTicksNS();
    EXPECT(!AwaitNewRetrace(&seen, &shown, WAIT_MS * SDL_NS_PER_MS));
    EXPECT(SDL_GetTicksNS() - start >= WAIT_MS * SDL_NS_PER_MS);
    EXPECT(SDL_GetAtomicInt(&f_RaisedCount) == paused);
    EXPECT(seen == paused);

    ResumeRetraceClock();
    EXPECT(AwaitNewRetrace(&seen, &shown, PROMPT_NS));
    EXPECT(seen > paused);
    (void)StopRetraceClock(&shown);
}

static int SDLCALL PauseClock(void *unused) {
    (void)unused;
    PauseRetraceClock();
    SDL_SetAtomicInt(&f_HasPaused, 1);
    return 0;
}

// A pause that comes while a retrace is being raised waits for it to end,
// and none follows
static void TestPauseWaitsForRetraceBeingRaised(void) {
    const void *shown = NULL;
    SDL_Thread *pauser;
    long paused;

    f_HeldRetraceGo = SDL_CreateSemaphore(0);
    SDL_SetAtomicInt(&f_HasPaused, 0);
    EXPECT(StartFakeClock(0, 0));
    SDL_SetAtomicInt(&f_HeldRetrace, 3);
    while (SDL_GetAtomicInt(&f_IsHolding) == 0) {
        SDL_Delay(1);
    }

    pauser = SDL_CreateThread(PauseClock, "pauser", NULL);
    SDL_Delay(WAIT_MS);
    EXPECT(SDL_GetAtomicInt(&f_HasPaused) == 0);
    SDL_SignalSemaphore(f_HeldRetraceGo);
    SDL_WaitThread(pauser, NULL);
    paused = SDL_GetAtomicInt(&f_RaisedCount);
    EXPECT(paused == 3);
    SDL_Delay(10 * PERIOD_NS / SDL_NS_PER_MS);
    EXPECT(SDL_GetAtomicInt(&f_RaisedCount) == paused);
    (void)StopRetraceClock(&shown);
    SDL_DestroySemaphore(f_HeldRetraceGo);
}

// The time paused isn't a stall
static void TestPauseIsNoStall(void) {
    const void *shown = NULL;
    long seen = 0;

    EXPECT(StartFakeClock(0, 0));
    EXPECT(AwaitNewRetrace(&seen, &shown, PROMPT_NS));
    PauseRetraceClock();
    SDL_Delay((Uint32)(2 * STALL_THRESHOLD_NS / SDL_NS_PER_MS));
    ResumeRetraceClock();
    seen = SDL_GetAtomicInt(&f_RaisedCount);
    EXPECT(AwaitNewRetrace(&seen, &shown, PROMPT_NS));
    EXPECT(AwaitNewRetrace(&seen, &shown, PROMPT_NS));
    (void)StopRetraceClock(&shown);
    EXPECT(SDL_GetAtomicInt(&f_StallReportCount) == 0);
}

// A retrace that takes longer than the threshold is reported as a stall
static void TestSlowRetraceIsStall(void) {
    const void *shown = NULL;
    long seen = 0;

    EXPECT(StartFakeClock(0, 0));
    SDL_SetAtomicInt(&f_SlowRetrace, 3);
    while (seen < 5 && AwaitNewRetrace(&seen, &shown, PROMPT_NS)) {
    }

    (void)StopRetraceClock(&shown);
    EXPECT(SDL_GetAtomicInt(&f_StallReportCount) == 1);
}

// The clock stops at its retrace limit exactly, and gives the last frame
static void TestRetraceLimitFinishes(void) {
    const void *shown = NULL;

    EXPECT(StartFakeClock(10, 0));
    EXPECT(AwaitFinish());
    SDL_Delay(10 * PERIOD_NS / SDL_NS_PER_MS);
    EXPECT(SDL_GetAtomicInt(&f_RaisedCount) == 10);
    EXPECT(StopRetraceClock(&shown) == 10);
    EXPECT(shown == &f_Framebuffers[10 % FRAMEBUFFER_COUNT]);
}

// The clock stops at the retrace that brings the game to its frame limit
static void TestGameFrameLimitFinishes(void) {
    const void *shown = NULL;

    EXPECT(StartFakeClock(0, 5));
    EXPECT(AwaitFinish());
    EXPECT(StopRetraceClock(&shown) == 10);
}

// A stopped clock raises nothing more, whether running or paused
static void TestStopEndsRetraces(void) {
    const void *shown = NULL;
    long stopped;

    EXPECT(StartFakeClock(0, 0));
    SDL_Delay(10);
    stopped = StopRetraceClock(&shown);
    EXPECT(stopped == SDL_GetAtomicInt(&f_RaisedCount));
    SDL_Delay(10 * PERIOD_NS / SDL_NS_PER_MS);
    EXPECT(SDL_GetAtomicInt(&f_RaisedCount) == stopped);
    EXPECT(!HasRetraceClockFinished());

    EXPECT(StartFakeClock(0, 0));
    PauseRetraceClock();
    stopped = StopRetraceClock(&shown);
    EXPECT(stopped == SDL_GetAtomicInt(&f_RaisedCount));
}

// The reader gives the framebuffer of the newest retrace raised: the
// second's while the third is held, then the third's
static void TestReaderGivesNewestFramebuffer(void) {
    const Uint64 start = SDL_GetTicksNS();
    const void *shown = NULL;
    bool isHolding;

    f_HeldRetraceGo = SDL_CreateSemaphore(0);
    SDL_SetAtomicInt(&f_RaisedCount, 0);
    SDL_SetAtomicInt(&f_SlowRetrace, 0);
    SDL_SetAtomicInt(&f_IsHolding, 0);
    SDL_SetAtomicInt(&f_HeldRetrace, 3);
    EXPECT(StartRetraceClock(&f_Hooks, PERIOD_NS, 3, 0));
    while (SDL_GetAtomicInt(&f_IsHolding) == 0 && SDL_GetTicksNS() - start < PROMPT_NS) {
        SDL_Delay(1);
    }

    isHolding = SDL_GetAtomicInt(&f_IsHolding) != 0;
    EXPECT(isHolding);
    if (isHolding) {
        EXPECT(ReadNewestRetraceFramebuffer() == &f_Framebuffers[2]);
    }

    SDL_SignalSemaphore(f_HeldRetraceGo);
    EXPECT(AwaitFinish());
    EXPECT(ReadNewestRetraceFramebuffer() == &f_Framebuffers[3 % FRAMEBUFFER_COUNT]);
    (void)StopRetraceClock(&shown);
    SDL_DestroySemaphore(f_HeldRetraceGo);
}

int main(void) {
    TestNextRetraceTime();
    TestRetracesGoOnWhileWindowWaits();
    TestEachWaitGivesNewerRetrace();
    TestPauseHoldsRetraces();
    TestPauseWaitsForRetraceBeingRaised();
    TestPauseIsNoStall();
    TestSlowRetraceIsStall();
    TestRetraceLimitFinishes();
    TestGameFrameLimitFinishes();
    TestStopEndsRetraces();
    TestReaderGivesNewestFramebuffer();
    return ReportTestResults("retrace_clock_test");
}
