/*
 * log_lock.h - a spin-and-sleep lock around log appends. plat_log_append opens the file, seeks to the end and writes,
 * so two tasks (tf_ui and tf_dark) appending at once could land on the same end offset and lose a line.
 * On the 600D (ARMv5) the test-and-set is SWP; the host tests use the compiler's atomic exchange.
 * Header-only with the sleep passed in, so tests/host can drive it with threads.
 */
#ifndef T3I_LOG_LOCK_H
#define T3I_LOG_LOCK_H

static volatile int ll_flag;

/* Plain static, not inline: the camera build is -Werror=inline. */
static __attribute__((unused)) int ll_swap(volatile int *p)
{
#ifdef __arm__
    int old;
    __asm__ volatile("swp %0, %1, [%2]" : "=&r"(old) : "r"(1), "r"(p) : "memory");
    return old;
#else
    return __atomic_exchange_n(p, 1, __ATOMIC_ACQUIRE);
#endif
}

/* Take the lock, sleeping 20 ms between tries (the holder may be a lower-priority task that needs the CPU). */
static __attribute__((unused)) void ll_acquire(void (*sleep_ms)(int))
{
    while (ll_swap(&ll_flag))
        sleep_ms(20);
}

static __attribute__((unused)) void ll_release(void)
{
#ifdef __arm__
    __asm__ volatile("" ::: "memory");
    ll_flag = 0;
#else
    __atomic_store_n(&ll_flag, 0, __ATOMIC_RELEASE);
#endif
}

#endif
