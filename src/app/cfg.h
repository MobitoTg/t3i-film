#ifndef T3I_CFG_H
#define T3I_CFG_H

/* T3IFILM/ORIG.CFG and STATE.CFG: small ASCII files in one frame,
 *     T3IFILM <KIND> 1
 *     ...body lines...
 *     END <8 hex digits: sum of every byte above>
 * so a half-written or damaged file is recognised and never trusted. Pure C. */

#define TF_CFG_MAX   2048       /* bytes, both files */
#define TF_SNAP_MAX  16
#define TF_VAL_MAX   0x20

struct tf_prop_val {
    unsigned id;
    unsigned len;
    unsigned char data[TF_VAL_MAX];
};

/* The user's original value of every setting we may touch (ORIG.CFG body: `P <id> <len> <hex bytes>`). */
struct tf_snap {
    unsigned n;
    struct tf_prop_val p[TF_SNAP_MAX];
};

/* Bytes written, or -1 if it does not fit / the snapshot is unusable. */
int tf_orig_encode(const struct tf_snap *s, char *out, unsigned max);
/* 0 on success, -1 on any damage (bad frame or checksum, bad line, repeated id, length mismatch). */
int tf_orig_decode(const char *buf, unsigned len, struct tf_snap *s);

/* STATE.CFG body: `recipe=NAME.RCP`, or `recipe=STOCK`. Further keys are ignored (room for later
 * milestones). A recipe name is "" for stock. */
int tf_state_encode(const char *recipe, char *out, unsigned max);
int tf_state_decode(const char *buf, unsigned len, char recipe[13]);

/* 1 if buf is a complete frame (magic, END line, matching sum): the check plat_file_recover uses. */
int tf_cfg_valid(const void *buf, unsigned len);

/* The value of one id in a snapshot, or NULL. */
const struct tf_prop_val *tf_snap_find(const struct tf_snap *s, unsigned id);

#endif
