/*
 * M1 app: honour T3IFILM/SAFE, otherwise draw "t3i-film <build>" and log a line.
 *
 * app_main() runs inside Canon's init_task, before the card is mounted, so it
 * cannot read the SAFE file itself. It starts one task, tf_ui, and that task
 * does the check. With SAFE present tf_ui returns having drawn and written
 * nothing, and no other task is ever created (architecture §4.1).
 */
#include "main.h"
#include "plat.h"

#ifndef VERSION
#define VERSION "dev"
#endif

#define CARD_ROOT  "B:/"
#define BOOT_FILE  CARD_ROOT "AUTOEXEC.BIN"  /* we were loaded from it, so it marks "card is up" */
#define APP_DIR    CARD_ROOT "T3IFILM"
#define SAFE_FILE  APP_DIR "/SAFE"
#define LOG_FILE   APP_DIR "/LOG.TXT"

#define CARD_WAIT_TICKS 300   /* x100 ms: give up after 30 s and leave the camera stock */

/* Two short blinks: a boot is visible with the screen off. SAFE blinks nothing
 * (docs name no safe-mode code, ui-inventory B8/SF5). */
static void boot_blink(void)
{
    for (int i = 0; i < 2; i++) {
        plat_led(1);
        plat_sleep(150);
        plat_led(0);
        plat_sleep(150);
    }
}

int tf_run(int frames)
{
    int tries = 0;
    while (!plat_file_exists(BOOT_FILE)) {
        if (++tries > CARD_WAIT_TICKS)
            return TF_NO_CARD;
        plat_sleep(100);
    }

    if (plat_file_exists(SAFE_FILE))
        return TF_SAFE;

    boot_blink();
    plat_mkdir(APP_DIR);
    plat_log_append(LOG_FILE, "t3i-film " VERSION " started");

    for (tries = 0; !plat_screen_ready() && tries < CARD_WAIT_TICKS; tries++)
        plat_sleep(100);

    /* Canon repaints its own screens now and then, so redraw while we run. */
    for (int i = 0; frames < 0 || i < frames; i++) {
        plat_text(24, 24, PLAT_COLOR_WHITE, 3, "t3i-film " VERSION);
        plat_sleep(500);
    }
    return TF_OK;
}

static void ui_task(void *arg)
{
    (void)arg;
    tf_run(-1);
}

void app_main(void)
{
    /* 0x1F: lowest practical priority, below Canon's GUI tasks (architecture §4.2). */
    plat_task("tf_ui", 0x1F, 0x4000, ui_task, 0);
}
