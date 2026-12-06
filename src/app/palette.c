/*
 * palette.c - read-only diagnostics: Canon's palette entries, the mode dial, live view. Nothing is written.
 */
#include "main.h"
#include "palette.h"
#include "plat.h"

static char *put_hex32(char *p, unsigned v)
{
    static const char d[] = "0123456789abcdef";
    for (int i = 7; i >= 0; i--)
        *p++ = d[(v >> (4 * i)) & 15];
    *p = 0;
    return p;
}

void tf_pal_log_once(int display_on)
{
    static int done;
    /* Indices we draw with (1 white, 2 black, 5 cyan, 51/65 greys) plus a few above Canon's GUI range. */
    static const unsigned char idx[] = { 0, 1, 2, 5, 51, 65, 0x50, 0x80, 0xC0, 0xF0, 0xFF };
    if (done || !display_on)
        return;
    done = 1;
    for (unsigned i = 0; i < sizeof idx; i++) {
        char l[48];
        char *p = tf_put_str(l, "pal[");
        p = tf_put_int(p, idx[i]);
        p = tf_put_str(p, "] canon=");
        put_hex32(p, plat_palette_canon(idx[i]));
        plat_log_append(TF_LOG_FILE, l);
    }
}

#define DIAG_MAX 30             /* change lines per boot */
#define DIAG_EVERY 10           /* ticks (100 ms): the once-a-second palette look */

static const unsigned char watched[] = { 1, 2, 5, 51, 65 };
#define N_WATCHED ((int)sizeof watched)

static void state_suffix(char *p, int gs, int gm)
{
    p = tf_put_str(p, " gui state=");
    p = tf_put_int(p, gs);
    p = tf_put_str(p, " mode=");
    tf_put_int(p, gm);
}

static int diag_budget = DIAG_MAX;

void tf_diag_tick(int gs, int gm, int on)
{
    static unsigned base[N_WATCHED];
    static int have_base, ticks, last_gs = -1, last_gm = -1;
    static int last_mode = -9999, last_lv = -9999;
    char l[128];

    if (!on)
        return;
    ticks++;

    if (!have_base) {                   /* boot values */
        for (int i = 0; i < N_WATCHED; i++)
            base[i] = plat_palette_canon(watched[i]);
        have_base = 1;
    }

    int moved = gs != last_gs || gm != last_gm;
    last_gs = gs;
    last_gm = gm;
    if (moved || ticks % DIAG_EVERY == 0) {
        for (int i = 0; i < N_WATCHED; i++) {
            unsigned now = plat_palette_canon(watched[i]);
            if (now == base[i])
                continue;
            if (diag_budget-- > 0) {
                char *p = tf_put_str(l, "pal change idx=");
                p = tf_put_int(p, watched[i]);
                p = tf_put_str(p, " old=");
                p = put_hex32(p, base[i]);
                p = tf_put_str(p, " new=");
                p = put_hex32(p, now);
                state_suffix(p, gs, gm);
                plat_log_append(TF_LOG_FILE, l);
            }
            base[i] = now;              /* log each change once */
        }
    }

    int mode, lv;
    if (plat_prop_get(PLAT_PROP_SHOOTING_MODE, &mode) == 0 && mode != last_mode) {
        last_mode = mode;
        if (diag_budget-- > 0) {
            char *p = tf_put_str(l, "mode dial: shooting mode=");
            p = tf_put_int(p, mode);
            state_suffix(p, gs, gm);
            plat_log_append(TF_LOG_FILE, l);
        }
    }
    if (plat_prop_get(PLAT_PROP_LV_ACTION, &lv) == 0 && lv != last_lv) {
        last_lv = lv;
        if (diag_budget-- > 0) {
            char *p = tf_put_str(l, "live view action=");
            p = tf_put_int(p, lv);
            state_suffix(p, gs, gm);
            plat_log_append(TF_LOG_FILE, l);
        }
    }
}
