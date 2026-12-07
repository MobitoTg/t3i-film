#ifndef T3I_DEVELOP_H
#define T3I_DEVELOP_H

/* Develop hook (M4 slice 3, a test hook for one on-body run; the real darkroom queue is M5).
 *
 * Takes the newest Canon JPEG on the card (highest DCIM folder, highest IMG_nnnn.JPG), applies halation 0.6
 * and mild grain with the coefficient-domain codec in src/codec, and writes the result as a NEW file next to it,
 * T3I_nnnn.JPG in T3IFILM/DEV (outside DCIM, created if missing), through T3I_nnnn.PRT and a rename. The original is only ever opened for reading.
 * Runs in the tf_ui task and blocks for the whole job (tens of seconds on the camera). Time per pass and the
 * working memory go to LOG.TXT. */

enum {
    TF_DEV_OK = 0,
    TF_DEV_SAFE = -1,           /* T3IFILM/SAFE exists */
    TF_DEV_BUSY = -2,           /* capture, recording, Canon screen, or state unknown (same guard as property writes) */
    TF_DEV_NO_SOURCE = -3,      /* no IMG_nnnn.JPG in the newest DCIM folder */
    TF_DEV_NO_MEM = -4,         /* Canon's heap could not give the working memory */
    TF_DEV_NOT_BASELINE = -5,   /* progressive/arithmetic/12-bit/odd layout: not touched */
    TF_DEV_READ = -6,           /* cannot read the source */
    TF_DEV_WRITE = -7,          /* cannot create or write the new file: card full or write-protected */
    TF_DEV_CODEC = -8           /* corrupt source data or the result failed its end check */
};

int tf_dev_run(void);
const char *tf_dev_status(void);    /* one line for the menu's status row */

#endif
