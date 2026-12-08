/*
 * ui.c - off-screen buffer with dirty-rectangle copy, Trash-button toggle, placeholder panel.
 *
 * Two tasks meet here. tf_ui_button() runs in Canon's gui task: it decides consume/pass, flips
 * `ui_open` and queues a log event, nothing slower. tf_ui_tick() runs in our tf_ui task: it
 * writes the log lines and does all the drawing.
 */
#include <string.h>
#include "main.h"
#include "ui.h"
#include "plat.h"
#include "font.h"
#include "stats.h"
#include "rcp.h"
#include "develop.h"
#include "dark.h"
#include "dark_text.h"

#ifndef VERSION
#define VERSION "dev"
#endif

#define LOG_EVENT_MAX   160    /* button/UI lines per boot, so LOG.TXT stays bounded */
#define PERF_LOG_MAX    90     /* perf lines per boot */
#define BENCH_RUNS      20     /* back-to-back full redraws, once per boot, at the first menu open */
#define KEY_LOG_MAX     40     /* of those, key lines (to learn what each button sends) */
#define REFRESH_TICKS   5      /* Canon repaints now and then: redraw the panel every 500 ms */

/* Full-screen recipe list (M3, plain; the designed picker is M6): row 0 is "Stock (restore)", then one row per
 * recipe file. Up/Down move, SET applies the highlighted row, Trash closes. */
#define ROW_VISIBLE 8
#define ROW_X      40
#define ROW_Y0     104
#define ROW_STEP   38
#define ROW_H      32
#define ROW_W      (PLAT_SCREEN_W - 2 * ROW_X)
#define ROW_PAD    16      /* text inset inside a row, both ends */
#define HINT_GAP   24      /* at least this much between the longest name and the hint column */
#define STATUS_Y   416
#define HINT_Y     444

/* Text colours (Canon palette indices). Anti-aliased greys only where the background is known (black). */
static const struct tf_ramp ramp_white = TF_RAMP_SOLID(PLAT_COLOR_WHITE);   /* 1-bit, over Canon's screens */
static const struct tf_ramp ramp_on_black = TF_RAMP_WHITE_ON_BLACK;        /* grey indices 51/65 of Canon's palette */
static const struct tf_ramp ramp_black = TF_RAMP_SOLID(PLAT_COLOR_BLACK);  /* 1-bit, on the highlight */
static const struct tf_ramp ramp_grey = TF_RAMP_SOLID(65);                 /* 1-bit grey: explanations (hints) on black */

static unsigned char *fb;      /* 720x480, 0 = not drawn */
static unsigned char *under;   /* Canon's whole screen as it was when we opened */
static int dx0, dy0, dx1, dy1; /* dirty rectangle (empty when dx1 <= dx0) */

static volatile int ui_open;       /* wanted state, set from the gui task */
static volatile int sel;           /* highlighted row, moved from the gui task */
static volatile int pick_req;      /* row + 1 the user pressed SET on; the tf_ui task acts on it */
static int top, drawn_top;         /* first visible row */
static volatile int restore_ok;    /* closing under Canon's own steam must not paint old pixels back */
static int panel_drawn, since, drawn_sel, suppressed;
static int hint_x;                 /* left edge of the hint column, the same for every recipe row */
static int show_rcp;               /* the status row shows the recipe layer's line (after a recipe pick) instead of the darkroom's */
static int overlay_seen;           /* photos were waiting: the overlay may say "all developed" */

/* Measured redraw cost, microseconds (see log_perf). The tf_ui task runs at the lowest priority, so
 * a sample that Canon's tasks interrupted shows up as a large max. */
static struct tf_stat st_draw, st_flush, st_move, st_overlay, st_save, st_restore;
static int perf_logged, benched;

