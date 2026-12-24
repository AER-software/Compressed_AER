/* Runs f(ctx, job, worker) for job 0..jobs-1 on up to `threads` threads; the caller is worker 0. Jobs start in order. Without threads, or if
   one cannot be started, the caller does the work. */
#ifndef AER_PAR_H
#define AER_PAR_H
enum { PAR_MAX = 64 };
void par_for(int threads, unsigned jobs, void (*f)(void *ctx, unsigned job, unsigned worker), void *ctx);
#endif
