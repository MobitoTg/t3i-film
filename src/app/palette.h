#ifndef T3I_PALETTE_H
#define T3I_PALETTE_H

/* Our own palette entries (M2 slice 5 spike): five colours in indices Canon's GUI does not use,
 * so the menu can have a true black instead of Canon's dark navy. Written when the display is on,
 * checked again on every tick while our menu is open and once a second otherwise; every time Canon
 * has changed them we log it, count it per kind of Canon screen, and write them again. */

#define TF_PAL_BLACK 0xF0
#define TF_PAL_GREY1 0xF1   /* about 33% of white */
#define TF_PAL_GREY2 0xF2   /* about 66% */
#define TF_PAL_WHITE 0xF3
#define TF_PAL_CYAN  0xF4
#define TF_PAL_N     5

/* Entry word: opacity<<24 | Y<<16 | U<<8 | V. */
unsigned tf_pal_pack(int opacity, int y, int u, int v);
void tf_pal_unpack(unsigned e, int *opacity, int *y, int *u, int *v);

/* Kinds of Canon screen a reset is counted under. */
enum { PAL_IDLE, PAL_MENU, PAL_PLAY, PAL_Q, PAL_REVIEW, PAL_DISPLAY_BACK, PAL_OTHER, PAL_KINDS };
int tf_pal_kind(int gui_state, int gui_mode, int display_was_off);

/* Call every 100 ms from tf_ui with Canon's state; menu_open runs the check every tick. */
void tf_pal_tick(int gui_state, int gui_mode, int display_on, int menu_open);

/* 1 when our entries were written and read back right at the last check: the menu may use them. */
int tf_pal_ok(void);

/* The colour to draw with: ours when verified, else Canon's own index. */
int tf_pal_black(void);
int tf_pal_grey1(void);
int tf_pal_grey2(void);
int tf_pal_white(void);
int tf_pal_cyan(void);

/* Resets seen so far for a kind of screen. */
int tf_pal_resets(int kind);

#endif
