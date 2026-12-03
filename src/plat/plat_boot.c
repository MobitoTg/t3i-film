/*
 * plat_boot.c - hooks called by Magic Lantern's boot code
 * (vendor/ml/src/boot-d45-ch.c) and the M0 plat API on top of DryOS.
 *
 * Linked into the same GPLv2 binary as the ML code; see NOTICE.
 */
#include "dryos.h"
#include "plat.h"

/* Called before Canon's init_task. Nothing to do yet. */
void boot_pre_init_task(void)
{
}

/* Called right after Canon's init_task while Canon's own init continues. */
void boot_post_init_task(void)
{
    app_main();
}

void plat_sleep(int ms)
{
    msleep(ms);
}

void plat_task(const char *name, int prio, int stack_size, void (*fn)(void *), void *arg)
{
    task_create(name, prio, stack_size, fn, arg);
}

void plat_led(int on)
{
    MEM(CARD_LED_ADDRESS) = on ? LEDON : LEDOFF;
}
