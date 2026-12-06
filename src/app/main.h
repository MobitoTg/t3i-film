#ifndef T3I_MAIN_H
#define T3I_MAIN_H

#define TF_APP_DIR  "B:/T3IFILM"
#define TF_LOG_FILE TF_APP_DIR "/LOG.TXT"

enum { TF_OK = 0, TF_SAFE = 1, TF_NO_CARD = 2 };

/* The "should we draw?" rule: only on Canon's idle shooting screen with the display on.
 * Everything else (MENU, Q, PLAY and its sub-modes, review after a shot, Canon's settings
 * dialogs, display off) is Canon's. */
int tf_should_draw(int gui_state, int gui_mode, int display_on);

/* Body of the tf_ui task. frames < 0 draws forever; a count is for host tests. */
int tf_run(int frames);

/* Append-style string builders for log lines (ui.c): return the end of the written text. */
char *tf_put_str(char *p, const char *s);
char *tf_put_int(char *p, int v);

#endif
