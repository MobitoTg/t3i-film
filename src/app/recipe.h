#ifndef T3I_RECIPE_H
#define T3I_RECIPE_H

/* Recipe files, T3IFILM/RECIPES, one .RCP per recipe (architecture section 7): ASCII key=value text. Several pairs may share a
 * line, ';' starts a comment, `name=` takes the rest of its line, and `hint=` (last key on its line) takes the rest of
 * that line: a one-line usage tip shown while the recipe is highlighted in the menu. Keys and enum values ignore case.
 * Unknown keys are ignored. Every key we know is range-checked; one bad value, a repeated key, a stray word,
 * a non-ASCII byte or an inconsistent combination makes the whole recipe invalid, and an invalid recipe is
 * listed but never applied. M3 acts on the L1a fields only: style=*.PST, grain, halation and finish are
 * recognised and left alone (they belong to later milestones). */

#define TF_RCP_MAX_BYTES 4096
#define TF_RCP_NAME_LEN  24
#define TF_RCP_ERR_LEN   40
/* Hint text, at most 40 characters: the menu's status line is 640 px wide (720 px screen less two 40 px
 * margins) and the widest glyph of the small font advances 16 px ('%', 'W'), so any 40 printable characters fit
 * on one line. */
#define TF_RCP_HINT_LEN  41

/* Which fields the file set (bit per field). */
enum {
    TF_R_BASE = 1 << 0, TF_R_CONTRAST = 1 << 1, TF_R_SATURATION = 1 << 2, TF_R_TONE = 1 << 3,
    TF_R_SHARPNESS = 1 << 4, TF_R_MONO_FILTER = 1 << 5, TF_R_MONO_TONING = 1 << 6,
    TF_R_WB = 1 << 7, TF_R_KELVIN = 1 << 8, TF_R_WBS_BA = 1 << 9, TF_R_WBS_GM = 1 << 10,
    TF_R_ALO = 1 << 11, TF_R_HTP = 1 << 12,
    TF_R_NAME = 1 << 13,
    /* known keys we accept and do not act on in M3 */
    TF_R_STYLE = 1 << 14, TF_R_GRAIN = 1 << 15, TF_R_HALATION = 1 << 16, TF_R_FINISH = 1 << 17,
    TF_R_HINT = 1 << 18
};

/* base: index of Canon's preset style (also the offset of its settings property). */
enum { TF_BASE_STANDARD, TF_BASE_PORTRAIT, TF_BASE_LANDSCAPE, TF_BASE_NEUTRAL, TF_BASE_FAITHFUL, TF_BASE_MONOCHROME };
/* wb: Canon's own WB mode numbers. Custom (6) is not offered. */
enum { TF_WB_AUTO = 0, TF_WB_SUNNY = 1, TF_WB_CLOUDY = 2, TF_WB_TUNGSTEN = 3, TF_WB_FLUORESCENT = 4,
       TF_WB_FLASH = 5, TF_WB_SHADE = 8, TF_WB_KELVIN = 9 };
/* alo: Canon's numbers (std 0, low 1, high 2, off 3). htp: 0 off, 1 on. Filter: none, yellow, orange, red,
 * green (0-4). Toning: none, sepia, blue, purple, green (0-4). */

struct tf_recipe {
    char file[13];                      /* 8.3 name, filled in by the caller */
    char name[TF_RCP_NAME_LEN];         /* from name=, else empty */
    char hint[TF_RCP_HINT_LEN];         /* from hint=, else empty */
    int valid;                          /* 1 only if the whole file parsed clean */
    char err[TF_RCP_ERR_LEN];           /* first problem, when invalid */
    unsigned set;                       /* TF_R_ bits */
    int base, contrast, saturation, tone, sharpness, mono_filter, mono_toning;
    int wb, kelvin, wbs_ba, wbs_gm, alo, htp;
};

/* Parse len bytes of a recipe file. Always fills *r (name, hint and err included); returns r->valid. */
int tf_recipe_parse(const char *buf, unsigned len, struct tf_recipe *r);

#endif
