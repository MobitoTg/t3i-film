#ifndef T3I_DEVELOP_H
#define T3I_DEVELOP_H

#include "dq.h"

/* The develop (M4 slice 3-4 codec path, M5 refactor): one JPEG from the card is read three times (headers, halation
 * analysis, develop), the result goes to a new file T3IFILM/DEV/<DCIM folder>/T3I_nnnn.JPG through T3I_nnnn.PRT and
 * a rename. The original is only ever opened for reading, DCIM is never written, and an existing T3I_ file is never
 * replaced. Time per pass and the working memory go to LOG.TXT.
 *
 * tf_dev_job() is what the darkroom worker (M5) calls: source, destination and look come from the queue entry,
 * and a gate decides, before every card call and every 64 MCUs, whether to go on, wait (the files stay open and
 * the codec state stays in RAM) or give up the photo (close everything, delete the .PRT, TF_DEV_ABORTED).
 * tf_dev_run() is the M4 test hook (newest JPEG, replaces its own earlier output, blocks the calling task): the
 * Trash menu row and the emulator selftest use it. */

enum {
    TF_DEV_EXISTS = 1,          /* the output is already there: nothing done (not an error) */
    TF_DEV_OK = 0,
    TF_DEV_SAFE = -1,           /* T3IFILM/SAFE exists */
    TF_DEV_BUSY = -2,           /* capture, recording, Canon screen, or state unknown (same guard as property writes) */
    TF_DEV_NO_SOURCE = -3,      /* no IMG_nnnn.JPG in the newest DCIM folder */
    TF_DEV_NO_MEM = -4,         /* Canon's heap could not give the working memory */
    TF_DEV_NOT_BASELINE = -5,   /* progressive/arithmetic/12-bit/odd layout: not touched */
    TF_DEV_READ = -6,           /* cannot read the source */
    TF_DEV_WRITE = -7,          /* cannot create or write the new file: card full or write-protected */
    TF_DEV_CODEC = -8,          /* corrupt source data or the result failed its end check */
    TF_DEV_ABORTED = -9,        /* the gate said stop: nothing left behind, nothing logged as an error */
    TF_DEV_GONE = -10           /* the source is no longer on the card (deleted since it was queued) */
};

/* What the gate answers each time develop asks. PAUSE is asked again after about 50 ms. */
enum { TF_GATE_RUN = 0, TF_GATE_PAUSE = 1, TF_GATE_ABORT = 2 };

/* What develop's read callback returns to the codec when the gate said ABORT (the codec stops as for any I/O error). */
#define TF_DEV_RD_ABORT (-1000)

/* Develop one queue entry. gate may be NULL (always RUN). Does not touch the queue file: the caller owns it. */
int tf_dev_job(const struct dq_job *job, int (*gate)(void));
/* 1 if the output of this entry already exists (the queue step "already developed: mark it done"). */
int tf_dev_out_exists(const struct dq_job *job);
/* Boot sweep: delete every T3I_*.PRT in T3IFILM/DEV and in each folder under it (ours by name and place; a .PRT is
 * never a finished file). Logs each. Returns how many were removed. */
int tf_dev_sweep(void);

/* Pass 2 progress of the running job, 0-100 (MCUs done); 0 before it starts. */
unsigned tf_dev_percent(void);

int tf_dev_run(void);
const char *tf_dev_status(void);    /* one line for the menu's status row */

#endif
