/*
 * dark.c - the darkroom worker, see dark.h and docs/m5-queue.md (sections 3-7, amended by 15).
 *
 * One task, tf_dark. tf_dark_boot() repairs and loads the queue and sweeps stale partials; tf_dark_step() is one pass of the
 * loop: poll the guard properties, decide RUN / PAUSE / ABORT (dark_gate.c), and when it is RUN write the queue if it changed,
 * scan if a capture happened, or develop the next photo. The same decision is the gate that develop asks before every card
 * call and every 64 MCUs.
 *
 * Rules that shape the code:
 *  - Card work only on RUN. A queue rewrite also waits HOLD_MS after the last non-RUN decision ("never right after a pause"):
 *    one rewrite is 30-70 ms with outliers up to 0.5 s on the body (section 15.2), the slowest card call we make.
 *  - The state on the card is always enough to recover: an unwritten "done" is found again by "output exists", an unwritten
 *    "abort gave the attempt back" only costs an attempt.
 *  - Log lines about the guards, the gate and the queue go through a RAM ring that is drained only on RUN, so the
 *    worker adds no card call at the moment Canon becomes busy.
 */
#include <string.h>
#include "main.h"
#include "plat.h"
#include "dark.h"
#include "dark_gate.h"
#include "develop.h"
#include "dq.h"
#include "stats.h"

#define QUEUE_FILE  TF_APP_DIR "/QUEUE.DAT"
#define QUEUE_BAD   TF_APP_DIR "/QUEUE.BAD"
#define DCIM_DIR    "B:/DCIM"

#define BOOT_WAIT_MS    5000    /* after power-on the user is probably about to shoot (and the card is cold) */
#define HOLD_MS         100     /* no card work this soon after a non-RUN decision */
#define SCAN_QUIET_MS   2000    /* job state 0 for this long before a scan */
#define POLL_MS         250
#define YIELD_EVERY_MS  500     /* a 20 ms sleep after this much running, so no Canon task at 0x1F or below starves */
#define GUARD_FREE_KB   (512u * 1024u)  /* free space to keep after a photo is written (docs/m5-queue.md Q3) */
#define BATT_MIN        2       /* BATTERY_POWER at or above this runs (2 = full on the body; the rest of the scale is unmapped) */
#define SCAN_FOLDERS    32
#define LQ_N            48
#define LQ_LEN          112
#define PROP_LOG_MAX    300     /* lines per watched property per boot */

_Static_assert((int)TF_DARK_RUN == (int)TF_GATE_RUN && (int)TF_DARK_PAUSE == (int)TF_GATE_PAUSE && (int)TF_DARK_ABORT == (int)TF_GATE_ABORT,
               "the gate answers must be the develop gate's");

/* --- state ------------------------------------------------------------------------------------------------------ */
static struct dq *q;
static struct dq_scan *sc;
static char *qbuf;

static volatile unsigned in_seq;        /* user keys (written by Canon's gui task) */
static unsigned in_seen, in_ms;
static volatile int force_flag;
static volatile int held;               /* Stop pressed (either mode): hold the queue until Develop now or power-on; never saved */
static volatile int stopping;           /* Stop pressed while a photo runs in Manual: it finishes, nothing starts after it */
static volatile char mode_want;         /* the menu's requested mode, until the worker has applied it */
static char cur_name[13];

static int off, first_enable, dirty, scan_due;
static const char *dirty_why = "";
static unsigned job_seq, job0_since, boot_until, hold_until, retry_at;
static unsigned prev_free_kb;           /* Canon's last free-space figure in KB, for the delta in the log */
static unsigned own_total_kb;           /* KB we wrote since boot: Canon's in-session free-space figure never includes them */
static unsigned own_kb;                 /* KB we wrote since the last FREE_SPACE delivery (see guard_check) */
static int pausing, in_dev;
static unsigned pause_t0, ok_t, yield_t;
static unsigned run_done;
static const char *last_why = "";
static int guard_code, batt_logged;

/* The queue in RAM differs from the file: rewritten at the next RUN step. */
static void mark_dirty(const char *why)
{
    dirty = 1;
    dirty_why = why;
}

/* --- clock: the camera's microsecond timer is 20 bits (1.05 s), so accumulate it. Called at least every few ms of work
 * (the gate) and every poll. --- */
