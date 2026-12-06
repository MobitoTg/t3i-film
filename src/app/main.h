#ifndef T3I_MAIN_H
#define T3I_MAIN_H

enum { TF_OK = 0, TF_SAFE = 1, TF_NO_CARD = 2 };

/* The "should we draw?" rule: only on Canon's idle shooting screen with the display on.
 * Everything else (MENU, Q, PLAY and its sub-modes, review after a shot, Canon's settings
 * dialogs, display off) is Canon's. */
int tf_should_draw(int gui_state, int gui_mode, int display_on);

/* Body of the tf_ui task. frames < 0 draws forever; a count is for host tests. */
int tf_run(int frames);

#endif
