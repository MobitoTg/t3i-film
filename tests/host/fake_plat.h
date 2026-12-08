/* Fake plat layer for the app tests: a tiny card, a call log, and a scriptable Canon GUI.
 * Include after main.c. The GUI starts idle with the display on; set on_sleep to change it
 * (it runs at every plat_sleep, i.e. once per 100 ms tick). */
static unsigned fake_pal[256];                          /* Canon's table; tests change entries */
unsigned plat_palette_canon(int i) { return fake_pal[i & 255]; }   /* read-only diagnostics only */
static int suppress_on, suppress_calls, unsuppress_calls;
static int nui, npal, nperf, ndiag;
static char diag_log[40][128];
static char perf_log[24][96];
static unsigned fake_us;
unsigned plat_us(void) { fake_us += 150; return fake_us & 0xFFFFF; }
static char ui_log[16][96];
static int alloc_ok = 1, blits, saves, restores;
static int has_boot, has_safe, ticks, mkdirs, texts, logs, screen_up, logs_gui;
static char last_log[128], last_text[64], gui_log[8][64];

static char text_at_y[PLAT_SCREEN_H][96];   /* the last text drawn with its top at each y, */
static int text_x_at_y[PLAT_SCREEN_H], text_color_at_y[PLAT_SCREEN_H];   /* its x and solid colour */
static int draw_at[64];  /* value of ticks at each text draw */
static int gui_state, gui_mode, display_on = 1, props_started, prop_delivered = 1;
static void (*on_sleep)(int tick);
void plat_sleep(int ms) { (void)ms; ticks++; if (on_sleep) on_sleep(ticks); }
void plat_task(const char *n, int p, int s, void (*f)(void *), void *a) { (void)n; (void)p; (void)s; (void)f; (void)a; }
static int led_on_count, led_state;
void plat_led(int on) { led_state = on; if (on) led_on_count++; }
int plat_file_exists(const char *p)
{
    if (!strcmp(p, "B:/AUTOEXEC.BIN")) return has_boot;
    if (!strcmp(p, "B:/T3IFILM/SAFE")) return has_safe;
    return 0;
}
int plat_mkdir(const char *p) { (void)p; mkdirs++; return 0; }
int plat_log_append(const char *p, const char *l)
{
    CHECK(!strcmp(p, "B:/T3IFILM/LOG.TXT"));
    if (!strncmp(l, "gui state=", 10)) {
        if (logs_gui < 8) snprintf(gui_log[logs_gui], 64, "%s", l);
        logs_gui++;
        return 0;
    }
    if (!strncmp(l, "perf", 4)) { if (nperf < 24) snprintf(perf_log[nperf], 96, "%s", l); nperf++; return 0; }
    if (!strncmp(l, "pal change", 10) || !strncmp(l, "mode dial", 9) || !strncmp(l, "live view", 9)) {
        if (ndiag < 40) snprintf(diag_log[ndiag], 128, "%s", l);
        ndiag++;
        return 0;
    }
    if (!strncmp(l, "pal", 3)) { npal++; return 0; }
    if (!strncmp(l, "trash", 5) || !strncmp(l, "menu", 4) || !strncmp(l, "ui ", 3) || !strncmp(l, "button", 6) || !strncmp(l, "canon", 5) || !strncmp(l, "arrow", 5)) {
        if (nui < 16) snprintf(ui_log[nui], 96, "%s", l);
        nui++;
        return 0;
    }
    logs++;
    snprintf(last_log, sizeof last_log, "%s", l);
    return 0;
}
int plat_screen_ready(void) { return screen_up; }
static unsigned char fake_fb[PLAT_SCREEN_W * PLAT_SCREEN_H];
void *plat_alloc(unsigned n) { (void)n; return alloc_ok ? (void *)fake_fb : 0; }
void plat_bmp_blit(const unsigned char *s, int x, int y, int w, int h, int z) { (void)s; (void)x; (void)y; (void)w; (void)h; (void)z; blits++; }
void plat_bmp_save(unsigned char *d, int x, int y, int w, int h) { (void)d; (void)x; (void)y; (void)w; (void)h; saves++; }
void plat_bmp_restore(const unsigned char *s, int x, int y, int w, int h) { (void)s; (void)x; (void)y; (void)w; (void)h; restores++; }
void plat_canon_bmp_suppress(int on) { suppress_on = on; if (on) suppress_calls++; else unsuppress_calls++; }
int plat_canon_bmp_suppressed(void) { return suppress_on; }
static int (*button_cb)(int);
void plat_on_button(int (*cb)(int)) { button_cb = cb; }
/* The app draws text through gfx.c (tested on its own in test_gfx.c); here we only record calls. */
const struct tf_font tf_font_title = { 39, 31, 0, 0 }, tf_font_body = { 28, 22, 0, 0 }, tf_font_small = { 20, 16, 0, 0 };
int tf_draw_text(const struct tf_surface *s, const struct tf_font *f, int x, int y, const char *t, const struct tf_ramp *r)
{
    (void)s; (void)f;
    if (texts < 64) draw_at[texts] = ticks;
    texts++;
    snprintf(last_text, sizeof last_text, "%s", t);
    if (y >= 0 && y < PLAT_SCREEN_H) {
        snprintf(text_at_y[y], sizeof text_at_y[y], "%s", t);
        text_x_at_y[y] = x;
        text_color_at_y[y] = r->c[3];
    }
    return (int)strlen(t) * 8;
}
int tf_text_width(const struct tf_font *f, const char *t) { (void)f; return (int)strlen(t) * 8; }

