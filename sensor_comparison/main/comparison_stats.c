#include "comparison_stats.h"

#include <math.h>

void comparison_stats_reset(comparison_stats_t *stats) /*function*/
{
    *stats = (comparison_stats_t){0};
}

void comparison_stats_add(comparison_stats_t *stats, double mv1, double mv2)
{
    const double diff = mv1 - mv2;
    if (stats->count == 0) {
        stats->min1_mv = stats->max1_mv = mv1;
        stats->min2_mv = stats->max2_mv = mv2;
        stats->min_diff_mv = stats->max_diff_mv = diff;
    } else {
        if (mv1 < stats->min1_mv) stats->min1_mv = mv1;
        if (mv1 > stats->max1_mv) stats->max1_mv = mv1;
        if (mv2 < stats->min2_mv) stats->min2_mv = mv2;
        if (mv2 > stats->max2_mv) stats->max2_mv = mv2;
        if (diff < stats->min_diff_mv) stats->min_diff_mv = diff;
        if (diff > stats->max_diff_mv) stats->max_diff_mv = diff;
    }

    const double n = (double)++stats->count;
    stats->mean1_mv += (mv1 - stats->mean1_mv) / n;
    stats->mean2_mv += (mv2 - stats->mean2_mv) / n;
    stats->mean_diff_mv += (diff - stats->mean_diff_mv) / n;
    stats->mean_abs_diff_mv += (fabs(diff) - stats->mean_abs_diff_mv) / n;
}
