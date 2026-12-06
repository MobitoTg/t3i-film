/*
 * plat_palette.c - Canon's bitmap palette on the 600D (DIGIC 4): read Canon's table, write entries.
 *
 * Method and values are Magic Lantern's (dev @ 142472e9):
 *   - LCD_Palette (stubs.S, RAM 0x1C36C) is an int array, 3 words per colour index: word 0 is the
 *     display register for bank A, word 2 is Canon's own 32-bit entry (opacity<<24 | Y<<16 | U<<8 | V).
 *     Bank B's register for the same index is word 0 of entry (index + 0x100), i.e. LCD_Palette[3*i + 0x300].
 *   - ML writes both banks with EngDrvOut: src/tweaks.c alter_bitmap_palette_entry(), and
 *     src/bmp.c palette_disable(). Its EngDrvOut wrapper (src/debug.c) refuses while the LCLK bit
 *     MEM(0xC0400008) & 2 is clear, which is also when the display is off.
 *   - src/screenshot.c reads what was last poked with shamem_read(register), falling back to
 *     Canon's table when that is 0.
 * RAM/engio register writes only: no property writes, nothing persisted.
 *
 * Linked into the same GPLv2 binary as the ML code; see NOTICE.
 */
#include "dryos.h"
#include "plat.h"

extern int LCD_Palette[];                       /* stubs.S */
extern void _EngDrvOut(uint32_t reg, uint32_t value);   /* stubs.S */

#define LCLK_REG 0xC0400008

unsigned plat_palette_canon(int idx)
{
    return (unsigned)LCD_Palette[3 * (idx & 0xFF) + 2];
}

unsigned plat_palette_shadow(int idx)
{
    unsigned v = shamem_read(LCD_Palette[3 * (idx & 0xFF)]);
    return v ? v : plat_palette_canon(idx);
}

int plat_palette_write(int idx, unsigned value)
{
    if (!(MEM(LCLK_REG) & 0x2))
        return -1;                              /* display clock off: the engio call may fail */
    idx &= 0xFF;
    _EngDrvOut(LCD_Palette[3 * idx], value);
    _EngDrvOut(LCD_Palette[3 * idx + 0x300], value);
    return 0;
}
