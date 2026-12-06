/*
 * rcp.c - recipe list, apply, restore, ORIG.CFG and STATE.CFG (see rcp.h).
 *
 * Which property carries which recipe field, and how it is encoded, is Magic Lantern's for DIGIC 4/5
 * (picstyle.c, lens.c); the checks that stand between us and Canon's NVRAM are in plat_prop_set.
 * Fields we do not write (ALO, HTP, Monochrome filter/toning) are logged as skipped, never guessed.
 */
#include <string.h>
#include "main.h"
#include "plat.h"
#include "rcp.h"

#define ORIG_PATH  TF_APP_DIR "/ORIG.CFG"
#define STATE_PATH TF_APP_DIR "/STATE.CFG"
#define RCP_DIR    TF_APP_DIR "/RECIPES"
#define SAFE_PATH  TF_APP_DIR "/SAFE"

/* Write order: picture style settings first, then the style selection, then WB shift, then WB the way
 * ML's lens_set_kelvin does it (LV pair, then PH pair; mode before kelvin). */
static const unsigned managed[] = {
    PLAT_PROP_PICSET_STD + 0, PLAT_PROP_PICSET_STD + 1, PLAT_PROP_PICSET_STD + 2,
    PLAT_PROP_PICSET_STD + 3, PLAT_PROP_PICSET_STD + 4, PLAT_PROP_PICSET_STD + 5,
    PLAT_PROP_PICTURE_STYLE, PLAT_PROP_WBS_GM, PLAT_PROP_WBS_BA,
    PLAT_PROP_WB_MODE_LV, PLAT_PROP_WB_KELVIN_LV, PLAT_PROP_WB_MODE_PH, PLAT_PROP_WB_KELVIN_PH,
};
#define N_MANAGED (sizeof managed / sizeof managed[0])

unsigned tf_rcp_managed_count(void) { return N_MANAGED; }
unsigned tf_rcp_managed_id(unsigned i) { return i < N_MANAGED ? managed[i] : 0; }

static struct tf_snap orig;
static int orig_state;                      /* 0 no ORIG.CFG, 1 loaded, -1 present but unusable */
static char active[13];                     /* STATE.CFG's recipe; "" is stock */
static int state_known;                     /* STATE.CFG exists and holds `active` */
static struct tf_recipe list[TF_RCP_MAX];
static int nlist;
static char status[72];
static int last_ps;
static char cfgbuf[TF_CFG_MAX];             /* one file at a time */
static char rbuf[TF_RCP_MAX_BYTES];

static void rlog(const char *a, const char *b)
{
    char line[96];
    char *p = tf_put_str(line, a);
    if (b)
        p = tf_put_str(p, b);
    plat_log_append(TF_LOG_FILE, line);
}

static void rlog_int(const char *a, int v, const char *b)
{
    char line[96];
    char *p = tf_put_str(line, a);
    p = tf_put_int(p, v);
    if (b)
        tf_put_str(p, b);
    plat_log_append(TF_LOG_FILE, line);
}

/* --- ORIG.CFG / STATE.CFG --- */

static void load_orig(void)
{
    orig_state = 0;
    memset(&orig, 0, sizeof orig);
    if (!plat_file_exists(ORIG_PATH))
        return;
    int n = plat_file_read(ORIG_PATH, cfgbuf, sizeof cfgbuf);
    orig_state = n > 0 && tf_orig_decode(cfgbuf, (unsigned)n, &orig) == 0 ? 1 : -1;
    if (orig_state < 0)
        memset(&orig, 0, sizeof orig);
}

static void load_state(void)
{
    active[0] = 0;
    state_known = 0;
    if (!plat_file_exists(STATE_PATH))
        return;
    int n = plat_file_read(STATE_PATH, cfgbuf, sizeof cfgbuf);
    if (n > 0 && tf_state_decode(cfgbuf, (unsigned)n, active) == 0)
        state_known = 1;
    else
        active[0] = 0;
}

