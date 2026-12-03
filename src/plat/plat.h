/*
 * plat.h - the only camera API our feature code (src/app/) may include.
 *
 * Implemented in src/plat/ on top of the Magic Lantern boot code in
 * vendor/ml/ and the 600D stubs in platform/600D.102/. App code never
 * includes dryos.h or any vendor/ml header, so plat/ can later be swapped
 * for a clean-room loader without touching features (architecture §3).
 *
 * M0 carries only what the placeholder needs. The rest of the §13 API
 * (plat_bmp_*, plat_prop_get/set, plat_on_event, plat_fs_*, plat_log)
 * arrives with M1 and later.
 */
#ifndef T3I_PLAT_H
#define T3I_PLAT_H

/* Sleep the calling task. The DryOS minimum is about 20 ms. */
void plat_sleep(int ms);

/* Start a DryOS task. Lower prio number = higher priority. */
void plat_task(const char *name, int prio, int stack_size, void (*fn)(void *), void *arg);

/* Card-access LED on (1) or off (0). */
void plat_led(int on);

/* Provided by the app (src/app/). Called once, right after Canon's init_task. */
void app_main(void);

#endif
