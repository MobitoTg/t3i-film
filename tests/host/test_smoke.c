/* First host test: proves the harness builds, runs and counts failures. */
#include <string.h>
#include "t3i_test.h"

static void harness_counts(void)
{
    CHECK(1 + 1 == 2);
    CHECK_EQ(strlen("T3IFILM"), 7);
}

static void harness_reports_failure(void)
{
    /* Run a deliberately failing check, confirm it was counted, then undo it. */
    int before = t3i_failures;
    fprintf(stderr, "  (expected failure follows)\n");
    CHECK(0);
    int counted = (t3i_failures == before + 1);
    t3i_failures = before;
    CHECK(counted);
}

int main(void)
{
    RUN(harness_counts);
    RUN(harness_reports_failure);
    return TEST_RESULT;
}
