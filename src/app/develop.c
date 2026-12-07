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

/* The look for this test: mild grain, halation 0.6 (decision: slice 2 verdict). */
#define HAL_STRENGTH  0.6f
#define HAL_THRESHOLD 200.f
#define HAL_RADIUS_PX 24.f
#define GRAIN_STRENGTH 2.0f
#define GRAIN_SIZE     1.5f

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

typedef struct { void *h; } rd_t;
static unsigned rd_off;                 /* offset in the current source pass */
static int rd_failed, rd_last_want, rd_last_got;
static int rd_cb(void *c, uint8_t *buf, size_t n)
{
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
    unsigned t0 = now_us();
    int k = plat_fwrite(w->h, d, (unsigned)n);
    io_write_us += now_us() - t0;
    if (k != (int)n) { w->failed = 1; return 1; }
    bytes_out += (unsigned)n;
    if (n >= 2) { w->tail[0] = d[n - 2]; w->tail[1] = d[n - 1]; }
    else if (n == 1) { w->tail[0] = w->tail[1]; w->tail[1] = d[0]; }
    return 0;
}

/* --- source selection: newest folder, newest IMG_nnnn.JPG --- */
static char best_dir[16], best_file[16];
static int best_num;

static int dir_cb(const char *name, void *arg)
{
    (void)arg;
    if (strlen(name) == 8 && name[0] >= '1' && name[0] <= '9' && strcmp(name, best_dir) > 0)
        strcpy(best_dir, name);
    return 0;
}

static int file_cb(const char *name, void *arg)
{
    (void)arg;
    if (strlen(name) != 12 || memcmp(name, "IMG_", 4) || strcmp(name + 8, ".JPG"))
        return 0;
    int n = 0;
    for (int i = 4; i < 8; i++) {
        if (name[i] < '0' || name[i] > '9') return 0;
        n = n * 10 + (name[i] - '0');
    }
    if (n >= best_num) { best_num = n; strcpy(best_file, name); }
    return 0;
}

/* --- working memory: kept for the session (plat_alloc never frees) and reused by later runs --- */
static jc_work *wk;
static uint8_t *plane;
static unsigned plane_cells;

