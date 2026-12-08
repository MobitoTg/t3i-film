/*
 * selftest.c - the M3 emulator proof run (make qemu-build QEMU_SELFTEST=y). Never part of a camera build.
 *
 * Drives the same code the menu uses: reads every setting we manage, applies each sample recipe in turn
 * through tf_rcp_pick, restores Stock, and logs every setting's bytes before, after each step and at the
 * end, plus whether the restored bytes equal the starting ones. Also pokes the safety layer with writes it
 * must refuse. Everything goes to LOG.TXT with a "selftest" prefix.
 */
#include <string.h>
#include "main.h"
#include "plat.h"
#include "rcp.h"
#include "develop.h"
#include "dq.h"

#define MAXV 0x20

static unsigned char before[TF_SNAP_MAX][MAXV];
static int before_len[TF_SNAP_MAX];

static void say(const char *a, const char *b)
{
    char line[120];
    char *p = tf_put_str(line, "selftest ");
    p = tf_put_str(p, a);
    if (b)
        tf_put_str(p, b);
    plat_log_append(TF_LOG_FILE, line);
}

/* One line per managed setting; keep != 0 stores the bytes for the final comparison. */
static void dump(const char *tag, int keep)
{
    static const char hx[] = "0123456789abcdef";
    for (unsigned i = 0; i < tf_rcp_managed_count(); i++) {
        unsigned char v[MAXV];
        unsigned id = tf_rcp_managed_id(i);
        int n = plat_prop_read(id, v, MAXV);
        char line[160];
        char *p = tf_put_str(line, "selftest dump ");
        p = tf_put_str(p, tag);
        p = tf_put_str(p, " ");
        for (int k = 7; k >= 0; k--)
            *p++ = hx[(id >> (4 * k)) & 15];
        p = tf_put_str(p, " len=");
        p = tf_put_int(p, n);
        p = tf_put_str(p, " ");
        for (int k = 0; k < n; k++) {
            *p++ = hx[v[k] >> 4];
            *p++ = hx[v[k] & 15];
        }
        *p = 0;
        plat_log_append(TF_LOG_FILE, line);
        if (keep) {
            before_len[i] = n;
            if (n > 0)
                memcpy(before[i], v, (unsigned)n);
        }
    }
}

static int equal_to_before(void)
{
    for (unsigned i = 0; i < tf_rcp_managed_count(); i++) {
        unsigned char v[MAXV];
        unsigned id = tf_rcp_managed_id(i);
        int n = plat_prop_read(id, v, MAXV);
        if (id == PLAT_PROP_AE_COMP && n < 0 && before_len[i] < 0)
            continue;                                   /* optional, and never delivered: nothing to compare */
        if (n != before_len[i] || n <= 0 || memcmp(v, before[i], (unsigned)n) != 0)
            return 0;
    }
    return 1;
}

/* Does the emulator echo a change of this setting back? (Settings that go through the MPU may not.) */
static void probe(unsigned id, int v)
{
    char line[80];
    int old = 0;
    plat_prop_read(id, &old, 4);
    int r = plat_prop_set(id, &v, 4);
    char *p = tf_put_str(line, "selftest probe ");
    p = tf_put_int(p, (int)id);
    p = tf_put_str(p, " old=");
    p = tf_put_int(p, old);
    p = tf_put_str(p, " new=");
    p = tf_put_int(p, v);
    p = tf_put_str(p, " rc=");
    tf_put_int(p, r);
    plat_log_append(TF_LOG_FILE, line);
    plat_prop_set(id, &old, 4);                            /* put it back (a no-op if the write did not take) */
}

