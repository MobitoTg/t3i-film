/*
 * develop.c - see develop.h.
 *
 * Passes: (1) read headers; (2) halation analysis, decode only; (3) decode, halation + grain, re-encode, write.
 * The source is opened three times and always read front to back in 16 KB pieces. Every byte of the original that
 * we do not change (EXIF, Canon markers, tables) is copied by the codec; only the scan data differs.
 */
#include <stdint.h>
#include <string.h>
#include "main.h"
#include "plat.h"
#include "develop.h"
#include "stats.h"
#include "../codec/jpegc.h"
#include "../codec/grain.h"
#include "../codec/halation.h"

#define DCIM        "B:/DCIM"
#define DEV_DIR     TF_APP_DIR "/DEV"       /* developed files live here, outside DCIM: Canon never lists or renumbers them */
#define SAFE_PATH   TF_APP_DIR "/SAFE"

/* The look comes with the job (dq_look: integers, so it can be stored in QUEUE.DAT). v / d computed in double and
 * rounded once, so 60/100 is exactly the float 0.6f the host tool reads (-ffast-math would turn a float division by a
 * constant into a multiply by 0.01f, one ulp off). */
static float look_f(unsigned v, unsigned d)
{
    return (float)((double)v / (double)d);
}

static char status[72] = "Develop: not run";

const char *tf_dev_status(void) { return status; }

static void say(const char *a, const char *b)
{
    char *p = tf_put_str(status, a);
    if (b) {
        unsigned room = sizeof status - 1 - (unsigned)(p - status), n = (unsigned)strlen(b);
        if (n > room) n = room;
        memcpy(p, b, n);
        p[n] = 0;
    }
}

static void dlog(const char *a, const char *b)
{
    char line[120];
    char *p = tf_put_str(line, "develop ");
    p = tf_put_str(p, a);
    if (b) tf_put_str(p, b);
    plat_log_append(TF_LOG_FILE, line);
}

/* --- clock: the camera's microsecond timer is 20 bits (wraps every 1.05 s), so accumulate it. Called at
 * least every few ms of work, from the I/O wrappers and every 256 MCUs. 32 bits of us hold 71 minutes. --- */
static unsigned clk_last, clk_total;
static unsigned now_us(void)
{
    unsigned t = plat_us();
    clk_total += tf_us_elapsed(clk_last, t);
    clk_last = t;
    return clk_total;
}

static unsigned io_read_us, io_write_us;
static unsigned bytes_in, bytes_out;

/* --- the gate (M5): asked before every card call and every 64 MCUs. PAUSE sleeps right here, in the callback, with the
 * files open and the codec state untouched; ABORT sets `aborted`, and the next read or write callback fails the codec. --- */
static int (*gate_fn)(void);
static int aborted;
static unsigned paused_us;

static int gate_stop(void)
{
    if (aborted)
        return 1;
    while (gate_fn) {
        int g = gate_fn();
        if (g == TF_GATE_RUN)
            break;
        if (g == TF_GATE_ABORT) {
            aborted = 1;
            return 1;
        }
        unsigned t0 = now_us();
        plat_sleep(50);
        paused_us += now_us() - t0;
    }
    return 0;
}

typedef struct { void *h; } rd_t;
static unsigned rd_off;                 /* offset in the current source pass */
static int rd_failed, rd_last_want, rd_last_got;
static int rd_cb(void *c, uint8_t *buf, size_t n)
{
    if (gate_stop())
        return TF_DEV_RD_ABORT;
    unsigned t0 = now_us();
    int k = plat_fread(((rd_t *)c)->h, buf, (unsigned)n);
    io_read_us += now_us() - t0;
    rd_last_want = (int)n; rd_last_got = k;
    if (k > 0) { bytes_in += (unsigned)k; rd_off += (unsigned)k; }
    else if (k < 0 && !rd_failed) {     /* a card read error is a read error, whatever the codec makes of the bytes */
        char line[100], *p = tf_put_str(line, "read error at offset "); p = tf_put_int(p, (int)rd_off);
        p = tf_put_str(p, ": asked "); p = tf_put_int(p, (int)n); p = tf_put_str(p, ", got "); tf_put_int(p, k);
        dlog(line, 0);
        rd_failed = 1;
    }
    return k;
}

