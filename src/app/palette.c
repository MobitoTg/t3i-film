/*
 * palette.c - one-shot, read-only log of Canon's palette entries (diagnostic only).
 */
#include "main.h"
#include "palette.h"
#include "plat.h"

static char *put_hex32(char *p, unsigned v)
{
    static const char d[] = "0123456789abcdef";
    for (int i = 7; i >= 0; i--)
        *p++ = d[(v >> (4 * i)) & 15];
    *p = 0;
    return p;
}

void tf_pal_log_once(int display_on)
{
    static int done;
    /* Indices we draw with (1 white, 2 black, 5 cyan, 51/65 greys) plus a few above Canon's GUI range. */
    static const unsigned char idx[] = { 0, 1, 2, 5, 51, 65, 0x50, 0x80, 0xC0, 0xF0, 0xFF };
    if (done || !display_on)
        return;
    done = 1;
    for (unsigned i = 0; i < sizeof idx; i++) {
        char l[48];
        char *p = tf_put_str(l, "pal[");
        p = tf_put_int(p, idx[i]);
        p = tf_put_str(p, "] canon=");
        put_hex32(p, plat_palette_canon(idx[i]));
        plat_log_append(TF_LOG_FILE, l);
    }
}