static void refusals(void)
{
    probe(PLAT_PROP_WB_MODE_PH, 1);
    probe(PLAT_PROP_WB_MODE_LV, 1);
    probe(PLAT_PROP_WB_KELVIN_PH, 4300);
    probe(PLAT_PROP_WB_KELVIN_LV, 4300);
    probe(PLAT_PROP_WBS_BA, 2);
    probe(PLAT_PROP_WBS_GM, 2);
    probe(PLAT_PROP_AE_COMP, 5);                           /* +2/3 stop */
    int v = 1, r;
    r = plat_prop_set(PLAT_PROP_AE_COMP, &v, 4);           /* 1/8 stop: not a third or half step */
    say(r == PLAT_PS_RANGE ? "ok: exposure comp. 1/8 refused (range)" : "FAIL: exposure comp. 1/8 not refused", 0);
    v = 3;
    r = plat_prop_set(PLAT_PROP_AE_COMP, &v, 2);           /* wrong length */
    say(r == PLAT_PS_LEN ? "ok: 2-byte exposure comp. write refused (length)" : "FAIL: 2-byte exposure comp. not refused", 0);
    v = 1;
    r = plat_prop_set(0x8000003D, &v, 4);                  /* ALO: not on the whitelist */
    say(r == PLAT_PS_NOT_ALLOWED ? "ok: ALO write refused (not whitelisted)" : "FAIL: ALO write not refused", 0);
    v = 99999;
    r = plat_prop_set(PLAT_PROP_WB_KELVIN_PH, &v, 4);      /* out of range */
    say(r == PLAT_PS_RANGE ? "ok: kelvin 99999 refused (range)" : "FAIL: kelvin 99999 not refused", 0);
    r = plat_prop_set(PLAT_PROP_WB_KELVIN_PH, &v, 2);      /* wrong length */
    say(r == PLAT_PS_LEN ? "ok: 2-byte kelvin write refused (length)" : "FAIL: 2-byte write not refused", 0);
}

/* --- M5 S2: the queue model and the queue-driven develop, run serially on the card image. One scan of DCIM into an
 * in-memory queue (the worker task arrives in S3), then every entry through tf_dev_job with a scripted gate: one pause now
 * and then, and one ABORT in the middle of pass 2 of the first photo, which must leave nothing and develop fine later (the
 * halation plane is reused). QUEUE.DAT is written and read back through the real atomic helper. --- */
static int st_calls, st_abort_done, st_toggle;
static int st_gate(void)
{
    st_calls++;
    if (!st_abort_done && st_calls == 120) {
        st_abort_done = 1;
        return TF_GATE_ABORT;
    }
    if (st_calls % 9 == 0 && !st_toggle) {
        st_toggle = 1;
        return TF_GATE_PAUSE;
    }
    st_toggle = 0;
    return TF_GATE_RUN;
}

static char st_folders[8][9];
static int st_nf;
static int st_dir_cb(const char *name, void *arg)
{
    (void)arg;
    if (dq_folder_num(name) != 0 && st_nf < 8)
        strcpy(st_folders[st_nf++], name);
    return 0;
}

struct st_ctx { struct dq_scan *sc; const char *folder; };
static int st_file_cb(const char *name, void *arg)
{
    struct st_ctx *c = arg;
    dq_scan_offer(c->sc, c->folder, name, 1);       /* size: the real worker takes it from the card */
    return 0;
}

