/* The darkroom gate's truth table (docs/m5-queue.md section 3, amended by section 15): every row of the table, the
 * order between rows, the unknown values, the 30 s expiry, and a brute-force check over the whole input space. */
#include <string.h>
#include "t3i_test.h"
#include "../../src/app/dark_gate.c"

/* An idle camera: everything delivered, nothing going on, no recent key. */
static struct tf_dark_snap idle(void)
{
    struct tf_dark_snap s;
    memset(&s, 0, sizeof s);
    s.known = 1;
    s.ms_since_input = 60000;
    return s;
}

#define EXPECT(s, want) CHECK_EQ(tf_dark_decide(&(s)), (want))

static void an_idle_camera_runs(void)
{
    struct tf_dark_snap s = idle();
    EXPECT(s, TF_DARK_RUN);
    CHECK(!strcmp(tf_dark_why(&s), ""));
}

static void unknown_state_pauses_then_aborts_after_30_s(void)
{
    struct tf_dark_snap s = idle();
    s.known = 0;
    EXPECT(s, TF_DARK_PAUSE);
    s.paused_ms = 30000;
    EXPECT(s, TF_DARK_PAUSE);               /* the limit is "more than 30 s" */
    s.paused_ms = 30001;
    EXPECT(s, TF_DARK_ABORT);
    /* unknown beats everything else: the other fields mean nothing yet */
    s = idle(); s.known = 0; s.gui_mode = TF_DARK_GM_PLAY;
    EXPECT(s, TF_DARK_PAUSE);
}

static void play_and_menu_abort_at_once(void)
{
    struct tf_dark_snap s = idle();
    s.gui_mode = TF_DARK_GM_PLAY; s.gui_state = 1;
    EXPECT(s, TF_DARK_ABORT);
    s.gui_mode = TF_DARK_GM_MENU;
    EXPECT(s, TF_DARK_ABORT);
    s = idle(); s.gui_state = 1;            /* gui_state 1 alone (the boot value) */
    EXPECT(s, TF_DARK_ABORT);
    s.gui_state = 2;
    EXPECT(s, TF_DARK_ABORT);
    /* even when busy for other reasons, and with no pause time behind it */
    s = idle(); s.gui_mode = TF_DARK_GM_PLAY; s.job = 0x0B; s.half = 1; s.rec = 2;
    EXPECT(s, TF_DARK_ABORT);
    CHECK(!strcmp(tf_dark_why(&s), "Canon playback or menu"));
}

static void a_screen_not_on_the_table_aborts(void)
{
    int odd[] = { 3, 7, 0x0A, 0x11, 0x1E, 0x20, 0x21, 0x44, 0x7F, 255, -1 };
    for (unsigned i = 0; i < sizeof odd / sizeof odd[0]; i++) {
        struct tf_dark_snap s = idle();
        s.gui_mode = odd[i];
        EXPECT(s, TF_DARK_ABORT);
        CHECK(!strcmp(tf_dark_why(&s), "unknown Canon screen"));
    }
}

static void movie_and_live_view_pause_and_nothing_starts_there(void)
{
    struct tf_dark_snap s = idle();
    s.rec = 1; EXPECT(s, TF_DARK_PAUSE);
    s.rec = 2; EXPECT(s, TF_DARK_PAUSE);
    s = idle(); s.movie_mode = 1; EXPECT(s, TF_DARK_PAUSE);
    s = idle(); s.lv = 1; EXPECT(s, TF_DARK_PAUSE);
    s.forced = 1; EXPECT(s, TF_DARK_PAUSE);                 /* forced does not waive live view */
    s.paused_ms = 40000; EXPECT(s, TF_DARK_ABORT);
    s = idle(); s.rec = 2; s.paused_ms = 31000; EXPECT(s, TF_DARK_ABORT);
}

static void a_capture_or_card_job_pauses(void)
{
    int jobs[] = { 0x0B, 0x0A, 1, 7 };
    for (unsigned i = 0; i < sizeof jobs / sizeof jobs[0]; i++) {
        struct tf_dark_snap s = idle();
        s.job = jobs[i];
        EXPECT(s, TF_DARK_PAUSE);
        CHECK(!strcmp(tf_dark_why(&s), "Canon busy"));
    }
}

