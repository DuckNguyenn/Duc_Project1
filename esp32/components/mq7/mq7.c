#include "mq7.h"

#include "esp_rom_sys.h"

static mq7_config_t s_mq7;
static bool s_inited = false;

esp_err_t mq7_init(const mq7_config_t *config)
{
    if (config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    s_mq7 = *config;

    if (s_mq7.sample_count == 0) {
        s_mq7.sample_count = 32;
    }

    s_inited = true;
    return ESP_OK;
}

esp_err_t mq7_read(mq7_data_t *out)
{
    if (!s_inited || out == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    int raw_sum = 0;
    int ok_count = 0;

    for (int i = 0; i < s_mq7.sample_count; i++) {
        int raw = 0;

        esp_err_t ret = adc_oneshot_read(s_mq7.adc_handle, s_mq7.channel, &raw);

        if (ret == ESP_OK) {
            raw_sum += raw;
            ok_count++;
        }

        esp_rom_delay_us(1000);
    }

    if (ok_count == 0) {
        return ESP_FAIL;
    }

    int raw_avg = raw_sum / ok_count;
    int mv_adc = (raw_avg * 3300) / 4095;

    out->raw = raw_avg;
    out->mv_adc = mv_adc;
    out->voltage_adc = (float)mv_adc / 1000.0f;
    out->voltage_real = out->voltage_adc * s_mq7.divider_ratio;

    return ESP_OK;
}
