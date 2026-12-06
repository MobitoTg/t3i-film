/* SAFE-file logic of the M1 app, run against a fake plat layer. */
#include <string.h>
#include "t3i_test.h"

#define VERSION "testhash"
#include "../../src/app/main.c"
#include "../../src/app/ui.c"
#include "../../src/app/fmt.c"
#include "../../src/app/palette.c"

#include "fake_plat.h"

static void reset(int boot, int safe, int screen)
{
    gui_state = gui_mode = 0; display_on = 1; on_sleep = 0; props_started = logs_gui = 0;
    has_boot = boot; has_safe = safe; screen_up = screen;
    ticks = mkdirs = texts = logs = led_on_count = led_state = 0;
    last_log[0] = last_text[0] = 0;
}

static void normal_boot_logs_and_draws(void)
{
    reset(1, 0, 1);
    CHECK_EQ(tf_run(3), TF_OK);
    CHECK_EQ(logs, 1);
    CHECK_EQ(texts, 1);  /* drawn at once, then refreshed every 500 ms */
    CHECK_EQ(props_started, 1);
    CHECK(!strcmp(last_log, "t3i-film testhash started"));
    CHECK(!strcmp(last_text, "t3i-film testhash"));
    CHECK_EQ(led_on_count, 2);  /* two blinks, LED left off */
    CHECK_EQ(led_state, 0);
}

static void safe_file_means_no_log_no_draw_no_dir(void)
{
    reset(1, 1, 1);
    CHECK_EQ(tf_run(3), TF_SAFE);
    CHECK_EQ(logs, 0);
    CHECK_EQ(texts, 0);
    CHECK_EQ(mkdirs, 0);
    CHECK_EQ(led_on_count, 0);
    CHECK_EQ(props_started, 0);  /* SAFE: no property registration either */
    CHECK_EQ(logs_gui, 0);
}

static void card_never_up_does_nothing(void)
{
    reset(0, 0, 1);
    CHECK_EQ(tf_run(3), TF_NO_CARD);
    CHECK_EQ(logs, 0);
    CHECK_EQ(texts, 0);
    CHECK_EQ(led_on_count, 0);
    CHECK(ticks >= 300);  /* it waited, then gave up */
}

static void screen_never_up_still_terminates(void)
{
    reset(1, 0, 0);
    CHECK_EQ(tf_run(2), TF_OK);
    CHECK_EQ(logs, 1);
}

int main(void)
{
    RUN(normal_boot_logs_and_draws);
    RUN(safe_file_means_no_log_no_draw_no_dir);
    RUN(card_never_up_does_nothing);
    RUN(screen_never_up_still_terminates);
    return TEST_RESULT;
}
