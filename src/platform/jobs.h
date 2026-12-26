/* Pieces of work spread over the machine's other cores (the Vita: a helper thread on each of cores 1
 * and 2, and on core 3 when the system lets an application use it). Without helpers (the PC) the
 * caller does each piece itself when it waits for it, in order.
 *
 * One batch at a time, from one thread:  jobs_start(fn, ctx, n);  jobs_wait(i) for the pieces as they
 * are needed;  jobs_finish().  fn(ctx, i) must only touch piece i's own data and things nobody changes
 * until jobs_finish. */
#ifndef TOMI_JOBS_H
#define TOMI_JOBS_H

#define JOBS_MAX 256            /* pieces in a batch */

void jobs_start(void (*fn)(void *ctx, int i), void *ctx, int n);
/* until piece i is done (doing others meanwhile) */
void jobs_wait(int i);
/* until piece i is done, doing nothing else meanwhile - for a piece that needs an earlier piece of
 * the same batch: jobs_wait there could take a later piece that needs the one being waited in,
 * on the same thread, and never come back (the Vita froze, r55). Earlier pieces are always taken
 * already, so this ends. */
void jobs_wait_done(int i);
/* until all are done */
void jobs_finish(void);
extern int jobs_helpers;        /* helper threads running */
extern int jobs_wander;         /* 1: the calling thread is not tied to core 0 (game.txt "wander", tests) */
extern unsigned jobs_busy_us[3];        /* how long each helper has worked (for the log, which takes it back to 0) */
extern unsigned jobs_naps;      /* how often a wait was long enough to sleep */

#endif
