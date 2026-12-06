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
        int n = plat_prop_read(tf_rcp_managed_id(i), v, MAXV);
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
    int v = 1, r;
    r = plat_prop_set(0x8000003D, &v, 4);                  /* ALO: not on the whitelist */
    say(r == PLAT_PS_NOT_ALLOWED ? "ok: ALO write refused (not whitelisted)" : "FAIL: ALO write not refused", 0);
    v = 99999;
    r = plat_prop_set(PLAT_PROP_WB_KELVIN_PH, &v, 4);      /* out of range */
    say(r == PLAT_PS_RANGE ? "ok: kelvin 99999 refused (range)" : "FAIL: kelvin 99999 not refused", 0);
    r = plat_prop_set(PLAT_PROP_WB_KELVIN_PH, &v, 2);      /* wrong length */
    say(r == PLAT_PS_LEN ? "ok: 2-byte kelvin write refused (length)" : "FAIL: 2-byte write not refused", 0);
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
    /* M4 slice 3: the develop hook on whatever IMG_nnnn.JPG the card image carries (make sd-image DCIM_JPEG=...) */
    say("develop hook: start", 0);
    int dr = tf_dev_run();
    tf_put_int(b, dr);
    say("develop rc (0 = ok): ", b);
    say("develop status: ", tf_dev_status());
    say("done", 0);
}