/* --- button events: single producer (gui task), single consumer (tf_ui task) --- */
enum { EV_OPEN = 1, EV_TRASH_CLOSE, EV_PASS, EV_CANON_CLOSE, EV_ARROW, EV_KEY, EV_PICK };
struct ev { int kind, gs, gm, on; };
#define RING 16
static struct ev ring[RING];
static volatile unsigned head, tail;
static int logged, keys_logged;

static void push(int kind, int gs, int gm, int on)
{
    unsigned h = head;
    if (h - tail >= RING)
        return;                         /* full: drop (the log is best effort) */
    ring[h % RING] = (struct ev){ kind, gs, gm, on };
    head = h + 1;
}

static void canon_state(int *gs, int *gm, int *on)
{
    *gs = PLAT_GUI_STATE_IDLE;          /* ML's default until Canon delivers a value */
    plat_prop_get(PLAT_PROP_GUI_STATE, gs);
    *gm = plat_gui_mode();
    *on = plat_display_on();
}

/* While our menu is up it owns every user button: a key it has no use for does nothing, and only
 * leaving the menu gives the keys back. The 600D numbers its button events from 0 up to the shutter
 * (half press 0x48 ... full release 0x4B); everything from 0x48 up is the shutter or a system
 * event (0x61 OLC refresh, power / card-door / slot commands) that Canon must keep seeing. */
static int is_user_button(int code)
{
    return code >= 0 && code < PLAT_BTN_SYSTEM_MIN;
}

static void close_for_canon(void)
{
    ui_open = 0;
    restore_ok = 0;
    plat_canon_bmp_suppress(0);     /* Canon is about to draw: let it draw now, not 100 ms from now */
}

#ifdef T3I_PROBE
void tf_probe_button(int code);
#endif

int tf_ui_button(int code)
{
    int gs, gm, on;
#ifdef T3I_PROBE
    tf_probe_button(code);
#endif
    /* The darkroom waits 2 s after the last user key. Our own menu's keys do not count (it works while the menu is up),
     * but the key that opens it and the one that closes it do. */
    if (is_user_button(code) && (!ui_open || code == PLAT_BTN_TRASH))
        tf_dark_input();

    if (ui_open && !is_user_button(code)) {
        if (code == PLAT_BTN_FULLSHUTTER) {   /* Canon's review is about to show: give the screen back */
            close_for_canon();
            canon_state(&gs, &gm, &on);
            push(EV_CANON_CLOSE, gs, gm, on);
        }
        if (code != PLAT_BTN_SYSTEM_NOISE)
            push(EV_KEY, code, 0, 0);
        return 0;                       /* shutter and system events always reach Canon */
    }
    if (!ui_open && code != PLAT_BTN_TRASH)
        return 0;                       /* closed: only Trash is ours */

    canon_state(&gs, &gm, &on);
    int ours = tf_should_draw(gs, gm, on);

    if (code == PLAT_BTN_TRASH) {
        if (ui_open) {
            ui_open = 0;
            restore_ok = ours;
            push(ours ? EV_TRASH_CLOSE : EV_CANON_CLOSE, gs, gm, on);
            return ours;
        }
        if (ours && under) {
            restore_ok = 1;
            sel = 0;
            ui_open = 1;
            push(EV_OPEN, gs, gm, on);
            return 1;
        }
        push(EV_PASS, gs, gm, on);      /* Canon's erase etc. */
        return 0;
    }

    /* Menu is open from here on, and this is a user button other than Trash. */
    if (!ours)
        return 0;                       /* Canon owns the screen; the tick closes us */
    if (code == PLAT_BTN_UP || code == PLAT_BTN_DOWN) {
        int d = code == PLAT_BTN_UP ? -1 : 1, n = sel + d;
        if (n >= 0 && n <= tf_rcp_count() + 1)  /* after the recipes: "Develop now" and "Darkroom: Auto/Manual" */
            sel = n;
        push(EV_ARROW, sel, d, 0);
    } else if (code == PLAT_BTN_SET) {
        pick_req = sel + 1;
        push(EV_PICK, sel, 0, 0);
    } else if (code != PLAT_BTN_UP_R && code != PLAT_BTN_DOWN_R) {
        push(EV_KEY, code, 1, 0);       /* consumed, does nothing (yet) */
    }
    return 1;                           /* press and release alike: Canon never sees half a key */
}

