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

/* Atomically set *flag to 1 and return what it held: 0 means the caller took it (ARM SWP). The flag is cleared by a plain
 * write. For the few places two of our tasks could otherwise both start the same one-at-a-time job. */
int plat_test_and_set(volatile int *flag);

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

/* Number of deliveries Canon has made of a watched property so far (wraps at 2^31); a change means "it was
 * delivered again", even when the value is the same. 0 if not watched or never delivered. */
unsigned plat_prop_seq(unsigned id);

/* Canon's half-shutter flag (ML HALFSHUTTER_PRESSED, RAM 0x1bdc on the 600D): 1 while held. */
int plat_halfshutter(void);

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
#define PLAT_BTN_SET   4     /* BGMT_PRESS_SET */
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

/* --- Camera settings (M3). The only way our code changes a Canon setting is plat_prop_set(), which
 * enforces the whitelist below (architecture sections 5.2, 7 and 10). Read from the property slave's
 * cache (the 600D has no verified prop_get_value stub, so Canon's own deliveries are what we know).
 * IDs and encodings follow Magic Lantern (property.h, picstyle.c, lens.c) for DIGIC 4/5. --- */
#define PLAT_PROP_MVR_REC_START 0x80030033  /* ML: 0 no, 1 starting, 2 recording */
#define PLAT_PROP_JOB_STATE     0x80030012  /* ML PROP_LAST_JOB_STATE: 0 idle; capture or card write otherwise */
#define PLAT_PROP_PICTURE_STYLE 0x80000028  /* len 4: 0x81 Std 0x82 Portrait 0x83 Landscape 0x84 Neutral 0x85 Faithful 0x86 Mono, 0x21-23 User Def */
#define PLAT_PROP_PICSET_STD    0x02060001  /* ..0x02060006 = Std, Portrait, Landscape, Neutral, Faithful, Mono; len 0x18:
                                             * int32 contrast, sharpness, saturation, tone, then two words we never change */
#define PLAT_PROP_PICSET_COUNT  6
#define PLAT_PROP_WB_MODE_PH    0x8000000D  /* len 4: 0 auto 1 sun 2 cloud 3 tungsten 4 fluor 5 flash 6 custom 8 shade 9 kelvin */
#define PLAT_PROP_WB_KELVIN_PH  0x8000000E
#define PLAT_PROP_WB_MODE_LV    0x80050018  /* ML writes the LV pair together with the PH pair (lens.c lens_set_kelvin) */
#define PLAT_PROP_WB_KELVIN_LV  0x80050019
#define PLAT_PROP_WBS_GM        0x80000010  /* len 4, signed, -9..9 */
#define PLAT_PROP_WBS_BA        0x80000011
/* Exposure compensation: ML property.h:152 `PROP_AE 0x80000008 // signed 8-bit value`, written by ML as a 4-byte
 * int (lens.c:2698 prop_request_change_wait(PROP_AE, &ae, 4, 100)) and read as (int8_t) of the first word
 * (lens.c:1701). Units 1/8 stop; thirds are 3 and 5 (lens.c:302-303); the 600D range is +-5 stops (MAX_AE_EV 5,
 * platform/600D.102/consts.h:201). We write the low-byte form (as Canon reports WB shift on this body) and
 * compare by the signed low byte, as ML does (lens.c:2699). */
#define PLAT_PROP_AE_COMP       0x80000008
/* 1 and *eighths set if the 4 bytes at b are an exposure compensation Canon uses: the signed byte in the low
 * byte with the rest 0, or sign-extended (as ML writes it), within the 600D's +-5 stops and on a third or half
 * step (lens.c:302-303); else 0. Two values are the same setting when their eighths are equal: plat_prop_set's
 * "unchanged" and read-back checks compare them that way. Pure: no camera access. */
int plat_ec_decode(const void *b, int *eighths);

/* plat_prop_set() results. */
enum {
    PLAT_PS_OK = 0,
    PLAT_PS_SAFE = -1,          /* T3IFILM/SAFE exists: no property writes at all */
    PLAT_PS_NOT_ALLOWED = -2,   /* id is not on the whitelist */
    PLAT_PS_BUSY = -3,          /* capture, recording, or a Canon dialog / menu / playback is up */
    PLAT_PS_UNKNOWN_STATE = -4, /* Canon has not told us the state yet: treated as busy */
    PLAT_PS_NO_CURRENT = -5,    /* Canon has not delivered the current value */
    PLAT_PS_LEN = -6,           /* length differs from the whitelist or from Canon's own */
    PLAT_PS_RANGE = -7,         /* value outside the allowed range */
    PLAT_PS_IMMUTABLE = -8,     /* the write would change bytes we never change */
    PLAT_PS_READBACK = -9       /* Canon did not report the new value within 1 s */
};

