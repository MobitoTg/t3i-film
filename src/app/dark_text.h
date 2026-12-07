#ifndef T3I_DARK_TEXT_H
#define T3I_DARK_TEXT_H
/* dark_text.h - the words the menu shows for the darkroom (docs/m5-queue.md section 7 and 8). Pure C, host-tested. */
#include "dark.h"

/* The status line, e.g. "Developing 2 of 5: IMG_9840 (64%)", "Darkroom paused: card under 512 MB free". */
void tf_dark_status_line(const struct tf_dark_status *s, char *out, unsigned max);
/* The two menu rows: "  Develop now (3 waiting)" / "  Stop developing", "  Darkroom: Auto" / "  Darkroom: Manual". */
void tf_dark_row_develop(const struct tf_dark_status *s, char *out, unsigned max);
void tf_dark_row_mode(const struct tf_dark_status *s, char *out, unsigned max);
/* The overlay counter on the shooting screen: "Darkroom: 3 waiting", "Developing 2 of 5 (64%)", then "Darkroom: all developed"
 * once after photos were waiting. *seen remembers that photos were waiting. Returns 0 (out empty) when there is nothing to show. */
int tf_dark_overlay_line(const struct tf_dark_status *s, int *seen, char *out, unsigned max);

#endif
