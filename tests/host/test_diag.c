/* Read-only palette / mode dial / live view diagnostics (palette.c). */
#include <string.h>
#include "t3i_test.h"

#define VERSION "testhash"
#include "../../src/app/main.c"
#include "../../src/app/ui.c"
#include "../../src/app/fmt.c"
#include "../../src/app/palette.c"
#include "fake_plat.h"

/* palette.c keeps its state in function statics; every test therefore uses its own sequence from
 * the same boot, in order. */
static void tick(int gs, int gm, int on) { tf_diag_tick(gs, gm, on); }

static void quiet_while_nothing_changes(void)
{
    fake_pal[1] = 0x03eb0000u; fake_pal[2] = 0x03000000u; fake_pal[5] = 0x039029b0u;
    fake_pal[51] = 0x035c0000u; fake_pal[65] = 0x03a50000u;
    for (int i = 0; i < 50; i++) tick(0, 0, 1);
    CHECK_EQ(ndiag, 0);
}

static void logs_a_palette_change_once_with_gui_state(void)
{
    fake_pal[2] = 0x03100020u;                               /* Canon swapped black during a mode change */
    for (int i = 0; i < 12; i++) tick(0, 0, 1);              /* noticed within a second */
    CHECK_EQ(ndiag, 1);
    CHECK(!strcmp(diag_log[0], "pal change idx=2 old=03000000 new=03100020 gui state=0 mode=0"));
    for (int i = 0; i < 30; i++) tick(0, 0, 1);
    CHECK_EQ(ndiag, 1);                                      /* once, not every second */
    fake_pal[2] = 0x03000000u;                               /* and back */
    tick(1, 2, 1);                                           /* a gui mode change checks at once */
    CHECK_EQ(ndiag, 2);
    CHECK(!strcmp(diag_log[1], "pal change idx=2 old=03100020 new=03000000 gui state=1 mode=2"));
}

static void display_off_is_not_looked_at(void)
{
    fake_pal[5] = 0x1234;
    for (int i = 0; i < 30; i++) tick(0, 0, 0);
    CHECK_EQ(ndiag, 2);
    tick(0, 0, 1); tick(0, 0, 1);
    for (int i = 0; i < 10; i++) tick(0, 0, 1);
    CHECK_EQ(ndiag, 3);
    CHECK(strstr(diag_log[2], "pal change idx=5 old=039029b0 new=00001234"));
}

static void mode_dial_and_live_view_changes_are_logged(void)
{
    int n = ndiag;
    fake_mode_prop = 1;                                      /* Av */
    tick(0, 0, 1);
    CHECK_EQ(ndiag, n + 1);
    CHECK(!strcmp(diag_log[n], "mode dial: shooting mode=1 gui state=0 mode=0"));
    tick(0, 0, 1);
    CHECK_EQ(ndiag, n + 1);                                  /* unchanged: silent */
    fake_mode_prop = 0xFF; tick(0, 0, 1); fake_mode_prop = 3; tick(0, 0, 1);   /* the odd values in between */
    CHECK_EQ(ndiag, n + 3);
    fake_lv_prop = 0; tick(0, 0, 1);
    CHECK(!strcmp(diag_log[n + 3], "live view action=0 gui state=0 mode=0"));
}

static void log_is_capped(void)
{
    for (int i = 0; i < 200; i++) { fake_mode_prop = 10 + i; tick(0, 0, 1); }
    CHECK(ndiag <= DIAG_MAX);
}

/* The diagnostics are read-only by construction: the fake has no palette write call to record. */
int main(void)
{
    RUN(quiet_while_nothing_changes);
    RUN(logs_a_palette_change_once_with_gui_state);
    RUN(display_off_is_not_looked_at);
    RUN(mode_dial_and_live_view_changes_are_logged);
    RUN(log_is_capped);
    return TEST_RESULT;
}
