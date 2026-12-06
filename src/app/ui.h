#ifndef T3I_UI_H
#define T3I_UI_H

/* The off-screen buffer, the Trash-button toggle and the placeholder panel (M2 slice 2).
 *
 * Rule for the button (decision D5, revised): a Trash press opens our UI only where drawing is
 * allowed (tf_should_draw: gui_state 0, gui mode 0, display on) and is consumed there. In every
 * other state it goes to Canon untouched, so Canon's erase in playback keeps working. While our
 * UI is open, Trash and MENU close it (consumed); nothing else is consumed, and the shutter
 * never is. If Canon takes the screen while we are open (PLAY, display off), we just close. */

/* Allocate the buffers and start watching buttons. tf_ui task, once the card and screen are up.
 * Returns 1 when the UI works; 0 if memory ran out (no drawing, buttons all pass). */
int tf_ui_init(void);

/* Button callback, runs in Canon's gui task: returns 1 to consume, 0 to pass. Fast, no card access. */
int tf_ui_button(int code);

/* Every 100 ms from the tf_ui task with Canon's current state: logs button decisions, opens and
 * closes the panel, redraws it every 500 ms. */
void tf_ui_tick(int gui_state, int gui_mode, int display_on);

/* 1 while the panel is open (so the small overlay stays out of its way). */
int tf_ui_is_open(void);

/* Draw the small overlay text through the off-screen buffer. */
void tf_ui_overlay(const char *text);

#endif
