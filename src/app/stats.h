#ifndef T3I_STATS_H
#define T3I_STATS_H

/* Min / average / max of microsecond samples, and the elapsed time on the camera's 20-bit
 * microsecond timer (it wraps every 1,048,576 us; plat_us() in plat.h). Header-only so tests
 * can use it unchanged. */

#define TF_US_MASK 0xFFFFFu

struct tf_stat { unsigned n, min, max, sum; };

static unsigned tf_us_elapsed(unsigned t0, unsigned t1)
{
    return (t1 - t0) & TF_US_MASK;           /* correct across one wrap */
}

static void tf_stat_reset(struct tf_stat *s)
{
    s->n = s->min = s->max = s->sum = 0;
}

static void tf_stat_add(struct tf_stat *s, unsigned us)
{
    if (s->n == 0 || us < s->min) s->min = us;
    if (us > s->max) s->max = us;
    s->sum += us;                            /* 32 bits hold over an hour of samples */
    s->n++;
}

static unsigned tf_stat_avg(const struct tf_stat *s)
{
    return s->n ? s->sum / s->n : 0;
}

#endif