static unsigned clk_prev, clk_rem, clk_ms;
static unsigned now_ms(void)
{
    unsigned t = plat_us();
    clk_rem += tf_us_elapsed(clk_prev, t);
    clk_prev = t;
    clk_ms += clk_rem / 1000;
    clk_rem %= 1000;
    return clk_ms;
}

/* --- log ring --------------------------------------------------------------------------------------------------- */
static char lq[LQ_N][LQ_LEN];
static unsigned lq_head, lq_tail, lq_dropped;

static void lq_push(const char *body)
{
    if (lq_head - lq_tail >= LQ_N) {    /* full: drop the oldest and say so later */
        lq_tail++;
        lq_dropped++;
    }
    char *slot = lq[lq_head % LQ_N];
    char *p = tf_put_str(slot, "dark t=");
    p = tf_put_int(p, (int)now_ms());
    p = tf_put_str(p, " ");
    unsigned room = LQ_LEN - 1 - (unsigned)(p - slot), n = (unsigned)strlen(body);
    if (n > room)
        n = room;
    memcpy(p, body, n);
    p[n] = 0;
    lq_head++;
}

/* Write up to max queued lines to LOG.TXT. Only called on a RUN decision. Returns how many. */
static int lq_drain(int max)
{
    int n = 0;
    while (lq_tail != lq_head && n < max) {
        plat_log_append(TF_LOG_FILE, lq[lq_tail % LQ_N]);
        lq_tail++;
        n++;
    }
    if (lq_tail == lq_head && lq_dropped) {
        char b[48], *p = tf_put_str(b, "dark log ring dropped ");
        p = tf_put_int(p, (int)lq_dropped);
        tf_put_str(p, " lines");
        lq_dropped = 0;
        lq_push(b);
    }
    return n;
}

/* Small line builder: "a" + number + "b" + number ... ended by 0 (strings and ints alternate by type tag). */
static char *put_u(char *p, unsigned v) { return tf_put_int(p, (int)v); }

/* --- status snapshot (seqlock: this task writes, tf_ui reads) --------------------------------------------------- */
static volatile unsigned st_seq;
static struct tf_dark_status st;

static void publish(unsigned code, const char *why, const char *name)
{
    struct tf_dark_status n;
    memset(&n, 0, sizeof n);
    n.code = code;
    n.mode = q ? q->mode : 0;
    n.forced = force_flag;
    n.waiting = q ? q->n : 0;
    n.index = run_done + 1;
    n.batch = run_done + n.waiting;
    n.percent = code == TF_DS_DEVELOP ? tf_dev_percent() : 0;
    if (name) {
        strncpy(n.name, name, sizeof n.name - 1);
    }
    if (why) {
        strncpy(n.why, why, sizeof n.why - 1);
    }
    st_seq++;
    st = n;
    st_seq++;
}

void tf_dark_status_get(struct tf_dark_status *out)
{
    for (int i = 0; i < 20; i++) {
        unsigned s0 = st_seq;
        if (s0 & 1)
            continue;
        *out = st;
        if (st_seq == s0)
            break;
    }
    /* The menu must show a press at once, not when the worker next publishes (a develop runs about 28 s between steps). */
    out->forced = force_flag;
    out->held = held;
    out->stopping = stopping;
    if (mode_want && out->mode)
        out->mode = mode_want;
}

void tf_dark_input(void) { in_seq++; }
/* Menu actions: posted by tf_ui, logged by the worker (the log ring has one producer; the time is the worker's clock a few
 * ms later). Ring of 8; a full ring drops the newest. */
enum { ACT_MODE = 1, ACT_NOW, ACT_STOP, ACT_IGNORED, ACT_NOTHING };
static volatile unsigned act_head, act_tail;
static volatile int act_code[8], act_arg[8];
static void act_post(int code, int arg)
{
    unsigned h = act_head;
    if (h - act_tail >= 8)
        return;
    act_code[h % 8] = code;
    act_arg[h % 8] = arg;
    act_head = h + 1;
}

void tf_dark_mode_toggle(void)
{
    char cur = mode_want ? mode_want : q ? q->mode : 'A';
    mode_want = cur == 'M' ? 'A' : 'M';
    act_post(ACT_MODE, mode_want);
}