/* Where a codec failure happened: source offset and the last read, so a failure on the body can be told apart. */
static void log_where(const char *what, int rc)
{
    char line[140], *p = tf_put_str(line, what);
    p = tf_put_str(p, " rc="); p = tf_put_int(p, rc);
    p = tf_put_str(p, " at source offset "); p = tf_put_int(p, (int)rd_off);
    p = tf_put_str(p, ", last read asked "); p = tf_put_int(p, rd_last_want);
    p = tf_put_str(p, " got "); tf_put_int(p, rd_last_got);
    dlog(line, 0);
}

typedef struct { void *h; uint8_t tail[2]; int failed; } wr_t;
static int wr_cb(void *c, const uint8_t *d, size_t n)
{
    wr_t *w = c;
    if (gate_stop()) { w->failed = 1; return 1; }
    unsigned t0 = now_us();
    int k = plat_fwrite(w->h, d, (unsigned)n);
    io_write_us += now_us() - t0;
    if (k != (int)n) { w->failed = 1; return 1; }
    bytes_out += (unsigned)n;
    if (n >= 2) { w->tail[0] = d[n - 2]; w->tail[1] = d[n - 1]; }
    else if (n == 1) { w->tail[0] = w->tail[1]; w->tail[1] = d[0]; }
    return 0;
}

/* --- working memory: kept for the session (plat_alloc never frees) and reused by later runs --- */
static jc_work *wk;
static uint8_t *plane;
static unsigned plane_cells;

/* Which photo the halation plane in RAM belongs to. The plane is a pure function of the source and the look, so a restart
 * of the same photo (after a pause that ran out, or a power-off-free abort) skips pass 1. Cleared while pass 1 writes it. */
static struct {
    int valid;
    char folder[9], pre;
    unsigned num, size, width, height, scan_off, cells;
    struct dq_look look;
} plane_of;

static volatile unsigned prog_pct;       /* pass 2 progress for the menu: MCUs done x 100 / MCUs in all */
unsigned tf_dev_percent(void) { return prog_pct; }

typedef struct { hal_t *h; grain_t *g; unsigned n, total; } combo_t;
static void combo_mcu(void *c, const jc_info *in, int mx, int my, int16_t blk[][64])
{
    combo_t *k = c;
    hal_mcu(k->h, in, mx, my, blk);
    grain_mcu(k->g, in, mx, my, blk);
    if ((++k->n & 63) == 0) {           /* about 8 ms of pass-2 compute on the body */
        now_us();                       /* keep the 20-bit timer's wrap count right */
        if (k->total)
            prog_pct = k->n * 100u / k->total;
        gate_stop();                    /* may sleep (PAUSE); an ABORT only sets the flag, the next read or write acts on it */
    }
}

static char *put_ms(char *p, unsigned us)
{
    p = tf_put_int(p, (int)(us / 1000));
    return tf_put_str(p, " ms");
}

static void fail(int code, const char *msg, const char *part)
{
    if (part) plat_file_remove(part);
    say(msg, 0);
    dlog(msg, 0);
    (void)code;
}

/* The gate said stop: nothing is left behind, and nothing is logged as an error. */
static int give_up(const char *part)
{
    if (part) plat_file_remove(part);
    say("Develop paused: restarts later", 0);
    return TF_DEV_ABORTED;
}

/* --- paths of one job --- */
struct paths {
    char src[40];       /* B:/DCIM/100CANON/IMG_9839.JPG */
    char dstdir[32];    /* B:/T3IFILM/DEV/100CANON */
    char dst[48];       /* ... /T3I_9839.JPG */
    char part[48];      /* ... /T3I_9839.PRT */
    char name[16];      /* T3I_9839.JPG */
};

static void job_paths(const struct dq_job *j, struct paths *pa)
{
    char sn[13];
    dq_src_name(j, sn);
    dq_out_name(j, pa->name);
    char *p = tf_put_str(pa->src, DCIM "/");
    p = tf_put_str(p, j->folder);
    p = tf_put_str(p, "/");
    tf_put_str(p, sn);
    p = tf_put_str(pa->dstdir, DEV_DIR "/");
    tf_put_str(p, j->folder);
    p = tf_put_str(pa->dst, pa->dstdir);
    p = tf_put_str(p, "/");
    tf_put_str(p, pa->name);
    strcpy(pa->part, pa->dst);
    strcpy(pa->part + strlen(pa->part) - 3, "PRT");
}

