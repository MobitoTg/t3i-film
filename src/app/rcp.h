#ifndef T3I_RCP_H
#define T3I_RCP_H

#include "recipe.h"
#include "cfg.h"

/* Recipes in the camera (M3): the list on the card, apply, restore, ORIG.CFG and STATE.CFG.
 *
 * Every apply starts from the user's ORIG snapshot, not from whatever the camera shows now: the target
 * of a recipe is "original settings, then this recipe's fields", so switching A to B leaves nothing of A
 * behind. Only properties that differ from the target are written (each through plat_prop_set).
 * ORIG.CFG is taken at the first apply and deleted once Stock has been restored and verified, so the next
 * apply snapshots the camera as the user has set it by then.
 * Everything here runs in the tf_ui task. */

enum {
    TF_RCP_OK = 0,
    TF_RCP_NOTHING = 1,         /* restore with no snapshot: the camera is already stock */
    TF_RCP_PARTIAL = 2,         /* done, except exposure compensation, which was left alone (reason in LOG.TXT) */
    TF_RCP_INVALID = -1,        /* the recipe file is flagged invalid */
    TF_RCP_SAFE = -2,           /* T3IFILM/SAFE exists */
    TF_RCP_BUSY = -3,           /* capture, recording, Canon screen, or state not known yet */
    TF_RCP_NO_PROPS = -4,       /* Canon has not delivered a setting we need, or its length is odd */
    TF_RCP_ORIG_BAD = -5,       /* ORIG.CFG exists but cannot be trusted: nothing is written */
    TF_RCP_ORIG_WRITE = -6,     /* could not save ORIG.CFG: nothing is written */
    TF_RCP_WRITE = -7,          /* plat_prop_set refused or failed; see tf_rcp_last_ps() and LOG.TXT */
    TF_RCP_VERIFY = -8          /* written, but a final read-back differs from the target */
};

#define TF_RCP_MAX 15           /* recipes listed (plus Stock) */

/* Boot: finish interrupted file replaces, load ORIG.CFG and STATE.CFG. Card up, not SAFE. */
void tf_rcp_init(void);

/* Re-read T3IFILM/RECIPES. Cheap enough to call whenever the menu opens. */
void tf_rcp_refresh(void);

/* Menu rows: 0 is "Stock (restore)", then the recipes in file-name order. */
int tf_rcp_count(void);
const struct tf_recipe *tf_rcp_get(int i);          /* i >= 1; NULL out of range */
void tf_rcp_label(int i, char *out, unsigned max);  /* "* NAME" for the active one, "NAME (invalid)" etc. */
const char *tf_rcp_active(void);                    /* file name of the active recipe, "" for stock */

/* Apply row i (blocking, up to a few seconds) and set the status line. */
void tf_rcp_pick(int i);
const char *tf_rcp_status(void);

int tf_rcp_apply(const struct tf_recipe *r);
int tf_rcp_restore(void);
int tf_rcp_last_ps(void);                           /* plat_prop_set's code behind the last TF_RCP_WRITE */

/* The settings we may touch, in write order (for tests and the emulator self-test). The last one, exposure
 * compensation, is optional: Canon may not have delivered it. */
unsigned tf_rcp_managed_count(void);
unsigned tf_rcp_managed_id(unsigned i);

#endif