void tf_rcp_init(void)
{
    plat_file_recover(ORIG_PATH, tf_cfg_valid, cfgbuf, sizeof cfgbuf);
    plat_file_recover(STATE_PATH, tf_cfg_valid, cfgbuf, sizeof cfgbuf);
    load_orig();
    load_state();
    char line[80];
    char *p = tf_put_str(line, "rcp init: orig=");
    p = tf_put_str(p, orig_state > 0 ? "yes" : orig_state < 0 ? "UNUSABLE" : "no");
    p = tf_put_str(p, " state=");
    p = tf_put_str(p, !state_known ? "none" : active[0] ? active : "STOCK");
    plat_log_append(TF_LOG_FILE, line);
    if (orig_state > 0 && !active[0])
        plat_log_append(TF_LOG_FILE, "rcp init: ORIG.CFG without an active recipe (interrupted apply?)");
}

/* Only on change. A failure is logged; the settings themselves are already where they should be. */
static void save_state(const char *file)
{
    if (state_known && strcmp(active, file) == 0)
        return;
    int n = tf_state_encode(file, cfgbuf, sizeof cfgbuf);
    if (n > 0 && plat_file_write_atomic(STATE_PATH, cfgbuf, (unsigned)n) == 0) {
        strcpy(active, file);
        state_known = 1;
        rlog("rcp state saved: ", file[0] ? file : "STOCK");
    } else {
        strcpy(active, file);
        rlog("rcp state NOT saved: ", file);
    }
}

/* --- property images --- */

static int read_cur(struct tf_snap *s)
{
    memset(s, 0, sizeof *s);
    for (unsigned i = 0; i < N_MANAGED; i++) {
        struct tf_prop_val *v = &s->p[i];
        int n = plat_prop_read(managed[i], v->data, TF_VAL_MAX);
        if (n <= 0) {
            rlog("rcp: Canon has not delivered a setting we need", 0);
            return -1;
        }
        v->id = managed[i];
        v->len = (unsigned)n;
    }
    s->n = N_MANAGED;
    return 0;
}

static struct tf_prop_val *val(struct tf_snap *s, unsigned id)
{
    return (struct tf_prop_val *)tf_snap_find(s, id);
}

static void set_word(struct tf_prop_val *v, int idx, int x)
{
    if (v && v->len >= 4u * (unsigned)(idx + 1))
        memcpy(v->data + 4 * idx, &x, 4);
}

/* The camera as it should be for r: the original with r's fields laid over it. */
static void patch(struct tf_snap *d, const struct tf_recipe *r)
{
    if (r->set & TF_R_BASE) {
        struct tf_prop_val *ps = val(d, PLAT_PROP_PICSET_STD + (unsigned)r->base);
        if (r->set & TF_R_CONTRAST)   set_word(ps, 0, r->contrast);
        if (r->set & TF_R_SHARPNESS)  set_word(ps, 1, r->sharpness);
        if (r->set & TF_R_SATURATION) set_word(ps, 2, r->saturation);
        if (r->set & TF_R_TONE)       set_word(ps, 3, r->tone);
        set_word(val(d, PLAT_PROP_PICTURE_STYLE), 0, 0x81 + r->base);
    }
    if (r->set & TF_R_WB) {
        set_word(val(d, PLAT_PROP_WB_MODE_LV), 0, r->wb);
        set_word(val(d, PLAT_PROP_WB_MODE_PH), 0, r->wb);
        if (r->wb == TF_WB_KELVIN) {
            set_word(val(d, PLAT_PROP_WB_KELVIN_LV), 0, r->kelvin);
            set_word(val(d, PLAT_PROP_WB_KELVIN_PH), 0, r->kelvin);
        }
    }
    if (r->set & TF_R_WBS_BA) set_word(val(d, PLAT_PROP_WBS_BA), 0, r->wbs_ba & 0xFF);
    if (r->set & TF_R_WBS_GM) set_word(val(d, PLAT_PROP_WBS_GM), 0, r->wbs_gm & 0xFF);
    if (r->set & (TF_R_ALO | TF_R_HTP | TF_R_MONO_FILTER | TF_R_MONO_TONING))
        rlog("rcp skipped (encoding not verified for the 600D): alo htp mono_filter mono_toning", 0);
}

