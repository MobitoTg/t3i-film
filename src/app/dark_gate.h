#ifndef T3I_DARK_GATE_H
#define T3I_DARK_GATE_H
/*
 * dark_gate.h - the darkroom's idle decision (docs/m5-queue.md section 3, amended by section 15). Pure C, no plat
 * calls: the worker fills a snapshot from cheap reads and asks tf_dark_decide(). The answer uses the same values as
 * the develop gate (develop.h TF_GATE_RUN/PAUSE/ABORT).
 */

enum { TF_DARK_RUN = 0, TF_DARK_PAUSE = 1, TF_DARK_ABORT = 2 };

#define TF_DARK_QUIET_MS      2000      /* no user key for this long before the worker may run */
#define TF_DARK_PAUSE_MAX_MS  30000     /* a pause this long becomes an ABORT: no files held open for long */

/* Canon GUI mode values (600D, platform consts.h): 0 idle, 1 PLAY, 2 MENU, 4 picture style, 5 WB, 6 image quality,
 * 8 drive mode, 9 focus mode, 0x10 quick review (seen on the body for about 2.8 s after each shot), 0x1F Q menu,
 * 0x22 flash AE. */
#define TF_DARK_GM_PLAY 1
#define TF_DARK_GM_MENU 2

struct tf_dark_snap {
    int known;                  /* GUI_STATE, JOB_STATE and MVR_REC have all been delivered */
    int job;                    /* JOB_STATE: 0 idle */
    int gui_state;
    int gui_mode;
    int rec;                    /* MVR_REC_START: 0 not recording */
    int movie_mode;             /* the mode dial is on movie */
    int lv;                     /* live view is on (or anything but "stopped") */
    int half;                   /* the half-shutter flag */
    unsigned ms_since_input;    /* since the last user key (our own menu's keys do not count) */
    int forced;                 /* "Develop now" is active: waives the quiet timer only */
    unsigned paused_ms;         /* how long the worker has been continuously paused (0 when running) */
};

/* TF_DARK_RUN, PAUSE or ABORT. ABORT screens (PLAY, MENU, any screen not on the table) abort at once; every PAUSE
 * becomes an ABORT after TF_DARK_PAUSE_MAX_MS. */
int tf_dark_decide(const struct tf_dark_snap *s);
/* A short reason for the same decision (for the status line and the log); "" for RUN. */
const char *tf_dark_why(const struct tf_dark_snap *s);

#endif