void tf_dark_menu_develop(void)
{
    if (stopping) {                     /* a second SET while stopping: harmless */
        act_post(ACT_IGNORED, 0);
    } else if (force_flag || in_dev) {  /* Stop always stops, in either mode: the photo running finishes, then the queue holds */
        force_flag = 0;
        held = 1;
        stopping = in_dev;
        act_post(ACT_STOP, in_dev);
    } else if (q && q->n) {
        held = 0;
        force_flag = 1;
        act_post(ACT_NOW, (int)q->n);
    } else
        act_post(ACT_NOTHING, 0);
}

void tf_dark_force(int on) { force_flag = on != 0; }
int tf_dark_forced(void) { return force_flag; }

/* --- guard property deliveries: every one is logged (the body visit answers section 15.3 from these) ----------------- */
struct gprop { unsigned id; const char *name; unsigned seen, lines; };
static struct gprop gp[] = {
    { PLAT_PROP_FREE_SPACE, "FREE_SPACE", 0, 0 },
    { PLAT_PROP_CLUSTER_SIZE, "CLUSTER_SIZE", 0, 0 },
    { PLAT_PROP_BATTERY_POWER, "BATTERY_POWER", 0, 0 },
    { PLAT_PROP_LV_ACTION, "LV_ACTION", 0, 0 },
    { PLAT_PROP_MVR_REC_START, "MVR_REC_START", 0, 0 },
    { PLAT_PROP_SHOOTING_MODE, "SHOOTING_MODE", 0, 0 },
    { PLAT_PROP_AUTO_POWEROFF, "AUTO_POWEROFF", 0, 0 },
};
#define N_GP (sizeof gp / sizeof gp[0])

static void poll_props(void)
{
    for (unsigned i = 0; i < N_GP; i++) {
        unsigned n = plat_prop_seq(gp[i].id);
        if (n == gp[i].seen)
            continue;
        unsigned delta = n - gp[i].seen;
        gp[i].seen = n;
        int v = 0;
        int have = plat_prop_get(gp[i].id, &v) == 0;
        if (gp[i].id == PLAT_PROP_FREE_SPACE) {
            /* A delivery is the new base: what we wrote since the last one is either in it or not. Always logged, with how far
             * Canon's figure moved, so the log alone says whether our writes are in it (a shot costs about 8 MB; our output
             * about 7 MB each). */
            int cs = 0;
            unsigned kb = have && plat_prop_get(PLAT_PROP_CLUSTER_SIZE, &cs) == 0 && cs >= 1024 ? (unsigned)v * ((unsigned)cs >> 10) : 0;
            char b[120], *p = tf_put_str(b, "own writes since the last free-space delivery: ");
            p = put_u(p, own_kb);
            p = tf_put_str(p, " KB, Canon's figure ");
            if (kb && prev_free_kb) {
                p = tf_put_str(p, kb < prev_free_kb ? "fell by " : "rose by ");
                p = put_u(p, kb < prev_free_kb ? prev_free_kb - kb : kb - prev_free_kb);
                p = tf_put_str(p, " KB");
            } else
                p = tf_put_str(p, "has no earlier value");
            if (gp[i].lines < PROP_LOG_MAX)
                lq_push(b);
            if (kb)
                prev_free_kb = kb;
            own_kb = 0;
        }
        if (gp[i].lines >= PROP_LOG_MAX)
            continue;
        gp[i].lines++;
        char b[100], *p = tf_put_str(b, "prop ");
        p = tf_put_str(p, gp[i].name);
        p = tf_put_str(p, " n=");
        p = put_u(p, n);
        if (delta > 1) {
            p = tf_put_str(p, " (+");
            p = put_u(p, delta);
            p = tf_put_str(p, ")");
        }
        if (have) {
            p = tf_put_str(p, " w0=");
            tf_put_int(p, v);
        } else
            tf_put_str(p, " unreadable");
        lq_push(b);
    }
}