static void the_half_shutter_pauses(void)
{
    struct tf_dark_snap s = idle();
    s.half = 1;
    EXPECT(s, TF_DARK_PAUSE);
    s.forced = 1;
    EXPECT(s, TF_DARK_PAUSE);
}

static void review_q_and_dialogs_pause_not_abort(void)
{
    /* quick review as seen on the body: gui_state 3 with gui_mode 0x10 */
    struct tf_dark_snap s = idle();
    s.gui_state = 3; s.gui_mode = 0x10;
    EXPECT(s, TF_DARK_PAUSE);
    s.gui_mode = 0;  EXPECT(s, TF_DARK_PAUSE);              /* gui_state 3 alone */
    s = idle(); s.gui_mode = 0x10; EXPECT(s, TF_DARK_PAUSE);  /* mode alone: without 0x10 on the table every shot would abort */
    s = idle(); s.gui_state = 12; EXPECT(s, TF_DARK_PAUSE);
    s = idle(); s.gui_state = 9; s.gui_mode = 0x1F; EXPECT(s, TF_DARK_PAUSE);
    /* seen on the body, M5 S3/S4 visit: 9/0x23, 10/0x2B, 10/0x26 aborted two develops */
    s = idle(); s.gui_state = 9;  s.gui_mode = 0x23; EXPECT(s, TF_DARK_PAUSE);
    s = idle(); s.gui_state = 10; s.gui_mode = 0x2B; EXPECT(s, TF_DARK_PAUSE);
    s = idle(); s.gui_state = 10; s.gui_mode = 0x26; EXPECT(s, TF_DARK_PAUSE);
    s = idle(); s.gui_state = 10; s.gui_mode = 0x55; EXPECT(s, TF_DARK_PAUSE);   /* a dialog state wins over an unlisted mode */
    s = idle(); s.gui_state = 9;  s.gui_mode = 0x2B; s.paused_ms = 30001; EXPECT(s, TF_DARK_ABORT);
    int dialogs[] = { 4, 5, 6, 8, 9, 0x1F, 0x22, 0x23, 0x26, 0x2B };
    for (unsigned i = 0; i < sizeof dialogs / sizeof dialogs[0]; i++) {
        s = idle(); s.gui_mode = dialogs[i];
        EXPECT(s, TF_DARK_PAUSE);
    }
    s = idle(); s.gui_state = 3; s.gui_mode = 0x10; s.paused_ms = 30001;
    EXPECT(s, TF_DARK_ABORT);                               /* a review that lasts 30 s is not a review */
    s = idle(); s.gui_state = 5;                            /* a gui_state we do not know: wait, never start */
    EXPECT(s, TF_DARK_PAUSE);
}

static void a_recent_key_pauses_unless_forced(void)
{
    struct tf_dark_snap s = idle();
    s.ms_since_input = 0;    EXPECT(s, TF_DARK_PAUSE);
    s.ms_since_input = 1999; EXPECT(s, TF_DARK_PAUSE);
    s.ms_since_input = 2000; EXPECT(s, TF_DARK_RUN);
    s.ms_since_input = 5;    s.forced = 1; EXPECT(s, TF_DARK_RUN);
    CHECK(!strcmp(tf_dark_why(&s), ""));
}

static void a_long_pause_aborts_but_a_short_one_does_not(void)
{
    struct tf_dark_snap s = idle();
    s.half = 1;
    s.paused_ms = 29999; EXPECT(s, TF_DARK_PAUSE);
    s.paused_ms = 30000; EXPECT(s, TF_DARK_PAUSE);
    s.paused_ms = 30001; EXPECT(s, TF_DARK_ABORT);
    /* running is never touched by the pause counter */
    s = idle(); s.paused_ms = 99999; EXPECT(s, TF_DARK_RUN);
}

