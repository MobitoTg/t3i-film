#ifndef T3I_PALETTE_H
#define T3I_PALETTE_H

/* Read-only palette diagnostic. The M2 slice 5 spike showed that custom palette entries do not work
 * on the 600D (see docs/architecture.md section 9), so we never write the palette. This logs Canon's
 * own entries once per boot, the first time the display is on. */
void tf_pal_log_once(int display_on);

#endif
