/* dark_gate.c - see dark_gate.h. Rows are in the order of docs/m5-queue.md section 3. */
#include "dark_gate.h"

/* Screens where Canon can only show a value or a menu entry: wait, do not give up. 0x23, 0x26 and 0x2B were seen on the
 * body (gui_state 9 and 10, M5 S3/S4 visit) when a setting button was pressed; they cost a develop each when they aborted. */
static int pause_screen(int gm)
{
    return gm == 4 || gm == 5 || gm == 6 || gm == 8 || gm == 9 || gm == 0x10 || gm == 0x1F || gm == 0x22 ||
           gm == 0x23 || gm == 0x26 || gm == 0x2B;
}

static int judge(const struct tf_dark_snap *s, const char **why)
{
    const char *w = "";
    int r = TF_DARK_PAUSE;

    if (!s->known)
        w = "Canon state unknown";
    else if (s->gui_mode == TF_DARK_GM_PLAY || s->gui_mode == TF_DARK_GM_MENU || s->gui_state == 1 || s->gui_state == 2) {
        *why = "Canon playback or menu";
        return TF_DARK_ABORT;           /* files can be erased or the card formatted here */
    } else if (s->gui_mode != 0 && !pause_screen(s->gui_mode) && s->gui_state != 9 && s->gui_state != 10) {
        /* gui_state 9 and 10 are Canon's setting dialogs and Q screen (never erase or format): wait for those whatever the mode */
        *why = "unknown Canon screen";
        return TF_DARK_ABORT;
    } else if (s->rec != 0 || s->movie_mode)
        w = "movie mode";
    else if (s->lv)
        w = "live view";
    else if (s->job != 0)
        w = "Canon busy";
    else if (s->half)
        w = "half-press";
    else if (s->gui_state != 0 || s->gui_mode != 0)     /* review (3, 12, 0x10), Q (9, 0x1F), settings dialogs (9, 10), anything else */
        w = "Canon screen";
    else if (s->ms_since_input < TF_DARK_QUIET_MS && !s->forced)
        w = "recent button";
    else
        r = TF_DARK_RUN;

    if (r == TF_DARK_PAUSE && s->paused_ms > TF_DARK_PAUSE_MAX_MS)
        r = TF_DARK_ABORT;
    *why = w;
    return r;
}

int tf_dark_decide(const struct tf_dark_snap *s)
{
    const char *w;
    return judge(s, &w);
}

const char *tf_dark_why(const struct tf_dark_snap *s)
{
    const char *w;
    judge(s, &w);
    return w;
}
