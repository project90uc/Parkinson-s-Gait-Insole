#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "comparison_stats.h"

static void equal(double actual, double expected)
{
    assert(fabs(actual - expected) < 1e-8);
}

int main(void)
{
    comparison_stats_t s;
    comparison_stats_reset(&s);
    assert(s.count == 0);
    comparison_stats_add(&s, 2000, 1000);
    comparison_stats_add(&s, 1000, 2000);
    assert(s.count == 2);
    equal(s.mean1_mv, 1500);
    equal(s.mean2_mv, 1500);
    equal(s.mean_diff_mv, 0);
    equal(s.mean_abs_diff_mv, 1000);
    equal(s.min_diff_mv, -1000);
    equal(s.max_diff_mv, 1000);

    comparison_stats_reset(&s);
    comparison_stats_add(&s, 500, 1500);
    assert(s.count == 1);
    equal(s.min1_mv, 500);
    equal(s.max1_mv, 500);
    equal(s.min_diff_mv, -1000);
    equal(s.max_diff_mv, -1000);

    comparison_stats_reset(&s);
    for (int i = 0; i < 10000; ++i) comparison_stats_add(&s, 1234, 1234);
    assert(s.count == 10000);
    equal(s.mean_diff_mv, 0);
    equal(s.mean_abs_diff_mv, 0);
    equal(s.min1_mv, 1234);
    equal(s.max2_mv, 1234);

    comparison_stats_reset(&s);
    double sum1 = 0, sum2 = 0, sum_abs = 0;
    for (int i = 0; i < 1000; ++i) {
        double a = (i * 37) % 3301, b = (i * 91 + 17) % 3301;
        sum1 += a; sum2 += b; sum_abs += fabs(a - b);
        comparison_stats_add(&s, a, b);
    }
    equal(s.mean1_mv, sum1 / 1000.);
    equal(s.mean2_mv, sum2 / 1000.);
    equal(s.mean_diff_mv, (sum1 - sum2) / 1000.);
    equal(s.mean_abs_diff_mv, sum_abs / 1000.);
    puts("PASS: signed/absolute means, extrema, reset, long constant and varying input");
}
