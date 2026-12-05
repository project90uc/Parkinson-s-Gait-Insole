idf_component_register(SRCS "sensor_comparison.c" "comparison_stats.c"
                       INCLUDE_DIRS "."
                       REQUIRES esp_adc esp_timer)
