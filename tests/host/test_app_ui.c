/* Trash-button gating: open only where slice 1 allows drawing, consume only then,
 * close on Trash only (MENU is a consumed no-op while open), never consume anything else, and give the screen back to Canon. */
#include <string.h>
#include "t3i_test.h"

#define VERSION "testhash"
#include "../../src/app/main.c"
#include "../../src/app/ui.c"
#include "../../src/app/fmt.c"
#include "../../src/app/palette.c"
#include "fake_plat.h"

#define TRASH PLAT_BTN_TRASH
#define MENU  PLAT_BTN_MENU
#define PLAT_BTN_LEFT_FOR_TEST 2

static void reset(void)
{
    has_boot = screen_up = 1; has_safe = 0;
    ticks = mkdirs = texts = logs = logs_gui = led_on_count = led_state = props_started = 0;
    gui_state = gui_mode = 0; display_on = 1; on_sleep = 0; prop_delivered = 1;
    last_log[0] = last_text[0] = 0;
    nui = blits = saves = restores = nperf = 0; benched = perf_logged = 0; fake_us = 0; suppress_on = suppress_calls = unsuppress_calls = 0; sel = 0; alloc_ok = 1; button_cb = 0;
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
    CHECK(!strcmp(ui_log[1], "canon drawing suppressed"));
    CHECK(!strcmp(ui_log[2], "ui open"));
    CHECK(suppress_on);                        /* Canon's drawing is off while we are up */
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
    CHECK(!strncmp(ui_log[3], "trash consume (close)", 21));
    CHECK(!strcmp(ui_log[4], "canon drawing restored"));
    CHECK(!strcmp(ui_log[5], "ui close"));
    CHECK(!suppress_on);
    CHECK_EQ(button_cb(TRASH), 1);             /* and it opens again */
    CHECK(tf_ui_is_open());
}

static void menu_passes_when_closed_and_is_a_consumed_noop_when_open(void)
{
    reset();
    CHECK_EQ(button_cb(MENU), 0);              /* closed: Canon's menu opens as usual */
    CHECK_EQ(nui, 0);
    button_cb(TRASH); tick();
    CHECK_EQ(button_cb(MENU), 1);              /* open: swallowed, press ... */
    CHECK(tf_ui_is_open());
    CHECK(suppress_on);
    tick();
    CHECK_EQ(restores, 0);
    CHECK(tf_ui_is_open());                    /* ... and it does not close us */
}

static void closed_passes_every_button_open_consumes_every_user_button(void)
{
    reset();
    for (int c = 0; c < 0x100; c++)
        if (c != TRASH)
            CHECK_EQ(button_cb(c), 0);         /* closed: nothing but Trash */
    CHECK_EQ(nui, 0);
    button_cb(TRASH); tick();
    for (int c = 0; c < PLAT_BTN_SYSTEM_MIN; c++) {
        if (c == TRASH)
            continue;                          /* the only key that closes the menu */
        CHECK_EQ(button_cb(c), 1);             /* Left, Right, SET, Q, INFO, DISP, ISO, PLAY, zoom, dial... */
    }
    CHECK(tf_ui_is_open());                    /* none of them leaves the menu, PLAY included */
    CHECK(suppress_on);
}

/* SET picks the highlighted row: consumed, acted on by the tf_ui task (not the button hook), and only while the menu is up. */
static void set_picks_the_highlighted_row_from_the_tick(void)
{
    reset();
    rcp_picks = 0; rcp_last_pick = -1;
    CHECK_EQ(button_cb(PLAT_BTN_SET), 0);          /* closed: Canon's SET */
    tick();
    CHECK_EQ(rcp_picks, 0);
    button_cb(TRASH); tick();
    button_cb(PLAT_BTN_DOWN); button_cb(PLAT_BTN_DOWN_R);
    CHECK_EQ(button_cb(PLAT_BTN_SET), 1);
    CHECK_EQ(rcp_picks, 0);                        /* the hook only records the press */
    tick();
    CHECK_EQ(rcp_picks, 1);
    CHECK_EQ(rcp_last_pick, 1);
    tick();
    CHECK_EQ(rcp_picks, 1);                        /* once per press */
    CHECK(tf_ui_is_open());
    /* a SET that lands as Canon takes the screen is dropped, not applied later */
    button_cb(PLAT_BTN_SET);
    canon(1, 1, 1);
    tick();
    CHECK_EQ(rcp_picks, 1);
    canon(0, 0, 1);
    button_cb(TRASH); tick();
    tick();
    CHECK_EQ(rcp_picks, 1);
}

