/* Fake plat layer for the app tests: a tiny card, a call log, and a scriptable Canon GUI.
 * Include after main.c. The GUI starts idle with the display on; set on_sleep to change it
 * (it runs at every plat_sleep, i.e. once per 100 ms tick). */
static int has_boot, has_safe, ticks, mkdirs, texts, logs, screen_up, logs_gui;
static char last_log[128], last_text[64], gui_log[8][64];

static int draw_at[64];  /* value of ticks at each plat_text call */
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
    logs++;
    snprintf(last_log, sizeof last_log, "%s", l);
    return 0;
}
int plat_screen_ready(void) { return screen_up; }
void plat_text(int x, int y, int c, int s, const char *t)
{
    (void)x; (void)y; (void)c; (void)s;
    if (texts < 64) draw_at[texts] = ticks;
    texts++;
    snprintf(last_text, sizeof last_text, "%s", t);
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

