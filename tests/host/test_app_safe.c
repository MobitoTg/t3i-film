/* SAFE-file logic of the M1 app, run against a fake plat layer. */
#include <string.h>
#include "t3i_test.h"

#define VERSION "testhash"
#include "../../src/app/main.c"

/* --- fake plat: a tiny card plus a call log --- */
static int has_boot, has_safe, ticks, mkdirs, texts, logs, screen_up;
static char last_log[128], last_text[64];

void plat_sleep(int ms) { (void)ms; ticks++; }
void plat_task(const char *n, int p, int s, void (*f)(void *), void *a) { (void)n; (void)p; (void)s; (void)f; (void)a; }
static int led_on_count, led_state;
void plat_led(int on) { led_state = on; if (on) led_on_count++; }
int plat_file_exists(const char *p)
{
    if (!strcmp(p, "B:/AUTOEXEC.BIN")) return has_boot;
    if (!strcmp(p, "B:/T3IFILM/SAFE")) return has_safe;
    return 0;
}
int plat_mkdir(const char *p) { (void)p; mkdirs++; return 0; }
int plat_log_append(const char *p, const char *l)
{
    CHECK(!strcmp(p, "B:/T3IFILM/LOG.TXT"));
    logs++;
    snprintf(last_log, sizeof last_log, "%s", l);
    return 0;
}
int plat_screen_ready(void) { return screen_up; }
void plat_text(int x, int y, int c, int s, const char *t)
{
    (void)x; (void)y; (void)c; (void)s;
    texts++;
    snprintf(last_text, sizeof last_text, "%s", t);
}

static void reset(int boot, int safe, int screen)
{
    has_boot = boot; has_safe = safe; screen_up = screen;
    ticks = mkdirs = texts = logs = led_on_count = led_state = 0;
    last_log[0] = last_text[0] = 0;
}

static void normal_boot_logs_and_draws(void)
{
    reset(1, 0, 1);
    CHECK_EQ(tf_run(3), TF_OK);
    CHECK_EQ(logs, 1);
    CHECK_EQ(texts, 3);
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