int tf_dev_out_exists(const struct dq_job *job)
{
    struct paths pa;
    job_paths(job, &pa);
    return plat_file_exists(pa.dst);
}

static int retry_ok;                    /* the last failure was the end-of-pass check, not a refusal: worth one more try */

static int dev_once(const struct dq_job *job, int replace)
{
    char line[160], *p;
    int rc;
    struct paths pa;
    job_paths(job, &pa);
    char sn[13];
    dq_src_name(job, sn);

    if (!replace && plat_file_exists(pa.dst))
        return TF_DEV_EXISTS;

    clk_last = plat_us(); clk_total = 0; io_read_us = io_write_us = bytes_in = bytes_out = 0;
    retry_ok = 0; aborted = 0; paused_us = 0;
    unsigned t_start = now_us();

    if (!wk) wk = plat_alloc(sizeof *wk);
    if (!wk) {
        p = tf_put_str(line, "no memory: need "); p = tf_put_int(p, (int)sizeof *wk);
        dlog(line, 0); say("Not enough memory (LOG.TXT)", 0); return TF_DEV_NO_MEM;
    }

    /* pass 0: headers, to size the halation plane and to refuse non-baseline files before anything is written */
    rd_t rd;
    rd.h = plat_fopen_r(pa.src);
    if (!rd.h) {
        if (!plat_file_exists(pa.src)) { say("Source is gone", 0); dlog("source gone: ", sn); return TF_DEV_GONE; }
        fail(TF_DEV_READ, "Cannot read the source JPEG", 0); return TF_DEV_READ;
    }
    rd_off = 0; rd_failed = 0;
    rc = jc_parse_stream(wk, rd_cb, &rd);
    plat_fclose(rd.h);
    if (aborted) return give_up(0);
    if (rc) log_where("header parse failed", rc);
    if (rd_failed || rc == JC_ERR_IO) { fail(TF_DEV_READ, "Card read error (LOG.TXT)", 0); return TF_DEV_READ; }
    if (rc == JC_ERR_UNSUPPORTED || rc == JC_ERR_FORMAT) { fail(TF_DEV_NOT_BASELINE, "Not a baseline JPEG: left alone", 0); return TF_DEV_NOT_BASELINE; }
    if (rc) { fail(TF_DEV_READ, "Cannot read the source JPEG", 0); return TF_DEV_READ; }
    unsigned cells = (unsigned)hal_cells(&wk->info);
    if (cells > plane_cells) {                         /* a bigger image than any before: a new plane (the old one stays) */
        uint8_t *a = plat_alloc(cells);
        if (!a) {
            p = tf_put_str(line, "no memory: need "); p = tf_put_int(p, (int)cells); p = tf_put_str(p, " bytes for the halation plane");
            dlog(line, 0); say("Not enough memory (LOG.TXT)", 0); return TF_DEV_NO_MEM;
        }
        plane = a; plane_cells = cells;
        plane_of.valid = 0;
    }
    plat_io_boost();                                   /* big card buffers, now that the working memory is ours */

    static hal_t hal;
    static grain_t gr;
    const struct dq_look *lk = &job->look;
    rc = hal_init(&hal, &wk->info, plane, look_f(lk->hal_str, 100), look_f(lk->hal_thr, 1), look_f(lk->hal_rad, 1), (uint32_t)job->num);
    if (rc) { fail(TF_DEV_NOT_BASELINE, "Not a 3-component JPEG: left alone", 0); return TF_DEV_NOT_BASELINE; }
    grain_init(&gr, &wk->info, (uint32_t)job->num, look_f(lk->grain_str, 10), look_f(lk->grain_size, 10));

    p = tf_put_str(line, sn); p = tf_put_str(p, " ");
    p = tf_put_int(p, wk->info.width); p = tf_put_str(p, "x"); p = tf_put_int(p, wk->info.height);
    p = tf_put_str(p, ": working memory "); p = tf_put_int(p, (int)(sizeof *wk) + (int)plane_cells);
    p = tf_put_str(p, " bytes (codec "); p = tf_put_int(p, (int)sizeof *wk);
    p = tf_put_str(p, ", halation plane "); p = tf_put_int(p, (int)plane_cells); tf_put_str(p, ")");
    dlog("start ", line);
    p = tf_put_str(line, "card buffers "); p = tf_put_int(p, (int)plat_io_buf_size()); tf_put_str(p, " bytes each, reads asked 16384 at a time");
    dlog(line, 0);

    /* pass 1: halation analysis, unless the plane in RAM is already this photo's */
    /* an entry without a source size (the M4 test hook) never reuses: nothing tells two photos with one name apart */
    int reuse = job->size != 0 && plane_of.valid && plane_of.num == job->num && plane_of.pre == job->pre && plane_of.size == job->size
                && plane_of.cells == cells && plane_of.width == (unsigned)wk->info.width && plane_of.height == (unsigned)wk->info.height
                && plane_of.scan_off == (unsigned)wk->info.scan_off && !strcmp(plane_of.folder, job->folder)
                && !memcmp(&plane_of.look, &job->look, sizeof job->look);
    unsigned rd1 = 0;
    if (reuse) {
        dlog("pass 1 skipped: halation plane reused", 0);
    } else {
        plane_of.valid = 0;                            /* the plane is half written from here until pass 1 ends */
        unsigned t1 = now_us();
        rd.h = plat_fopen_r(pa.src);
        if (!rd.h) { fail(TF_DEV_READ, "Cannot read the source JPEG", 0); return TF_DEV_READ; }
        rd_off = 0; rd_failed = 0;
        rc = hal_analyze(&hal, wk, rd_cb, &rd);
        plat_fclose(rd.h);
        unsigned t2 = now_us();
        if (aborted) return give_up(0);
        if (rc) log_where("pass 1 failed", rc);
        if (rc && (rd_failed || rc == JC_ERR_IO)) { fail(TF_DEV_READ, "Card read error (LOG.TXT)", 0); return TF_DEV_READ; }
        if (rc) { fail(TF_DEV_CODEC, "Source JPEG is damaged: left alone", 0); return TF_DEV_CODEC; }
        plane_of.valid = 1;
        strcpy(plane_of.folder, job->folder);
        plane_of.pre = job->pre; plane_of.num = job->num; plane_of.size = job->size; plane_of.cells = cells;
        plane_of.width = (unsigned)wk->info.width; plane_of.height = (unsigned)wk->info.height;
        plane_of.scan_off = (unsigned)wk->info.scan_off; plane_of.look = job->look;
        p = tf_put_str(line, "pass 1 (halation analysis): "); p = put_ms(p, t2 - t1);
        p = tf_put_str(p, ", card read "); p = put_ms(p, io_read_us);
        dlog(line, 0);
        rd1 = io_read_us;
    }

    /* pass 2: develop into NAME.PRT */
    if (plat_mkdir(DEV_DIR) != 0 || plat_mkdir(pa.dstdir) != 0) { fail(TF_DEV_WRITE, "Cannot create T3IFILM/DEV", 0); return TF_DEV_WRITE; }
    if (plat_file_exists(pa.part)) plat_file_remove(pa.part);      /* a leftover from a power cut; ours by name */
    wr_t wr;
    wr.h = plat_fopen_w(pa.part);
    wr.tail[0] = wr.tail[1] = 0; wr.failed = 0;
    if (!wr.h) { fail(TF_DEV_WRITE, "Cannot create the new file (card full or locked)", 0); return TF_DEV_WRITE; }
    rd.h = plat_fopen_r(pa.src);
    if (!rd.h) { plat_fclose(wr.h); fail(TF_DEV_READ, "Cannot read the source JPEG", pa.part); return TF_DEV_READ; }
    combo_t cb = { &hal, &gr, 0, (unsigned)wk->info.mcus_x * (unsigned)wk->info.mcus_y };
    prog_pct = 0;
    jc_stats st;
    unsigned t3 = now_us();
    rd_off = 0; rd_failed = 0;
    rc = jc_process(wk, rd_cb, &rd, combo_mcu, &cb, wr_cb, &wr, &st);
    if (!wr.failed && !aborted) {                      /* the card write is behind: this is where the last of it happens */
        unsigned tf0 = now_us();
        if (plat_fflush(wr.h) != 0) wr.failed = 1;
        io_write_us += now_us() - tf0;
    }
    plat_fclose(rd.h);
    plat_fclose(wr.h);
    unsigned t4 = now_us();
    if (aborted) return give_up(pa.part);
    if (rc && !wr.failed) log_where("pass 2 failed", rc);
    if (!wr.failed && (rd_failed || rc == JC_ERR_IO)) { fail(TF_DEV_READ, "Card read error: original untouched (LOG.TXT)", pa.part); return TF_DEV_READ; }
    if (wr.failed) { fail(TF_DEV_WRITE, "Write failed (card full?): original untouched", pa.part); return TF_DEV_WRITE; }
    if (rc || st.flags || wr.tail[0] != 0xFF || wr.tail[1] != 0xD9 || bytes_out < 1024) {
        fail(TF_DEV_CODEC, "Result failed its check: original untouched", pa.part);
        p = tf_put_str(line, "codec rc="); p = tf_put_int(p, rc); p = tf_put_str(p, " flags="); p = tf_put_int(p, (int)st.flags);
        p = tf_put_str(p, " scan_in="); p = tf_put_int(p, (int)st.scan_in_len);
        p = tf_put_str(p, " out="); p = tf_put_int(p, (int)bytes_out);
        p = tf_put_str(p, " tail="); p = tf_put_int(p, wr.tail[0] << 8 | wr.tail[1]);
        dlog(line, 0);
        log_where("pass 2 ended", rc);           /* source offset and last read: where the data went wrong */
        retry_ok = rc == 0 && st.flags != 0;     /* clean decode, odd end: bytes read wrongly, not a damaged file */
        return TF_DEV_CODEC;
    }
    p = tf_put_str(line, "pass 2 (develop + write): "); p = put_ms(p, t4 - t3);
    p = tf_put_str(p, ", card read "); p = put_ms(p, io_read_us - rd1);
    p = tf_put_str(p, ", card write "); p = put_ms(p, io_write_us);
    dlog(line, 0);

    /* The queue never replaces a T3I file (the name is unique per Canon object); the M4 test hook replaces its own earlier
     * output, and only now that the new file is complete. */
    if (plat_file_exists(pa.dst)) {
        if (!replace) { plat_file_remove(pa.part); return TF_DEV_EXISTS; }
        if (plat_file_remove(pa.dst) != 0) { fail(TF_DEV_WRITE, "Cannot replace the old T3I file", pa.part); return TF_DEV_WRITE; }
    }
    if (plat_file_rename(pa.part, pa.dst) != 0 || !plat_file_exists(pa.dst)) { fail(TF_DEV_WRITE, "Rename failed: result left as .PRT", 0); return TF_DEV_WRITE; }

    unsigned t_end = now_us();
    p = tf_put_str(line, sn); p = tf_put_str(p, " -> "); p = tf_put_str(p, pa.name);
    p = tf_put_str(p, " ok: total "); p = put_ms(p, t_end - t_start);
    if (paused_us) { p = tf_put_str(p, " (paused "); p = put_ms(p, paused_us); p = tf_put_str(p, ")"); }
    p = tf_put_str(p, ", in "); p = tf_put_int(p, (int)bytes_in);   /* three reads: headers + pass 1 + pass 2 */
    p = tf_put_str(p, " bytes read, out "); p = tf_put_int(p, (int)bytes_out); tf_put_str(p, " bytes");
    dlog(line, 0);
    say("Developed: ", pa.name);
    return TF_DEV_OK;
}

