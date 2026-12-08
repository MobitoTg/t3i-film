/* The darkroom's words in the menu: status line, the two rows, and the overlay counter. */
#include <string.h>
#include "t3i_test.h"
#include "../../src/app/main.h"
#include "../../src/app/fmt.c"
#include "../../src/app/dark_text.c"

static struct tf_dark_status st(unsigned code, unsigned waiting, unsigned idx, unsigned batch, unsigned pct, const char *name, const char *why, int forced, char mode)
{
    struct tf_dark_status s;
    memset(&s, 0, sizeof s);
    s.code = code; s.waiting = waiting; s.index = idx; s.batch = batch; s.percent = pct; s.forced = forced; s.mode = mode;
    strcpy(s.name, name); strcpy(s.why, why);
    return s;
}
static char line[96];
#define LINE(s) (tf_dark_status_line(&(s), line, sizeof line), line)

static void the_status_line_says_what_the_worker_does(void)
{
    struct tf_dark_status s;
    s = st(TF_DS_FIRST, 0, 1, 0, 0, "", "", 0, 'A');
    CHECK(!strcmp(LINE(s), "Darkroom: waiting for first button"));
    s = st(TF_DS_START, 0, 1, 0, 0, "", "", 0, 'A'); CHECK(!strcmp(LINE(s), "Darkroom: starting"));
    s = st(TF_DS_WAITING, 3, 1, 3, 0, "", "Canon busy", 0, 'A'); CHECK(!strcmp(LINE(s), "Darkroom: 3 waiting"));
    s = st(TF_DS_WAITING, 3, 1, 3, 0, "", "Canon busy", 1, 'A'); CHECK(!strcmp(LINE(s), "Darkroom paused: Canon busy"));
    s = st(TF_DS_DEVELOP, 4, 2, 5, 64, "IMG_9840.JPG", "", 0, 'A'); CHECK(!strcmp(LINE(s), "Developing 2 of 5: IMG_9840 (64%)"));
    s = st(TF_DS_PAUSED_CARD, 2, 1, 2, 0, "", "card under 512 MB free", 0, 'A'); CHECK(!strcmp(LINE(s), "Darkroom paused: card under 512 MB free"));
    s = st(TF_DS_PAUSED_BATT, 2, 1, 2, 0, "", "battery low", 0, 'A'); CHECK(!strcmp(LINE(s), "Darkroom paused: battery low"));
    s = st(TF_DS_MANUAL, 2, 1, 2, 0, "", "", 0, 'M'); CHECK(!strcmp(LINE(s), "Darkroom: Manual, 2 waiting"));
    s = st(TF_DS_IDLE, 0, 1, 0, 0, "", "", 0, 'A'); CHECK(!strcmp(LINE(s), "Darkroom: all developed"));
    s = st(TF_DS_OFF_MEM, 0, 1, 0, 0, "", "not enough memory", 0, 'A'); CHECK(!strcmp(LINE(s), "Darkroom off: not enough memory"));
    s = st(TF_DS_SCAN, 0, 1, 0, 0, "", "", 0, 'A'); CHECK(!strcmp(LINE(s), "Darkroom: looking for new photos"));
    char small[12];
    s = st(TF_DS_FIRST, 0, 1, 0, 0, "", "", 0, 'A');
    tf_dark_status_line(&s, small, sizeof small);               /* never overruns */
    CHECK_EQ(strlen(small), 11);
}

static void the_rows_follow_the_state(void)
{
    char r[48];
    struct tf_dark_status s = st(TF_DS_WAITING, 3, 1, 3, 0, "", "", 0, 'A');
    tf_dark_row_develop(&s, r, sizeof r); CHECK(!strcmp(r, "  Develop now (3 waiting)"));
    s.forced = 1; tf_dark_row_develop(&s, r, sizeof r); CHECK(!strcmp(r, "  Stop developing"));
    tf_dark_row_mode(&s, r, sizeof r); CHECK(!strcmp(r, "  Darkroom: Auto"));
    s.mode = 'M'; tf_dark_row_mode(&s, r, sizeof r); CHECK(!strcmp(r, "  Darkroom: Manual"));
    s.mode = 0; tf_dark_row_mode(&s, r, sizeof r); CHECK(!strcmp(r, "  Darkroom: Auto"));       /* queue not loaded yet */
    s.stopping = 1; tf_dark_row_develop(&s, r, sizeof r); CHECK(!strcmp(r, "  Stopping... (finishing this photo)"));
    s = st(TF_DS_DEVELOP, 3, 1, 3, 40, "IMG_9840.JPG", "", 0, 'M'); s.stopping = 1;
    char l[96]; tf_dark_status_line(&s, l, sizeof l); CHECK(!strcmp(l, "Stopping: finishing IMG_9840 (40%)"));
    s.stopping = 0; s.held = 1; s.code = TF_DS_MANUAL; s.waiting = 4;
    tf_dark_status_line(&s, l, sizeof l); CHECK(!strcmp(l, "Darkroom: stopped, 4 waiting"));
    int seen = 0; tf_dark_overlay_line(&s, &seen, l, sizeof l); CHECK(!strcmp(l, "Darkroom: stopped, 4 waiting"));
    s.stopping = 1; s.held = 0; s.code = TF_DS_DEVELOP; tf_dark_overlay_line(&s, &seen, l, sizeof l); CHECK(!strcmp(l, "Stopping after this photo (40%)"));
}

static void the_overlay_counter_shows_only_while_there_is_something_to_say(void)
{
    char o[48];
    int seen = 0;
    struct tf_dark_status s = st(TF_DS_IDLE, 0, 1, 0, 0, "", "", 0, 'A');
    CHECK_EQ(tf_dark_overlay_line(&s, &seen, o, sizeof o), 0); CHECK_EQ(o[0], 0);   /* nothing ever waited: silent */
    s = st(TF_DS_START, 2, 1, 2, 0, "", "", 0, 'A');
    CHECK_EQ(tf_dark_overlay_line(&s, &seen, o, sizeof o), 0);
    s = st(TF_DS_WAITING, 3, 1, 3, 0, "", "", 0, 'A');
    CHECK_EQ(tf_dark_overlay_line(&s, &seen, o, sizeof o), 1); CHECK(!strcmp(o, "Darkroom: 3 waiting"));
    s = st(TF_DS_DEVELOP, 3, 2, 5, 64, "IMG_1.JPG", "", 0, 'A');
    CHECK_EQ(tf_dark_overlay_line(&s, &seen, o, sizeof o), 1); CHECK(!strcmp(o, "Developing 2 of 5 (64%)"));
    s = st(TF_DS_MANUAL, 2, 1, 2, 0, "", "", 0, 'M');
    CHECK_EQ(tf_dark_overlay_line(&s, &seen, o, sizeof o), 1); CHECK(!strcmp(o, "Darkroom: 2 waiting"));
    s = st(TF_DS_IDLE, 0, 1, 0, 0, "", "", 0, 'A');
    CHECK_EQ(tf_dark_overlay_line(&s, &seen, o, sizeof o), 1); CHECK(!strcmp(o, "Darkroom: all developed"));
    s = st(TF_DS_FIRST, 0, 1, 0, 0, "", "", 0, 'A');
    CHECK_EQ(tf_dark_overlay_line(&s, &seen, o, sizeof o), 0);
}

int main(void)
{
    RUN(the_status_line_says_what_the_worker_does);
    RUN(the_rows_follow_the_state);
    RUN(the_overlay_counter_shows_only_while_there_is_something_to_say);
    return TEST_RESULT;
}
