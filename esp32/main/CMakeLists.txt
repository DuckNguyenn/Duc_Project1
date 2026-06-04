idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES
        dht
        mq7
        gp2y1010
        esp_adc
        esp_driver_gpio
        led_actuator
        wifi_conn
        mqtt
        json
)