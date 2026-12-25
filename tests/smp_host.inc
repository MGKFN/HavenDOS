/* tests/smp_host.inc -- smp_run() (include/smp.h) with threads, for tests
   that run on a PC. t_cores: how many; 1 is an ordinary loop. */
#include <pthread.h>
static int t_cores = 1;
static struct { void (*fn)(void *, int); void *arg; int n, next, done; unsigned job; } t_j;
static pthread_mutex_t t_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t t_go = PTHREAD_COND_INITIALIZER;
static void t_work(void)
{
    for (int i; (i = __atomic_fetch_add(&t_j.next, 1, __ATOMIC_ACQ_REL)) < t_j.n; ) { t_j.fn(t_j.arg, i); __atomic_fetch_add(&t_j.done, 1, __ATOMIC_ACQ_REL); }
}
static int t_in;                                                /* threads inside t_work */
static void *t_thread(void *a)
{
    (void)a;
    unsigned seen = 0;
    for (;;) {
        pthread_mutex_lock(&t_mu);
        while (t_j.job == seen || __atomic_load_n(&t_j.next, __ATOMIC_ACQUIRE) >= t_j.n) { seen = t_j.job; pthread_cond_wait(&t_go, &t_mu); }
        seen = t_j.job; __atomic_fetch_add(&t_in, 1, __ATOMIC_ACQ_REL);
        pthread_mutex_unlock(&t_mu);
        t_work();
        __atomic_fetch_sub(&t_in, 1, __ATOMIC_ACQ_REL);
    }
    return 0;
}
int smp_cores(void) { return t_cores; }
void smp_run(void (*fn)(void *, int), void *arg, int n)
{
    static int made = 1;
    if (t_cores < 2 || n < 2) { for (int i = 0; i < n; i++) fn(arg, i); return; }
    for (pthread_t t; made < t_cores; made++) pthread_create(&t, 0, t_thread, 0);
    pthread_mutex_lock(&t_mu);
    while (__atomic_load_n(&t_in, __ATOMIC_ACQUIRE)) ;          /* the last job's stragglers */
    t_j.fn = fn; t_j.arg = arg; t_j.n = n; t_j.done = 0; t_j.next = 0; t_j.job++;
    pthread_cond_broadcast(&t_go);
    pthread_mutex_unlock(&t_mu);
    t_work();
    while (__atomic_load_n(&t_j.done, __ATOMIC_ACQUIRE) < n) ;
}