/* Canon's latest value of a whitelisted property: its length (copied to buf, at most max bytes), or
 * -1 if it is not watched, Canon has not delivered it, or it does not fit. */
int plat_prop_read(unsigned id, void *buf, unsigned max);

/* 0 if a property write would be allowed right now (not SAFE, idle, not recording, not capturing), else
 * the PLAT_PS_ reason. */
int plat_prop_busy(void);

/* Change one Canon setting. Refuses (nothing written) unless: no SAFE file, id whitelisted, len equals
 * both the whitelist and Canon's current length, value in range, bytes we never change identical to
 * Canon's, and plat_prop_busy() is 0. A write equal to the current value is not sent. After a write it
 * waits up to 1 s for Canon to report the new value (PLAT_PS_READBACK if it does not) and logs the
 * outcome to LOG.TXT either way. Sleeps: call from our own task only, never from the button hook. */
int plat_prop_set(unsigned id, const void *buf, unsigned len);

/* The guard properties of the darkroom (M5, docs/m5-queue.md section 15): free card space in clusters, the cluster size in
 * bytes, the battery level (2 at full on the body; the scale below is not mapped yet) and Canon's auto-power-off setting in
 * seconds. All int words, delivered by Canon; only watched, never written. */
#define PLAT_PROP_FREE_SPACE    0x0201000a
#define PLAT_PROP_CLUSTER_SIZE  0x02010007
#define PLAT_PROP_BATTERY_POWER 0x80030004
#define PLAT_PROP_AUTO_POWEROFF 0x80000024

/* --- Card files, M3 --- */

/* Read a whole file: its length, -1 if it cannot be opened, -2 if it is longer than max. */
int plat_file_read(const char *path, void *buf, unsigned max);

/* Replace a file crash-safely: write NAME.TMP, check it, remove the old file, rename. 0 on success.
 * Whatever the moment of a power cut, either the old file or the new one is complete (see
 * plat_file_recover for the one in-between state). */
int plat_file_write_atomic(const char *path, const void *buf, unsigned len);

/* Boot-time cleanup after a power cut: if path is gone but NAME.TMP is there and valid(its content)
 * says it is complete, rename it into place; otherwise drop a leftover NAME.TMP. scratch/max hold
 * the content for the check. 1 if path exists afterwards, else 0. */
int plat_file_recover(const char *path, int (*valid)(const void *, unsigned), void *scratch, unsigned max);

/* Remove a file; 0 if it is gone afterwards (also when it never existed). */
int plat_file_remove(const char *path);

/* Call cb(name, arg) for every regular file in dir, in directory order; cb returns nonzero to stop.
 * Returns the number of files seen, -1 if dir cannot be listed. Names are as Canon gives them (upper case 8.3). */
int plat_dir_list(const char *dir, int (*cb)(const char *name, void *arg), void *arg);

/* Like plat_dir_list, but the callback also gets the file's size in bytes (the directory entry's, no open needed). */
int plat_dir_list_sz(const char *dir, int (*cb)(const char *name, unsigned size, void *arg), void *arg);

/* --- Streaming card files (M4 develop hook) --- */

/* Open for reading / create for writing (the path must not exist: Canon's create does not check). NULL on failure. */
void *plat_fopen_r(const char *path);
void *plat_fopen_w(const char *path);
/* Bytes read (fills n unless the file ends; 0 at the end, negative on error) / written (less than n on error, e.g. card full).
 * Both go through a DMA-safe buffer (Canon's file calls bypass the data cache, so any buffer may be passed) that reads
 * ahead and writes behind in big pieces: a write error can therefore show up in a LATER plat_fwrite or in plat_fflush. */
int plat_fread(void *h, void *buf, unsigned n);
int plat_fwrite(void *h, const void *buf, unsigned n);
/* Send everything still buffered to the card. 0 if all of it was written. Call before closing a file you wrote. */
int plat_fflush(void *h);
void plat_fclose(void *h);
/* Give streamed files big (64 KB) buffers if Canon's heap can spare them (16 KB otherwise). Call once the working
 * memory is allocated, before the main passes. Safe to call again. */
void plat_io_boost(void);
/* The smaller of the two file buffers now, in bytes (for the log). */
unsigned plat_io_buf_size(void);
/* Rename; 0 on success. Canon's rename does not overwrite: remove the target first. */
int plat_file_rename(const char *from, const char *to);
/* Like plat_dir_list, but for sub-directories (names as Canon gives them, e.g. "100CANON"). */
int plat_subdir_list(const char *dir, int (*cb)(const char *name, void *arg), void *arg);

/* Provided by the app (src/app/). Called once, right after Canon's init_task. */
void app_main(void);

#endif
