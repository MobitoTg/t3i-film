/*
 * M0 placeholder app: proves the boot chain links and our code is reached.
 * Blinks the card LED slowly in a low-priority task. M1 replaces this with
 * the "t3i-film" text + LOG.TXT hello world.
 */
#include "plat.h"

static void blink_task(void *arg)
{
    (void)arg;
    for (;;) {
        plat_led(1);
        plat_sleep(500);
        plat_led(0);
        plat_sleep(500);
    }
}

void app_main(void)
{
    /* 0x1F: lowest practical priority, below Canon's GUI tasks (architecture §4.2). */
    plat_task("tf_m0", 0x1F, 0x1000, blink_task, 0);
}
