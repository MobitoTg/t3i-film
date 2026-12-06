/*
 * plat.h - the only camera API our feature code (src/app/) may include.
 *
 * Implemented in src/plat/ on top of the Magic Lantern boot code in
 * vendor/ml/ and the 600D stubs in platform/600D.102/. App code never
 * includes dryos.h or any vendor/ml header, so plat/ can later be swapped
 * for a clean-room loader without touching features (architecture §3).
 *
 * M0 carries only what the placeholder needs. The rest of the §13 API
 * (plat_bmp_*, plat_prop_get/set, plat_on_event, plat_fs_*, plat_log)
 * arrives with M1 and later.
 */
#ifndef T3I_PLAT_H
#define T3I_PLAT_H

/* Sleep the calling task. The DryOS minimum is about 20 ms. */
void plat_sleep(int ms);

/* Start a DryOS task. Lower prio number = higher priority. */
void plat_task(const char *name, int prio, int stack_size, void (*fn)(void *), void *arg);

/* Card-access LED on (1) or off (0). */
void plat_led(int on);

/* --- Card files. Paths look like "B:/T3IFILM/LOG.TXT" (B: is the SD card). --- */

/* 1 if the file can be opened for reading, else 0. Needs a mounted card, and must not
 * be called from Canon's init_task (the card is not up yet): call it from our own task. */
int plat_file_exists(const char *path);

/* Make sure a directory exists. 0 if it is there afterwards, -1 if creating it failed.
 * (Canon's mkdir does not check: calling it on an existing directory adds a duplicate entry.) */
int plat_mkdir(const char *path);

/* Append one line (plus newline) to a file, creating it if needed. 0 on success. */
int plat_log_append(const char *path, const char *line);

/* --- Screen. Coordinates are in the visible 720x480 area. --- */
#define PLAT_COLOR_WHITE 1
#define PLAT_COLOR_BLACK 2

/* 1 once Canon's bitmap VRAM exists. */
int plat_screen_ready(void);

/* Draw text with the built-in 8x8 font, enlarged by an integer scale. */
void plat_text(int x, int y, int color, int scale, const char *text);

/* --- What Canon's GUI is showing (architecture §4.3). Values are Magic Lantern's, 600D. --- */

/* Property IDs plat_prop_get can answer: only these are watched (the 600D has no
 * prop_get_value stub, so plat follows them with a property slave). */
#define PLAT_PROP_GUI_STATE 0x80020000  /* ML PROP_GUI_STATE */

/* gui_state values: 0 idle (shooting screen, LV), 1 PLAY/MENU, 2 menu->disp, 3 quick review,
 * 9 Q menu, 12 quick review zoom. Only 0 is idle. */
#define PLAT_GUI_STATE_IDLE 0
/* Canon's GUI mode: 0 idle, 1 PLAY, 2 MENU, 0x1F Q (unavi), 4/5/8/9... settings dialogs. */
#define PLAT_GUI_MODE_IDLE 0

/* Start following the watched properties. Call once from one of our tasks, after Canon's
 * init is done (the card being up is a good sign). Safe to call again: it does nothing. */
void plat_props_start(void);

/* Latest value of a watched property: 0 and *value set, or -1 if the property is not
 * watched or Canon has not delivered it yet. */
int plat_prop_get(unsigned id, int *value);

/* Canon's current GUI mode (ML CURRENT_GUI_MODE). */
int plat_gui_mode(void);

/* 1 if Canon's display is on (ML DISPLAY_IS_ON), 0 if it is blanked. */
int plat_display_on(void);

/* Provided by the app (src/app/). Called once, right after Canon's init_task. */
void app_main(void);

#endif
