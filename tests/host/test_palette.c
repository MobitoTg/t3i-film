/* Palette entry encode/decode and the "did Canon reset our entries?" detector. */
#include <string.h>
#include "t3i_test.h"

#define VERSION "testhash"
#include "../../src/app/main.c"
#include "../../src/app/ui.c"
#include "../../src/app/palette.c"
#include "fake_plat.h"


static void reset(void)
{
    has_boot = screen_up = 1; has_safe = 0;
    ticks = logs = 0; PAL_RESET();
}

static void entry_encode_decode(void)
{
    CHECK_EQ(tf_pal_pack(3, 0, 0, 0), 0x03000000u);          /* true black, opaque */
    CHECK_EQ(tf_pal_pack(3, 0xFF, 0, 0), 0x03ff0000u);
    CHECK_EQ(tf_pal_pack(0, 0xfc, 0, 0), 0x00fc0000u);       /* Canon's index 0: transparent */
    CHECK_EQ(tf_pal_pack(3, 0x46, -34, 0x7f), 0x0346de7fu);  /* a real Canon entry, U signed */
    int op, y, u, v;
    tf_pal_unpack(0x0346de7fu, &op, &y, &u, &v);
    CHECK_EQ(op, 3); CHECK_EQ(y, 0x46); CHECK_EQ(u, -34); CHECK_EQ(v, 0x7f);
    tf_pal_unpack(tf_pal_pack(1, 200, -128, 127), &op, &y, &u, &v);
    CHECK_EQ(op, 1); CHECK_EQ(y, 200); CHECK_EQ(u, -128); CHECK_EQ(v, 127);
}

static void kinds_of_canon_screen(void)
{
    CHECK_EQ(tf_pal_kind(0, 0, 0), PAL_IDLE);
    CHECK_EQ(tf_pal_kind(1, 2, 0), PAL_MENU);
    CHECK_EQ(tf_pal_kind(1, 1, 0), PAL_PLAY);
    CHECK_EQ(tf_pal_kind(9, 0x1F, 0), PAL_Q);
    CHECK_EQ(tf_pal_kind(3, 0, 0), PAL_REVIEW);
    CHECK_EQ(tf_pal_kind(0, 0, 1), PAL_DISPLAY_BACK);        /* display just came back */
    CHECK_EQ(tf_pal_kind(0, 5, 0), PAL_OTHER);
}

static void writes_once_and_verifies(void)
{
    reset();
    tf_pal_tick(0, 0, 1, 0);
    CHECK(tf_pal_ok());
    CHECK_EQ(pal_writes, TF_PAL_N);
    CHECK_EQ(pal_disp[TF_PAL_BLACK], 0x03000000u);           /* true black */
    CHECK_EQ(pal_disp[TF_PAL_WHITE], 0x03eb0000u);           /* Canon white Y, no chroma */
    CHECK_EQ(pal_disp[TF_PAL_GREY1], 0x035c0000u);           /* Canon's grey 51 luma, no chroma */
    CHECK_EQ(pal_disp[TF_PAL_GREY2], 0x03a50000u);
    CHECK_EQ(pal_disp[TF_PAL_CYAN], 0x03a0f0d0u);            /* Canon's cyan, forced opaque */
    CHECK(npal >= 15);                                       /* Canon's entries were logged */
    CHECK_EQ(tf_pal_black(), TF_PAL_BLACK);
    CHECK_EQ(tf_pal_white(), TF_PAL_WHITE);
    for (int i = 0; i < 50; i++) tf_pal_tick(0, 0, 1, 0);
    CHECK_EQ(pal_writes, TF_PAL_N);                          /* intact: nothing rewritten */
    CHECK_EQ(tf_pal_resets(PAL_IDLE), 0);
}

