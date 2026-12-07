/*
 * probe.c - M5 slice S0 body probe (docs/m5-queue.md section 12). Compiled only into `make probe-build`
 * (-DT3I_PROBE); the normal build never contains it.
 *
 * One task, tf_probe, polls every 20 ms and writes T3IFILM/PROBE.TXT (its own file, so it never
 * races tf_ui's LOG.TXT appends). It logs: every delivery of the candidate free-space, cluster-size,
 * battery and auto-power-off properties (and the already-watched Canon state ones, for context) with
 * length and bytes; half-shutter flag transitions and button events; GUI mode and display changes; and
 * how long a DCIM folder listing and a 4 KB atomic write take. It is passive: no property is
 * requested or written, and it never touches DCIM.
 */
#ifdef T3I_PROBE
#include <string.h>
#include "main.h"
#include "plat.h"
#include "plat_probe.h"
#include "stats.h"

#define PROBE_FILE  TF_APP_DIR "/PROBE.TXT"
#define PROBE_DAT   TF_APP_DIR "/PROBE.DAT"
#define PER_ID_MAX  40          /* lines per property, so the file stays small */
#define HEX_MAX     96
#define TIMING_NONE 0xFFFFFFFFu

struct pid { const char *name; unsigned id; };
static const struct pid ids[] = {
    { "GUI_STATE", PLAT_PROP_GUI_STATE }, { "JOB_STATE", PLAT_PROP_JOB_STATE },
    { "LV_ACTION", PLAT_PROP_LV_ACTION }, { "MVR_REC_START", PLAT_PROP_MVR_REC_START },
    { "SHOOTING_MODE", PLAT_PROP_SHOOTING_MODE },
#define PROBE_ENTRY(name, id) { name, id },
    PROBE_IDS(PROBE_ENTRY)
};
#define N_IDS (sizeof ids / sizeof ids[0])
static unsigned last_seq[N_IDS], shown[N_IDS];

/* A tick clock from the wrapping 20-bit microsecond timer: valid while we poll more often than 1 s. */
static unsigned prev_us, rem_us, now_ms;
static void tick_clock(void)
{
    unsigned t = plat_us();
    rem_us += tf_us_elapsed(prev_us, t);
    prev_us = t;
    now_ms += rem_us / 1000;
    rem_us %= 1000;
}

/* Button events, pushed by Canon's gui task (tf_ui_button), drained here. */
#define BRING 32
static volatile unsigned bcode[BRING], bhead;
static unsigned btail;
void tf_probe_button(int code)
{
    if (code == PLAT_BTN_SYSTEM_NOISE)
        return;
    unsigned h = bhead;
    if (h - btail >= BRING)
        return;
    bcode[h % BRING] = (unsigned)code;
    bhead = h + 1;
}

static char line[64 + 2 * HEX_MAX + 32];

static char *put_hex(char *p, unsigned v, int digits)
{
    for (int i = digits - 1; i >= 0; i--)
        *p++ = "0123456789abcdef"[(v >> (4 * i)) & 15];
    *p = 0;
    return p;
}

static char *put_uint(char *p, unsigned v)
{
    char t[10];
    int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n)
        *p++ = t[--n];
    *p = 0;
    return p;
}

/* "t=<ms> " plus the caller's text goes out as one line. */
static void out(const char *what)
{
    char *p = tf_put_str(line, "t=");
    p = put_uint(p, now_ms);
    p = tf_put_str(p, " ");
    tf_put_str(p, what);
    plat_log_append(PROBE_FILE, line);
}

static void log_prop(unsigned i, unsigned seq)
{
    unsigned char b[HEX_MAX];
    int len = plat_prop_read(ids[i].id, b, sizeof b);
    char t[64 + 2 * HEX_MAX + 16];
    char *p = tf_put_str(t, "P ");
    p = tf_put_str(p, ids[i].name);
    p = tf_put_str(p, " 0x");
    p = put_hex(p, ids[i].id, 8);
    p = tf_put_str(p, " n=");
    p = put_uint(p, seq);
    if (len < 0) {
        tf_put_str(p, " len=? (too long to keep, or read raced)");
    } else {
        p = tf_put_str(p, " len=");
        p = put_uint(p, (unsigned)len);
        unsigned w = (unsigned)b[0] | (unsigned)b[1] << 8 | (unsigned)b[2] << 16 | (unsigned)b[3] << 24;
        p = tf_put_str(p, " w0=");
        p = put_uint(p, w);
        p = tf_put_str(p, " hex=");
        for (int k = 0; k < len; k++)
            p = put_hex(p, b[k], 2);
    }
    out(t);
}

/* --- timings --- */
static int count_cb(const char *name, void *arg)
{
    (void)name;
    (*(int *)arg)++;
    return 0;
}

struct newest { char name[16]; };
static int newest_cb(const char *name, void *arg)
{
    struct newest *n = arg;
    int num = name[0] >= '0' && name[0] <= '9' && name[1] >= '0' && name[1] <= '9' && name[2] >= '0' && name[2] <= '9';
    if (num && strlen(name) < sizeof n->name && strcmp(name, n->name) > 0)
        strcpy(n->name, name);      /* Canon folder names (100CANON) sort by number */
    return 0;
}