/* Log the menu actions posted since the last call (called from every gate check and every step). */
static void act_poll(void)
{
    while (act_tail != act_head) {
        unsigned i = act_tail % 8;
        int code = act_code[i], arg = act_arg[i];
        act_tail++;
        char b[100], *p = tf_put_str(b, "menu: ");
        switch (code) {
        case ACT_MODE:
            p = tf_put_str(p, "mode -> ");
            tf_put_str(p, arg == 'M' ? "Manual" : "Auto");
            break;
        case ACT_NOW:
            p = tf_put_str(p, "develop now, ");
            p = put_u(p, (unsigned)arg);
            tf_put_str(p, " waiting");
            break;
        case ACT_STOP:
            p = tf_put_str(p, "stop requested, ");
            if (arg) {
                p = tf_put_str(p, "finishing ");
                p = tf_put_str(p, cur_name);
            } else
                p = tf_put_str(p, "nothing running");
            tf_put_str(p, ", held until Develop now or power-on");
            break;
        case ACT_IGNORED:
            tf_put_str(p, "SET ignored: already stopping");
            break;
        default:
            tf_put_str(p, "develop now ignored: nothing waiting");
            break;
        }
        lq_push(b);
    }
}

/* --- the decision ----------------------------------------------------------------------------------------------- */
static void take_snap(struct tf_dark_snap *s, unsigned now)
{
    int gs = 0, job = 0, rec = 0, mode = 0, lv = 1;
    int have = plat_prop_get(PLAT_PROP_GUI_STATE, &gs) == 0;
    have &= plat_prop_get(PLAT_PROP_JOB_STATE, &job) == 0;
    have &= plat_prop_get(PLAT_PROP_MVR_REC_START, &rec) == 0;
    s->known = have;
    s->gui_state = gs;
    s->job = job;
    s->rec = rec;
    s->gui_mode = plat_gui_mode();
    s->movie_mode = plat_prop_get(PLAT_PROP_SHOOTING_MODE, &mode) == 0 && mode == 20;     /* 600D mode dial: 20 = movie */
    /* LV_ACTION: 1 = live view stopped (the boot value on the body). Anything else counts as live view; a never-delivered
     * property counts as not in live view. */
    s->lv = plat_prop_get(PLAT_PROP_LV_ACTION, &lv) == 0 && lv != 1;
    s->half = plat_halfshutter();
    unsigned n = in_seq;
    if (n != in_seen) {
        in_seen = n;
        in_ms = now;
    }
    s->ms_since_input = now - in_ms;
    s->forced = force_flag;
    s->paused_ms = pausing ? now - pause_t0 : 0;
}

/* Take a snapshot, decide, and track pauses. Logs (into the ring) only the events that happen while a develop runs. */
static int eval(struct tf_dark_snap *s)
{
    unsigned now = now_ms();
    act_poll();
    poll_props();
    take_snap(s, now);
    int d = tf_dark_decide(s);
    last_why = tf_dark_why(s);
    if (d == TF_DARK_RUN) {
        if (pausing && in_dev) {
            char b[64], *p = tf_put_str(b, "gate resumed after ");
            p = put_u(p, now - pause_t0);
            tf_put_str(p, " ms");
            lq_push(b);
        }
        pausing = 0;
        ok_t = now;
    } else {
        hold_until = now + HOLD_MS;
        if (!pausing) {
            pausing = 1;
            pause_t0 = now;
            if (in_dev) {
                /* Onset to quiet is at most the time since the last check that said RUN: the gate is asked before every
                 * card call and every 64 MCUs, so this covers the compute and the call that was in flight. */
                char b[96], *p = tf_put_str(b, d == TF_DARK_ABORT ? "gate abort (" : "gate pause (");
                p = tf_put_str(p, last_why);
                p = tf_put_str(p, "): worker quiet within ");
                p = put_u(p, now - ok_t);
                tf_put_str(p, " ms of the last RUN check");
                lq_push(b);
            }
        }
    }
    return d;
}

/* The gate develop asks. */
static int gate_cb(void)
{
    struct tf_dark_snap s;
    int d = eval(&s);
    if (d == TF_DARK_RUN) {
        lq_drain(1);                    /* one log line per check at most: a few ms, while Canon is idle */
        unsigned now = clk_ms;
        if (now - yield_t >= YIELD_EVERY_MS) {
            plat_sleep(20);
            yield_t = now_ms();
        }
    }
    return d;
}

/* --- guards ----------------------------------------------------------------------------------------------------- */
enum { G_OK = 0, G_CARD, G_BATT };