/* Write what differs, then read everything back once more. */
static int push(const struct tf_snap *cur, const struct tf_snap *want)
{
    int changed = 0;
    for (unsigned i = 0; i < N_MANAGED; i++) {
        const struct tf_prop_val *c = tf_snap_find(cur, managed[i]), *w = tf_snap_find(want, managed[i]);
        if (!c || !w || c->len != w->len)
            return TF_RCP_NO_PROPS;
        if (memcmp(c->data, w->data, w->len) == 0)
            continue;
        int rc = plat_prop_set(w->id, w->data, w->len);
        if (rc != PLAT_PS_OK) {
            last_ps = rc;
            rlog_int("rcp stopped: plat_prop_set returned ", rc, 0);
            return rc == PLAT_PS_BUSY || rc == PLAT_PS_UNKNOWN_STATE ? TF_RCP_BUSY :
                   rc == PLAT_PS_SAFE ? TF_RCP_SAFE : TF_RCP_WRITE;
        }
        changed++;
    }
    struct tf_snap now;
    if (read_cur(&now))
        return TF_RCP_NO_PROPS;
    for (unsigned i = 0; i < N_MANAGED; i++) {
        const struct tf_prop_val *c = tf_snap_find(&now, managed[i]), *w = tf_snap_find(want, managed[i]);
        if (!c || !w || c->len != w->len || memcmp(c->data, w->data, w->len) != 0) {
            rlog_int("rcp VERIFY FAILED on property ", (int)managed[i], 0);
            return TF_RCP_VERIFY;
        }
    }
    char line[80];
    char *p = tf_put_str(line, "rcp verified: all ");
    p = tf_put_int(p, (int)N_MANAGED);
    p = tf_put_str(p, " settings match the target, wrote ");
    tf_put_int(p, changed);
    plat_log_append(TF_LOG_FILE, line);
    return TF_RCP_OK;
}

static int gate(void)
{
    int b = plat_prop_busy();
    return b == 0 ? 0 : b == PLAT_PS_SAFE ? TF_RCP_SAFE : TF_RCP_BUSY;
}

int tf_rcp_apply(const struct tf_recipe *r)
{
    rlog("rcp apply ", r->file);
    if (!r->valid)
        return TF_RCP_INVALID;
    int g = gate();
    if (g)
        return g;
    struct tf_snap cur, want;
    if (read_cur(&cur))
        return TF_RCP_NO_PROPS;
    if (orig_state < 0)
        return TF_RCP_ORIG_BAD;
    if (orig_state == 0) {              /* first apply: keep the user's own settings */
        int n = tf_orig_encode(&cur, cfgbuf, sizeof cfgbuf);
        if (n < 0 || plat_file_write_atomic(ORIG_PATH, cfgbuf, (unsigned)n) != 0)
            return TF_RCP_ORIG_WRITE;
        orig = cur;
        orig_state = 1;
        rlog_int("rcp ORIG.CFG saved, settings: ", (int)cur.n, 0);
    }
    want = orig;
    patch(&want, r);
    int rc = push(&cur, &want);
    if (rc == TF_RCP_OK || rc == TF_RCP_VERIFY)
        save_state(r->file);
    return rc;
}

int tf_rcp_restore(void)
{
    rlog("rcp restore stock", 0);
    if (orig_state == 0) {
        if (state_known && active[0])
            save_state("");
        return TF_RCP_NOTHING;
    }
    if (orig_state < 0)
        return TF_RCP_ORIG_BAD;
    int g = gate();
    if (g)
        return g;
    struct tf_snap cur;
    if (read_cur(&cur))
        return TF_RCP_NO_PROPS;
    int rc = push(&cur, &orig);
    if (rc != TF_RCP_OK)
        return rc;
    rlog("rcp restored: every managed setting equals ORIG.CFG byte for byte", 0);
    save_state("");
    if (plat_file_remove(ORIG_PATH) == 0) {
        orig_state = 0;
        memset(&orig, 0, sizeof orig);
    }
    return TF_RCP_OK;
}

int tf_rcp_last_ps(void)
{
    return last_ps;
}

/* --- the list --- */

