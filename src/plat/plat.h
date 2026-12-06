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
#define PLAT_COLOR_CYAN  5   /* Canon palette index (ML COLOR_CYAN); the only highlight colour so far */

/* 1 once Canon's bitmap VRAM exists. */
int plat_screen_ready(void);

/* --- What Canon's GUI is showing (architecture §4.3). Values are Magic Lantern's, 600D. --- */

/* Property IDs plat_prop_get can answer: only these are watched (the 600D has no
 * prop_get_value stub, so plat follows them with a property slave). */
#define PLAT_PROP_GUI_STATE 0x80020000  /* ML PROP_GUI_STATE */
#define PLAT_PROP_SHOOTING_MODE 0x80000000  /* ML PROP_SHOOTING_MODE: the mode dial; "during a mode switch it takes other values" */
#define PLAT_PROP_LV_ACTION 0x80050022      /* ML PROP_LV_ACTION: 0 live view start, 1 stop */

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

/* --- Off-screen drawing (M2 slice 2). Buffers are 720x480 bytes, one palette index per pixel. --- */
#define PLAT_SCREEN_W 720
#define PLAT_SCREEN_H 480

/* Canon heap memory, or NULL. Never freed (we keep it for the whole session). Call from our own task. */
void *plat_alloc(unsigned size);

/* Copy the w*h rectangle at (x,y) from a 720x480 buffer into Canon's bitmap VRAM, clipped to the
 * visible window. With skip_zero, buffer pixels of 0 (not drawn) leave Canon's pixel alone. */
void plat_bmp_blit(const unsigned char *src, int x, int y, int w, int h, int skip_zero);

/* Copy that rectangle out of Canon's VRAM into a tightly packed w*h buffer, and back. */
void plat_bmp_save(unsigned char *dst, int x, int y, int w, int h);
void plat_bmp_restore(const unsigned char *src, int x, int y, int w, int h);

/* --- Buttons. --- */
#define PLAT_BTN_MENU  6     /* BGMT_MENU */
#define PLAT_BTN_PLAY  0xB   /* BGMT_PLAY */
#define PLAT_BTN_UP    0x27  /* BGMT_PRESS_UP, released by 0x28 */
#define PLAT_BTN_UP_R  0x28
#define PLAT_BTN_DOWN  0x29  /* BGMT_PRESS_DOWN, released by 0x2A */
#define PLAT_BTN_DOWN_R 0x2A
#define PLAT_BTN_SYSTEM_MIN 0x48  /* 600D: button codes below are user keys; 0x48 and up are the shutter
                                      * (0x48 half press, 0x49 release, 0x4A full press, 0x4B release) and
                                      * Canon system events (0x61 OLC refresh, power/card-door commands) */
#define PLAT_BTN_FULLSHUTTER 0x4A
#define PLAT_BTN_SYSTEM_NOISE 0x61  /* arrives constantly; never worth a log line */
#define PLAT_BTN_TRASH 0xD   /* BGMT_TRASH: one event per press, no release event on the 600D */

/* Button hook. cb(code) runs in Canon's gui_main_task for every button event, BEFORE Canon
 * sees it, so it must return fast and never block or touch the card. It returns 1 to consume
 * the event (Canon never sees it) or 0 to pass it on untouched. Set once; NULL (the default)
 * passes everything. */
void plat_on_button(int (*cb)(int code));

/* Stop Canon drawing into its bitmap VRAM (on=1) or let it draw again (on=0): ML's
 * canon_gui_disable_front_buffer / enable_front_buffer, which set and clear Canon's
 * WINSYS_BMP_DIRTY_BIT_NEG flag (RAM 0xADAC on the 600D). A plain int write, safe from any task,
 * and idempotent. Always pair every on=1 with an on=0, or Canon's own screens stay frozen. */
void plat_canon_bmp_suppress(int on);

/* 1 while suppressed. */
int plat_canon_bmp_suppressed(void);

/* --- Canon's bitmap palette: read-only. An entry is opacity<<24 | Y<<16 | U<<8 | V. We never write
 * it: the slice 5 spike failed on hardware (docs/architecture.md section 9). --- */

/* Canon's own table value for a colour index 0-255. */
unsigned plat_palette_canon(int idx);

/* Microsecond clock: Canon's 20-bit DIGIC timer (register 0xC0242014, ML timer.h GET_DIGIC_TIMER).
 * Wraps every 1,048,576 us; subtract and mask (stats.h tf_us_elapsed). A plain read. */
unsigned plat_us(void);

/* Provided by the app (src/app/). Called once, right after Canon's init_task. */
void app_main(void);

#endif
