/*
 * plat_prop.c - plat_prop_set: the only door to Canon's settings. The rules are in propguard.c; this file
 * supplies the camera: the SAFE file, Canon's state, the cached current values, and the change request.
 *
 * Writes use Canon's _prop_request_change (ML stub, 600D.102 0xFF05B6E4, as ML's prop_request_change
 * does after its own length check). Reads come from the property slave in plat_gui.c.
 *
 * Linked into the same GPLv2 binary as the ML code; see NOTICE.
 */
#include "dryos.h"
#include "plat.h"
#include "propguard.h"

extern void _prop_request_change(unsigned property, const void *addr, size_t len);

#define SAFE_PATH "B:/T3IFILM/SAFE"
#define LOG_PATH  "B:/T3IFILM/LOG.TXT"
#define PROP_LOG_MAX 200    /* lines per boot, so LOG.TXT cannot grow without bound */

static int env_safe(void)
{
    return plat_file_exists(SAFE_PATH);
}

/* Canon's state, from the same properties the draw rule uses, plus recording and job state. Anything
 * Canon has not told us yet counts as unknown, which refuses. */
static void env_log(const char *line);

static char *add_str(char *p, const char *s)
{
    while (*s)
        *p++ = *s++;
    return p;
}

static char *add_int(char *p, int v)
{
    char t[11];
    int n = 0;
    unsigned u = v < 0 ? 0u - (unsigned)v : (unsigned)v;
    if (v < 0)
        *p++ = '-';
    do { t[n++] = '0' + u % 10; u /= 10; } while (u);
    while (n)
        *p++ = t[--n];
    return p;
}

static int env_busy(void)
{
    int gs = -1, mvr = -1, job = -1;
    int have_gs = plat_prop_get(PLAT_PROP_GUI_STATE, &gs) == 0;
    int have_mvr = plat_prop_get(PLAT_PROP_MVR_REC_START, &mvr) == 0;
    int have_job = plat_prop_get(PLAT_PROP_JOB_STATE, &job) == 0;
    int gm = plat_gui_mode();
    int r = !have_gs || !have_mvr || !have_job ? PLAT_PS_UNKNOWN_STATE :
            gs != PLAT_GUI_STATE_IDLE || gm != PLAT_GUI_MODE_IDLE || mvr != 0 || job != 0 ? PLAT_PS_BUSY : 0;
    if (r) {                            /* say what we saw, so an unexpected refusal can be diagnosed from LOG.TXT */
        char line[96], *p = add_str(line, "prop state: gui_state=");
        p = add_int(p, gs);
        p = add_str(p, " gui_mode=");
        p = add_int(p, gm);
        p = add_str(p, " rec=");
        p = add_int(p, mvr);
        p = add_str(p, " job=");
        p = add_int(p, job);
        p = add_str(p, " delivered=");
        p = add_int(p, have_gs);
        p = add_int(p, have_mvr);
        p = add_int(p, have_job);
        *p = 0;
        env_log(line);
    }
    return r;
}

static void env_request(unsigned id, const void *buf, unsigned len)
{
    _prop_request_change(id, buf, len);
}

static void env_log(const char *line)
{
    static int n;
    if (n < PROP_LOG_MAX) {
        n++;
        plat_log_append(LOG_PATH, line);
    }
}

static const struct pg_env env = { env_safe, env_busy, plat_prop_read, env_request, plat_sleep, env_log };

int plat_prop_busy(void)
{
    return env_safe() ? PLAT_PS_SAFE : env_busy();
}

int plat_prop_set(unsigned id, const void *buf, unsigned len)
{
    return pg_set(&env, id, buf, len);
}