static int guard_check(const struct dq_job *j, const char **why)
{
    int fc = 0, cs = 0, bt = 0;
    int have_fc = plat_prop_get(PLAT_PROP_FREE_SPACE, &fc) == 0;
    int have_cs = plat_prop_get(PLAT_PROP_CLUSTER_SIZE, &cs) == 0;
    int have_bt = plat_prop_get(PLAT_PROP_BATTERY_POWER, &bt) == 0;

    if (have_fc && have_cs && cs >= 1024 && fc >= 0) {
        /* free KB = clusters x (cluster bytes / 1024): bytes would overflow 32 bits (880532 x 32768) */
        unsigned free_kb = (unsigned)fc * ((unsigned)cs >> 10);
        unsigned avail = free_kb > own_total_kb ? free_kb - own_total_kb : 0;
        unsigned src_kb = (j->size + 1023u) >> 10;
        unsigned need = GUARD_FREE_KB + (src_kb * 16u + 9u) / 10u;      /* the floor plus 1.6 x the source */
        if (avail < need) {
            *why = "card under 512 MB free";
            return G_CARD;
        }
    } else {
#ifndef CONFIG_QEMU
        *why = "card space unknown";    /* filling the card is the one guard failure that hurts shooting: closed */
        return G_CARD;
#endif
    }
    if (have_bt) {
        if (bt < BATT_MIN) {
            *why = "battery low";
            return G_BATT;
        }
    } else if (!batt_logged) {          /* an unknown battery costs runtime, not files (a pull mid-develop is safe): open */
        batt_logged = 1;
        lq_push("battery unknown: guard open");
    }
    *why = "";
    return G_OK;
}

/* --- the queue file --------------------------------------------------------------------------------------------- */
static unsigned rw_max_us;

/* Write the whole queue; the duration is logged on its own line, apart from the develop's I/O. 0 on success. */
static int write_queue(const char *reason)
{
    int n = dq_encode(q, qbuf, DQ_FILE_MAX);
    if (n <= 0) {
        lq_push("queue encode failed");
        return -1;
    }
    unsigned t0 = plat_us();
    int r = plat_file_write_atomic(QUEUE_FILE, qbuf, (unsigned)n);
    unsigned us = tf_us_elapsed(t0, plat_us());
    if (us > rw_max_us)
        rw_max_us = us;
    char b[100], *p = tf_put_str(b, "queue rewrite ");
    p = put_u(p, us / 1000);
    p = tf_put_str(p, " ms (");
    p = tf_put_str(p, reason);
    p = tf_put_str(p, r == 0 ? "), max " : "), FAILED, max ");
    p = put_u(p, rw_max_us / 1000);
    p = tf_put_str(p, " ms, ");
    p = put_u(p, q->n);
    tf_put_str(p, " pending");
    lq_push(b);
    if (r == 0)
        dirty = 0;
    return r;
}

/* --- scan ------------------------------------------------------------------------------------------------------- */
struct scan_ctx { const char *folder; unsigned files; int stopped; };
static char scan_dirs[SCAN_FOLDERS][9];
static int scan_nd;

static int scan_dir_cb(const char *name, void *arg)
{
    (void)arg;
    if (scan_nd < SCAN_FOLDERS && dq_scan_folder_wanted(sc, name))
        strcpy(scan_dirs[scan_nd++], name);
    return 0;
}

static int scan_file_cb(const char *name, unsigned size, void *arg)
{
    struct scan_ctx *c = arg;
    dq_scan_offer(sc, c->folder, name, size);
    if ((++c->files & 31) == 0) {       /* a cold listing of a full folder is seconds: stop the moment Canon is busy */
        struct tf_dark_snap s;
        if (eval(&s) != TF_DARK_RUN || hold_until > clk_ms) {
            c->stopped = 1;
            return 1;
        }
    }
    return 0;
}

