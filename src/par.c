#include "par.h"
#include <pthread.h>
#include <stdatomic.h>

typedef struct { atomic_uint next; unsigned jobs; void (*f)(void *, unsigned, unsigned); void *ctx; } work;
typedef struct { work *w; unsigned id; pthread_t t; } worker;
static void *run(void *a) {
    worker *me = a;
    for (unsigned j; (j = atomic_fetch_add(&me->w->next, 1)) < me->w->jobs;) me->w->f(me->w->ctx, j, me->id);
    return NULL;
}
void par_for(int threads, unsigned jobs, void (*f)(void *, unsigned, unsigned), void *ctx) {
    work w = {0, jobs, f, ctx};
    worker t[PAR_MAX];
    unsigned n = threads < 1 ? 1 : threads > PAR_MAX ? PAR_MAX : (unsigned)threads, up = 1;
    if (n > jobs) n = jobs;
    for (; up < n; up++) {
        t[up] = (worker){&w, up, 0};
        if (pthread_create(&t[up].t, NULL, run, &t[up])) break;
    }
    t[0] = (worker){&w, 0, 0};
    run(&t[0]);
    while (--up) pthread_join(t[up].t, NULL);
}
