/* Fake plat layer for the app tests: a tiny card, a call log, and a scriptable Canon GUI.
 * Include after main.c. The GUI starts idle with the display on; set on_sleep to change it
 * (it runs at every plat_sleep, i.e. once per 100 ms tick). */
/* Fake palette: Canon's table (white, cyan set) and the display's current entries. */
static unsigned pal_canon[256], pal_disp[256];
static int pal_writes, pal_write_fails, pal_stuck;     /* pal_stuck: writes are accepted but never show */
unsigned plat_palette_canon(int i) { return pal_canon[i & 255]; }
unsigned plat_palette_shadow(int i) { return pal_disp[i & 255] ? pal_disp[i & 255] : pal_canon[i & 255]; }
int plat_palette_write(int i, unsigned v)
{
    if (pal_write_fails) return -1;
    pal_writes++;
    if (!pal_stuck) pal_disp[i & 255] = v;
    return 0;
}
static __attribute__((unused)) void pal_reset(void)
{
    memset(pal_disp, 0, sizeof pal_disp); memset(pal_canon, 0, sizeof pal_canon);
    pal_canon[1] = 0x03eb0000u;   /* white: opaque, Y 0xeb */
    pal_canon[51] = 0x035c0000u; pal_canon[65] = 0x03a50000u;   /* Canon's 33% and 66% greys */
    pal_canon[5] = 0x03a0f0d0u;             /* cyan */
    pal_writes = pal_write_fails = pal_stuck = 0;
}
#define PAL_RESET() do { pal_reset(); pal_started = pal_ok = pal_ticks = pal_was_off = 0; pal_last_on = 1; \
    memset(pal_resets, 0, sizeof pal_resets); pal_log_budget = 60; npal = 0; } while (0)
static int suppress_on, suppress_calls, unsuppress_calls;
static int nui, npal;
static char ui_log[16][96];
static int alloc_ok = 1, blits, saves, restores;
static int has_boot, has_safe, ticks, mkdirs, texts, logs, screen_up, logs_gui;
static char last_log[128], last_text[64], gui_log[8][64];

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
    (void)s; (void)f; (void)x; (void)y; (void)r;
    if (texts < 64) draw_at[texts] = ticks;
    texts++;
    snprintf(last_text, sizeof last_text, "%s", t);
    return (int)strlen(t) * 8;
}

void plat_props_start(void) { props_started++; }
int plat_prop_get(unsigned id, int *v)
{
    CHECK_EQ(id, PLAT_PROP_GUI_STATE);
    if (!prop_delivered) return -1;
    *v = gui_state;
    return 0;
}
int plat_gui_mode(void) { return gui_mode; }
int plat_display_on(void) { return display_on; }

