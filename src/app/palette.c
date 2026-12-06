/*
 * palette.c - our palette entries and the "does Canon reset them?" detector.
 */
#include "main.h"
#include "palette.h"
#include "plat.h"

#define CLOSED_EVERY 10         /* ticks (100 ms each): once a second while the menu is closed */

static unsigned pal_want[TF_PAL_N]; /* what we put in 0xF0.. */
static int pal_ok;                  /* written and verified at the last look */
static int pal_started;             /* entries computed and the Canon entries logged */
static int pal_ticks, pal_was_off, pal_last_on = 1;
static int pal_resets[PAL_KINDS];
static int pal_log_budget = 60;     /* palette lines per boot, like the other logs */

unsigned tf_pal_pack(int opacity, int y, int u, int v)
{
    return ((unsigned)(opacity & 0xFF) << 24) | ((unsigned)(y & 0xFF) << 16) |
           ((unsigned)(u & 0xFF) << 8) | (unsigned)(v & 0xFF);
}

void tf_pal_unpack(unsigned e, int *opacity, int *y, int *u, int *v)
{
    *opacity = (int)(e >> 24) & 0xFF;
    *y = (int)(e >> 16) & 0xFF;
    *u = (signed char)(e >> 8);
    *v = (signed char)e;
}

static char *put_hex32(char *p, unsigned v)
{
    static const char d[] = "0123456789abcdef";
    for (int i = 7; i >= 0; i--)
        *p++ = d[(v >> (4 * i)) & 15];
    *p = 0;
    return p;
}

static void say(const char *s)
{
    if (pal_log_budget-- > 0)
        plat_log_append(TF_LOG_FILE, s);
}

/* "pal[<idx>] canon=<entry> display=<entry>" */
static void log_entry(int idx)
{
    char l[64];
    char *p = tf_put_str(l, "pal[");
    p = tf_put_int(p, idx);
    p = tf_put_str(p, "] canon=");
    p = put_hex32(p, plat_palette_canon(idx));
    p = tf_put_str(p, " display=");
    put_hex32(p, plat_palette_shadow(idx));
    say(l);
}

int tf_pal_kind(int gs, int gm, int display_was_off)
{
    if (display_was_off)
        return PAL_DISPLAY_BACK;
    if (gm == 2)
        return PAL_MENU;
    if (gm == 1 || (gs == 1 && gm != 2))
        return PAL_PLAY;
    if (gm == 0x1F || gs == 9)
        return PAL_Q;
    if (gs == 3 || gs == 12)
        return PAL_REVIEW;
    if (gs == 0 && gm == 0)
        return PAL_IDLE;
    return PAL_OTHER;
}

/* Our five colours, taken from Canon's own white, greys 51/65 and cyan so a wrong guess at the YUV scale
 * cannot happen (QEMU's ROM table: white Y 0xEB, greys Y 0x5C and 0xA5, all without chroma): only black is
 * new, and it is plain Y 0 with no chroma, the lowest value the entry can hold. */
static void build(void)
{
    int op, y, u, v;
    tf_pal_unpack(plat_palette_canon(PLAT_COLOR_WHITE), &op, &y, &u, &v);
    pal_want[TF_PAL_BLACK - TF_PAL_BLACK] = tf_pal_pack(3, 0, 0, 0);
    pal_want[TF_PAL_WHITE - TF_PAL_BLACK] = tf_pal_pack(3, y, 0, 0);
    tf_pal_unpack(plat_palette_canon(51), &op, &y, &u, &v);
    pal_want[TF_PAL_GREY1 - TF_PAL_BLACK] = tf_pal_pack(3, y, 0, 0);
    tf_pal_unpack(plat_palette_canon(65), &op, &y, &u, &v);
    pal_want[TF_PAL_GREY2 - TF_PAL_BLACK] = tf_pal_pack(3, y, 0, 0);
    tf_pal_unpack(plat_palette_canon(PLAT_COLOR_CYAN), &op, &y, &u, &v);
    pal_want[TF_PAL_CYAN - TF_PAL_BLACK] = tf_pal_pack(3, y, u, v);
}

static int mismatches(void)
{
    int n = 0;
    for (int i = 0; i < TF_PAL_N; i++)
        n += plat_palette_shadow(TF_PAL_BLACK + i) != pal_want[i];
    return n;
}

static int write_all(void)
{
    for (int i = 0; i < TF_PAL_N; i++)
        if (plat_palette_write(TF_PAL_BLACK + i, pal_want[i]) != 0)
            return -1;
    return 0;
}

void tf_pal_tick(int gs, int gm, int on, int menu_open)
{
    pal_ticks++;
    int was_off_now = pal_was_off;
    if (!on) {
        pal_was_off = 1;
        pal_last_on = 0;
        pal_ok = 0;                         /* nothing can be written or trusted while blanked */
        return;
    }
    if (!pal_last_on)
        was_off_now = 1;
    pal_last_on = 1;

    if (!pal_started) {
        static const unsigned char idx[] = { 0, 1, 2, 5, 51, 65, 0x50, 0x80, 0xC0, 0xF0, 0xF1, 0xF2, 0xF3, 0xF4, 0xFF };
        for (unsigned i = 0; i < sizeof idx; i++)
            log_entry(idx[i]);
        build();
        pal_started = 1;
        pal_was_off = was_off_now = 0;
        if (write_all() == 0 && mismatches() == 0) {
            pal_ok = 1;
            say("palette written and verified");
        } else {
            say("palette write failed or not readable back: menu keeps Canon's colours");
        }
        log_entry(TF_PAL_BLACK);
        log_entry(TF_PAL_CYAN);
        return;
    }

    if (!menu_open && !was_off_now && pal_ticks % CLOSED_EVERY)
        return;                         /* closed: once a second, plus right after the display returns */

    int bad = mismatches();
    if (bad == 0) {
        pal_ok = 1;                         /* intact (also after the display came back) */
        pal_was_off = 0;
        return;
    }
    int kind = tf_pal_kind(gs, gm, was_off_now);
    pal_resets[kind]++;
    {
        char l[192];
        char *p = tf_put_str(l, "palette reset by canon (gui state=");
        p = tf_put_int(p, gs);
        p = tf_put_str(p, " mode=");
        p = tf_put_int(p, gm);
        p = tf_put_str(p, ") kind=");
        p = tf_put_int(p, kind);
        p = tf_put_str(p, " entries=");
        p = tf_put_int(p, bad);
        p = tf_put_str(p, " resets idle/menu/play/q/review/display-back/other=");
        for (int k = 0; k < PAL_KINDS; k++) {
            p = tf_put_int(p, pal_resets[k]);
            if (k < PAL_KINDS - 1)
                p = tf_put_str(p, "/");
        }
        say(l);
    }
    pal_ok = write_all() == 0 && mismatches() == 0;
    pal_was_off = 0;
}

int tf_pal_ok(void) { return pal_ok; }
int tf_pal_resets(int kind) { return pal_resets[kind]; }

int tf_pal_black(void) { return pal_ok ? TF_PAL_BLACK : PLAT_COLOR_BLACK; }
int tf_pal_grey1(void) { return pal_ok ? TF_PAL_GREY1 : 51; }
int tf_pal_grey2(void) { return pal_ok ? TF_PAL_GREY2 : 65; }
int tf_pal_white(void) { return pal_ok ? TF_PAL_WHITE : PLAT_COLOR_WHITE; }
int tf_pal_cyan(void)  { return pal_ok ? TF_PAL_CYAN : PLAT_COLOR_CYAN; }