/* --- off-screen buffer --- */
static void dirty(int x, int y, int w, int h)
{
    if (dx1 <= dx0) { dx0 = x; dy0 = y; dx1 = x + w; dy1 = y + h; return; }
    if (x < dx0) dx0 = x;
    if (y < dy0) dy0 = y;
    if (x + w > dx1) dx1 = x + w;
    if (y + h > dy1) dy1 = y + h;
}

static void fb_rect(int x, int y, int w, int h, int color)
{
    for (int r = 0; r < h; r++)
        for (int c = 0; c < w; c++)
            fb[(y + r) * PLAT_SCREEN_W + x + c] = color;
    dirty(x, y, w, h);
}

static void fb_text(int x, int y, const struct tf_font *f, const struct tf_ramp *ramp, const char *s)
{
    struct tf_surface surf = { fb, PLAT_SCREEN_W, PLAT_SCREEN_H };
    int w = tf_draw_text(&surf, f, x, y, s, ramp);
    dirty(x - 2, y, w + 4, f->height);      /* glyph ink can reach a pixel or two past the pen */
}

static void fb_flush(void)
{
    if (dx1 > dx0)
        plat_bmp_blit(fb, dx0, dy0, dx1 - dx0, dy1 - dy0, 1);
    dx0 = dy0 = dx1 = dy1 = 0;
}

void tf_ui_overlay(const char *text)
{
    if (!fb)
        return;
    unsigned t0 = plat_us();
    fb_text(24, 24, &tf_font_body, &ramp_white, text);
    struct tf_dark_status ds;
    char line[48];
    tf_dark_status_get(&ds);
    if (tf_dark_overlay_line(&ds, &overlay_seen, line, sizeof line)) {     /* a black plate, so a shorter text leaves nothing behind */
        fb_rect(24, 54, 260, 22, PLAT_COLOR_BLACK);
        fb_text(24, 56, &tf_font_small, &ramp_white, line);
    }
    fb_flush();
    tf_stat_add(&st_overlay, tf_us_elapsed(t0, plat_us()));
}

/* Row `row`'s usage hint, or 0. Stock, Develop now, the Darkroom row and invalid recipes have none. */
static const char *row_hint(int row)
{
    const struct tf_recipe *r = tf_rcp_get(row);
    return r && r->valid && r->hint[0] ? r->hint : 0;
}

/* s into out, cut and ended with "..." if wider than room px (nothing if even "..." does not fit). A safety net:
 * the shipped hints fit whole (test_recipe.c checks them with the real font). */
static void fit_text(const struct tf_font *f, const char *s, int room, char *out, unsigned max)
{
    unsigned n = 0;
    while (s[n] && n + 1 < max)
        n++;
    memcpy(out, s, n);
    out[n] = 0;
    if (tf_text_width(f, out) <= room)
        return;
    while (n > 0 && n + 4 > max)
        n--;
    for (; n > 0; n--) {
        memcpy(out + n, "...", 4);
        if (tf_text_width(f, out) <= room)
            return;
    }
    out[0] = 0;
}

/* One hint column for the whole list: the widest name that has a hint (as if active, "* "), a gap, then the next
 * 8 px grid line. Computed when the list is read, so it never moves while the menu is open. */
static void place_hints(void)
{
    int w = 0;
    for (int i = 1; i < tf_rcp_count(); i++) {
        const struct tf_recipe *r = tf_rcp_get(i);
        if (row_hint(i)) {
            int lw = tf_text_width(&tf_font_body, r->name[0] ? r->name : r->file);
            if (lw > w)
                w = lw;
        }
    }
    hint_x = (ROW_X + ROW_PAD + tf_text_width(&tf_font_body, "* ") + w + HINT_GAP + 7) & ~7;
}

