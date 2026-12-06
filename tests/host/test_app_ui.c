/* Trash-button gating: open only where slice 1 allows drawing, consume only then,
 * close on Trash or MENU, never consume anything else, and give the screen back to Canon. */
#include <string.h>
#include "t3i_test.h"

#define VERSION "testhash"
#include "../../src/app/main.c"
#include "../../src/app/ui.c"
#include "fake_plat.h"

#define TRASH PLAT_BTN_TRASH
#define MENU  PLAT_BTN_MENU

static void reset(void)
{
    has_boot = screen_up = 1; has_safe = 0;
    ticks = mkdirs = texts = logs = logs_gui = led_on_count = led_state = props_started = 0;
    gui_state = gui_mode = 0; display_on = 1; on_sleep = 0; prop_delivered = 1;
    last_log[0] = last_text[0] = 0;
    nui = blits = saves = restores = 0; alloc_ok = 1; button_cb = 0;
    fb = under = 0; ui_open = panel_drawn = 0; head = tail = 0; logged = 0;
    dx0 = dy0 = dx1 = dy1 = 0;
    CHECK(tf_ui_init());
}

static void tick(void) { tf_ui_tick(gui_state, gui_mode, display_on); }
static void canon(int gs, int gm, int on) { gui_state = gs; gui_mode = gm; display_on = on; }

static void opens_and_consumes_on_idle_screen(void)
{
    reset();
    CHECK(button_cb == tf_ui_button);          /* hook registered */
    CHECK_EQ(button_cb(TRASH), 1);
    CHECK(tf_ui_is_open());
    tick();
    CHECK_EQ(saves, 1);
    CHECK(blits >= 1);
    CHECK(!strncmp(ui_log[0], "trash consume (open) state=0 mode=0 display=1", 45));
    CHECK(!strcmp(ui_log[1], "ui open"));
}

/* Canon's own screens: Trash must reach Canon (erase in playback), nothing opens. */
static void passes_everywhere_else(void)
{
    int gs[] = { 1, 1, 0, 1, 9, 0, 3, 12, 0, 0 };
    int gm[] = { 1, 2, 1, 0, 0, 0x1F, 0, 0, 5, 0 };
    int on[] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 0 };
    for (int k = 0; k < 10; k++) {
        reset();
        canon(gs[k], gm[k], on[k]);
        CHECK_EQ(button_cb(TRASH), 0);
        CHECK(!tf_ui_is_open());
        tick();
        CHECK_EQ(saves, 0);
        CHECK_EQ(blits, 0);
        CHECK(!strncmp(ui_log[0], "trash pass state=", 17));
        CHECK_EQ(nui, 1);
    }
}

static void trash_again_closes_and_restores(void)
{
    reset();
    button_cb(TRASH); tick();
    CHECK_EQ(button_cb(TRASH), 1);
    CHECK(!tf_ui_is_open());
    tick();
    CHECK_EQ(restores, 1);
    CHECK(!strncmp(ui_log[2], "trash consume (close)", 21));
    CHECK(!strcmp(ui_log[3], "ui close"));
    CHECK_EQ(button_cb(TRASH), 1);             /* and it opens again */
    CHECK(tf_ui_is_open());
}

static void menu_closes_only_when_open(void)
{
    reset();
    CHECK_EQ(button_cb(MENU), 0);              /* closed: Canon's menu opens as usual */
    CHECK_EQ(nui, 0);
    button_cb(TRASH); tick();
    CHECK_EQ(button_cb(MENU), 1);
    tick();
    CHECK_EQ(restores, 1);
    CHECK(!strncmp(ui_log[2], "menu consume (close)", 20));
}

static void other_buttons_are_never_consumed(void)
{
    int codes[] = { 0, 1, 2, 3, 4, 5, 7, 8, 9, 0xB, 0x13, 0x1C, 0x1D, 0x23, 0x24, 0x27, 0x29, 0x33, 0x48, 0xE, 0x10 };
    reset();
    for (unsigned i = 0; i < sizeof codes / sizeof codes[0]; i++)
        CHECK_EQ(button_cb(codes[i]), 0);
    button_cb(TRASH); tick();
    for (unsigned i = 0; i < sizeof codes / sizeof codes[0]; i++)
        CHECK_EQ(button_cb(codes[i]), 0);      /* also while open, shutter included */
    CHECK(tf_ui_is_open());
}

static void canon_taking_the_screen_closes_without_painting_back(void)
{
    reset();
    button_cb(TRASH); tick();
    canon(1, 1, 1);                            /* PLAY pressed while we are open */
    tick();
    CHECK(!tf_ui_is_open());
    CHECK_EQ(restores, 0);
    CHECK_EQ(button_cb(TRASH), 0);             /* Canon's erase works */
    CHECK(!strcmp(ui_log[2], "ui close (canon took the screen)"));
}

static void trash_racing_a_canon_screen_passes(void)
{
    reset();
    button_cb(TRASH);                          /* open, tick has not run yet */
    canon(1, 2, 1);                            /* MENU appears */
    CHECK_EQ(button_cb(TRASH), 0);             /* belongs to Canon now */
    CHECK(!tf_ui_is_open());
    tick();
    CHECK_EQ(restores, 0);
}

static void display_off_passes(void)
{
    reset();
    canon(0, 0, 0);
    CHECK_EQ(button_cb(TRASH), 0);
    CHECK(!tf_ui_is_open());
}

static void no_memory_means_no_hook(void)
{
    reset();
    alloc_ok = 0; button_cb = 0; fb = under = 0;
    CHECK(!tf_ui_init());
    CHECK(button_cb == 0);                     /* plat passes every button */
    tick();
    CHECK_EQ(blits, 0);
}

static void panel_redraws_every_500ms_while_open(void)
{
    reset();
    button_cb(TRASH);
    for (int i = 0; i < 11; i++) tick();
    CHECK_EQ(saves, 1);
    CHECK_EQ(blits, 3);                        /* open + 2 refreshes */
}

/* Through tf_run: a press at tick 5, a second at 20; overlay text only while closed. */
static void script(int t)
{
    if (t == 5 || t == 20) button_cb(TRASH);
}
static void full_loop(void)
{
    reset();
    on_sleep = script;
    int before = texts;
    CHECK_EQ(tf_run(30), TF_OK);
    CHECK(!tf_ui_is_open());
    CHECK_EQ(saves, 1);
    CHECK_EQ(restores, 1);
    CHECK(texts - before > 3);
    CHECK_EQ(nui, 4);
}

int main(void)
{
    RUN(opens_and_consumes_on_idle_screen);
    RUN(passes_everywhere_else);
    RUN(trash_again_closes_and_restores);
    RUN(menu_closes_only_when_open);
    RUN(other_buttons_are_never_consumed);
    RUN(canon_taking_the_screen_closes_without_painting_back);
    RUN(trash_racing_a_canon_screen_passes);
    RUN(display_off_passes);
    RUN(no_memory_means_no_hook);
    RUN(panel_redraws_every_500ms_while_open);
    RUN(full_loop);
    return TEST_RESULT;
}