static void falls_back_to_canon_colours_when_not_verified(void)
{
    reset(); pal_stuck = 1;                                  /* writes accepted but never show */
    tf_pal_tick(0, 0, 1, 0);
    CHECK(!tf_pal_ok());
    CHECK_EQ(tf_pal_black(), PLAT_COLOR_BLACK);
    CHECK_EQ(tf_pal_cyan(), PLAT_COLOR_CYAN);
    CHECK_EQ(tf_pal_grey1(), 51);
    reset(); pal_write_fails = 1;                            /* display clock off */
    tf_pal_tick(0, 0, 1, 0);
    CHECK(!tf_pal_ok());
    CHECK_EQ(tf_pal_white(), PLAT_COLOR_WHITE);
}

static void canon_reset_is_detected_counted_per_screen_and_rewritten(void)
{
    reset();
    tf_pal_tick(0, 0, 1, 0);
    memset(&pal_disp[TF_PAL_BLACK], 0, TF_PAL_N * sizeof(unsigned));   /* Canon entered MENU and reset them */
    for (int i = 0; i < 10; i++) tf_pal_tick(1, 2, 1, 0);              /* closed: noticed within a second */
    CHECK_EQ(tf_pal_resets(PAL_MENU), 1);
    CHECK(tf_pal_ok());
    CHECK_EQ(pal_disp[TF_PAL_BLACK], 0x03000000u);                     /* put back */
    pal_disp[TF_PAL_CYAN] = 0x1234;                                    /* later, in PLAY */
    for (int i = 0; i < 10; i++) tf_pal_tick(1, 1, 1, 0);
    CHECK_EQ(tf_pal_resets(PAL_PLAY), 1);
    CHECK_EQ(tf_pal_resets(PAL_MENU), 1);
    CHECK_EQ(tf_pal_resets(PAL_IDLE), 0);
}

static void checks_every_tick_while_menu_open_once_a_second_when_closed(void)
{
    reset();
    tf_pal_tick(0, 0, 1, 0);
    pal_disp[TF_PAL_GREY2] = 7;
    tf_pal_tick(0, 0, 1, 1);                                 /* menu open: caught on the very next tick */
    CHECK_EQ(tf_pal_resets(PAL_IDLE), 1);
    pal_disp[TF_PAL_GREY2] = 7;
    int n = 0;
    while (tf_pal_resets(PAL_IDLE) == 1 && n < 20) { tf_pal_tick(0, 0, 1, 0); n++; }
    CHECK(n > 1 && n <= 10);                                 /* closed: waits for the 1 s check */
}

static void display_off_pauses_checks_and_return_is_its_own_kind(void)
{
    reset();
    tf_pal_tick(0, 0, 1, 0);
    memset(&pal_disp[TF_PAL_BLACK], 0, TF_PAL_N * sizeof(unsigned));
    for (int i = 0; i < 30; i++) tf_pal_tick(0, 0, 0, 0);    /* blanked: no writes, no verdicts */
    CHECK_EQ(pal_writes, TF_PAL_N);
    CHECK(!tf_pal_ok());
    CHECK_EQ(tf_pal_black(), PLAT_COLOR_BLACK);              /* menu would use Canon's colours */
    tf_pal_tick(0, 0, 1, 0);                                 /* back on: checked at once, not after a second */
    CHECK_EQ(tf_pal_resets(PAL_DISPLAY_BACK), 1);
    CHECK(tf_pal_ok());
    CHECK_EQ(pal_disp[TF_PAL_BLACK], 0x03000000u);
}

static void log_is_bounded(void)
{
    reset();
    tf_pal_tick(0, 0, 1, 0);
    for (int i = 0; i < 500; i++) {
        pal_disp[TF_PAL_BLACK] = i + 1;
        tf_pal_tick(0, 0, 1, 1);
    }
    CHECK(npal <= 60);
}

int main(void)
{
    RUN(entry_encode_decode);
    RUN(kinds_of_canon_screen);
    RUN(writes_once_and_verifies);
    RUN(falls_back_to_canon_colours_when_not_verified);
    RUN(canon_reset_is_detected_counted_per_screen_and_rewritten);
    RUN(checks_every_tick_while_menu_open_once_a_second_when_closed);
    RUN(display_off_pauses_checks_and_return_is_its_own_kind);
    RUN(log_is_bounded);
    return TEST_RESULT;
}