static void draw_row(int i)
{
    if (i < top || i >= top + ROW_VISIBLE || i > tf_rcp_count() + 1)
        return;
    int y = ROW_Y0 + (i - top) * ROW_STEP, on = i == sel;
    char label[48];
    struct tf_dark_status ds;
    if (i >= tf_rcp_count())
        tf_dark_status_get(&ds);
    if (i == tf_rcp_count())
        tf_dark_row_develop(&ds, label, sizeof label);
    else if (i == tf_rcp_count() + 1)
        tf_dark_row_mode(&ds, label, sizeof label);
    else
        tf_rcp_label(i, label, sizeof label);
    fb_rect(ROW_X, y, ROW_W, ROW_H, on ? PLAT_COLOR_CYAN : PLAT_COLOR_BLACK);
    int ty = y + (ROW_H - tf_font_body.height) / 2;
    fb_text(ROW_X + ROW_PAD, ty, &tf_font_body, on ? &ramp_black : &ramp_on_black, label);
    const char *h = row_hint(i);
    if (h) {                            /* small grey type on the name's baseline; black on the highlight (9:1 on cyan) */
        char fit[TF_RCP_HINT_LEN + 3];
        fit_text(&tf_font_small, h, ROW_X + ROW_W - ROW_PAD - hint_x, fit, sizeof fit);
        fb_text(hint_x, ty + tf_font_body.ascent - tf_font_small.ascent, &tf_font_small, on ? &ramp_black : &ramp_grey, fit);
    }
}

static void draw_status(const char *text)
{
    char line[96];
    if (!text) {                        /* the darkroom's line */
        struct tf_dark_status ds;
        tf_dark_status_get(&ds);
        tf_dark_status_line(&ds, line, sizeof line);
        text = line;
    }
    fb_rect(ROW_X, STATUS_Y, ROW_W, 24, PLAT_COLOR_BLACK);
    fb_text(ROW_X, STATUS_Y, &tf_font_small, &ramp_on_black, text);
}


/* Keep the highlighted row inside the window of ROW_VISIBLE rows. */
static void follow_sel(void)
{
    if (sel < top)
        top = sel;
    else if (sel >= top + ROW_VISIBLE)
        top = sel - ROW_VISIBLE + 1;
}

/* The whole screen into the off-screen buffer; nothing reaches VRAM until fb_flush. */
static void draw_screen_fb(void)
{
    follow_sel();
    fb_rect(0, 0, PLAT_SCREEN_W, PLAT_SCREEN_H, PLAT_COLOR_BLACK);
    fb_text(ROW_X, 24, &tf_font_title, &ramp_on_black, "t3i-film");
    fb_text(ROW_X, 70, &tf_font_small, &ramp_on_black, VERSION);
    for (int i = top; i < top + ROW_VISIBLE; i++)
        draw_row(i);
    drawn_sel = sel;
    drawn_top = top;
    draw_status(show_rcp ? tf_rcp_status() : 0);
    fb_text(ROW_X, HINT_Y, &tf_font_small, &ramp_on_black, "Up/Down: move   SET: apply   TRASH: close");
}

/* One full draw plus one full flush, each timed. */
static void draw_screen(void)
{
    unsigned t0 = plat_us();
    draw_screen_fb();
    unsigned t1 = plat_us();
    fb_flush();
    unsigned t2 = plat_us();
    tf_stat_add(&st_draw, tf_us_elapsed(t0, t1));
    tf_stat_add(&st_flush, tf_us_elapsed(t1, t2));
}