static void us_line(const char *tag, unsigned us, int n, const char *extra)
{
    char t[96];
    char *p = tf_put_str(t, tag);
    p = tf_put_str(p, " us=");
    p = put_uint(p, us);
    p = tf_put_str(p, " n=");
    p = tf_put_int(p, n);
    tf_put_str(p, extra);
    out(t);
}

static unsigned char blk[4096];

static void timings(const char *why)
{
    char t[64];
    tf_put_str(tf_put_str(t, "TIMING start "), why);
    out(t);

    struct newest nw;
    nw.name[0] = 0;
    unsigned t0 = plat_us();
    int nf = plat_subdir_list("B:/DCIM", newest_cb, &nw);
    us_line("T dcim-subfolders", tf_us_elapsed(t0, plat_us()), nf, nw.name[0] ? "" : " (none)");
    if (nw.name[0]) {
        char path[40];
        tf_put_str(tf_put_str(path, "B:/DCIM/"), nw.name);
        int n = 0;
        t0 = plat_us();
        int r = plat_dir_list(path, count_cb, &n);
        unsigned us = tf_us_elapsed(t0, plat_us());
        char x[32];
        tf_put_str(tf_put_str(x, " folder="), nw.name);
        us_line("T dcim-list", us, r, x);
    }

    for (unsigned i = 0; i < sizeof blk; i++)
        blk[i] = (unsigned char)('a' + i % 26);
    struct tf_stat st;
    tf_stat_reset(&st);
    int fails = 0;
    for (int k = 0; k < 5; k++) {
        t0 = plat_us();
        int r = plat_file_write_atomic(PROBE_DAT, blk, sizeof blk);
        tf_stat_add(&st, tf_us_elapsed(t0, plat_us()));
        fails += r != 0;
        tick_clock();
    }
    char x[64];
    char *p = tf_put_str(x, " min=");
    p = put_uint(p, st.min);
    p = tf_put_str(p, " max=");
    p = put_uint(p, st.max);
    p = tf_put_str(p, " fails=");
    tf_put_int(p, fails);
    us_line("T atomic-4k-write avg", tf_stat_avg(&st), (int)st.n, x);
    plat_file_remove(PROBE_DAT);
    out("TIMING end");
}

static void probe_task(void *arg)
{
    (void)arg;
    prev_us = plat_us();
    plat_file_remove(PROBE_DAT);
    out("probe start");

    int half = -1, last_gm = -2, last_on = -2;
    unsigned timing_due = 3000, job_seq = plat_prop_seq(PLAT_PROP_JOB_STATE);
    int timings_done = 0, silent_done = 0;

    for (;;) {
        plat_sleep(20);
        tick_clock();

        int h = plat_halfshutter();
        if (h != half) {
            out(h ? "H halfshutter flag 1" : "H halfshutter flag 0");
            half = h;
        }
        int gm = plat_gui_mode(), on = plat_display_on();
        if (gm != last_gm || on != last_on) {
            char t[48];
            char *p = tf_put_str(t, "G guimode=");
            p = tf_put_int(p, gm);
            p = tf_put_str(p, " display=");
            tf_put_int(p, on);
            out(t);
            last_gm = gm;
            last_on = on;
        }
        while (btail != bhead) {
            char t[32];
            char *p = tf_put_str(t, "B button 0x");
            put_hex(p, bcode[btail % BRING], 2);
            btail++;
            out(t);
        }
        for (unsigned i = 0; i < N_IDS; i++) {
            unsigned s = plat_prop_seq(ids[i].id);
            if (s == last_seq[i])
                continue;
            last_seq[i] = s;
            if (shown[i]++ < PER_ID_MAX)
                log_prop(i, s);
        }

        /* the cost of the queue's file work, at rest (3 s after start) and again 3 s after each shot's job-state
         * change (three times), when the DCIM folder has grown */
        unsigned js = plat_prop_seq(PLAT_PROP_JOB_STATE);
        if (js != job_seq) {
            job_seq = js;
            if (timings_done < 4 && timing_due == TIMING_NONE)
                timing_due = now_ms + 3000;
        }
        if (timing_due != TIMING_NONE && now_ms >= timing_due) {
            char w[16];
            tf_put_str(tf_put_str(w, "run "), timings_done ? "after-shot" : "boot");
            timings(w);
            timings_done++;
            timing_due = TIMING_NONE;
        }

        /* once, 20 s in: which candidates never delivered anything */
        if (!silent_done && now_ms > 20000) {
            silent_done = 1;
            char t[200];
            char *p = tf_put_str(t, "S never delivered:");
            for (unsigned i = 0; i < N_IDS; i++)
                if (shown[i] == 0)
                    p = tf_put_str(tf_put_str(p, " "), ids[i].name);
            out(t);
        }
    }
}

void tf_probe_start(void)
{
    plat_task("tf_probe", 0x1F, 0x4000, probe_task, 0);
}
#endif
