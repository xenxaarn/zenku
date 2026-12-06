/*
 * Zenku NetSurf frontend: the callback scheduler.
 *
 * NetSurf schedules work (reflow, cache cleaning, redraw coalescing) through
 * misc.schedule. Callbacks are kept in a small list ordered by due time and
 * fired from the frontend's event loop.
 */

#include <stdlib.h>

#include "utils/errors.h"
#include "utils/sys_time.h"
#include "ns.h"

struct ns_callback {
    struct ns_callback *next;
    struct timeval tv;
    void (*callback)(void *p);
    void *p;
};

static struct ns_callback *g_schedule;

static nserror schedule_remove(void (*callback)(void *p), void *p)
{
    struct ns_callback **pp = &g_schedule;

    while (*pp) {
        if ((*pp)->callback == callback && (*pp)->p == p) {
            struct ns_callback *dead = *pp;
            *pp = dead->next;
            free(dead);
            return NSERROR_OK;
        }
        pp = &(*pp)->next;
    }
    return NSERROR_NOT_FOUND;
}

nserror ns_schedule(int t, void (*callback)(void *p), void *p)
{
    struct ns_callback *cb;
    struct timeval tv;

    schedule_remove(callback, p);
    if (t < 0) {
        return NSERROR_OK;
    }
    cb = (struct ns_callback *)calloc(1, sizeof(*cb));
    if (!cb) {
        return NSERROR_NOMEM;
    }
    gettimeofday(&cb->tv, NULL);
    cb->tv.tv_sec += t / 1000;
    cb->tv.tv_usec += (t % 1000) * 1000;
    if (cb->tv.tv_usec >= 1000000) {
        cb->tv.tv_usec -= 1000000;
        cb->tv.tv_sec++;
    }
    cb->callback = callback;
    cb->p = p;
    cb->next = g_schedule;
    g_schedule = cb;
    return NSERROR_OK;
}

/* Fire the callbacks that are due as of entry. Callbacks scheduled while
 * these run (NetSurf reschedules its own cache pump with delay 0) are left for
 * the next call, so the loop always makes progress. Returns the milliseconds
 * until the next callback, or -1 when none remain. */
int ns_schedule_run(void)
{
    struct timeval now;
    struct ns_callback *due = NULL;
    struct ns_callback *cb;
    struct ns_callback **pp;
    int soonest = -1;

    gettimeofday(&now, NULL);

    /* Detach every callback that is due right now. */
    pp = &g_schedule;
    while (*pp) {
        cb = *pp;
        if (cb->tv.tv_sec < now.tv_sec ||
            (cb->tv.tv_sec == now.tv_sec && cb->tv.tv_usec <= now.tv_usec)) {
            *pp = cb->next;
            cb->next = due;
            due = cb;
        } else {
            pp = &cb->next;
        }
    }

    while (due) {
        cb = due;
        due = cb->next;
;
        cb->callback(cb->p);
;
        free(cb);
    }

    gettimeofday(&now, NULL);
    for (cb = g_schedule; cb; cb = cb->next) {
        long ms = (long)(cb->tv.tv_sec - now.tv_sec) * 1000 +
                  (long)(cb->tv.tv_usec - now.tv_usec) / 1000;
        if (ms < 0) {
            ms = 0;
        }
        if (soonest < 0 || ms < soonest) {
            soonest = (int)ms;
        }
    }
    return soonest;
}
