/*
 * Project90 two-FSR BENCH TEST. ESP32-C6, ESP-IDF 6.0.x, GPIO2 / GPIO3.
 * ADC voltage comparison only: no pressure calibration, gait classifier,
 * vibration control, SD logging, BLE, or full-rate recording yet.
 */
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <unistd.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "sdkconfig.h"
#include "comparison_stats.h"

#if !CONFIG_IDF_TARGET_ESP32C6
#error "This pin mapping/calibration is for ESP32-C6. Confirm hardware before porting."
#endif

static const char *TAG = "fsr_test";
static const adc_channel_t CHANNELS[2] = {ADC_CHANNEL_2, ADC_CHANNEL_3};
static adc_oneshot_unit_handle_t adc_handle;
static adc_cali_handle_t cal_handles[2];
static QueueHandle_t latest_snapshot;
static QueueHandle_t reset_requests;

typedef struct {
    comparison_stats_t stats;
    uint32_t trial;
    uint64_t sequence;
    uint32_t read_errors;
    uint32_t overruns;
    int64_t timestamp_us;
    int64_t elapsed_us;
    int64_t interval_us;
    int64_t max_interval_us;
    int64_t acquisition_us;
    double mv1, mv2;
    double raw1, raw2;
} snapshot_t;

static void init_adc(void)
{
    const adc_oneshot_unit_init_cfg_t unit_config = {
        .unit_id = ADC_UNIT_1,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&unit_config, &adc_handle));

    const adc_oneshot_chan_cfg_t channel_config = {
        .bitwidth = ADC_BITWIDTH_12,
        .atten = ADC_ATTEN_DB_12,
    };
    for (int i = 0; i < 2; ++i) {
        ESP_ERROR_CHECK(adc_oneshot_config_channel(adc_handle, CHANNELS[i],
                                                  &channel_config));
        /* C6 calibration is channel-dependent: create a handle per channel. */
        const adc_cali_curve_fitting_config_t cal_config = {
            .unit_id = ADC_UNIT_1,
            .chan = CHANNELS[i],
            .atten = ADC_ATTEN_DB_12,
            .bitwidth = ADC_BITWIDTH_12,
        };
        ESP_ERROR_CHECK(adc_cali_create_scheme_curve_fitting(&cal_config,
                                                            &cal_handles[i]));
    }
}

static esp_err_t read_pair(snapshot_t *out)
{
    int raw_sum[2] = {0};
    int mv_sum[2] = {0};
    const int64_t started_us = esp_timer_get_time();

    for (int sample = 0; sample < CONFIG_FSR_AVERAGES; ++sample) {
        for (int channel = 0; channel < 2; ++channel) {
            int raw, mv;
            esp_err_t err = adc_oneshot_read(adc_handle, CHANNELS[channel], &raw);
            if (err != ESP_OK) return err;
            err = adc_cali_raw_to_voltage(cal_handles[channel], raw, &mv);
            if (err != ESP_OK) return err;
            raw_sum[channel] += raw;
            mv_sum[channel] += mv;
        }
    }

    const int64_t ended_us = esp_timer_get_time();
    out->timestamp_us = started_us + (ended_us - started_us) / 2;
    out->acquisition_us = ended_us - started_us;
    out->raw1 = raw_sum[0] / (double)CONFIG_FSR_AVERAGES;
    out->raw2 = raw_sum[1] / (double)CONFIG_FSR_AVERAGES;
    out->mv1 = mv_sum[0] / (double)CONFIG_FSR_AVERAGES;
    out->mv2 = mv_sum[1] / (double)CONFIG_FSR_AVERAGES;
    return ESP_OK;
}

static void sample_task(void *unused)
{
    (void)unused;
    snapshot_t out = {.trial = 1};
    int64_t trial_started_us = esp_timer_get_time();
    int64_t previous_us = 0;
    const TickType_t period_ticks = pdMS_TO_TICKS(CONFIG_FSR_SAMPLE_PERIOD_MS);
    ESP_ERROR_CHECK(period_ticks > 0 ? ESP_OK : ESP_ERR_INVALID_ARG);
    TickType_t wake_tick = xTaskGetTickCount();

    while (1) {
        char request;
        if (xQueueReceive(reset_requests, &request, 0) == pdTRUE) {
            const uint32_t next_trial = out.trial + 1;
            out = (snapshot_t){.trial = next_trial};
            trial_started_us = esp_timer_get_time();
            previous_us = 0;
            wake_tick = xTaskGetTickCount();
        }

        ++out.sequence;
        const esp_err_t err = read_pair(&out);
        if (err == ESP_OK) {
            out.interval_us = previous_us ? out.timestamp_us - previous_us : 0;
            if (out.interval_us > out.max_interval_us) {
                out.max_interval_us = out.interval_us;
            }
            previous_us = out.timestamp_us;
            out.elapsed_us = out.timestamp_us - trial_started_us;
            comparison_stats_add(&out.stats, out.mv1, out.mv2);
            /* Preview queue intentionally retains only the newest snapshot.
             * All valid samples enter statistics, but this is NOT a recording
             * queue. Add a separate loss-checked SD queue for full-rate data.
             */
            xQueueOverwrite(latest_snapshot, &out);
        } else {
            ++out.read_errors;
            if (out.read_errors == 1 || out.read_errors % 50 == 0) {
                ESP_LOGW(TAG, "ADC pair discarded (%s), failures=%" PRIu32,
                         esp_err_to_name(err), out.read_errors);
            }
        }

        if (xTaskDelayUntil(&wake_tick, period_ticks) == pdFALSE) {
            ++out.overruns;
            /* Avoid a burst of catch-up reads after a delayed iteration. */
            wake_tick = xTaskGetTickCount();
        }
    }
}