/* An independent statement of the table, for the brute-force check below. */
static int expected(const struct tf_dark_snap *s)
{
    if (!s->known) return s->paused_ms > 30000 ? TF_DARK_ABORT : TF_DARK_PAUSE;
    int play_menu = s->gui_mode == 1 || s->gui_mode == 2 || s->gui_state == 1 || s->gui_state == 2;
    int table = s->gui_mode == 0 || s->gui_mode == 4 || s->gui_mode == 5 || s->gui_mode == 6 || s->gui_mode == 8 ||
                s->gui_mode == 9 || s->gui_mode == 0x10 || s->gui_mode == 0x1F || s->gui_mode == 0x22 ||
                s->gui_mode == 0x23 || s->gui_mode == 0x26 || s->gui_mode == 0x2B || s->gui_state == 9 || s->gui_state == 10;
    if (play_menu || !table) return TF_DARK_ABORT;
    int busy = s->rec || s->movie_mode || s->lv || s->job || s->half || s->gui_state != 0 || s->gui_mode != 0 ||
               (s->ms_since_input < 2000 && !s->forced);
    if (!busy) return TF_DARK_RUN;
    return s->paused_ms > 30000 ? TF_DARK_ABORT : TF_DARK_PAUSE;
}

static void the_whole_input_space_agrees_with_the_table(void)
{
    static const int states[] = { 0, 1, 2, 3, 5, 9, 10, 12 };
    static const int modes[] = { 0, 1, 2, 4, 6, 7, 0x10, 0x1F, 0x22, 0x2B, 0x44 };
    static const int jobs[] = { 0, 0x0B };
    static const int recs[] = { 0, 2 };
    static const unsigned inputs[] = { 0, 1999, 2000, 60000 };
    static const unsigned pauses[] = { 0, 30000, 30001 };
    long n = 0, runs = 0;
    for (int known = 0; known <= 1; known++)
    for (unsigned a = 0; a < sizeof states / sizeof states[0]; a++)
    for (unsigned b = 0; b < sizeof modes / sizeof modes[0]; b++)
    for (unsigned c = 0; c < sizeof jobs / sizeof jobs[0]; c++)
    for (unsigned d = 0; d < sizeof recs / sizeof recs[0]; d++)
    for (int movie = 0; movie <= 1; movie++)
    for (int lv = 0; lv <= 1; lv++)
    for (int half = 0; half <= 1; half++)
    for (unsigned e = 0; e < sizeof inputs / sizeof inputs[0]; e++)
    for (int forced = 0; forced <= 1; forced++)
    for (unsigned f = 0; f < sizeof pauses / sizeof pauses[0]; f++) {
        struct tf_dark_snap s = { known, jobs[c], states[a], modes[b], recs[d], movie, lv, half, inputs[e], forced, pauses[f] };
        int got = tf_dark_decide(&s), want = expected(&s);
        n++;
        runs += got == TF_DARK_RUN;
        if (got != want) {
            CHECK_EQ(got, want);
            return;
        }
        /* RUN always has an empty reason, anything else a reason */
        CHECK((got == TF_DARK_RUN) == (tf_dark_why(&s)[0] == 0));
        /* forced waives only the quiet timer: with it off the answer is never "more running" */
        struct tf_dark_snap u = s;
        u.forced = 0;
        CHECK(got != TF_DARK_RUN || tf_dark_decide(&u) == TF_DARK_RUN || s.ms_since_input < 2000);
        /* a longer pause never turns a stop into RUN */
        u = s; u.paused_ms = 99999;
        CHECK((got == TF_DARK_RUN) == (tf_dark_decide(&u) == TF_DARK_RUN));
    }
    CHECK(n > 100000 && runs > 0);
}

int main(void)
{
    RUN(an_idle_camera_runs);
    RUN(unknown_state_pauses_then_aborts_after_30_s);
    RUN(play_and_menu_abort_at_once);
    RUN(a_screen_not_on_the_table_aborts);
    RUN(movie_and_live_view_pause_and_nothing_starts_there);
    RUN(a_capture_or_card_job_pauses);
    RUN(the_half_shutter_pauses);
    RUN(review_q_and_dialogs_pause_not_abort);
    RUN(a_recent_key_pauses_unless_forced);
    RUN(a_long_pause_aborts_but_a_short_one_does_not);
    RUN(the_whole_input_space_agrees_with_the_table);
    return TEST_RESULT;
}