/* One scan of DCIM: the mark's folder and every folder above it. Returns 0 when it finished, 1 if Canon got busy. */
static int do_scan(void)
{
    unsigned t0 = now_ms();
    publish(TF_DS_SCAN, "", 0);
    dq_scan_begin(sc, q);
    scan_nd = 0;
    plat_subdir_list(DCIM_DIR, scan_dir_cb, 0);
    struct scan_ctx c = { 0, 0, 0 };
    for (int i = 0; i < scan_nd && !c.stopped; i++) {
        char dir[24], *p = tf_put_str(dir, DCIM_DIR "/");
        tf_put_str(p, scan_dirs[i]);
        c.folder = scan_dirs[i];
        struct tf_dark_snap s;
        if (eval(&s) != TF_DARK_RUN) {
            c.stopped = 1;
            break;
        }
        plat_dir_list_sz(dir, scan_file_cb, &c);
    }
    if (c.stopped) {
        lq_push("scan interrupted: Canon got busy");
        return 1;
    }
    char b[120], *p;
    if (first_enable) {
        dq_first_enable(q, sc->newest_key ? sc->newest_folder : 0, sc->newest_num);
        first_enable = 0;
        mark_dirty("first enable");
        p = tf_put_str(b, "first enable: mark ");
        p = tf_put_str(p, q->mark_folder[0] ? q->mark_folder : "none");
        p = tf_put_str(p, " ");
        p = put_u(p, q->mark_num);
        p = tf_put_str(p, ", nothing queued; ");
    } else {
        char mf[9];
        memcpy(mf, q->mark_folder, 9);
        unsigned mn = q->mark_num;
        unsigned added = dq_scan_commit(q, sc, &(struct dq_look)DQ_LOOK_M4);
        if (added || mn != q->mark_num || memcmp(mf, q->mark_folder, 9))
            mark_dirty("scan");
        p = tf_put_str(b, "scan: queued ");
        p = put_u(p, added);
        p = tf_put_str(p, ", mark ");
        p = tf_put_str(p, q->mark_folder[0] ? q->mark_folder : "none");
        p = tf_put_str(p, " ");
        p = put_u(p, q->mark_num);
        p = tf_put_str(p, ", ");
    }
    p = put_u(p, c.files);
    p = tf_put_str(p, " files in ");
    p = put_u(p, (unsigned)scan_nd);
    p = tf_put_str(p, " folders, ");
    p = put_u(p, now_ms() - t0);
    tf_put_str(p, " ms");
    lq_push(b);
    scan_due = 0;
    return 0;
}

/* --- boot ------------------------------------------------------------------------------------------------------- */
int tf_dark_boot(void)
{
    off = first_enable = dirty = pausing = in_dev = 0;
    scan_due = 1;
    hold_until = retry_at = own_kb = own_total_kb = run_done = 0;
    held = 0;
    guard_code = G_OK;
    batt_logged = 0;
    rw_max_us = 0;
    lq_head = lq_tail = lq_dropped = 0;
    for (unsigned i = 0; i < N_GP; i++)
        gp[i].seen = gp[i].lines = 0;
    clk_prev = plat_us();
    clk_rem = clk_ms = 0;
    in_seen = in_seq;
    in_ms = 0;
    unsigned now = now_ms();

    if (!q) q = plat_alloc(sizeof *q);
    if (!sc) sc = plat_alloc(sizeof *sc);
    if (!qbuf) qbuf = plat_alloc(DQ_FILE_MAX);
    if (!q || !sc || !qbuf) {
        off = 1;
        lq_push("darkroom off: no memory for the queue");
        publish(TF_DS_OFF_MEM, "not enough memory", 0);
        return -1;
    }

    plat_file_recover(QUEUE_FILE, dq_valid, qbuf, DQ_FILE_MAX);
    int n = plat_file_read(QUEUE_FILE, qbuf, DQ_FILE_MAX);
    int present = plat_file_exists(QUEUE_FILE);
    char b[100], *p;
    if (n >= 0 && dq_load(q, qbuf, (unsigned)n) == 0) {
        p = tf_put_str(b, "boot: queue ");
        p = put_u(p, q->n);
        p = tf_put_str(p, " pending, mark ");
        p = tf_put_str(p, q->mark_folder[0] ? q->mark_folder : "none");
        p = tf_put_str(p, " ");
        p = put_u(p, q->mark_num);
        p = tf_put_str(p, ", done ");
        p = put_u(p, q->done);
        p = tf_put_str(p, ", mode ");
        *p++ = q->mode;
        *p = 0;
        lq_push(b);
    } else {
        if (present) {                  /* there is a file, and it is no good (or will not open): keep it for diagnosis */
            plat_file_remove(QUEUE_BAD);
            int rr = plat_file_rename(QUEUE_FILE, QUEUE_BAD);
            lq_push(rr == 0 ? "boot: QUEUE.DAT damaged, kept as QUEUE.BAD" : "boot: QUEUE.DAT damaged, rename to QUEUE.BAD failed");
            if (rr != 0)
                plat_file_remove(QUEUE_FILE);   /* never trust it again */
        } else
            lq_push("boot: no QUEUE.DAT");
        dq_init(q);
        first_enable = 1;
    }
    int swept = tf_dev_sweep();
    p = tf_put_str(b, "boot: swept ");
    p = put_u(p, (unsigned)swept);
    tf_put_str(p, " stale .PRT");
    lq_push(b);

    job_seq = plat_prop_seq(PLAT_PROP_JOB_STATE);
    job0_since = now;
    boot_until = now + BOOT_WAIT_MS;
    publish(TF_DS_START, "", 0);
    return 0;
}