/* One develop at a time: the worker and the Trash menu's test row both end up here, and the statics above are one job's. */
static volatile int dev_flag;

static int dev_job_retry(const struct dq_job *job, int (*gate)(void), int replace)
{
    if (plat_test_and_set(&dev_flag)) {
        say("Darkroom is developing: try again later", 0);
        return TF_DEV_BUSY;
    }
    gate_fn = gate;
    int r = dev_once(job, replace);
    if (r == TF_DEV_CODEC && retry_ok) {            /* a first run on the body once read bad bytes in pass 2 (cause not found) */
        dlog("retrying once", 0);
        r = dev_once(job, replace);                 /* the halation plane is reused: no second pass 1 */
    }
    gate_fn = 0;
    dev_flag = 0;
    return r;
}

int tf_dev_job(const struct dq_job *job, int (*gate)(void))
{
    return dev_job_retry(job, gate, 0);
}

/* --- boot sweep of stale .PRT files --- */
#define SWEEP_MAX 16
struct sweep { char name[SWEEP_MAX][16]; int n; };

static int sweep_cb(const char *name, void *arg)
{
    struct sweep *s = arg;
    unsigned l = (unsigned)strlen(name);
    if (l >= 9 && l <= 12 && memcmp(name, "T3I_", 4) == 0 && strcmp(name + l - 4, ".PRT") == 0 && s->n < SWEEP_MAX)
        strcpy(s->name[s->n++], name);
    return 0;
}

