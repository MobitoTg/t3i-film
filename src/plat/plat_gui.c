/*
 * plat_gui.c - what Canon's GUI is showing: property watch, GUI mode, display on/off.
 *
 * Mechanism and values are Magic Lantern's (dev @ 142472e9):
 *   - gui_state = PROP_GUI_STATE 0x80020000 (src/property.h), kept current by a property
 *     handler exactly as ML's propvalues.c does: PROP_INT(PROP_GUI_STATE, gui_state).
 *   - CURRENT_GUI_MODE (*(int*)0x3ef4) and DISPLAY_IS_ON (DISPLAY_STATEOBJ at 0x2480,
 *     ->current_state != 0): platform/600D.102/consts.h, which ML's menu code tests
 *     before it draws (menu.c: "!DISPLAY_IS_ON && CURRENT_GUI_MODE != GUIMODE_PLAY").
 *   - Registration follows ML's property.c: one slave with a property list and one global
 *     handler that ends with _prop_cleanup(token, property).
 *
 * Linked into the same GPLv2 binary as the ML code; see NOTICE.
 */
#include "dryos.h"
#include "plat.h"
#ifdef T3I_PROBE
#include "plat_probe.h"
#endif

/* Canon stubs (stubs.S); prototypes as in ML's property.h and property.c. */
extern void prop_register_slave(
    unsigned *property_list, unsigned count,
    void *(*prop_handler)(unsigned property, void *priv, void *addr, unsigned len),
    void *priv, void (*token_handler)(void *token));
extern void *_prop_cleanup(void *token, int property);

/* Properties we follow. One slot each; add an ID here to watch another property. Every delivery is
 * kept as raw bytes with its length (plat_prop_read), which is how the M3 safety layer knows Canon's
 * current value and length without a prop_get_value stub. Ints are read from the first word. */
#ifdef T3I_PROBE
#define WATCH_MAX_LEN 0x60      /* the battery report is 96 bytes */
#else
#define WATCH_MAX_LEN 0x20
#endif
static const unsigned watch_ids[] = {
    PLAT_PROP_GUI_STATE, PLAT_PROP_SHOOTING_MODE, PLAT_PROP_LV_ACTION,
    PLAT_PROP_MVR_REC_START, PLAT_PROP_JOB_STATE,
    PLAT_PROP_PICTURE_STYLE,
    PLAT_PROP_PICSET_STD + 0, PLAT_PROP_PICSET_STD + 1, PLAT_PROP_PICSET_STD + 2,
    PLAT_PROP_PICSET_STD + 3, PLAT_PROP_PICSET_STD + 4, PLAT_PROP_PICSET_STD + 5,
    PLAT_PROP_WB_MODE_PH, PLAT_PROP_WB_KELVIN_PH, PLAT_PROP_WB_MODE_LV, PLAT_PROP_WB_KELVIN_LV,
    PLAT_PROP_WBS_GM, PLAT_PROP_WBS_BA, PLAT_PROP_AE_COMP,
#ifndef T3I_PROBE
    /* the darkroom's guards (the probe build watches the same ones through PROBE_IDS) */
    PLAT_PROP_FREE_SPACE, PLAT_PROP_CLUSTER_SIZE, PLAT_PROP_BATTERY_POWER, PLAT_PROP_AUTO_POWEROFF,
#endif
#ifdef T3I_PROBE
#define PROBE_ID(name, id) id,
    PROBE_IDS(PROBE_ID)
#endif
};
#define N_WATCH (sizeof watch_ids / sizeof watch_ids[0])
static struct {
    volatile unsigned seq;      /* odd while the handler is copying */
    volatile unsigned len;      /* 0: never delivered */
    unsigned char data[WATCH_MAX_LEN];
} watch[N_WATCH];
static unsigned watch_list[N_WATCH];    /* prop_register_slave wants a writable list */

static void *global_token;
static int registered;

static void token_handler(void *token)
{
    global_token = token;
}

/* Runs in Canon's property task: copy the bytes and return fast. */
static void *global_handler(unsigned property, void *priv, void *buf, unsigned len)
{
    if (buf != NULL && len >= 4) {
        for (unsigned i = 0; i < N_WATCH; i++) {
            if (watch_ids[i] == property) {
                watch[i].seq++;
                watch[i].len = len <= WATCH_MAX_LEN ? len : WATCH_MAX_LEN + 1;  /* too long: seen, not stored */
                if (len <= WATCH_MAX_LEN)
                    memcpy(watch[i].data, buf, len);
                watch[i].seq++;
            }
        }
    }
    return _prop_cleanup(global_token, property);
}

void plat_props_start(void)
{
    if (registered)
        return;
    registered = 1;
    for (unsigned i = 0; i < N_WATCH; i++)
        watch_list[i] = watch_ids[i];
    prop_register_slave(watch_list, N_WATCH, global_handler, NULL, token_handler);
}

