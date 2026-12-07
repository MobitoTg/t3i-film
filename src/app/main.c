/*
 * M1-M3 app (ui.c has the Trash toggle and the off-screen buffer): honour T3IFILM/SAFE, otherwise draw "t3i-film <build>" and log a line,
 * and step aside whenever Canon's own screens (MENU, Q, PLAY, review) or a blank display are up.
 *
 * app_main() runs inside Canon's init_task, before the card is mounted, so it
 * cannot read the SAFE file itself. It starts one task, tf_ui, and that task
 * does the check. With SAFE present tf_ui returns having drawn and written
 * nothing, and no other task is ever created (architecture §4.1).
 */
#include "main.h"
#include "plat.h"
#include "ui.h"
#include "palette.h"
#include "rcp.h"
#include "dark.h"

#ifdef T3I_SELFTEST
void tf_selftest(void);
#endif
#ifdef T3I_PROBE
void tf_probe_start(void);
#endif

#ifndef VERSION
#define VERSION "dev"
#endif

#define CARD_ROOT  "B:/"
#define BOOT_FILE  CARD_ROOT "AUTOEXEC.BIN"  /* we were loaded from it, so it marks "card is up" */
#define SAFE_FILE  TF_APP_DIR "/SAFE"

#define CARD_WAIT_TICKS 300   /* x100 ms: give up after 30 s and leave the camera stock */
#define LOG_STATE_MAX   64    /* GUI-state change lines per boot, so LOG.TXT cannot grow without bound */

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

int tf_should_draw(int gui_state, int gui_mode, int display_on)
{
    return display_on && gui_state == PLAT_GUI_STATE_IDLE && gui_mode == PLAT_GUI_MODE_IDLE;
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
    plat_mkdir(TF_APP_DIR);
    plat_log_append(TF_LOG_FILE, "t3i-film " VERSION " started");

    for (tries = 0; !plat_screen_ready() && tries < CARD_WAIT_TICKS; tries++)
        plat_sleep(100);

    plat_props_start();
#ifdef T3I_PROBE
    tf_probe_start();                   /* M5 S0 body probe (make probe-build), never in the normal build */
#endif
    if (!tf_ui_init())
        plat_log_append(TF_LOG_FILE, "ui off: no memory for the off-screen buffer");
    tf_rcp_init();
#ifdef T3I_SELFTEST
    tf_selftest();                      /* emulator proof run (make qemu-build QEMU_SELFTEST=y), never in a camera build */
#else
    tf_dark_start();                    /* the darkroom worker (M5); not in the selftest build, whose serial queue run owns the card */
#endif

    /* Poll Canon's GUI state every 100 ms. Draw as soon as the screen is ours again
     * (so a return from MENU shows within ~200 ms), then refresh every 500 ms because
     * Canon repaints its own screens now and then. */
    int shown = 0, since = 0, last_key = -1, logged = 0;
    for (int i = 0; frames < 0 || i < frames; i++) {
        int gs = PLAT_GUI_STATE_IDLE;       /* ML's default until Canon delivers a value */
        plat_prop_get(PLAT_PROP_GUI_STATE, &gs);
        int gm = plat_gui_mode(), on = plat_display_on();
        int draw = tf_should_draw(gs, gm, on);

        int key = (gs & 0xFF) | (gm & 0xFF) << 8 | on << 16;
        if (key != last_key && logged < LOG_STATE_MAX) {
            char line[64];
            char *p = tf_put_str(line, "gui state=");
            p = tf_put_int(p, gs);
            p = tf_put_str(p, " mode=");
            p = tf_put_int(p, gm);
            p = tf_put_str(p, " display=");
            p = tf_put_int(p, on);
            tf_put_str(p, draw ? " draw" : " hide");
            plat_log_append(TF_LOG_FILE, line);
            logged++;
        }
        last_key = key;

        tf_pal_log_once(on);
        tf_diag_tick(gs, gm, on);
        tf_ui_tick(gs, gm, on);
        if (draw && !tf_ui_is_open() && (!shown || since >= 5)) {
            tf_ui_overlay("t3i-film " VERSION);
            since = 0;
        }
        since++;
        shown = draw;
        plat_sleep(100);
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
    /* Below Canon's GUI tasks (architecture §4.2). tf_ui is 0x1E, one above the darkroom worker (0x1F, tf_dark_start), so the
     * menu stays responsive while a develop runs; it only sleeps on 100 ms ticks. */
    plat_task("tf_ui", 0x1E, 0x4000, ui_task, 0);
}
