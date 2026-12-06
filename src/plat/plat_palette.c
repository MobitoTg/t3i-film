/*
 * plat_palette.c - read Canon's bitmap palette table on the 600D. Read-only.
 *
 * LCD_Palette (stubs.S, RAM 0x1C36C, ML dev @ 142472e9) is an int array, 3 words per colour index;
 * word 2 is Canon's own 32-bit entry (ML src/tweaks.c reads it the same way). Writing entries
 * (ML's EngDrvOut method) was tried and dropped: see docs/architecture.md section 9.
 *
 * Linked into the same GPLv2 binary as the ML code; see NOTICE.
 */
#include "dryos.h"
#include "plat.h"

extern int LCD_Palette[];                       /* stubs.S */

unsigned plat_palette_canon(int idx)
{
    return (unsigned)LCD_Palette[3 * (idx & 0xFF) + 2];
}

/* ML src/timer.h: GET_DIGIC_TIMER() reads this 20-bit microsecond timer. */
unsigned plat_us(void)
{
    return MEM(0xC0242014) & 0xFFFFF;
}