static int add_name(const char *name, void *arg)
{
    (void)arg;
    unsigned n = (unsigned)strlen(name);
    if (nlist >= TF_RCP_MAX || n < 5 || n > 12 || name[0] == '.' || strcmp(name + n - 4, ".RCP") != 0)
        return 0;
    int i = nlist;
    while (i > 0 && strcmp(list[i - 1].file, name) > 0) {       /* keep file-name order */
        list[i] = list[i - 1];
        i--;
    }
    memset(&list[i], 0, sizeof list[i]);
    strcpy(list[i].file, name);
    nlist++;
    return 0;
}

void tf_rcp_refresh(void)
{
    nlist = 0;
    plat_dir_list(RCP_DIR, add_name, 0);
    for (int i = 0; i < nlist; i++) {
        char path[40];
        char *p = tf_put_str(path, RCP_DIR "/");
        tf_put_str(p, list[i].file);
        int n = plat_file_read(path, rbuf, sizeof rbuf);
        if (n >= 0) {
            tf_recipe_parse(rbuf, (unsigned)n, &list[i]);
        } else {
            list[i].valid = 0;
            strcpy(list[i].err, n == -2 ? "file too large" : "cannot read file");
        }
        if (!list[i].valid)
            rlog(list[i].file, " is invalid");
    }
    rlog_int("rcp list: ", nlist, " recipe files");
}

int tf_rcp_count(void)
{
    return nlist + 1;
}

const struct tf_recipe *tf_rcp_get(int i)
{
    return i >= 1 && i <= nlist ? &list[i - 1] : NULL;
}

const char *tf_rcp_active(void)
{
    return active;
}

void tf_rcp_label(int i, char *out, unsigned max)
{
    char tmp[64];
    char *p = tmp;
    const struct tf_recipe *r = tf_rcp_get(i);
    int on = r ? strcmp(active, r->file) == 0 : active[0] == 0;
    p = tf_put_str(p, on ? "* " : "  ");
    if (!r) {
        p = tf_put_str(p, "Stock (restore)");
    } else {
        p = tf_put_str(p, r->name[0] ? r->name : r->file);
        if (!r->valid)
            tf_put_str(p, "  (invalid)");
    }
    unsigned n = (unsigned)strlen(tmp);
    if (n >= max)
        n = max - 1;
    memcpy(out, tmp, n);
    out[n] = 0;
}

const char *tf_rcp_status(void)
{
    return status;
}

static void set_status(const char *a, const char *b)
{
    char *p = tf_put_str(status, a);
    if (b) {
        unsigned room = sizeof status - 1 - (unsigned)(p - status);
        unsigned n = (unsigned)strlen(b);
        if (n > room)
            n = room;
        memcpy(p, b, n);
        p[n] = 0;
    }
}

void tf_rcp_pick(int i)
{
    const struct tf_recipe *r = tf_rcp_get(i);
    int rc;
    if (i < 0 || i >= tf_rcp_count())
        return;
    if (plat_file_exists(SAFE_PATH)) {          /* belt and braces: the app does not even start with SAFE */
        set_status("SAFE file present: nothing written", 0);
        return;
    }
    rc = r ? tf_rcp_apply(r) : tf_rcp_restore();
    rlog_int("rcp result ", rc, 0);
    switch (rc) {
    case TF_RCP_OK:       set_status(r ? "Applied: " : "Stock settings restored", r ? (r->name[0] ? r->name : r->file) : 0); break;
    case TF_RCP_NOTHING:  set_status("Already stock: nothing to restore", 0); break;
    case TF_RCP_INVALID:  set_status("Invalid recipe: ", r->err); break;
    case TF_RCP_SAFE:     set_status("SAFE file present: nothing written", 0); break;
    case TF_RCP_BUSY:     set_status("Not now: Canon is busy or in a menu", 0); break;
    case TF_RCP_NO_PROPS: set_status("Camera settings not readable yet: try again", 0); break;
    case TF_RCP_ORIG_BAD: set_status("ORIG.CFG unreadable: nothing written", 0); break;
    case TF_RCP_ORIG_WRITE: set_status("Cannot save ORIG.CFG: nothing written", 0); break;
    case TF_RCP_VERIFY:   set_status("Applied, but a read-back differs (LOG.TXT)", 0); break;
    default:              set_status("Failed, see LOG.TXT. Pick Stock to undo.", 0); break;
    }
}