static void report_task(void *unused)
{
    (void)unused;
    snapshot_t out = {0};
    int64_t next_report_us = esp_timer_get_time() + 1000000;
    int64_t last_received_us = esp_timer_get_time();
    const int flags = fcntl(STDIN_FILENO, F_GETFL);
    const int input_ready = flags >= 0 &&
        fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK) >= 0;
    if (!input_ready) {
        ESP_LOGW(TAG, "Console input unavailable: use board RESET to clear stats");
    }

    while (1) {
        if (input_ready) {
            char c;
            while (read(STDIN_FILENO, &c, 1) == 1) {
                if (c == 'r' || c == 'R') {
                    xQueueOverwrite(reset_requests, &c);
                }
            }
        }
        if (xQueueReceive(latest_snapshot, &out, 0) == pdTRUE) {
            last_received_us = esp_timer_get_time();
        }

        const int64_t now_us = esp_timer_get_time();
        if (now_us >= next_report_us) {
            if (out.stats.count == 0 || now_us - last_received_us > 2000000) {
                ESP_LOGW(TAG, "No recent valid samples; do not interpret old means");
            } else {
                printf("trial=%" PRIu32 " t_us=%" PRId64 " duration_s=%.2f "
                       "n=%" PRIu64 " attempts=%" PRIu64 " | "
                       "V1=%.3f V2=%.3f diff=%.3f | "
                       "mean_V1=%.3f mean_V2=%.3f mean_diff=%.3f "
                       "mean_abs_diff=%.3f | "
                       "V1_min=%.3f V1_max=%.3f V2_min=%.3f V2_max=%.3f "
                       "diff_min=%.3f diff_max=%.3f | "
                       "raw1=%.1f raw2=%.1f dt_us=%" PRId64 " max_dt_us=%" PRId64
                       " acquire_us=%" PRId64 " errors=%" PRIu32 " overruns=%" PRIu32 "\n",
                       out.trial, out.timestamp_us, out.elapsed_us / 1e6,
                       out.stats.count, out.sequence,
                       out.mv1 / 1000., out.mv2 / 1000., (out.mv1 - out.mv2) / 1000.,
                       out.stats.mean1_mv / 1000., out.stats.mean2_mv / 1000.,
                       out.stats.mean_diff_mv / 1000., out.stats.mean_abs_diff_mv / 1000.,
                       out.stats.min1_mv / 1000., out.stats.max1_mv / 1000.,
                       out.stats.min2_mv / 1000., out.stats.max2_mv / 1000.,
                       out.stats.min_diff_mv / 1000., out.stats.max_diff_mv / 1000.,
                       out.raw1, out.raw2, out.interval_us, out.max_interval_us,
                       out.acquisition_us, out.read_errors, out.overruns);
            }
            next_report_us = now_us + 1000000;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void app_main(void)
{
    init_adc();
    latest_snapshot = xQueueCreate(1, sizeof(snapshot_t));
    reset_requests = xQueueCreate(1, sizeof(char));
    ESP_ERROR_CHECK(latest_snapshot && reset_requests ? ESP_OK : ESP_ERR_NO_MEM);

    ESP_LOGI(TAG, "ESP32-C6 GPIO2 / GPIO3; target=%.1f Hz; averages=%d; type r to reset",
             1000. / CONFIG_FSR_SAMPLE_PERIOD_MS, CONFIG_FSR_AVERAGES);
    ESP_LOGI(TAG, "Bench voltage comparison only. Reports are 1 Hz summaries, not full recordings.");
    ESP_LOGI(TAG, "Means accumulate since trial reset. Units: volts, ADC counts, microseconds.");
    const BaseType_t sample_created = xTaskCreate(sample_task, "fsr_sample", 4096,
                                                 NULL, 5, NULL);
    ESP_ERROR_CHECK(sample_created == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
    const BaseType_t report_created = xTaskCreate(report_task, "fsr_report", 6144,
                                                 NULL, 2, NULL);
    ESP_ERROR_CHECK(report_created == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}