static void darkroom(void)
{
    char b[16];
    struct dq *q = plat_alloc(sizeof *q);
    struct dq_scan *sc = plat_alloc(sizeof *sc);
    char *buf = plat_alloc(DQ_FILE_MAX);
    if (!q || !sc || !buf) {
        say("darkroom: no memory", 0);
        return;
    }
    tf_put_int(b, tf_dev_sweep());
    say("darkroom: boot sweep removed .PRT files: ", b);
    dq_init(q);
    dq_first_enable(q, "100CANON", 0);
    dq_scan_begin(sc, q);
    st_nf = 0;
    plat_subdir_list("B:/DCIM", st_dir_cb, 0);
    for (int i = 0; i < st_nf; i++) {
        if (!dq_scan_folder_wanted(sc, st_folders[i]))
            continue;
        char dir[24], *p = tf_put_str(dir, "B:/DCIM/");
        tf_put_str(p, st_folders[i]);
        struct st_ctx c = { sc, st_folders[i] };
        plat_dir_list(dir, st_file_cb, &c);
    }
    struct dq_look lk = DQ_LOOK_M4;
    unsigned added = dq_scan_commit(q, sc, &lk);
    tf_put_int(b, (int)added);
    say("darkroom: scan queued photos: ", b);
    int ok = 0, aborts = 0, other = 0;
    for (int guard = 0; guard < 60; guard++) {
        const struct dq_job *j = dq_next(q);
        if (!j)
            break;
        if (tf_dev_out_exists(j)) {
            dq_done(q);
            continue;
        }
        dq_start(q);
        int r = tf_dev_job(j, st_gate);
        if (r == TF_DEV_OK || r == TF_DEV_EXISTS) {
            dq_done(q);
            ok++;
        } else if (r == TF_DEV_ABORTED) {
            dq_unstart(q);                          /* an abort does not count against the photo */
            aborts++;
        } else {
            tf_put_int(b, r);
            say("darkroom: job failed rc=", b);
            dq_fail(q, r == TF_DEV_GONE ? DQ_R_GONE : r == TF_DEV_NOT_BASELINE ? DQ_R_NOTBASE : r == TF_DEV_CODEC ? DQ_R_DAMAGED : DQ_R_FAILED);
            other++;
        }
    }
    tf_put_int(b, ok);
    say("darkroom: developed: ", b);
    tf_put_int(b, aborts);
    say("darkroom: aborted by the gate and retried: ", b);
    tf_put_int(b, other);
    say("darkroom: other failures: ", b);
    tf_put_int(b, (int)q->n);
    say("darkroom: still pending: ", b);
    int n = dq_encode(q, buf, DQ_FILE_MAX);
    int w = n > 0 ? plat_file_write_atomic(TF_APP_DIR "/QUEUE.DAT", buf, (unsigned)n) : -1;
    tf_put_int(b, w);
    say("darkroom: QUEUE.DAT atomic write rc (0 = ok): ", b);
    int m = plat_file_read(TF_APP_DIR "/QUEUE.DAT", buf, DQ_FILE_MAX);
    struct dq *q2 = plat_alloc(sizeof *q2);
    int lr = q2 && m > 0 ? dq_load(q2, buf, (unsigned)m) : -1;
    tf_put_int(b, lr);
    say("darkroom: QUEUE.DAT read back and parsed rc (0 = ok): ", b);
    say(lr == 0 && q2->done == q->done && q2->n == q->n && !strcmp(q2->mark_folder, q->mark_folder) && q2->mark_num == q->mark_num
            ? "RESULT queue file round trip: YES" : "RESULT queue file round trip: NO", 0);
}

void tf_selftest(void)
{
    say("start", 0);
    int i;
    for (i = 0; i < 1200 && plat_prop_busy() != 0; i++)    /* up to 2 minutes for Canon's boot to settle */
        plat_sleep(100);
    char b[16];
    tf_put_int(b, plat_prop_busy());
    say("writes allowed after ticks (0 = yes): ", b);
    tf_put_int(b, i);
    say("waited ticks: ", b);
    dump("BEFORE", 1);
    refusals();

    tf_rcp_refresh();
    int n = tf_rcp_count();
    tf_put_int(b, n);
    say("menu rows: ", b);
    for (i = 1; i < n; i++) {
        const struct tf_recipe *r = tf_rcp_get(i);
        say("pick ", r->file);
        tf_rcp_pick(i);
        say("status: ", tf_rcp_status());
        dump(r->file, 0);
    }
    say("pick Stock", 0);
    tf_rcp_pick(0);
    say("status: ", tf_rcp_status());
    dump("RESTORED", 0);
    say(equal_to_before() ? "RESULT restored settings equal the original, byte for byte: YES"
                          : "RESULT restored settings equal the original, byte for byte: NO", 0);
    say(plat_file_exists(TF_APP_DIR "/ORIG.CFG") ? "ORIG.CFG still present after restore" : "ORIG.CFG removed after restore", 0);
    darkroom();
    /* M4 slice 3: the develop hook on whatever IMG_nnnn.JPG the card image carries (make sd-image DCIM_JPEG=...) */
    say("develop hook: start", 0);
    int dr = tf_dev_run();
    tf_put_int(b, dr);
    say("develop rc (0 = ok): ", b);
    say("develop status: ", tf_dev_status());
    say("done", 0);
}
