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

/* Canon stubs (stubs.S); prototypes as in ML's property.h and property.c. */
extern void prop_register_slave(
    unsigned *property_list, unsigned count,
    void *(*prop_handler)(unsigned property, void *priv, void *addr, unsigned len),
    void *priv, void (*token_handler)(void *token));
extern void *_prop_cleanup(void *token, int property);

/* Properties we follow. One slot each; add an ID here to watch another int property. */
static unsigned watch_ids[] = { PLAT_PROP_GUI_STATE };
#define N_WATCH (sizeof watch_ids / sizeof watch_ids[0])
static volatile int watch_value[N_WATCH];
static volatile int watch_seen[N_WATCH];

static void *global_token;
static int registered;

static void token_handler(void *token)
{
    global_token = token;
}

/* Runs in Canon's property task: store the first word and return fast. */
static void *global_handler(unsigned property, void *priv, void *buf, unsigned len)
{
    if (buf != NULL && len >= 4) {
        for (unsigned i = 0; i < N_WATCH; i++) {
            if (watch_ids[i] == property) {
                watch_value[i] = *(int *)buf;
                watch_seen[i] = 1;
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
    prop_register_slave(watch_ids, N_WATCH, global_handler, NULL, token_handler);
}

int plat_prop_get(unsigned id, int *value)
{
    for (unsigned i = 0; i < N_WATCH; i++) {
        if (watch_ids[i] == id) {
            if (!watch_seen[i])
                return -1;
            *value = watch_value[i];
            return 0;
        }
    }
    return -1;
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