typedef struct { hal_t *h; grain_t *g; unsigned n; } combo_t;
static void combo_mcu(void *c, const jc_info *in, int mx, int my, int16_t blk[][64])
{
    combo_t *k = c;
    hal_mcu(k->h, in, mx, my, blk);
    grain_mcu(k->g, in, mx, my, blk);
    if ((++k->n & 255) == 0)
        now_us();                       /* keep the 20-bit timer's wrap count right */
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

static int retry_ok;                    /* the last failure was the end-of-pass check, not a refusal: worth one more try */

static int dev_once(void)
{
    char src[40], dst[40], part[40], line[160], *p;
    int rc;

    if (plat_file_exists(SAFE_PATH)) { say("SAFE file present: nothing done", 0); dlog("refused: SAFE", 0); return TF_DEV_SAFE; }
    if (plat_prop_busy() != 0) { say("Not now: Canon is busy or in a menu", 0); dlog("refused: busy", 0); return TF_DEV_BUSY; }

    best_dir[0] = best_file[0] = 0; best_num = -1;
    plat_subdir_list(DCIM, dir_cb, 0);
    if (best_dir[0]) {
        p = tf_put_str(src, DCIM "/"); p = tf_put_str(p, best_dir); *p = 0;
        plat_dir_list(src, file_cb, 0);
    }
    if (!best_file[0]) { say("No IMG_nnnn.JPG in the newest folder", 0); dlog("no source jpeg", 0); return TF_DEV_NO_SOURCE; }

    p = tf_put_str(src, DCIM "/"); p = tf_put_str(p, best_dir); p = tf_put_str(p, "/");
    char *dir_end = p;
    p = tf_put_str(p, best_file); *p = 0;
    char name[16];
    strcpy(name, best_file);
    memcpy(name, "T3I_", 4);                         /* T3I_nnnn.JPG */
    p = tf_put_str(dst, DEV_DIR "/"); p = tf_put_str(p, name); *p = 0;
    (void)dir_end;
    strcpy(part, dst);
    strcpy(part + strlen(part) - 3, "PRT");

    clk_last = plat_us(); clk_total = 0; io_read_us = io_write_us = bytes_in = bytes_out = 0;
    retry_ok = 0;
    unsigned t_start = now_us();

    if (!wk) wk = plat_alloc(sizeof *wk);
    if (!wk) {
        p = tf_put_str(line, "no memory: need "); p = tf_put_int(p, (int)sizeof *wk);
        dlog(line, 0); say("Not enough memory (LOG.TXT)", 0); return TF_DEV_NO_MEM;
    }

    /* pass 0: headers, to size the halation plane and to refuse non-baseline files before anything is written */
    rd_t rd;
    rd.h = plat_fopen_r(src);
    if (!rd.h) { fail(TF_DEV_READ, "Cannot read the source JPEG", 0); return TF_DEV_READ; }
    rd_off = 0; rd_failed = 0;
    rc = jc_parse_stream(wk, rd_cb, &rd);
    plat_fclose(rd.h);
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
    }
    plat_io_boost();                                   /* big card buffers, now that the working memory is ours */
    int num = 0;
    for (int i = 4; i < 8; i++) num = num * 10 + (best_file[i] - '0');

    static hal_t hal;
    static grain_t gr;
    rc = hal_init(&hal, &wk->info, plane, HAL_STRENGTH, HAL_THRESHOLD, HAL_RADIUS_PX, (uint32_t)num);
    if (rc) { fail(TF_DEV_NOT_BASELINE, "Not a 3-component JPEG: left alone", 0); return TF_DEV_NOT_BASELINE; }
    grain_init(&gr, &wk->info, (uint32_t)num, GRAIN_STRENGTH, GRAIN_SIZE);

    p = tf_put_str(line, best_file); p = tf_put_str(p, " ");
    p = tf_put_int(p, wk->info.width); p = tf_put_str(p, "x"); p = tf_put_int(p, wk->info.height);
    p = tf_put_str(p, ": working memory "); p = tf_put_int(p, (int)(sizeof *wk) + (int)plane_cells);
    p = tf_put_str(p, " bytes (codec "); p = tf_put_int(p, (int)sizeof *wk);
    p = tf_put_str(p, ", halation plane "); p = tf_put_int(p, (int)plane_cells); tf_put_str(p, ")");
    dlog("start ", line);
    p = tf_put_str(line, "card buffers "); p = tf_put_int(p, (int)plat_io_buf_size()); tf_put_str(p, " bytes each, reads asked 16384 at a time");
    dlog(line, 0);

    /* pass 1: halation analysis */
    unsigned t1 = now_us();
    rd.h = plat_fopen_r(src);
    if (!rd.h) { fail(TF_DEV_READ, "Cannot read the source JPEG", 0); return TF_DEV_READ; }
    rd_off = 0; rd_failed = 0;
    rc = hal_analyze(&hal, wk, rd_cb, &rd);
    plat_fclose(rd.h);
    unsigned t2 = now_us();
    if (rc) log_where("pass 1 failed", rc);
    if (rc && (rd_failed || rc == JC_ERR_IO)) { fail(TF_DEV_READ, "Card read error (LOG.TXT)", 0); return TF_DEV_READ; }
    if (rc) { fail(TF_DEV_CODEC, "Source JPEG is damaged: left alone", 0); return TF_DEV_CODEC; }
    p = tf_put_str(line, "pass 1 (halation analysis): "); p = put_ms(p, t2 - t1);
    p = tf_put_str(p, ", card read "); p = put_ms(p, io_read_us);
    dlog(line, 0);

    /* pass 2: develop into NAME.PRT */
    unsigned rd1 = io_read_us;
    if (plat_mkdir(DEV_DIR) != 0) { fail(TF_DEV_WRITE, "Cannot create T3IFILM/DEV", 0); return TF_DEV_WRITE; }
    if (plat_file_exists(part)) plat_file_remove(part);      /* a leftover from a power cut; ours by name */
    wr_t wr;
    wr.h = plat_fopen_w(part);
    wr.tail[0] = wr.tail[1] = 0; wr.failed = 0;
    if (!wr.h) { fail(TF_DEV_WRITE, "Cannot create the new file (card full or locked)", 0); return TF_DEV_WRITE; }
    rd.h = plat_fopen_r(src);
    if (!rd.h) { plat_fclose(wr.h); fail(TF_DEV_READ, "Cannot read the source JPEG", part); return TF_DEV_READ; }
    combo_t cb = { &hal, &gr, 0 };
    jc_stats st;
    unsigned t3 = now_us();
    rd_off = 0; rd_failed = 0;
    rc = jc_process(wk, rd_cb, &rd, combo_mcu, &cb, wr_cb, &wr, &st);
    if (!wr.failed) {                                  /* the card write is behind: this is where the last of it happens */
        unsigned tf0 = now_us();
        if (plat_fflush(wr.h) != 0) wr.failed = 1;
        io_write_us += now_us() - tf0;
    }
    plat_fclose(rd.h);
    plat_fclose(wr.h);
    unsigned t4 = now_us();
    if (rc && !wr.failed) log_where("pass 2 failed", rc);
    if (!wr.failed && (rd_failed || rc == JC_ERR_IO)) { fail(TF_DEV_READ, "Card read error: original untouched (LOG.TXT)", part); return TF_DEV_READ; }
    if (wr.failed) { fail(TF_DEV_WRITE, "Write failed (card full?): original untouched", part); return TF_DEV_WRITE; }
    if (rc || st.flags || wr.tail[0] != 0xFF || wr.tail[1] != 0xD9 || bytes_out < 1024) {
        fail(TF_DEV_CODEC, "Result failed its check: original untouched", part);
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

    /* the new file replaces an older T3I_ file of the same number (ours) only now that it is complete */
    if (plat_file_exists(dst) && plat_file_remove(dst) != 0) { fail(TF_DEV_WRITE, "Cannot replace the old T3I file", part); return TF_DEV_WRITE; }
    if (plat_file_rename(part, dst) != 0 || !plat_file_exists(dst)) { fail(TF_DEV_WRITE, "Rename failed: result left as .PRT", 0); return TF_DEV_WRITE; }

    unsigned t_end = now_us();
    p = tf_put_str(line, best_file); p = tf_put_str(p, " -> "); p = tf_put_str(p, name);
    p = tf_put_str(p, " ok: total "); p = put_ms(p, t_end - t_start);
    p = tf_put_str(p, ", in "); p = tf_put_int(p, (int)bytes_in);   /* three reads: headers + pass 1 + pass 2 */
    p = tf_put_str(p, " bytes read, out "); p = tf_put_int(p, (int)bytes_out); tf_put_str(p, " bytes");
    dlog(line, 0);
    say("Developed: ", name);
    return TF_DEV_OK;
}

int tf_dev_run(void)
{
    int r = dev_once();
    if (r == TF_DEV_CODEC && retry_ok) {            /* a first run on the body once read bad bytes in pass 2 (cause not found) */
        dlog("retrying once", 0);
        r = dev_once();
    }
    return r;
}
