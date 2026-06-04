#ifndef GP2Y1010_H
#define GP2Y1010_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"

typedef struct {
    adc_oneshot_unit_handle_t adc_handle;
    adc_channel_t channel;

    gpio_num_t led_gpio;
    bool led_active_low;

    float divider_ratio;
    float clean_air_voltage;

    uint16_t sample_count;
} gp2y1010_config_t;

typedef struct {
    int raw;
    int mv_adc;
    float voltage_adc;
    float voltage_real;
    float dust_ug_m3;
} gp2y1010_data_t;

esp_err_t gp2y1010_init(const gp2y1010_config_t *config);
esp_err_t gp2y1010_read(gp2y1010_data_t *out);

#endif