static void shutter_and_system_events_always_pass(void)
{
    int sys[] = { 0x48, 0x49, 0x4B, 0x61, 83, 85, 89, 0x8B, 0x100 };  /* 0x34/0x36 are event type 2: never offered to us */
    reset();
    button_cb(TRASH); tick();
    for (unsigned i = 0; i < sizeof sys / sizeof sys[0]; i++)
        CHECK_EQ(button_cb(sys[i]), 0);
    CHECK(tf_ui_is_open());                    /* half shutter and the rest leave the menu up */
    CHECK_EQ(restores, 0);
}

static void full_shutter_passes_and_gives_the_screen_to_canon(void)
{
    reset();
    button_cb(TRASH); tick();
    CHECK_EQ(button_cb(PLAT_BTN_FULLSHUTTER), 0);
    CHECK(!tf_ui_is_open());
    CHECK(!suppress_on);                       /* Canon can draw its review at once */
    tick();
    CHECK_EQ(restores, 0);
    CHECK_EQ(button_cb(0x4B), 0);              /* the release is Canon's too */
    CHECK_EQ(button_cb(PLAT_BTN_LEFT_FOR_TEST), 0);  /* and we are closed again */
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
    CHECK(!strcmp(ui_log[3], "canon drawing restored"));
    CHECK(!strcmp(ui_log[4], "ui close (canon took the screen)"));
    CHECK(!suppress_on);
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
    tick();                                    /* open: first draw plus the one-off bench's flushes */
    int opened = blits;
    for (int i = 0; i < 10; i++) tick();
    CHECK_EQ(saves, 1);
    CHECK_EQ(blits - opened, 2);               /* then one refresh per 500 ms */
    CHECK_EQ(suppress_calls, 1);               /* suppressed once, not on every refresh */
}

static void arrows_are_consumed_only_while_open_and_move_the_row(void)
{
    int up[] = { PLAT_BTN_UP, PLAT_BTN_UP_R, PLAT_BTN_DOWN, PLAT_BTN_DOWN_R };
    reset();
    for (int i = 0; i < 4; i++)
        CHECK_EQ(button_cb(up[i]), 0);         /* closed: Canon's */
    CHECK_EQ(nui, 0);
    button_cb(TRASH); tick();
    CHECK_EQ(sel, 0);
    CHECK_EQ(button_cb(PLAT_BTN_UP), 1);       /* press and release both consumed */
    CHECK_EQ(button_cb(PLAT_BTN_UP_R), 1);
    CHECK_EQ(sel, 0);                          /* clamped at the top */
    CHECK_EQ(button_cb(PLAT_BTN_DOWN), 1);
    CHECK_EQ(button_cb(PLAT_BTN_DOWN_R), 1);
    CHECK_EQ(sel, 1);
    button_cb(PLAT_BTN_DOWN); button_cb(PLAT_BTN_DOWN); button_cb(PLAT_BTN_DOWN);
    CHECK_EQ(sel, 4);                          /* clamped at the bottom: 3 recipe rows plus the two darkroom rows */
    int b = blits;
    tick();
    CHECK(blits > b);                          /* the highlight was redrawn */
    CHECK(!strcmp(ui_log[3], "arrow up row=0"));
    CHECK(!strcmp(ui_log[4], "arrow down row=1"));
    CHECK_EQ(button_cb(0x27 + 100), 0);        /* system codes still pass */
    CHECK_EQ(button_cb(2), 1);                 /* left and right do nothing, and Canon never sees them */
    CHECK_EQ(button_cb(3), 1);
    button_cb(TRASH); tick();                  /* closed again: arrows are Canon's, and reopening starts on row 0 */
    CHECK_EQ(button_cb(PLAT_BTN_DOWN), 0);
    button_cb(TRASH);
    CHECK_EQ(sel, 0);
}