int tf_ui_init(void)
{
    fb = plat_alloc(PLAT_SCREEN_W * PLAT_SCREEN_H);
    if (!fb)
        return 0;
    for (int i = 0; i < PLAT_SCREEN_W * PLAT_SCREEN_H; i++)
        fb[i] = 0;
    under = plat_alloc(PLAT_SCREEN_W * PLAT_SCREEN_H);
    if (!under)
        return 0;                       /* overlay still works; the menu never opens, buttons all pass */
    plat_on_button(tf_ui_button);
    return 1;
}

int tf_ui_is_open(void)
{
    return ui_open;
}

/* --- log lines --- */
static char *tf_put_hex(char *p, int v)
{
    static const char d[] = "0123456789abcdef";
    int n = v > 0xFF ? 3 : v > 0xF ? 2 : 1;
    for (int i = n - 1; i >= 0; i--)
        *p++ = d[(v >> (4 * i)) & 15];
    *p = 0;
    return p;
}

static void log_line(const char *what, const struct ev *e)
{
    if (logged >= LOG_EVENT_MAX)
        return;
    logged++;
    char line[96];
    char *p = tf_put_str(line, what);
    if (e) {
        p = tf_put_str(p, " state=");
        p = tf_put_int(p, e->gs);
        p = tf_put_str(p, " mode=");
        p = tf_put_int(p, e->gm);
        p = tf_put_str(p, " display=");
        tf_put_int(p, e->on);
    }
    plat_log_append(TF_LOG_FILE, line);
}

static void drain_log(void)
{
    while (tail != head) {
        struct ev e = ring[tail % RING];
        tail++;
        switch (e.kind) {
        case EV_OPEN:         log_line("trash consume (open)", &e); break;
        case EV_TRASH_CLOSE:  log_line("trash consume (close)", &e); break;
        case EV_PASS:         log_line("trash pass", &e); break;
        case EV_CANON_CLOSE:  log_line("button pass, canon owns screen", &e); break;
        case EV_KEY: {
            if (keys_logged++ >= KEY_LOG_MAX)
                break;              /* the dial can flood this; keep room for open/close lines */
            char l[48];
            char *p = tf_put_str(l, "key 0x");
            p = tf_put_hex(p, e.gs);
            tf_put_str(p, e.gm ? " consumed" : " passed to canon");
            log_line(l, 0);
            break;
        }
        case EV_PICK: {
            char l[32];
            char *p = tf_put_str(l, "set pressed row=");
            tf_put_int(p, e.gs);
            log_line(l, 0);
            break;
        }
        case EV_ARROW: {
            char l[40];
            char *p = tf_put_str(l, e.gm < 0 ? "arrow up row=" : "arrow down row=");
            tf_put_int(p, e.gs);
            log_line(l, 0);
            break;
        }
        }
    }
}

static void log_stat(const char *tag, const char *name, struct tf_stat *s)
{
    if (s->n && perf_logged < PERF_LOG_MAX) {
        char l[96];
        char *p = tf_put_str(l, "perf ");
        p = tf_put_str(p, tag);
        p = tf_put_str(p, " ");
        p = tf_put_str(p, name);
        p = tf_put_str(p, " n=");
        p = tf_put_int(p, (int)s->n);
        p = tf_put_str(p, " min=");
        p = tf_put_int(p, (int)s->min);
        p = tf_put_str(p, " avg=");
        p = tf_put_int(p, (int)tf_stat_avg(s));
        p = tf_put_str(p, " max=");
        p = tf_put_int(p, (int)s->max);
        tf_put_str(p, " us");
        perf_logged++;
        plat_log_append(TF_LOG_FILE, l);
    }
    tf_stat_reset(s);
}

static void log_perf(const char *tag)
{
    log_stat(tag, "draw-to-buffer", &st_draw);
    log_stat(tag, "full-flush", &st_flush);
    log_stat(tag, "highlight-move", &st_move);
    log_stat(tag, "overlay", &st_overlay);
    log_stat(tag, "save-under", &st_save);
    log_stat(tag, "restore", &st_restore);
}