int plat_prop_read(unsigned id, void *buf, unsigned max)
{
    for (unsigned i = 0; i < N_WATCH; i++) {
        if (watch_ids[i] != id)
            continue;
        for (int tries = 0; tries < 10; tries++) {      /* retry if the handler ran under us */
            unsigned s0 = watch[i].seq, len = watch[i].len;
            if (s0 & 1)
                continue;
            if (len == 0 || len > WATCH_MAX_LEN || len > max)
                return -1;
            memcpy(buf, watch[i].data, len);
            if (watch[i].seq == s0)
                return (int)len;
        }
        return -1;
    }
    return -1;
}

/* How many times Canon has delivered the property (0 if not watched or never delivered). */
unsigned plat_prop_seq(unsigned id)
{
    for (unsigned i = 0; i < N_WATCH; i++)
        if (watch_ids[i] == id)
            return watch[i].seq >> 1;
    return 0;
}

int plat_halfshutter(void)
{
    return HALFSHUTTER_PRESSED != 0;
}

int plat_prop_get(unsigned id, int *value)
{
    unsigned char tmp[WATCH_MAX_LEN];
    if (plat_prop_read(id, tmp, sizeof tmp) < 4)
        return -1;
    memcpy(value, tmp, 4);
    return 0;
}

int plat_gui_mode(void)
{
    return CURRENT_GUI_MODE;
}

int plat_display_on(void)
{
#if defined(CONFIG_QEMU) && defined(T3I_FAKE_DISPLAY_ON)
    /* qemu-eos never keeps Canon's display on at the idle screen, so the proof run
     * (make qemu-build QEMU_DISPLAY_ON=y) pretends it is on. Never in the camera build. */
    return 1;
#endif
    struct state_object *s = DISPLAY_STATEOBJ;
    return s != NULL && s->current_state != 0;
}

/* Canon's "front buffer" flag, exactly as ML's dialog_test.c does it (without ML's BMP lock). */
void plat_canon_bmp_suppress(int on)
{
    WINSYS_BMP_DIRTY_BIT_NEG = on ? 1 : 0;
}

int plat_canon_bmp_suppressed(void)
{
    return WINSYS_BMP_DIRTY_BIT_NEG != 0;
}

/* --- Button hook -------------------------------------------------------------------------
 * Same mechanism as ML's gui.c / init.c: a task-dispatch hook swaps the entry point of Canon's
 * gui_main_task for our copy of its loop, which offers every button event (type 0) to the app
 * first. Everything the app does not consume goes to Canon's own handler exactly as before.
 * Only the 600D (old DryOS, DIGIC 4) layout is handled. */

extern void gui_main_task(void);
extern void gui_init_end(void);
extern void task_trampoline(struct task *);
extern void (*task_dispatch_hook)();

struct gui_main_struct_600d {   /* offsets from ML gui.c; only the two we use */
    uint32_t pad0[3];
    uint32_t counter;           /* 0x0c */
    uint32_t pad1[8];
    struct msg_queue *msg_queue;/* 0x30 */
};
extern struct gui_main_struct_600d gui_main_struct;

static int (*button_cb)(int code);
static int hook_done;

void plat_on_button(int (*cb)(int code))
{
    button_cb = cb;
}

static void tf_gui_main_task(void)
{
    struct event *event = NULL;
    void *funcs[GMT_NFUNCS];
    memcpy(funcs, (void *)GMT_FUNCTABLE, 4 * GMT_NFUNCS);

    gui_init_end();

    for (;;) {
        msg_queue_receive(gui_main_struct.msg_queue, &event, 0);
        gui_main_struct.counter--;
        if (event == NULL)
            continue;

        int type = event->type;
        if (type == 0 && button_cb != NULL && button_cb(event->param))
            continue;           /* consumed: Canon never sees it */
        if (type < 0 || type >= GMT_NFUNCS)
            continue;
        void (*f)(struct event *) = funcs[type];
        if (f != NULL)
            f(event);
    }
}

/* Runs inside Canon's task dispatcher on every task switch: keep it tiny. */
static void tf_task_dispatch_hook(struct context **p_context_old)
{
    if (hook_done)
        return;
    struct task *next = *(struct task **)HIJACK_TASK_ADDR;
    if (!next || !p_context_old || !*p_context_old)
        return;
    /* only a task that is just starting, via the trampoline */
    if ((*p_context_old)->pc != (uint32_t)task_trampoline)
        return;
    if (next->entry == (void *)gui_main_task) {
        next->entry = (void *)tf_gui_main_task;
        hook_done = 1;
    }
}

void plat_gui_hook_install(void)
{
    task_dispatch_hook = (void (*)())tf_task_dispatch_hook;
}
