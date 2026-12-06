/* Pins two things found on the real camera: where a visible pixel lands in Canon's VRAM
 * (vram_map.h) and that a log append never creates a second directory entry (fio_append.h). */
#include <string.h>
#include "t3i_test.h"
#include "../../src/plat/vram_map.h"
#include "../../src/plat/fio_append.h"

static unsigned char vram[PLAT_VRAM_PITCH * 540];
#define AT(x, y) vram[(x) + (y) * 960]

/* vram2 points at the visible origin, so visible (x,y) is byte x + 960*y: no +120/+30. */
static void panel_lands_centred_not_shifted(void)
{
    static unsigned char fb[720 * 480];
    memset(vram, 0, sizeof vram);
    memset(fb, 0, sizeof fb);
    for (int y = 120; y < 360; y++)
        for (int x = 120; x < 600; x++)
            fb[x + y * 720] = 2;
    plat_vram_copy(vram, 1, fb, 720, 120, 120, 120, 120, 480, 240, 1);
    CHECK_EQ(AT(120, 120), 2);                  /* top-left of the panel: byte 120 + 120*960 */
    CHECK_EQ(AT(599, 359), 2);                  /* bottom-right */
    CHECK_EQ(AT(119, 120), 0);                  /* nothing left of it ... */
    CHECK_EQ(AT(600, 120), 0);
    CHECK_EQ(AT(120, 119), 0);
    CHECK_EQ(AT(120, 360), 0);
    CHECK_EQ(plat_vram_index(120, 120), 120u + 120u * 960u);
    int n = 0;
    for (unsigned i = 0; i < sizeof vram; i++)
        n += vram[i] != 0;
    CHECK_EQ(n, 480 * 240);                      /* and exactly the panel */
}

static void overlay_text_origin_is_the_visible_corner_offset(void)
{
    memset(vram, 0, sizeof vram);
    CHECK_EQ(plat_vram_index(24, 24), 24u + 24u * 960u);   /* where "t3i-film" at (24,24) starts */
}

static void clipping_never_leaves_the_visible_window(void)
{
    static unsigned char fb[720 * 480];
    memset(vram, 0, sizeof vram);
    memset(fb, 7, sizeof fb);
    plat_vram_copy(vram, 1, fb, 720, 700, 470, 700, 470, 100, 100, 0);   /* hangs off the corner */
    CHECK_EQ(AT(719, 479), 7);
    CHECK_EQ(AT(720, 470), 0);                   /* right margin of the 960-wide buffer */
    CHECK_EQ(AT(700, 480), 0);                   /* rows below the window */
    plat_vram_copy(vram, 1, fb, 720, -10, -10, -10, -10, 20, 20, 0);
    CHECK_EQ(AT(0, 0), 7);
    CHECK_EQ(AT(9, 9), 7);
    CHECK_EQ(AT(10, 10), 0);
}

static void save_then_restore_round_trips_and_skip_zero_overlays(void)
{
    static unsigned char under[100 * 50], fb[720 * 480];
    for (unsigned i = 0; i < sizeof vram; i++) vram[i] = (unsigned char)(i * 7);
    static unsigned char orig[sizeof vram];
    memcpy(orig, vram, sizeof vram);
    plat_vram_copy(vram, 0, under, 100, 0, 0, 50, 60, 100, 50, 0);      /* save */
    memset(fb, 0, sizeof fb);
    fb[55 + 60 * 720] = 9;                                               /* one drawn pixel */
    plat_vram_copy(vram, 1, fb, 720, 50, 60, 50, 60, 100, 50, 1);       /* overlay: zeros skipped */
    CHECK_EQ(AT(55, 60), 9);
    CHECK_EQ(AT(56, 60), orig[56 + 60 * 960]);
    plat_vram_copy(vram, 1, under, 100, 0, 0, 50, 60, 100, 50, 0);      /* restore */
    CHECK(!memcmp(vram, orig, sizeof vram));
}

/* The word/burst copy must equal a plain byte copy at every alignment, width and edge, with and without
 * zero-skipping (overlay). */
