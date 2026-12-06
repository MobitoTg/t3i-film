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
static int env_busy(void)
{
    int gs, mvr, job;
    if (plat_prop_get(PLAT_PROP_GUI_STATE, &gs) || plat_prop_get(PLAT_PROP_MVR_REC_START, &mvr) ||
        plat_prop_get(PLAT_PROP_JOB_STATE, &job))
        return PLAT_PS_UNKNOWN_STATE;
    if (gs != PLAT_GUI_STATE_IDLE || plat_gui_mode() != PLAT_GUI_MODE_IDLE || mvr != 0 || job != 0)
        return PLAT_PS_BUSY;
    return 0;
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