/* --- one photo -------------------------------------------------------------------------------------------------- */
static char reason_for(int r)
{
    return r == TF_DEV_GONE ? DQ_R_GONE : r == TF_DEV_NOT_BASELINE ? DQ_R_NOTBASE : r == TF_DEV_CODEC ? DQ_R_DAMAGED : DQ_R_FAILED;
}

static void develop_one(void)
{
    unsigned n0 = q->n;
    const struct dq_job *j = dq_next(q);
    if (q->n != n0)
        mark_dirty("skip");            /* a head that used up its tries was skipped as F */
    if (!j)
        return;
    const char *why = "";
    int g = guard_check(j, &why);
    if (g != G_OK) {
        if (guard_code != g) {
            char b[64], *p = tf_put_str(b, "guard: ");
            tf_put_str(p, why);
            lq_push(b);
        }
        guard_code = g;
        publish(g == G_CARD ? TF_DS_PAUSED_CARD : TF_DS_PAUSED_BATT, why, 0);
        retry_at = now_ms() + 1000;
        return;
    }
    guard_code = G_OK;

    char sn[13];
    dq_src_name(j, sn);
    strcpy(cur_name, sn);
    if (tf_dev_out_exists(j)) {         /* a cut between the rename and the queue write: it is done */
        char b[64], *p = tf_put_str(b, "already developed: ");
        tf_put_str(p, sn);
        lq_push(b);
        dq_done(q);
        mark_dirty("done");
        return;
    }

    dq_start(q);
    if (write_queue("start") != 0) {    /* an attempt we cannot record would make the limit meaningless: do not develop */
        dq_unstart(q);
        retry_at = now_ms() + 10000;
        return;
    }

    unsigned size = j->size;
    unsigned attempts = j->attempts;
    struct dq_job job = *j;             /* the queue is only changed by this task, but the log text below wants a stable copy */
    publish(TF_DS_DEVELOP, "", sn);
    {
        char b[80], *p = tf_put_str(b, "develop ");
        p = tf_put_str(p, sn);
        p = tf_put_str(p, " (attempt ");
        p = put_u(p, attempts);
        p = tf_put_str(p, ")");
        lq_push(b);
    }
    in_dev = 1;
    ok_t = now_ms();
    yield_t = ok_t;
    int r = tf_dev_job(&job, gate_cb);
    in_dev = 0;

    char b[100], *p;
    switch (r) {
    case TF_DEV_OK:
    case TF_DEV_EXISTS: {
        dq_done(q);
        run_done++;
        unsigned cs = 32768, c = 0;
        if (plat_prop_get(PLAT_PROP_CLUSTER_SIZE, (int *)&c) == 0 && c >= 1024)
            cs = c;
        unsigned est = size + size / 2 + size / 10;     /* 1.6 x: more than any output seen */
        own_kb += ((est + cs - 1) / cs) * (cs >> 10);
        own_total_kb += ((est + cs - 1) / cs) * (cs >> 10);
        p = tf_put_str(b, "developed ");
        p = tf_put_str(p, sn);
        lq_push(b);
        break;
    }
    case TF_DEV_ABORTED:
        dq_unstart(q);                  /* the gate stopped it: not the photo's fault */
        p = tf_put_str(b, "aborted ");
        p = tf_put_str(p, sn);
        p = tf_put_str(p, " (");
        p = tf_put_str(p, last_why);
        p = tf_put_str(p, "), restarts later");
        lq_push(b);
        break;
    case TF_DEV_BUSY:                   /* the Trash menu's test row is developing */
        dq_unstart(q);
        retry_at = now_ms() + 5000;
        break;
    case TF_DEV_NO_MEM:
        dq_unstart(q);
        off = 1;
        lq_push("darkroom off: Canon's heap refused the working memory");
        publish(TF_DS_OFF_MEM, "not enough memory", 0);
        break;
    default: {
        int skipped = dq_fail(q, reason_for(r));
        p = tf_put_str(b, skipped ? "skipped " : "failed, will retry ");
        p = tf_put_str(p, sn);
        p = tf_put_str(p, " rc=");
        p = tf_put_int(p, r);
        lq_push(b);
        retry_at = now_ms() + (r == TF_DEV_WRITE ? 30000u : 5000u);
        break;
    }
    }
    mark_dirty(r == TF_DEV_ABORTED ? "abort" : r == TF_DEV_OK || r == TF_DEV_EXISTS ? "done" : "result");
    if (q->n == 0) {
        run_done = 0;
        if (force_flag)
            lq_push("menu: develop now ended, queue empty");
        force_flag = 0;                 /* "Develop now" ends when the queue is empty */
    }
    if (stopping) {
        stopping = 0;
        char sb[48], *sp = tf_put_str(sb, "menu: stop completed, ");
        sp = put_u(sp, q->n);
        tf_put_str(sp, " waiting, held");
        lq_push(sb);
    }
}