static void word_copy_matches_byte_copy(void)
{
    static unsigned char src[400], d1[400], d2[400];
    for (unsigned i = 0; i < sizeof src; i++)
        src[i] = (i * 37 % 11 == 0) ? 0 : (unsigned char)(i * 13 + 1);   /* some zero (transparent) bytes */
    for (int skip = 0; skip < 2; skip++)
        for (int so = 0; so < 8; so++)
            for (int dof = 0; dof < 8; dof++)
                for (int n = 0; n < 70; n++) {
                    memset(d1, 0xAA, sizeof d1);
                    memset(d2, 0xAA, sizeof d2);
                    plat_copy_run(d1 + dof, src + so, n, skip);
                    for (int i = 0; i < n; i++)
                        if (!skip || src[so + i]) d2[dof + i] = src[so + i];
                    CHECK(!memcmp(d1, d2, sizeof d1));                   /* and nothing past the end */
                }
}

/* An opaque full-screen blit (the menu) is one burst per row and lands exactly. */
static void opaque_full_screen_flush_is_exact(void)
{
    static unsigned char fb[720 * 480];
    for (unsigned i = 0; i < sizeof fb; i++) fb[i] = (unsigned char)(i % 250 + 1);
    memset(vram, 0, sizeof vram);
    plat_vram_copy(vram, 1, fb, 720, 0, 0, 0, 0, 720, 480, 1);
    for (int y = 0; y < 480; y += 37)
        CHECK(!memcmp(&AT(0, y), &fb[y * 720], 720));
    CHECK_EQ(AT(720, 5), 0);                                     /* the 240-byte margin of each row is untouched */
}

/* --- fake card for fio_append --- */
static int exists_flag, creates, opens_fail, odd_handle, writes, closed;
static char content[256];
static void *f_open(const char *p) { (void)p; return opens_fail ? (void *)-1 : exists_flag ? (void *)(unsigned long)(odd_handle ? 0x1001 : 0x1000) : (void *)-1; }
static void *f_create(const char *p) { (void)p; creates++; exists_flag = 1; return (void *)(unsigned long)0x2000; }
static int f_exists(const char *p) { (void)p; return exists_flag; }
static void f_seek(void *h) { (void)h; }
static int f_write(void *h, const void *b, unsigned n) { (void)h; writes++; strncat(content, b, n); return (int)n; }
static void f_close(void *h) { (void)h; closed++; }
static const struct fio_ops ops = { f_open, f_create, f_exists, f_seek, f_write, f_close };

static void fio_reset(void) { exists_flag = creates = opens_fail = odd_handle = writes = closed = 0; content[0] = 0; }

static void append_creates_once_then_opens(void)
{
    fio_reset();
    CHECK_EQ(fio_append_line(&ops, "B:/T3IFILM/LOG.TXT", "a"), 0);
    CHECK_EQ(creates, 1);
    for (int i = 0; i < 5; i++)
        CHECK_EQ(fio_append_line(&ops, "B:/T3IFILM/LOG.TXT", "b"), 0);
    CHECK_EQ(creates, 1);                        /* never again */
    CHECK(!strcmp(content, "a\nb\nb\nb\nb\nb\n"));
}

static void odd_handle_is_a_valid_handle(void)
{
    fio_reset(); exists_flag = 1; odd_handle = 1;
    CHECK_EQ(fio_append_line(&ops, "p", "x"), 0);
    CHECK_EQ(creates, 0);                        /* the old bit-0 test created a second entry here */
    CHECK_EQ(closed, 1);
}

static void open_failing_on_an_existing_file_never_creates(void)
{
    fio_reset(); exists_flag = 1; opens_fail = 1;
    CHECK_EQ(fio_append_line(&ops, "p", "x"), -1);
    CHECK_EQ(creates, 0);
    CHECK_EQ(writes, 0);
}

int main(void)
{
    RUN(panel_lands_centred_not_shifted);
    RUN(overlay_text_origin_is_the_visible_corner_offset);
    RUN(clipping_never_leaves_the_visible_window);
    RUN(save_then_restore_round_trips_and_skip_zero_overlays);
    RUN(word_copy_matches_byte_copy);
    RUN(opaque_full_screen_flush_is_exact);
    RUN(append_creates_once_then_opens);
    RUN(odd_handle_is_a_valid_handle);
    RUN(open_failing_on_an_existing_file_never_creates);
    return TEST_RESULT;
}
