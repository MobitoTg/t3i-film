/*
 * ui.c - off-screen buffer with dirty-rectangle copy, Trash-button toggle, placeholder panel.
 *
 * Two tasks meet here. tf_ui_button() runs in Canon's gui task: it decides consume/pass, flips
 * `ui_open` and queues a log event, nothing slower. tf_ui_tick() runs in our tf_ui task: it
 * writes the log lines and does all the drawing.
 */
#include "main.h"
#include "ui.h"
#include "plat.h"

#ifndef VERSION
#define VERSION "dev"
#endif

#define LOG_EVENT_MAX   64     /* button/UI lines per boot, so LOG.TXT stays bounded */
#define REFRESH_TICKS   5      /* Canon repaints now and then: redraw the panel every 500 ms */

/* Placeholder panel: centred, small enough to keep a save-under copy cheap (115 KB). */
#define PANEL_W 480
#define PANEL_H 240
#define PANEL_X ((PLAT_SCREEN_W - PANEL_W) / 2)
#define PANEL_Y ((PLAT_SCREEN_H - PANEL_H) / 2)

#define FONT_CELL 8

static unsigned char *fb;      /* 720x480, 0 = not drawn */
static unsigned char *under;   /* Canon's pixels beneath the panel */
static int dx0, dy0, dx1, dy1; /* dirty rectangle (empty when dx1 <= dx0) */

static volatile int ui_open;       /* wanted state, set from the gui task */
static volatile int restore_ok;    /* closing under Canon's own steam must not paint old pixels back */
static int panel_drawn, since;

/* --- button events: single producer (gui task), single consumer (tf_ui task) --- */
enum { EV_OPEN = 1, EV_TRASH_CLOSE, EV_MENU_CLOSE, EV_PASS, EV_CANON_CLOSE };
struct ev { int kind, gs, gm, on; };
#define RING 16
static struct ev ring[RING];
static volatile unsigned head, tail;
static int logged;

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

int tf_ui_button(int code)
{
    if (code != PLAT_BTN_TRASH && code != PLAT_BTN_MENU)
        return 0;                       /* everything else is not ours: includes the shutter */
    int gs, gm, on;
    canon_state(&gs, &gm, &on);
    int ours = tf_should_draw(gs, gm, on);

    if (code == PLAT_BTN_TRASH) {
        if (ui_open) {
            ui_open = 0;
            restore_ok = ours;
            push(ours ? EV_TRASH_CLOSE : EV_CANON_CLOSE, gs, gm, on);
            return ours;
        }
        if (ours) {
            restore_ok = 1;
            ui_open = 1;
            push(EV_OPEN, gs, gm, on);
            return 1;
        }
        push(EV_PASS, gs, gm, on);      /* Canon's erase etc. */
        return 0;
    }
    /* MENU: only ever consumed to close our UI */
    if (ui_open) {
        ui_open = 0;
        restore_ok = ours;
        push(ours ? EV_MENU_CLOSE : EV_CANON_CLOSE, gs, gm, on);
        return ours;
    }
    return 0;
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

static void fb_text(int x, int y, int color, int scale, const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    plat_text_to(fb, x, y, color, scale, s);
    dirty(x, y, n * FONT_CELL * scale, FONT_CELL * scale);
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
    fb_text(24, 24, PLAT_COLOR_WHITE, 3, text);
    fb_flush();
}

static void draw_panel(void)
{
    fb_rect(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, PLAT_COLOR_WHITE);
    fb_rect(PANEL_X + 4, PANEL_Y + 4, PANEL_W - 8, PANEL_H - 8, PLAT_COLOR_BLACK);
    fb_text(PANEL_X + 40, PANEL_Y + 40, PLAT_COLOR_WHITE, 5, "t3i-film");
    fb_text(PANEL_X + 40, PANEL_Y + 110, PLAT_COLOR_WHITE, 2, VERSION);
    fb_text(PANEL_X + 40, PANEL_Y + 180, PLAT_COLOR_WHITE, 2, "TRASH or MENU: close");
    fb_flush();
}

int tf_ui_init(void)
{
    fb = plat_alloc(PLAT_SCREEN_W * PLAT_SCREEN_H);
    under = plat_alloc(PANEL_W * PANEL_H);
    if (!fb || !under) {
        fb = under = 0;
        return 0;
    }
    for (int i = 0; i < PLAT_SCREEN_W * PLAT_SCREEN_H; i++)
        fb[i] = 0;
    plat_on_button(tf_ui_button);
    return 1;
}

int tf_ui_is_open(void)
{
    return ui_open;
}

/* --- log lines --- */
char *tf_put_str(char *p, const char *s)
{
    while (*s)
        *p++ = *s++;
    *p = 0;
    return p;
}

char *tf_put_int(char *p, int v)
{
    char tmp[12];
    int n = 0;
    unsigned u = v < 0 ? 0u - (unsigned)v : (unsigned)v;
    do { tmp[n++] = '0' + u % 10; u /= 10; } while (u);
    if (v < 0)
        *p++ = '-';
    while (n)
        *p++ = tmp[--n];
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
        case EV_MENU_CLOSE:   log_line("menu consume (close)", &e); break;
        case EV_PASS:         log_line("trash pass", &e); break;
        case EV_CANON_CLOSE:  log_line("button pass, canon owns screen", &e); break;
        }
    }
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

    if (ui_open) {
        if (!panel_drawn) {
            plat_bmp_save(under, PANEL_X, PANEL_Y, PANEL_W, PANEL_H);
            draw_panel();
            panel_drawn = 1;
            since = 0;
            log_line("ui open", 0);
        } else if (++since >= REFRESH_TICKS) {
            draw_panel();
            since = 0;
        }
    } else if (panel_drawn) {
        if (restore_ok)
            plat_bmp_restore(under, PANEL_X, PANEL_Y, PANEL_W, PANEL_H);
        fb_rect(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, 0);
        dx0 = dy0 = dx1 = dy1 = 0;      /* nothing to flush: that was only to clear the buffer */
        panel_drawn = 0;
        log_line(restore_ok ? "ui close" : "ui close (canon took the screen)", 0);
    }
}
