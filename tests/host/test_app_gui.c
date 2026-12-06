/* "Step aside" rule: draw only on Canon's idle shooting screen, never over MENU, Q, PLAY,
 * review or a blank display; redraw within 200 ms when the screen is ours again. */
#include <string.h>
#include "t3i_test.h"

#define VERSION "testhash"
#include "../../src/app/main.c"
#include "../../src/app/ui.c"
#include "../../src/app/fmt.c"
#include "../../src/app/palette.c"
#include "fake_plat.h"

static void reset(void)
{
    has_boot = screen_up = 1; has_safe = 0;
    ticks = mkdirs = texts = logs = logs_gui = led_on_count = led_state = props_started = 0;
    gui_state = gui_mode = 0; display_on = 1; on_sleep = 0; prop_delivered = 1;
    last_log[0] = last_text[0] = 0;
}

/* One row per Canon screen. gui_state / gui_mode / display values are what ML's 600D code
 * sees: gui-common.h GUISTATE_*, consts.h GUIMODE_*. */
static void decision_table(void)
{
    CHECK(tf_should_draw(0, 0, 1));        /* normal shooting screen (also LV) */
    CHECK(!tf_should_draw(1, 2, 1));       /* MENU: GUISTATE_PLAYMENU + GUIMODE_MENU */
    CHECK(!tf_should_draw(0, 2, 1));       /* MENU, state not yet changed */
    CHECK(!tf_should_draw(1, 1, 1));       /* PLAY: GUISTATE_PLAYMENU + GUIMODE_PLAY */
    CHECK(!tf_should_draw(0, 1, 1));       /* PLAY, state not yet changed */
    CHECK(!tf_should_draw(1, 0, 1));       /* PLAY/MENU entering or leaving */
    CHECK(!tf_should_draw(2, 2, 1));       /* GUISTATE_MENUDISP */
    CHECK(!tf_should_draw(9, 0, 1));       /* GUISTATE_QMENU: Q screen */
    CHECK(!tf_should_draw(0, 0x1F, 1));    /* GUIMODE_Q_UNAVI */
    CHECK(!tf_should_draw(9, 0x1F, 1));    /* Q both */
    CHECK(!tf_should_draw(3, 0, 1));       /* GUISTATE_QR: review after a shot */
    CHECK(!tf_should_draw(12, 0, 1));      /* GUISTATE_QR_ZOOM */
    CHECK(!tf_should_draw(0, 5, 1));       /* GUIMODE_WB dialog */
    CHECK(!tf_should_draw(0, 6, 1));       /* GUIMODE_PICQ dialog */
    CHECK(!tf_should_draw(0, 0, 0));       /* display off */
    CHECK(!tf_should_draw(1, 2, 0));       /* display off in MENU */
}

static void draws_on_normal_screen_only_text_each_500ms(void)
{
    reset();
    CHECK_EQ(tf_run(30), TF_OK);
    CHECK_EQ(texts, 6);                    /* at ticks 0, 5, ... 25 */
    CHECK(!strcmp(last_text, "t3i-film testhash"));
    CHECK_EQ(logs_gui, 1);                 /* one line for the initial state */
    CHECK(!strcmp(gui_log[0], "gui state=0 mode=0 display=1 draw"));
}

static void draws_nothing_while_menu_q_play_review_or_display_off(void)
{
    int gs[] = { 1, 9, 1, 3, 0 }, gm[] = { 2, 0, 1, 0, 0 }, on[] = { 1, 1, 1, 1, 0 };
    for (int k = 0; k < 5; k++) {
        reset();
        gui_state = gs[k]; gui_mode = gm[k]; display_on = on[k];
        CHECK_EQ(tf_run(30), TF_OK);
        CHECK_EQ(texts, 0);
        CHECK_EQ(logs, 1);                 /* the "started" line is still written */
        CHECK_EQ(led_on_count, 2);         /* and the boot blinks still happen */
    }
}

/* GUI script: MENU is up during ticks MENU_FIRST..MENU_LAST (a tick is one plat_sleep). */
#define MENU_FIRST 17
#define MENU_LAST  34
static void menu_script(int tick)
{
    int in_menu = tick >= MENU_FIRST && tick <= MENU_LAST;
    gui_state = in_menu ? 1 : 0;
    gui_mode  = in_menu ? 2 : 0;
}

static void stops_in_menu_and_redraws_within_200ms_after(void)
{
    reset();
    on_sleep = menu_script;
    CHECK_EQ(tf_run(60), TF_OK);
    int in_menu = 0, first_after = -1;
    for (int i = 0; i < texts && i < 64; i++) {
        if (draw_at[i] >= MENU_FIRST && draw_at[i] <= MENU_LAST)
            in_menu++;
        else if (draw_at[i] > MENU_LAST && first_after < 0)
            first_after = draw_at[i];
    }
    CHECK(texts > 0);
    CHECK_EQ(in_menu, 0);                          /* nothing drawn while MENU is up */
    CHECK(first_after > MENU_LAST);
    CHECK(first_after - (MENU_LAST + 1) <= 1);     /* 100 ms ticks: back within 200 ms */
}

static void unknown_prop_defaults_to_idle_like_ml(void)
{
    reset();
    prop_delivered = 0;
    CHECK_EQ(tf_run(3), TF_OK);
    CHECK_EQ(texts, 1);
}

static void gui_log_is_bounded_and_only_on_change(void)
{
    reset();
    CHECK_EQ(tf_run(3), TF_OK);
    CHECK_EQ(logs_gui, 1);                  /* steady state: one line, not one per tick */
}

static void flip(int tick) { gui_state = tick % 2; }
static void log_cap(void)
{
    reset();
    on_sleep = flip;
    tf_run(500);
    CHECK_EQ(logs_gui, LOG_STATE_MAX);
}

int main(void)
{
    RUN(decision_table);
    RUN(draws_on_normal_screen_only_text_each_500ms);
    RUN(draws_nothing_while_menu_q_play_review_or_display_off);
    RUN(stops_in_menu_and_redraws_within_200ms_after);
    RUN(unknown_prop_defaults_to_idle_like_ml);
    RUN(gui_log_is_bounded_and_only_on_change);
    RUN(log_cap);
    return TEST_RESULT;
}