static void the_darkroom_rows_follow_the_recipes_and_do_not_block(void)
{
    reset();
    fake_dark = (struct tf_dark_status){ TF_DS_WAITING, 'A', 0, 3, 1, 3, 0, "", "Canon busy", 0, 0 };
    dark_forces = dark_toggles = 0; dark_last_force = -1;
    button_cb(TRASH); tick();
    int picks = rcp_picks;
    button_cb(PLAT_BTN_SET); tick();                       /* row 0: a recipe pick */
    CHECK_EQ(rcp_picks, picks + 1);
    CHECK_EQ(dark_forces + dark_toggles, 0);
    for (int i = 0; i < 3; i++) button_cb(PLAT_BTN_DOWN);
    CHECK_EQ(sel, 3);                                      /* "Develop now (3 waiting)" */
    button_cb(PLAT_BTN_SET); tick();
    CHECK_EQ(dark_forces, 1); CHECK_EQ(dark_last_force, 1);
    CHECK_EQ(rcp_picks, picks + 1);
    button_cb(PLAT_BTN_SET); tick();                       /* now "Stop developing" */
    CHECK_EQ(dark_forces, 2); CHECK_EQ(dark_last_force, 0);
    button_cb(PLAT_BTN_DOWN);
    CHECK_EQ(sel, 4);                                      /* "Darkroom: Auto/Manual" is the last row */
    button_cb(PLAT_BTN_SET); tick();
    CHECK_EQ(dark_toggles, 1);
    button_cb(PLAT_BTN_DOWN);
    CHECK_EQ(sel, 4);
    /* nothing waiting: "Develop now" does nothing */
    reset();
    fake_dark = (struct tf_dark_status){ TF_DS_IDLE, 'A', 0, 0, 1, 0, 0, "", "", 0, 0 };
    dark_forces = 0;
    button_cb(TRASH); tick();
    for (int i = 0; i < 3; i++) button_cb(PLAT_BTN_DOWN);
    button_cb(PLAT_BTN_SET); tick();
    CHECK_EQ(dark_forces, 0);
    fake_dark.forced = 0;
}

/* The status line's text is `text` (0: the darkroom's line). */
static int status_is(const char *text)
{
    char dl[96];
    if (!text) {
        struct tf_dark_status ds;
        tf_dark_status_get(&ds);
        tf_dark_status_line(&ds, dl, sizeof dl);
        text = dl;
    }
    return !strcmp(text_at_y[STATUS_Y], text);
}

static int row_y(int i) { return ROW_Y0 + (i - top) * ROW_STEP; }
static int hint_y(int i) { return row_y(i) + (ROW_H - tf_font_body.height) / 2 + tf_font_body.ascent - tf_font_small.ascent; }

/* Fill rows a..b with junk; after a redraw each must be one flat colour (the fake font draws no pixels), so nothing
 * of an earlier hint or highlight can stay behind. */
static void soil_rows(int a, int b)
{
    for (int i = a; i <= b; i++)
        for (int y = row_y(i); y < row_y(i) + ROW_H; y++)
            memset(fb + y * PLAT_SCREEN_W + ROW_X, 0xAB, ROW_W);
}

static int row_flat(int i, int color)
{
    for (int y = row_y(i); y < row_y(i) + ROW_H; y++)
        for (int x = ROW_X; x < ROW_X + ROW_W; x++)
            if (fb[y * PLAT_SCREEN_W + x] != color)
                return 0;
    return 1;
}

static void set_recipe(int i, const char *name, const char *hint)
{
    fake_rcp[i].valid = 1;
    strcpy(fake_rcp[i].name, name);
    strcpy(fake_rcp[i].hint, hint);
}

