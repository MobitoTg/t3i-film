#ifndef T3I_DARK_H
#define T3I_DARK_H
/*
 * dark.h - the darkroom worker (M5, docs/m5-queue.md): a low-priority task that finds new JPEGs, keeps T3IFILM/QUEUE.DAT and
 * develops one photo at a time whenever Canon is idle. Everything it knows about Canon comes from watched properties, the
 * half-shutter flag and the button stamp; it never writes a property, never writes in DCIM and never opens a Canon file for
 * writing.
 */

/* What the worker is doing, for the menu's status line (S4). */
enum {
    TF_DS_START = 0,            /* waiting after power-on (boot sweep, 5 s, then the boot scan) */
    TF_DS_IDLE,                 /* nothing waiting */
    TF_DS_WAITING,              /* photos waiting, Canon busy or recently used */
    TF_DS_SCAN,
    TF_DS_DEVELOP,
    TF_DS_PAUSED_CARD,          /* free space under the floor, or unknown */
    TF_DS_PAUSED_BATT,          /* battery low */
    TF_DS_MANUAL,               /* photos waiting, mode Manual and no "Develop now" */
    TF_DS_OFF_MEM,              /* Canon's heap refused the working memory: off until the next boot */
    TF_DS_FIRST                 /* no user key since power-on and Canon still reports gui_state 1: the worker waits for one */
};

struct tf_dark_status {
    unsigned code;              /* TF_DS_ */
    char mode;                  /* 'A' auto, 'M' manual (QUEUE.DAT MODE); 0 before the queue is loaded */
    int forced;                 /* "Develop now" is on */
    unsigned waiting;           /* photos in the queue (the one being developed included) */
    unsigned index, batch;      /* "2 of 5": this run's position and size */
    unsigned percent;           /* pass 2 progress of the current photo */
    char name[13];              /* IMG_9840.JPG while developing */
    char why[32];               /* the reason Canon counts as busy, or the guard that holds the queue */
};

/* Create the worker task. Call once, from tf_run, after the SAFE check (with SAFE no task exists at all). */
void tf_dark_start(void);

/* A user key was pressed (button hook, Canon's gui task): one volatile write. Our own menu's keys are not reported. */
void tf_dark_input(void);

/* "Develop now": waives the quiet timer and the Manual mode until the queue is empty. */
void tf_dark_force(int on);
int tf_dark_forced(void);

/* Copy of the worker's latest published state (a seqlock read: always a consistent snapshot). */
void tf_dark_status_get(struct tf_dark_status *out);

/* The menu's Auto/Manual row: ask the worker to flip the mode (it owns the queue; it rewrites QUEUE.DAT). */
void tf_dark_mode_toggle(void);

/* The worker's two halves, public so tests/host can drive them with a fake card and a fake clock. tf_dark_boot: recover and
 * load the queue, sweep stale .PRT files (0, or -1 when the working memory was refused). tf_dark_step: one pass of the loop;
 * returns 1 if it did card work (call again at once), 0 if it is waiting (sleep about 250 ms). */
int tf_dark_boot(void);
int tf_dark_step(void);

#endif
