#ifndef MQ7_H
#define MQ7_H

#include <stdint.h>
#include "esp_err.h"
#include "esp_adc/adc_oneshot.h"

typedef struct {
    adc_oneshot_unit_handle_t adc_handle;
    adc_channel_t channel;
    float divider_ratio;
    uint16_t sample_count;
} mq7_config_t;

typedef struct {
    int raw;
    int mv_adc;
    float voltage_adc;
    float voltage_real;
} mq7_data_t;

esp_err_t mq7_init(const mq7_config_t *config);
esp_err_t mq7_read(mq7_data_t *out);

#endif