static void recipe_rows_carry_their_hint(void)
{
    reset();
    fake_dark = (struct tf_dark_status){ TF_DS_WAITING, 'A', 0, 3, 1, 3, 0, "", "Canon busy", 0, 0 };
    memset(fake_rcp, 0, sizeof fake_rcp);
    memset(text_at_y, 0, sizeof text_at_y);
    set_recipe(1, "Portra 400", "Everyday, people, wandering");
    set_recipe(2, "Gold 200", "Short");
    button_cb(TRASH); tick();
    /* one column: after "* " + the widest hinted name + 24 px, on the 8 px grid (fake font: 8 px a character) */
    CHECK_EQ(hint_x, (ROW_X + ROW_PAD + 16 + 80 + HINT_GAP + 7) & ~7);
    CHECK_EQ(hint_x % 8, 0);
    CHECK(!strcmp(text_at_y[hint_y(1)], "Everyday, people, wandering"));
    CHECK(!strcmp(text_at_y[hint_y(2)], "Short"));
    CHECK_EQ(text_x_at_y[hint_y(1)], hint_x); CHECK_EQ(text_x_at_y[hint_y(2)], hint_x);
    CHECK_EQ(text_color_at_y[hint_y(1)], 65); CHECK_EQ(text_color_at_y[hint_y(2)], 65);     /* grey: an explanation */
    CHECK(hint_x + tf_text_width(&tf_font_small, fake_rcp[1].hint) <= ROW_X + ROW_W - ROW_PAD);
    CHECK(!text_at_y[hint_y(0)][0]);                       /* Stock, Develop now, Darkroom: no hint */
    CHECK(!text_at_y[hint_y(3)][0]);
    CHECK(!text_at_y[hint_y(4)][0]);
    CHECK(status_is(0));                                   /* the status line is the darkroom's, always */
    int b = blits;
    soil_rows(0, 1);
    button_cb(PLAT_BTN_DOWN); tick();                      /* highlight onto row 1 */
    CHECK_EQ(blits - b, 1);                                /* one flush: no flicker */
    CHECK(row_flat(0, PLAT_COLOR_BLACK)); CHECK(row_flat(1, PLAT_COLOR_CYAN));
    CHECK(!strcmp(text_at_y[hint_y(1)], "Everyday, people, wandering"));
    CHECK_EQ(text_color_at_y[hint_y(1)], PLAT_COLOR_BLACK);   /* black on the highlight, like the name */
    CHECK(status_is(0));
    soil_rows(1, 2);
    button_cb(PLAT_BTN_DOWN); tick();                      /* highlight off row 1, onto row 2 */
    CHECK(row_flat(1, PLAT_COLOR_BLACK)); CHECK(row_flat(2, PLAT_COLOR_CYAN));
    CHECK_EQ(text_color_at_y[hint_y(1)], 65);
    CHECK_EQ(text_color_at_y[hint_y(2)], PLAT_COLOR_BLACK);
    for (int i = 0; i < REFRESH_TICKS; i++) tick();
    CHECK(status_is(0));
    soil_rows(2, 3);
    button_cb(PLAT_BTN_DOWN); tick();                      /* Develop now */
    CHECK(row_flat(2, PLAT_COLOR_BLACK)); CHECK(row_flat(3, PLAT_COLOR_CYAN));
    CHECK_EQ(text_color_at_y[hint_y(2)], 65);
    /* an invalid recipe shows no hint */
    fake_rcp[2].valid = 0;
    memset(text_at_y, 0, sizeof text_at_y);
    button_cb(PLAT_BTN_UP); tick();
    CHECK(!text_at_y[hint_y(2)][0]);
    /* after a pick the status line is the recipe layer's, as before */
    button_cb(PLAT_BTN_UP); button_cb(PLAT_BTN_SET); tick();
    CHECK(status_is(tf_rcp_status()));
    CHECK(!strcmp(text_at_y[hint_y(1)], "Everyday, people, wandering"));
    button_cb(TRASH); tick();
    memset(fake_rcp, 0, sizeof fake_rcp);
    fake_dark = (struct tf_dark_status){ .code = TF_DS_IDLE, .mode = 'A' };
}

