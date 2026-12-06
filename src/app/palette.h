#ifndef T3I_PALETTE_H
#define T3I_PALETTE_H

/* Read-only diagnostics. The M2 slice 5 spike showed custom palette entries do not work on the 600D
 * (docs/architecture.md section 9), so we never write the palette. We only watch it. */

/* Log Canon's own entries once per boot, the first time the display is on. */
void tf_pal_log_once(int display_on);

/* Every tick from tf_ui. Logs, capped, with Canon's gui state/mode:
 *   - a change in Canon's entries 1, 2, 5, 51, 65 (checked once a second and whenever the gui state or
 *     mode changes): "pal change idx=N old=... new=...";
 *   - a change of the mode dial (PROP_SHOOTING_MODE) or live view start/stop (PROP_LV_ACTION). */
void tf_diag_tick(int gui_state, int gui_mode, int display_on);

#endif