/* Once per boot, at the first open: BENCH_RUNS full redraws back to back. */
static void bench(void)
{
    benched = 1;
    tf_stat_reset(&st_draw);
    tf_stat_reset(&st_flush);
    for (int i = 0; i < BENCH_RUNS; i++)
        draw_screen();
    log_stat("bench", "draw-to-buffer", &st_draw);
    log_stat("bench", "full-flush", &st_flush);
}

void tf_ui_tick(int gs, int gm, int on)
{
    drain_log();
    if (!fb)
        return;

    if (ui_open && !tf_should_draw(gs, gm, on)) {   /* Canon took the screen (PLAY, display off...) */
        ui_open = 0;
        restore_ok = 0;
    }
    if (!ui_open)
        pick_req = 0;                       /* a SET that arrived as the menu closed is dropped, never applied later */

    if (ui_open) {
        if (!panel_drawn) {
            show_rcp = 0;
            tf_rcp_refresh();
            place_hints();
            top = 0;
            unsigned ts = plat_us();
            plat_bmp_save(under, 0, 0, PLAT_SCREEN_W, PLAT_SCREEN_H);
            tf_stat_add(&st_save, tf_us_elapsed(ts, plat_us()));
            plat_canon_bmp_suppress(1);
            suppressed = 1;
            log_line("canon drawing suppressed", 0);
            draw_screen();
            panel_drawn = 1;
            since = 0;
            log_line("ui open", 0);
            if (!benched)
                bench();
        } else if (pick_req) {
            int row = pick_req - 1;
            pick_req = 0;
            draw_status("Working...");
            fb_flush();
            if (row == tf_rcp_count()) {
                show_rcp = 0;
                tf_dark_menu_develop();     /* the worker does the work and the log line; this task never blocks on it */
            } else if (row == tf_rcp_count() + 1) {
                show_rcp = 0;
                tf_dark_mode_toggle();
            } else {
                show_rcp = 1;
                tf_rcp_pick(row);           /* blocks for the read-backs: up to a few seconds */
            }
            draw_screen();
            since = 0;
        } else if (sel != drawn_sel) {
            unsigned tm = plat_us();
            follow_sel();
            if (top != drawn_top) {
                draw_screen_fb();           /* the window scrolled: every row moves */
            } else {
                draw_row(drawn_sel);        /* only the row that lost the highlight and the one that gained it */
                draw_row(sel);
            }
            drawn_sel = sel;
            fb_flush();
            tf_stat_add(&st_move, tf_us_elapsed(tm, plat_us()));
        } else if (++since >= REFRESH_TICKS) {
            for (int r = tf_rcp_count(); r <= tf_rcp_count() + 1; r++)
                draw_row(r);                /* the darkroom's rows and status line follow the worker */
            draw_status(show_rcp ? tf_rcp_status() : 0);
            dirty(0, 0, PLAT_SCREEN_W, PLAT_SCREEN_H);
            unsigned tf0 = plat_us();
            fb_flush();
            tf_stat_add(&st_flush, tf_us_elapsed(tf0, plat_us()));
            since = 0;
        }
    } else if (panel_drawn) {
        if (restore_ok) {
            unsigned tr = plat_us();
            plat_bmp_restore(under, 0, 0, PLAT_SCREEN_W, PLAT_SCREEN_H);
            tf_stat_add(&st_restore, tf_us_elapsed(tr, plat_us()));
        }
        plat_canon_bmp_suppress(0);
        if (suppressed)
            log_line("canon drawing restored", 0);
        suppressed = 0;
        for (int i = 0; i < PLAT_SCREEN_W * PLAT_SCREEN_H; i++)
            fb[i] = 0;
        dx0 = dy0 = dx1 = dy1 = 0;
        panel_drawn = 0;
        log_line(restore_ok ? "ui close" : "ui close (canon took the screen)", 0);
        log_perf("close");
    }
}
