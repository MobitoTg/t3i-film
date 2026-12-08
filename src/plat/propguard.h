/*
 * propguard.h - the whitelist and the write rules behind plat_prop_set (architecture sections 5.2, 7, 10).
 *
 * Pure C with an environment of function pointers, so tests/host drive the same code the camera runs.
 * Property IDs, lengths and encodings are Magic Lantern's for DIGIC 4/5 (property.h, picstyle.c, lens.c).
 * Left OUT on purpose, because an ID, length or encoding is not verified for the 600D:
 *   PROP_ALO and PROP_HTP (ML only reads them), the Monochrome filter and toning settings (ML's settings
 *   struct has no such fields), PROP_PICSTYLE_OF_USERDEF1..3 (M3 has no User Def base), custom WB.
 */
#ifndef T3I_PROPGUARD_H
#define T3I_PROPGUARD_H

#include "plat.h"

#define PG_MAX_LEN 0x20     /* longest value we hold (the 600D's picture style settings are 0x18) */

enum pg_kind { PG_STYLE = 1, PG_PICSET, PG_WBMODE, PG_KELVIN, PG_WBS, PG_EC };

struct pg_entry {
    unsigned id;
    unsigned char len;
    unsigned char kind;
};

/* The whitelist entry for an id, or NULL. */
const struct pg_entry *pg_find(unsigned id);
unsigned pg_count(void);
const struct pg_entry *pg_at(unsigned i);

/* PLAT_PS_OK, PLAT_PS_LEN or PLAT_PS_RANGE for a value we are asked to write. Does not look at Canon's
 * current value, so picture style settings are only length-checked here (pg_set checks their words). */
int pg_check_value(const struct pg_entry *e, const void *buf, unsigned len);

/* What pg_set needs from the camera. All pointers are required. */
struct pg_env {
    int  (*safe)(void);                                   /* 1 if T3IFILM/SAFE exists */
    int  (*busy)(void);                                   /* 0, or PLAT_PS_BUSY / PLAT_PS_UNKNOWN_STATE */
    int  (*cur)(unsigned id, void *buf, unsigned max);    /* Canon's latest value: length or -1 */
    void (*request)(unsigned id, const void *buf, unsigned len);   /* asks Canon to change it (async) */
    void (*sleep)(int ms);
    void (*log)(const char *line);
};

#define PG_READBACK_STEP_MS 20
#define PG_READBACK_STEPS   50      /* 1 s */

/* The whole rule set of plat_prop_set; see plat.h. */
int pg_set(const struct pg_env *env, unsigned id, const void *buf, unsigned len);

#endif
