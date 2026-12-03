/*
 * Minimal host test harness: each tests/host/test_*.c is its own program.
 * Use CHECK / CHECK_EQ inside TEST functions, run them from main() with RUN,
 * and return TEST_RESULT. Exit status 0 = all checks passed.
 */
#ifndef T3I_TEST_H
#define T3I_TEST_H

#include <stdio.h>

static int t3i_checks, t3i_failures;

#define CHECK(cond) do { \
    t3i_checks++; \
    if (!(cond)) { t3i_failures++; \
        fprintf(stderr, "  %s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); } \
} while (0)

#define CHECK_EQ(a, b) do { \
    long long t3i_a = (long long)(a), t3i_b = (long long)(b); \
    t3i_checks++; \
    if (t3i_a != t3i_b) { t3i_failures++; \
        fprintf(stderr, "  %s:%d: CHECK_EQ failed: %s == %lld, %s == %lld\n", \
                __FILE__, __LINE__, #a, t3i_a, #b, t3i_b); } \
} while (0)

#define RUN(fn) do { int t3i_before = t3i_failures; fn(); \
    printf("  %s %s\n", t3i_failures == t3i_before ? "ok  " : "FAIL", #fn); } while (0)

#define TEST_RESULT (printf("  %d checks, %d failed\n", t3i_checks, t3i_failures), t3i_failures != 0)

#endif
