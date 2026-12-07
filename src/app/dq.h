#ifndef T3I_DQ_H
#define T3I_DQ_H
/*
 * dq.h - the darkroom queue model (docs/m5-queue.md sections 4 and 5). Pure C, no plat calls: tests/host link it
 * unchanged. The file is T3IFILM/QUEUE.DAT, ASCII, one checksummed frame (frame.h):
 *
 *     T3IQ 1
 *     MODE A                                   A auto, M manual
 *     MARK 100CANON 9838                       highest JPEG ever enqueued (or seen at first enable); "MARK - 0000" = none
 *     DONE 1234                                developed in total
 *     P 100CANON I 9839 0 5049344 60 200 24 20 15   pending: folder, I=IMG_ M=_MG_, number, attempts, source bytes, look
 *     S 100CANON I 9700 3 D                    skipped: ... attempts, reason (D damaged, G gone, B not baseline, N name
 *     END 1a2b3c4d                             taken, F failed 3x); the last 16 are kept
 *
 * The queue is worked from the head: dq_next, dq_start, then dq_done / dq_skip / dq_fail / dq_unstart. The owner
 * (the darkroom task) rewrites the file after each of those, through plat_file_write_atomic.
 */

#define DQ_CAP        256       /* pending entries */
#define DQ_SKIP_KEEP  16        /* skipped entries kept in the file */
#define DQ_FILE_MAX   16384     /* encoded size bound (256 pending lines are about 11.5 KB) */
#define DQ_TRIES      3         /* starts before a photo is skipped as F */
#define DQ_DONE_MAX   99999999u

/* Skip reasons. */
#define DQ_R_DAMAGED  'D'
#define DQ_R_GONE     'G'
#define DQ_R_NOTBASE  'B'
#define DQ_R_NAME     'N'
#define DQ_R_FAILED   'F'

/* The look a photo is developed with, stored per entry: halation strength x100, threshold, radius px, grain
 * strength x10, grain size x10. The M4 look is DQ_LOOK_M4. */
struct dq_look {
    unsigned short hal_str, hal_thr, hal_rad, grain_str, grain_size;
};
#define DQ_LOOK_M4 { 60, 200, 24, 20, 15 }

struct dq_job {
    char folder[9];             /* DCIM folder, e.g. "100CANON" */
    char pre;                   /* 'I' IMG_nnnn.JPG, 'M' _MG_nnnn.JPG (Adobe RGB) */
    unsigned num;               /* 1..9999 */
    unsigned attempts;          /* starts so far, 0..DQ_TRIES */
    unsigned size;              /* source bytes when it was queued */
    struct dq_look look;
};

struct dq_skip {
    char folder[9];
    char pre;
    char reason;
    unsigned num, attempts;
};

struct dq {
    char mode;                  /* 'A' or 'M' */
    char mark_folder[9];        /* "" = no mark: every JPEG counts as new */
    unsigned mark_num;
    unsigned done;
    unsigned n;                 /* pending */
    struct dq_job p[DQ_CAP];
    unsigned ns;
    struct dq_skip s[DQ_SKIP_KEEP];
};

/* --- names --- */

/* 100..999 for a DCF folder name (3 digits 100-999 then 5 of A-Z 0-9 _), else 0. */
unsigned dq_folder_num(const char *folder);
/* "IMG_0001.JPG" or "_MG_0001.JPG" (number 0001-9999, upper case as Canon lists it): 1 and *pre, *num; else 0. */
int dq_name_parse(const char *name, char *pre, unsigned *num);
/* Source and output file names (13 bytes with the NUL): IMG_nnnn.JPG / _MG_nnnn.JPG, and T3I_nnnn.JPG. */
void dq_src_name(const struct dq_job *j, char out[13]);
void dq_out_name(const struct dq_job *j, char out[13]);

/* --- the file --- */

/* 1 if buf is a complete frame (magic, END line, matching sum): the check plat_file_recover uses. Content errors
 * are found by dq_load, which is what turns a file into QUEUE.BAD. */
int dq_valid(const void *buf, unsigned len);
/* Parse a whole file into q (zeroed first). 0, or -1 on any damage: bad frame or checksum, a line it does not
 * know, a line out of order, a bad value, a repeated (folder, number), too many lines. */
int dq_load(struct dq *q, const char *buf, unsigned len);
/* Bytes written, or -1 if it does not fit in max. */
int dq_encode(const struct dq *q, char *out, unsigned max);

/* --- the model --- */

/* A fresh queue: auto mode, no mark, nothing pending. */
void dq_init(struct dq *q);
void dq_set_mode(struct dq *q, char mode);
/* First enable (no valid file): the mark becomes the newest JPEG now and nothing is enqueued (folder NULL or ""
 * for a card with no JPEG at all). */
void dq_first_enable(struct dq *q, const char *folder, unsigned num);
/* Append one entry. 0, -1 queue full, -2 (folder, number) already pending, -3 bad argument. Does not move the mark. */
int dq_enqueue(struct dq *q, const char *folder, char pre, unsigned num, unsigned size, const struct dq_look *look);

/* The photo to work on, or NULL when nothing is pending. A head that was already started DQ_TRIES times is
 * skipped first as F (so a photo that hangs or crashes the camera is tried at most three times). */
const struct dq_job *dq_next(struct dq *q);
/* Count a start of the head (attempts+1); returns the new count. */
unsigned dq_start(struct dq *q);
/* Give a start back (an ABORT from the gate is not the photo's fault). */
void dq_unstart(struct dq *q);
/* The head is finished: remove it, done+1. */
void dq_done(struct dq *q);
/* The head is given up: remove it and keep a skipped line. */
void dq_skip(struct dq *q, char reason);
/* The head failed. G, B and N skip at once; D skips from the second start on and otherwise goes to the back for one
 * more try later; anything else goes to the back (dq_next skips it as F after DQ_TRIES starts). 1 if skipped. */
int dq_fail(struct dq *q, char reason);

/* --- finding new photos --- */

/* A scan collects the JPEGs above the mark from a card walk (folders: those dq_scan_folder_wanted accepts; every
 * file name offered), keeps the DQ_CAP lowest, and commits them in ascending order. */
struct dq_cand {
    unsigned key;               /* folder number * 10000 + file number */
    char folder[9];
    char pre;
    unsigned size;
};
struct dq_scan {
    unsigned mark_key;
    unsigned n;
    struct dq_cand c[DQ_CAP];
    unsigned newest_key;        /* the highest JPEG seen at all, mark or not (for dq_first_enable) */
    char newest_folder[9];
    unsigned newest_num;
};
void dq_scan_begin(struct dq_scan *sc, const struct dq *q);
/* 1 if the folder can hold new photos (a DCF name numbered at or above the mark's): list it. */
int dq_scan_folder_wanted(const struct dq_scan *sc, const char *folder);
/* One directory entry (size = its bytes; an empty file is not a photo and is passed over): JPEGs above the mark
 * are collected, anything else (CR2, MOV, odd names) is ignored. */
void dq_scan_offer(struct dq_scan *sc, const char *folder, const char *name, unsigned size);
/* Enqueue the collected photos in ascending order with the look, as many as fit; the mark moves to the last one
 * enqueued (so a full queue leaves the rest for the next scan). Returns how many were enqueued. */
unsigned dq_scan_commit(struct dq *q, const struct dq_scan *sc, const struct dq_look *look);

#endif
