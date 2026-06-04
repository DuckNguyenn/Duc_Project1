#include "led_actuator.h"

static led_actuator_config_t s_config;
static led_actuator_state_t s_state;
static bool s_inited = false;

static esp_err_t config_output_gpio(gpio_num_t gpio)
{
    gpio_config_t io_conf = {
        .pin_bit_mask = 1ULL << gpio,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };

    return gpio_config(&io_conf);
}

esp_err_t led_actuator_init(const led_actuator_config_t *config)
{
    if (config == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    s_config = *config;

    esp_err_t ret;

    ret = config_output_gpio(s_config.led_den_gpio);
    if (ret != ESP_OK) return ret;

    ret = config_output_gpio(s_config.led_quat_gpio);
    if (ret != ESP_OK) return ret;

    ret = config_output_gpio(s_config.led_hutbui_gpio);
    if (ret != ESP_OK) return ret;

    ret = config_output_gpio(s_config.led_dieuhoa_gpio);
    if (ret != ESP_OK) return ret;

    s_inited = true;

    s_state.den = false;
    s_state.quat = false;
    s_state.hutbui = false;
    s_state.dieuhoa = false;

    led_actuator_set_all(&s_state);

    return ESP_OK;
}

void led_actuator_set_den(bool on)
{
    if (!s_inited) return;

    s_state.den = on;
    gpio_set_level(s_config.led_den_gpio, on ? 1 : 0);
}

void led_actuator_set_quat(bool on)
{
    if (!s_inited) return;

    s_state.quat = on;
    gpio_set_level(s_config.led_quat_gpio, on ? 1 : 0);
}

void led_actuator_set_hutbui(bool on)
{
    if (!s_inited) return;

    s_state.hutbui = on;
    gpio_set_level(s_config.led_hutbui_gpio, on ? 1 : 0);
}

void led_actuator_set_dieuhoa(bool on)
{
    if (!s_inited) return;

    s_state.dieuhoa = on;
    gpio_set_level(s_config.led_dieuhoa_gpio, on ? 1 : 0);
}

void led_actuator_set_all(const led_actuator_state_t *state)
{
    if (!s_inited || state == NULL) {
        return;
    }

    led_actuator_set_den(state->den);
    led_actuator_set_quat(state->quat);
    led_actuator_set_hutbui(state->hutbui);
    led_actuator_set_dieuhoa(state->dieuhoa);
}

led_actuator_state_t led_actuator_get_state(void)
{
    return s_state;
}
