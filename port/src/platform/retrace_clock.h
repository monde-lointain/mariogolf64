/*
 * The retrace clock: raises the retraces in real time on a thread of its
 * own, so that the window's thread, which presents them, can wait for the
 * display without holding them up. On Metal, presenting with vsync waits
 * for a drawable, which can come slower than the retraces; the retraces,
 * and the game that waits for them, keep their pace, and the window shows
 * the newest retrace's frame each time it can.
 *
 * The clock raises one retrace each period. After a stall it starts afresh
 * rather than rush the game to catch up. It stops at either limit, when 0
 * isn't given for it, and logs its stalls through the hooks.
 */

#ifndef PLATFORM_RETRACE_CLOCK_H
#define PLATFORM_RETRACE_CLOCK_H

#include <SDL3/SDL_stdinc.h>

#include "stall_watch.h"

// How many periods late a retrace can be before the clock starts afresh
#define RETRACE_MAX_LATE_PERIODS 4

// What the clock calls, all on its own thread
typedef struct RetraceHooks {
    void *(*raise)(void); // Raises a retrace, giving the framebuffer it shows
    long (*countGameFrames)(void);
    void (*reportStalls)(Stalls stalls, long retraceCount, long gameFrame);
} RetraceHooks;

// When the retrace after one due at dueNs is due, where the clock finished
// that one at nowNs: a period after dueNs, or nowNs where that is more than
// RETRACE_MAX_LATE_PERIODS past it
Uint64 FindNextRetraceTime(Uint64 dueNs, Uint64 nowNs, Uint64 periodNs);

// Starts raising retraces every periodNs, the first at once, until a limit,
// unless 0, or StopRetraceClock. Tells whether the thread started.
bool StartRetraceClock(
    const RetraceHooks *hooks,
    Uint64 periodNs,
    long retraceLimit,
    long gameFrameLimit
);

// Waits up to timeoutNs for a retrace after the seenCount'th. Where one
// comes, sets seenCount to the count raised and shown to the newest's
// framebuffer, and tells so.
bool AwaitNewRetrace(long *seenCount, const void **shown, Uint64 timeoutNs);

// The newest retrace's framebuffer, while the clock runs
const void *ReadNewestRetraceFramebuffer(void);

// Stops raising retraces until ResumeRetraceClock; the retrace being raised
// finishes first
void PauseRetraceClock(void);

// Raises retraces again, the first at once, with the stall watch afresh
void ResumeRetraceClock(void);

// Whether the clock reached a limit and stopped
bool HasRetraceClockFinished(void);

// Stops the clock and waits for its thread to end. Gives the retraces
// raised, and sets shown to the last one's framebuffer.
long StopRetraceClock(const void **shown);

#endif