/* --- the loop --------------------------------------------------------------------------------------------------- */
int tf_dark_step(void)
{
    struct tf_dark_snap s;
    int d = eval(&s);
    unsigned now = clk_ms;
    int did = 0;

    unsigned js = plat_prop_seq(PLAT_PROP_JOB_STATE);
    if (js != job_seq) {                /* a capture, or another Canon card job: look again once it settles */
        job_seq = js;
        scan_due = 1;
    }
    if (s.job != 0)
        job0_since = 0;
    else if (job0_since == 0)
        job0_since = now ? now : 1;

    if (off) {
        if (d == TF_DARK_RUN && lq_drain(4))
            did = 1;
        return did;
    }
    if (mode_want) {                    /* the menu's Auto/Manual row */
        char w = mode_want;
        mode_want = 0;
        if (w != q->mode) {
            dq_set_mode(q, w);
            mark_dirty("mode");
        }
    }
    if (held && q->n == 0)
        held = 0;                       /* nothing left to hold */
    if (stopping && !in_dev) {
        stopping = 0;                   /* nothing is running: nothing to wait for */
        lq_push("menu: stop completed");
    }
    unsigned code = TF_DS_IDLE;
    if (s.gui_state == 1 && in_seq == 0)
        code = TF_DS_FIRST;             /* Canon reports gui_state 1 until the first user action (section 15.1) */
    else if (now < boot_until)
        code = TF_DS_START;
    else if (q->n) {
        code = (q->mode == 'A' || force_flag) && !held ? TF_DS_WAITING : TF_DS_MANUAL;
        if (guard_code != G_OK)
            code = guard_code == G_CARD ? TF_DS_PAUSED_CARD : TF_DS_PAUSED_BATT;
    }
    publish(code, code == TF_DS_WAITING || code == TF_DS_START ? last_why : guard_code != G_OK ? st.why : "", 0);

    if (d != TF_DARK_RUN)
        return 0;
    if (lq_drain(4))
        did = 1;
    if (now < boot_until || now < hold_until)
        return did;

    if (dirty) {
        if (write_queue(dirty_why) == 0)
            return 1;
        retry_at = now + 5000;          /* a failed write is retried in 5 s; nothing else runs meanwhile */
        return did;
    }
    if (retry_at && now < retry_at)
        return did;
    if (scan_due && job0_since && now - job0_since >= SCAN_QUIET_MS)
        return do_scan() == 0 ? 1 : did;
    if (q->n == 0)
        return did;
    if (held || (q->mode != 'A' && !force_flag))
        return did;
    develop_one();
    return 1;
}

static void dark_task(void *arg)
{
    (void)arg;
    if (tf_dark_boot() != 0) {
        for (;;) {                      /* off for this session: keep the log ring flowing, nothing else */
            tf_dark_step();
            plat_sleep(1000);
        }
    }
    for (;;) {
        if (!tf_dark_step())
            plat_sleep(POLL_MS);
        else
            plat_sleep(20);             /* a long run of card work still hands the CPU over */
    }
}

void tf_dark_start(void)
{
    plat_task("tf_dark", 0x1F, 0x5000, dark_task, 0);
}