static int sweep_dir(const char *dir)
{
    int total = 0;
    for (int round = 0; round < 8; round++) {          /* a listing is not kept across deletes: collect, delete, look again */
        struct sweep sw;
        sw.n = 0;
        plat_dir_list(dir, sweep_cb, &sw);
        if (sw.n == 0)
            break;
        for (int i = 0; i < sw.n; i++) {
            char path[64], *p = tf_put_str(path, dir);
            p = tf_put_str(p, "/");
            tf_put_str(p, sw.name[i]);
            if (plat_file_remove(path) == 0) {
                dlog("swept stale partial ", path);
                total++;
            }
        }
    }
    return total;
}

struct subdirs { char name[32][9]; int n; };

static int subdir_cb(const char *name, void *arg)
{
    struct subdirs *s = arg;
    if (dq_folder_num(name) != 0 && s->n < 32)
        strcpy(s->name[s->n++], name);
    return 0;
}

int tf_dev_sweep(void)
{
    struct subdirs sd;
    sd.n = 0;
    plat_subdir_list(DEV_DIR, subdir_cb, &sd);
    int total = sweep_dir(DEV_DIR);                    /* M4's flat layout */
    for (int i = 0; i < sd.n; i++) {
        char dir[40], *p = tf_put_str(dir, DEV_DIR "/");
        tf_put_str(p, sd.name[i]);
        total += sweep_dir(dir);
    }
    return total;
}

