/* Host preview of the real menu code: runs ui.c against a fake camera whose bitmap VRAM is a plain
 * array, opens the menu with a Trash press and writes the visible 720x480 window as a PPM.
 * Colours: Canon palette indices approximated (1 white, 2 black, 5 cyan, 38.. grey ramp). */
#include <stdio.h>
#include <string.h>
#include "plat.h"
#include "../src/plat/vram_map.h"
#include "../src/app/main.c"
#include "../src/app/ui.c"
#include "../src/app/dark_text.c"
#include "../src/app/fmt.c"
#include "../src/app/gfx.c"
#include "../src/app/font_data.c"

static unsigned char vram[PLAT_VRAM_PITCH * 540];
static unsigned char heap[2][720 * 480];
static int nheap;
int (*cb)(int);

void plat_sleep(int ms) { (void)ms; }
void plat_task(const char *n, int p, int s, void (*f)(void *), void *a) { (void)n; (void)p; (void)s; (void)f; (void)a; }
void plat_led(int on) { (void)on; }
int plat_file_exists(const char *p) { (void)p; return 1; }
int plat_mkdir(const char *p) { (void)p; return 0; }
int plat_log_append(const char *p, const char *l) { (void)p; (void)l; return 0; }
int plat_screen_ready(void) { return 1; }
void plat_props_start(void) {}
int plat_prop_get(unsigned id, int *v) { (void)id; *v = 0; return 0; }
int plat_gui_mode(void) { return 0; }
int plat_display_on(void) { return 1; }
unsigned plat_us(void) { static unsigned t; return t += 100; }
void *plat_alloc(unsigned n) { (void)n; return nheap < 2 ? heap[nheap++] : 0; }
void plat_on_button(int (*c)(int)) { cb = c; }
/* Recipe layer stand-in: the labels the camera would show for the three sample recipes. */
static const char *const labels[] = { "* Stock (restore)", "  Test B&W", "  Test cool slide", "  Test warm negative" };
void tf_rcp_init(void) {}
void tf_rcp_refresh(void) {}
int tf_rcp_count(void) { return 4; }
void tf_rcp_label(int i, char *out, unsigned max) { snprintf(out, max, "%s", labels[i]); }
void tf_rcp_pick(int i) { (void)i; }
const char *tf_rcp_status(void) { return "Applied: Test warm negative"; }
const struct tf_recipe *tf_rcp_get(int i) { (void)i; return NULL; }
static struct tf_dark_status dstat = { TF_DS_WAITING, 'A', 0, 3, 1, 3, 0, "", "Canon busy" };
void tf_dark_input(void) {}
void tf_dark_status_get(struct tf_dark_status *o) { *o = dstat; }
void tf_dark_force(int on) { (void)on; }
void tf_dark_mode_toggle(void) {}
void plat_canon_bmp_suppress(int on) { (void)on; }
int plat_canon_bmp_suppressed(void) { return 0; }
void plat_bmp_blit(const unsigned char *s, int x, int y, int w, int h, int z)
{ plat_vram_copy(vram, 1, (unsigned char *)s, 720, x, y, x, y, w, h, z); }
void plat_bmp_save(unsigned char *d, int x, int y, int w, int h) { plat_vram_copy(vram, 0, d, w, 0, 0, x, y, w, h, 0); }
void plat_bmp_restore(const unsigned char *s, int x, int y, int w, int h)
{ plat_vram_copy(vram, 1, (unsigned char *)s, w, 0, 0, x, y, w, h, 0); }

static void rgb(int idx, unsigned char *o)
{
    if (idx == 1) { o[0] = o[1] = o[2] = 255; }
    else if (idx == 2) { o[0] = o[1] = o[2] = 0; }
    else if (idx == 5) { o[0] = 0; o[1] = 190; o[2] = 200; }
    else if (idx >= 38 && idx <= 79) { o[0] = o[1] = o[2] = (idx - 38) * 255 / 41; }
    else { o[0] = 255; o[1] = 0; o[2] = 255; }          /* anything else shows as magenta */
}

int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    memset(vram, 2, sizeof vram);                       /* pretend Canon's screen is plain */
    if (!tf_ui_init()) return 3;
    cb(PLAT_BTN_TRASH);
    cb(PLAT_BTN_DOWN);                                  /* highlight the second row, as in use */
    tf_ui_tick(0, 0, 1);
    tf_ui_tick(0, 0, 1);
    FILE *f = fopen(argv[1], "wb");
    if (!f) return 4;
    fprintf(f, "P6\n720 480\n255\n");
    for (int y = 0; y < 480; y++)
        for (int x = 0; x < 720; x++) {
            unsigned char px[3];
            rgb(vram[plat_vram_index(x, y)], px);
            fwrite(px, 1, 3, f);
        }
    fclose(f);
    return 0;
}
