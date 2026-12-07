/* The log lock: two tasks appending through the real fio_append_line on a card whose "seek to end, write" is racy (the
 * end offset is read, the thread yields, then the write lands there). Without the lock lines are lost; with it every
 * line of both writers is in the file once. */
#include <pthread.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "t3i_test.h"
#include "../../src/plat/fio_append.h"
#include "../../src/plat/log_lock.h"

static char card[1 << 16];
static unsigned card_n;
static __thread unsigned handle_pos;

static void *op_open(const char *p) { (void)p; handle_pos = 0; return (void *)1; }
static void op_seek_end(void *h) { (void)h; handle_pos = card_n; sched_yield(); usleep(50); }   /* the race window */
static int op_write(void *h, const void *b, unsigned n)
{
    (void)h;
    memcpy(card + handle_pos, b, n);
    handle_pos += n;
    if (handle_pos > card_n) card_n = handle_pos;
    return (int)n;
}
static void op_close(void *h) { (void)h; }
static int op_exists(const char *p) { (void)p; return 1; }
static const struct fio_ops ops = { op_open, 0, op_exists, op_seek_end, op_write, op_close };

static void host_sleep(int ms) { usleep((unsigned)ms * 100); }       /* 10x faster than the camera's, same shape */

static int use_lock;
static void *writer(void *arg)
{
    char line[32];
    for (int i = 0; i < 60; i++) {
        snprintf(line, sizeof line, "%c%03d", (char)(intptr_t)arg, i);
        if (use_lock) ll_acquire(host_sleep);
        fio_append_line(&ops, "x", line);
        if (use_lock) ll_release();
    }
    return 0;
}

static int run(int lock)
{
    card_n = 0; use_lock = lock;
    pthread_t a, b;
    pthread_create(&a, 0, writer, (void *)(intptr_t)'a');
    pthread_create(&b, 0, writer, (void *)(intptr_t)'b');
    pthread_join(a, 0); pthread_join(b, 0);
    int lines = 0;
    for (unsigned i = 0; i < card_n; i++) lines += card[i] == '\n';
    int ok_a = 0, ok_b = 0;
    for (int i = 0; i < 60; i++) {
        char want[16];
        snprintf(want, sizeof want, "a%03d\n", i); card[card_n] = 0; ok_a += strstr(card, want) != 0;
        snprintf(want, sizeof want, "b%03d\n", i); ok_b += strstr(card, want) != 0;
    }
    return lines == 120 && ok_a == 60 && ok_b == 60;
}

static void without_the_lock_the_race_is_real(void) { CHECK(!run(0)); }     /* proves the harness can fail */
static void with_the_lock_every_line_survives(void) { for (int i = 0; i < 5; i++) CHECK(run(1)); }
static void the_lock_is_free_after_use(void) { CHECK_EQ(ll_flag, 0); CHECK_EQ(ll_swap(&ll_flag), 0); ll_release(); CHECK_EQ(ll_flag, 0); }

int main(void)
{
    RUN(without_the_lock_the_race_is_real);
    RUN(with_the_lock_every_line_survives);
    RUN(the_lock_is_free_after_use);
    return TEST_RESULT;
}
