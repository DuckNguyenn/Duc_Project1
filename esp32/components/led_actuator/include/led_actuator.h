#ifndef LED_ACTUATOR_H
#define LED_ACTUATOR_H

#include <stdbool.h>
#include "esp_err.h"
#include "driver/gpio.h"

typedef struct {
    gpio_num_t led_den_gpio;
    gpio_num_t led_quat_gpio;
    gpio_num_t led_hutbui_gpio;
    gpio_num_t led_dieuhoa_gpio;
} led_actuator_config_t;

typedef struct {
    bool den;
    bool quat;
    bool hutbui;
    bool dieuhoa;
} led_actuator_state_t;

esp_err_t led_actuator_init(const led_actuator_config_t *config);
void led_actuator_set_den(bool on);
void led_actuator_set_quat(bool on);
void led_actuator_set_hutbui(bool on);
void led_actuator_set_dieuhoa(bool on);
void led_actuator_set_all(const led_actuator_state_t *state);
led_actuator_state_t led_actuator_get_state(void);

#endif
