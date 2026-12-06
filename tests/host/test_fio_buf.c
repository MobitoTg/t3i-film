/* fio_buf.h: read-ahead and write-behind against a fake card (short reads, errors, a refused flush). */
#include <stdlib.h>
#include <string.h>
#include "t3i_test.h"
#include "../../src/plat/fio_buf.h"

static unsigned char card[100000], out[100000];
static unsigned card_len, out_len, reads, writes, read_fail_at, write_fail_after, max_req;
static int short_reads;

static int rd(void *h, void *b, unsigned n)
{
    (void)h; reads++;
    if (n > max_req) max_req = n;
    unsigned pos = *(unsigned *)h;
    if (read_fail_at && pos >= read_fail_at) return -5;
    unsigned a = card_len - pos;
    if (a > n) a = n;
    if (short_reads && a > 1000) a = 1000;              /* a card may return less than asked mid-file */
    memcpy(b, card + pos, a); *(unsigned *)h += a;
    return (int)a;
}
static int wr(void *h, const void *b, unsigned n)
{
    (void)h;
    if (write_fail_after && writes >= write_fail_after) return -1;
    writes++; memcpy(out + out_len, b, n); out_len += n;
    return (int)n;
}
static const struct fb_ops ops = { rd, wr };

static void reset(void) { reads = writes = out_len = read_fail_at = write_fail_after = max_req = 0; short_reads = 0; card_len = 70001; }

static void small_reads_come_from_big_ones(void)
{
    reset();
    static unsigned char big[16384 * 4]; struct fb f; unsigned pos = 0; fb_init(&f, big, sizeof big);
    unsigned total = 0; int n; static unsigned char chunk[5000];
    while ((n = fb_read(&ops, &pos, &f, chunk, sizeof chunk)) > 0) { CHECK(!memcmp(chunk, card + total, (size_t)n)); total += (unsigned)n; }
    CHECK_EQ(n, 0); CHECK_EQ(total, card_len);
    CHECK_EQ(reads, 70001 / 65536 + 1 + 1);              /* two data reads and the one that finds the end */
    CHECK_EQ(max_req, sizeof big);
    CHECK_EQ(fb_read(&ops, &pos, &f, chunk, 10), 0);     /* the end stays the end, without asking the card again */
    CHECK_EQ(reads, 3);
}

static void short_reads_from_the_card_are_fine(void)
{
    reset(); short_reads = 1;
    static unsigned char big[8192]; struct fb f; unsigned pos = 0; fb_init(&f, big, sizeof big);
    static unsigned char chunk[3000]; unsigned total = 0; int n;
    while ((n = fb_read(&ops, &pos, &f, chunk, sizeof chunk)) > 0) { CHECK(!memcmp(chunk, card + total, (size_t)n)); total += (unsigned)n; }
    CHECK_EQ(total, card_len);
}

static void a_read_error_is_reported_when_nothing_was_read_else_the_data_first(void)
{
    reset(); read_fail_at = 20000;
    static unsigned char big[8192]; struct fb f; unsigned pos = 0; fb_init(&f, big, sizeof big);
    static unsigned char chunk[4096]; int n, got = 0, err = 0;
    for (int i = 0; i < 20; i++) { n = fb_read(&ops, &pos, &f, chunk, sizeof chunk); if (n < 0) { err = n; break; } got += n; }
    CHECK_EQ(err, -5);
    CHECK(got >= 20000 - 8192 && got <= 24576);          /* everything the card delivered before failing was handed out */
}

static void small_writes_leave_in_big_ones_and_are_complete(void)
{
    reset();
    static unsigned char big[16384 * 2]; struct fb f; fb_init(&f, big, sizeof big);
    for (unsigned i = 0; i < card_len; i++) card[i] = (unsigned char)(i * 7 + 3);
    unsigned pos = 0, c;
    while (pos < card_len) { c = card_len - pos < 3000 ? card_len - pos : 3000; CHECK_EQ(fb_write(&ops, NULL, &f, card + pos, c), (int)c); pos += c; }
    CHECK(writes < card_len / 30000 + 1);                /* only full buffers so far */
    CHECK_EQ(fb_flush(&ops, NULL, &f), 0);
    CHECK_EQ(out_len, card_len); CHECK(!memcmp(out, card, card_len));
    CHECK_EQ(fb_flush(&ops, NULL, &f), 0);               /* flushing again writes nothing more */
    CHECK_EQ(out_len, card_len);
}

static void a_refused_write_fails_this_call_or_the_flush_and_stays_failed(void)
{
    reset(); write_fail_after = 1;                       /* the first big write works, the second does not */
    static unsigned char big[10000]; struct fb f; fb_init(&f, big, sizeof big);
    static unsigned char chunk[3000]; int bad = 0;
    for (int i = 0; i < 12 && !bad; i++) bad = fb_write(&ops, NULL, &f, chunk, sizeof chunk) != (int)sizeof chunk;
    CHECK(bad);
    CHECK_EQ(fb_write(&ops, NULL, &f, chunk, 1), -1);
    CHECK_EQ(fb_flush(&ops, NULL, &f), -1);
    reset(); write_fail_after = 1;                       /* the refusal hits only the final flush */
    fb_init(&f, big, sizeof big);
    CHECK_EQ(fb_write(&ops, NULL, &f, chunk, sizeof chunk), (int)sizeof chunk);
    CHECK_EQ(fb_flush(&ops, NULL, &f), 0);               /* first write is allowed */
    CHECK_EQ(fb_write(&ops, NULL, &f, chunk, sizeof chunk), (int)sizeof chunk);
    CHECK_EQ(fb_flush(&ops, NULL, &f), -1);
}

int main(void)
{
    RUN(small_reads_come_from_big_ones);
    RUN(short_reads_from_the_card_are_fine);
    RUN(a_read_error_is_reported_when_nothing_was_read_else_the_data_first);
    RUN(small_writes_leave_in_big_ones_and_are_complete);
    RUN(a_refused_write_fails_this_call_or_the_flush_and_stays_failed);
    return TEST_RESULT;
}