void plat_props_start(void) { props_started++; }
static int fake_mode_prop = -1, fake_lv_prop = -1;      /* -1: Canon has not delivered it */
int plat_prop_get(unsigned id, int *v)
{
    if (id == PLAT_PROP_SHOOTING_MODE) { if (fake_mode_prop < 0) return -1; *v = fake_mode_prop; return 0; }
    if (id == PLAT_PROP_LV_ACTION) { if (fake_lv_prop < 0) return -1; *v = fake_lv_prop; return 0; }
    CHECK_EQ(id, PLAT_PROP_GUI_STATE);
    if (!prop_delivered) return -1;
    *v = gui_state;
    return 0;
}
int plat_gui_mode(void) { return gui_mode; }
int plat_display_on(void) { return display_on; }


/* Recipe layer (rcp.c) stand-in: three rows, a pick log. */
static int rcp_picks, rcp_last_pick = -1, rcp_inits, rcp_refreshes;
static const char *const row_text[3] = { "First row", "Second row", "Third row" };
void tf_rcp_init(void) { rcp_inits++; }
void tf_rcp_refresh(void) { rcp_refreshes++; }
static int fake_rcp_n = 3;             /* rows, Stock included */
int tf_rcp_count(void) { return fake_rcp_n; }
void tf_rcp_label(int i, char *out, unsigned max) { if (i < 3) snprintf(out, max, "%s", row_text[i]); else snprintf(out, max, "Row %d", i); }
void tf_rcp_pick(int i) { rcp_picks++; rcp_last_pick = i; }
const char *tf_rcp_status(void) { return ""; }
static struct tf_recipe fake_rcp[16];  /* rows 1 .. fake_rcp_n - 1 are recipes; tests fill in name, valid and hint */
const struct tf_recipe *tf_rcp_get(int i) { return i >= 1 && i < fake_rcp_n ? &fake_rcp[i] : NULL; }
static int dev_runs;
int tf_dev_run(void) { dev_runs++; return 0; }
const char *tf_dev_status(void) { return ""; }

static int dark_inputs, dark_starts, dark_forces, dark_toggles, dark_last_force = -1;
static struct tf_dark_status fake_dark = { .code = TF_DS_IDLE, .mode = 'A' };
void tf_dark_input(void) { dark_inputs++; }
void tf_dark_start(void) { dark_starts++; }
void tf_dark_status_get(struct tf_dark_status *o) { *o = fake_dark; }
void tf_dark_force(int on) { dark_forces++; dark_last_force = on; fake_dark.forced = on; }
void tf_dark_mode_toggle(void) { dark_toggles++; }
void tf_dark_menu_develop(void) { if (fake_dark.forced) tf_dark_force(0); else if (fake_dark.waiting > 0) tf_dark_force(1); }
#include "../../src/app/dark_text.c"