static void hints_follow_their_rows_when_the_list_scrolls(void)
{
    reset();
    memset(fake_rcp, 0, sizeof fake_rcp);
    fake_rcp_n = 12;                                       /* Stock, 11 recipes, then Develop now and Darkroom: 14 rows */
    char nm[TF_RCP_NAME_LEN], h[TF_RCP_NAME_LEN];
    for (int i = 1; i < 12; i++) {
        snprintf(nm, sizeof nm, "Name %d", i);
        snprintf(h, sizeof h, "Hint %d", i);
        set_recipe(i, nm, i == 5 ? "" : h);                /* row 5 has none */
    }
    button_cb(TRASH); tick();
    for (int i = 0; i < 9; i++) button_cb(PLAT_BTN_DOWN);
    memset(text_at_y, 0, sizeof text_at_y);
    soil_rows(top, top + ROW_VISIBLE - 1);
    tick();
    CHECK_EQ(top, 2);                                      /* scrolled: rows 2..9 */
    for (int i = top; i < top + ROW_VISIBLE; i++) {
        snprintf(h, sizeof h, "Hint %d", i);
        CHECK(!strcmp(text_at_y[hint_y(i)], i == 5 ? "" : h));
        CHECK(row_flat(i, i == 9 ? PLAT_COLOR_CYAN : PLAT_COLOR_BLACK));
    }
    CHECK_EQ(text_color_at_y[hint_y(9)], PLAT_COLOR_BLACK);
    CHECK_EQ(text_color_at_y[hint_y(8)], 65);
    for (int i = 0; i < 4; i++) button_cb(PLAT_BTN_DOWN);  /* to the last row: Develop now and Darkroom come into view */
    memset(text_at_y, 0, sizeof text_at_y);
    tick();
    CHECK_EQ(top, 6);
    CHECK(!text_at_y[hint_y(12)][0]); CHECK(!text_at_y[hint_y(13)][0]);
    CHECK(!strcmp(text_at_y[hint_y(11)], "Hint 11"));
    button_cb(TRASH); tick();
    fake_rcp_n = 3;
    memset(fake_rcp, 0, sizeof fake_rcp);
}

static void a_hint_too_wide_is_cut_with_dots(void)
{
    char out[TF_RCP_HINT_LEN + 3];
    fit_text(&tf_font_small, "abcdefghij", 80, out, sizeof out);   /* fake font: 8 px a character */
    CHECK(!strcmp(out, "abcdefghij"));
    fit_text(&tf_font_small, "abcdefghij", 79, out, sizeof out);
    CHECK(!strcmp(out, "abcdef..."));
    fit_text(&tf_font_small, "abcdefghij", 23, out, sizeof out);
    CHECK(!strcmp(out, ""));
    fit_text(&tf_font_small, "abcdefghij", -40, out, sizeof out);
    CHECK(!strcmp(out, ""));
}

static void arrows_pass_when_canon_owns_the_screen(void)
{
    reset();
    button_cb(TRASH); tick();
    canon(1, 2, 1);                            /* MENU came up under us */
    CHECK_EQ(button_cb(PLAT_BTN_DOWN), 0);
    CHECK_EQ(sel, 0);
}

/* Suppress and restore always pair, whichever way we close. */
static void suppress_pairs_with_restore_on_every_close_path(void)
{
    for (int path = 0; path < 4; path++) {
        reset();
        button_cb(TRASH); tick();
        CHECK(suppress_on);
        if (path == 0) button_cb(TRASH);
        if (path == 1) canon(1, 1, 1);         /* PLAY, seen by the tick */
        if (path == 2) canon(0, 0, 0);         /* display off */
        if (path == 3) { CHECK_EQ(button_cb(PLAT_BTN_FULLSHUTTER), 0); CHECK(!suppress_on); }  /* Canon draws its review at once */
        tick();
        CHECK(!suppress_on);
        CHECK_EQ(suppress_calls, 1);
        CHECK(unsuppress_calls >= 1);
        CHECK_EQ(restores, path == 0 ? 1 : 0); /* only our own close paints Canon's old screen back */
    }
}

