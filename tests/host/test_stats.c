/* Stats helper and the wrap-safe microsecond difference. */
#include "t3i_test.h"
#include "../../src/app/stats.h"

static void min_avg_max(void)
{
    struct tf_stat s;
    tf_stat_reset(&s);
    CHECK_EQ(tf_stat_avg(&s), 0u);                           /* no samples: no division by zero */
    tf_stat_add(&s, 300); tf_stat_add(&s, 100); tf_stat_add(&s, 200);
    CHECK_EQ(s.n, 3u); CHECK_EQ(s.min, 100u); CHECK_EQ(s.max, 300u); CHECK_EQ(tf_stat_avg(&s), 200u);
    tf_stat_reset(&s);
    tf_stat_add(&s, 0);
    CHECK_EQ(s.min, 0u); CHECK_EQ(s.max, 0u);                /* a zero sample is a sample */
    tf_stat_add(&s, 5);
    CHECK_EQ(s.min, 0u); CHECK_EQ(s.max, 5u); CHECK_EQ(tf_stat_avg(&s), 2u);
}

static void elapsed_survives_the_20_bit_wrap(void)
{
    CHECK_EQ(tf_us_elapsed(100, 350), 250u);
    CHECK_EQ(tf_us_elapsed(1048576 - 10, 40), 50u);          /* timer wrapped between the reads */
    CHECK_EQ(tf_us_elapsed(7, 7), 0u);
}

int main(void)
{
    RUN(min_avg_max);
    RUN(elapsed_survives_the_20_bit_wrap);
    return TEST_RESULT;
}
