#include "gp2y1010.h"

#include "esp_rom_sys.h"

#define GP2Y_V_PER_UG_M3        0.005f

static gp2y1010_config_t s_gp2y;
static bool s_inited = false;

static void gp2y_led_on(void)
{
    gpio_set_level(s_gp2y.led_gpio, s_gp2y.led_active_low ? 0 : 1);
}

static void gp2y_led_off(void)
{
    gpio_set_level(s_gp2y.led_gpio, s_gp2y.led_active_low ? 1 : 0);
}

esp_err_t gp2y1010_init(const gp2y1010_config_t *config)
{
    if (config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    s_gp2y = *config;

    if (s_gp2y.sample_count == 0) {
        s_gp2y.sample_count = 10;
    }

    gpio_config_t io_conf = {
        .pin_bit_mask = 1ULL << s_gp2y.led_gpio,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };

    esp_err_t ret = gpio_config(&io_conf);
    if (ret != ESP_OK) {
        return ret;
    }

    gp2y_led_off();

    s_inited = true;
    return ESP_OK;
}

esp_err_t gp2y1010_read(gp2y1010_data_t *out)
{
    if (!s_inited || out == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    int raw_sum = 0;
    int ok_count = 0;

    for (int i = 0; i < s_gp2y.sample_count; i++) {
        int raw = 0;

        gp2y_led_on();

        /*
         * GP2Y1010 timing:
         * LED ON -> wait 280us -> read ADC -> LED OFF.
         */
        esp_rom_delay_us(280);

        esp_err_t ret = adc_oneshot_read(s_gp2y.adc_handle, s_gp2y.channel, &raw);

        esp_rom_delay_us(40);
        gp2y_led_off();

        if (ret == ESP_OK) {
            raw_sum += raw;
            ok_count++;
        }

        /*
         * Tổng chu kỳ khoảng 10ms.
         */
        esp_rom_delay_us(9680);
    }

    if (ok_count == 0) {
        return ESP_FAIL;
    }

    int raw_avg = raw_sum / ok_count;
    int mv_adc = (raw_avg * 3300) / 4095;

    out->raw = raw_avg;
    out->mv_adc = mv_adc;
    out->voltage_adc = (float)mv_adc / 1000.0f;
    out->voltage_real = out->voltage_adc * s_gp2y.divider_ratio;

    float dust = (out->voltage_real - s_gp2y.clean_air_voltage) / GP2Y_V_PER_UG_M3;

    if (dust < 0.0f) {
        dust = 0.0f;
    }

    out->dust_ug_m3 = dust;

    return ESP_OK;
}