static void no_suppression_without_opening(void)
{
    reset();
    canon(1, 1, 1);
    button_cb(TRASH); tick();
    CHECK_EQ(suppress_calls, 0);
    CHECK_EQ(unsuppress_calls, 0);
}

/* Redraw timing: a bench of 20 full redraws at the first open of a boot, a summary at every close. */
static void measures_and_logs_redraw_times(void)
{
    reset();
    button_cb(TRASH); tick();
    CHECK_EQ(nperf, 2);                                      /* bench: draw-to-buffer and full-flush */
    CHECK(!strncmp(perf_log[0], "perf bench draw-to-buffer n=20 ", 31));   /* 20 runs, 150 us per fake clock read */
    CHECK(strstr(perf_log[0], " min=150 avg=150 max=150 us"));
    CHECK(!strncmp(perf_log[1], "perf bench full-flush n=20 ", 27));
    button_cb(PLAT_BTN_DOWN); tick();
    button_cb(TRASH); tick();
    CHECK(nperf > 2);
    int seen_move = 0, seen_save = 0, seen_restore = 0;
    for (int i = 2; i < nperf && i < 24; i++) {
        CHECK(!strncmp(perf_log[i], "perf close ", 11));
        seen_move += strstr(perf_log[i], "highlight-move n=1 ") != 0;
        seen_save += strstr(perf_log[i], "save-under n=1 ") != 0;
        seen_restore += strstr(perf_log[i], "restore n=1 ") != 0;
    }
    CHECK_EQ(seen_move, 1); CHECK_EQ(seen_save, 1); CHECK_EQ(seen_restore, 1);
    int before = nperf;
    button_cb(TRASH); tick(); button_cb(TRASH); tick();      /* second session: no second bench */
    for (int i = before; i < nperf && i < 24; i++)
        CHECK(strstr(perf_log[i], "bench") == 0);
}

static void perf_log_is_capped(void)
{
    reset();
    for (int i = 0; i < 40; i++) { button_cb(TRASH); tick(); button_cb(TRASH); tick(); }
    CHECK(nperf <= PERF_LOG_MAX);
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
    CHECK_EQ(nui, 6);
}

int main(void)
{
    RUN(opens_and_consumes_on_idle_screen);
    RUN(passes_everywhere_else);
    RUN(trash_again_closes_and_restores);
    RUN(menu_passes_when_closed_and_is_a_consumed_noop_when_open);
    RUN(closed_passes_every_button_open_consumes_every_user_button);
    RUN(set_picks_the_highlighted_row_from_the_tick);
    RUN(shutter_and_system_events_always_pass);
    RUN(full_shutter_passes_and_gives_the_screen_to_canon);
    RUN(canon_taking_the_screen_closes_without_painting_back);
    RUN(trash_racing_a_canon_screen_passes);
    RUN(display_off_passes);
    RUN(no_memory_means_no_hook);
    RUN(panel_redraws_every_500ms_while_open);
    RUN(arrows_are_consumed_only_while_open_and_move_the_row);
    RUN(the_darkroom_rows_follow_the_recipes_and_do_not_block);
    RUN(recipe_rows_carry_their_hint);
    RUN(hints_follow_their_rows_when_the_list_scrolls);
    RUN(a_hint_too_wide_is_cut_with_dots);
    RUN(arrows_pass_when_canon_owns_the_screen);
    RUN(suppress_pairs_with_restore_on_every_close_path);
    RUN(no_suppression_without_opening);
    RUN(measures_and_logs_redraw_times);
    RUN(perf_log_is_capped);
    RUN(full_loop);
    return TEST_RESULT;
}