/* --- the M4 test hook: the newest folder, the newest IMG_nnnn.JPG, replaced on every run --- */
static char best_dir[16], best_file[16];
static int best_num;

static int dir_cb(const char *name, void *arg)
{
    (void)arg;
    if (dq_folder_num(name) != 0 && strcmp(name, best_dir) > 0)
        strcpy(best_dir, name);
    return 0;
}

static int file_cb(const char *name, void *arg)
{
    (void)arg;
    char pre;
    unsigned n;
    if (!dq_name_parse(name, &pre, &n) || pre != 'I')
        return 0;
    if ((int)n >= best_num) { best_num = (int)n; strcpy(best_file, name); }
    return 0;
}

int tf_dev_run(void)
{
    char src[40], *p;

    if (plat_file_exists(SAFE_PATH)) { say("SAFE file present: nothing done", 0); dlog("refused: SAFE", 0); return TF_DEV_SAFE; }
    if (plat_prop_busy() != 0) { say("Not now: Canon is busy or in a menu", 0); dlog("refused: busy", 0); return TF_DEV_BUSY; }

    best_dir[0] = best_file[0] = 0; best_num = -1;
    plat_subdir_list(DCIM, dir_cb, 0);
    if (best_dir[0]) {
        p = tf_put_str(src, DCIM "/"); p = tf_put_str(p, best_dir); *p = 0;
        plat_dir_list(src, file_cb, 0);
    }
    if (!best_file[0]) { say("No IMG_nnnn.JPG in the newest folder", 0); dlog("no source jpeg", 0); return TF_DEV_NO_SOURCE; }

    struct dq_job j;
    memset(&j, 0, sizeof j);
    strcpy(j.folder, best_dir);
    j.pre = 'I';
    j.num = (unsigned)best_num;
    j.look = (struct dq_look)DQ_LOOK_M4;
    return dev_job_retry(&j, 0, 1);
}
