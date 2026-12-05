#ifndef COMPARISON_STATS_H
#define COMPARISON_STATS_H

#include <stdint.h>

typedef struct {
    uint64_t count;
    double mean1_mv;
    double mean2_mv;
    double mean_diff_mv;
    double mean_abs_diff_mv;
    double min1_mv, max1_mv;
    double min2_mv, max2_mv;
    double min_diff_mv, max_diff_mv;
} comparison_stats_t;

void comparison_stats_reset(comparison_stats_t *stats);
void comparison_stats_add(comparison_stats_t *stats, double mv1, double mv2);

#endif
