#include <stdio.h>
#include <stdbool.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"

// Hệ thống thư viện MQTT & JSON
#include "mqtt_client.h"
#include "esp_crt_bundle.h"
#include "cJSON.h"

// Các thành phần driver thiết bị của bạn
#include "dht.h"
#include "mq7.h"
#include "gp2y1010.h"
#include "led_actuator.h"
#include "wifi_conn.h"

static const char *TAG = "MAIN";

/* ===================== PIN CONFIG (ĐỒNG BỘ 100% SƠ ĐỒ KICAD) ===================== */
#define DHT11_GPIO              GPIO_NUM_27
#define MQ7_ADC_CHANNEL         ADC_CHANNEL_7   /* GPIO35 = MQ7_A0 */
#define GP2Y_ADC_CHANNEL        ADC_CHANNEL_4   /* GPIO32 = GP2Y_A0 */
#define GP2Y_LED_GPIO           GPIO_NUM_4      /* GP2Y_LED điều khiển xung bụi */

// Thứ tự chân vật lý điều khiển đèn LED
#define LED_HUMID_GPIO          GPIO_NUM_16     /* LED D4 - Cảnh báo Độ Ẩm */
#define LED_TEMP_GPIO           GPIO_NUM_17     /* LED D3 - Cảnh báo Nhiệt độ */
#define LED_DUST_GPIO           GPIO_NUM_18     /* LED D2 - Cảnh báo Bụi PM2.5 */
#define LED_CO_GPIO             GPIO_NUM_19     /* LED D1 - Cảnh báo khí CO */

/* ===================== SENSOR CONFIG ===================== */
#define MQ7_DIVIDER_RATIO       2.0f
#define GP2Y_DIVIDER_RATIO      2.0f
#define GP2Y_CLEAN_AIR_VOLTAGE  0.1f            /* GIỮ NGUYÊN: Mức áp chạy chuẩn cảm biến bụi của bạn */
#define MQ7_SAMPLE_COUNT        32
#define GP2Y_SAMPLE_COUNT       10
#define MAIN_LOOP_DELAY_MS      2000

/* ===================== GLOBAL STATE & THRESHOLDS ===================== */
static adc_oneshot_unit_handle_t adc1_handle;
static esp_mqtt_client_handle_t mqtt_client = NULL;
static bool mqtt_connected = false;

// ĐÃ SẮP XẾP THỨ TỰ: Các cờ trạng thái logic nhị phân bật/tắt đèn
static bool led_humid_on = false;
static bool led_temp_on  = false;
static bool led_dust_on  = false;
static bool led_co_on    = false;

// ĐÃ SẮP XẾP THỨ TỰ: Bộ biến ngưỡng động nhận từ giao diện Web xuống
static float threshold_humid_on  = 80.0f; // Bật đèn khi độ ẩm >= 80%
static float threshold_humid_off = 75.0f; // Tắt đèn khi độ ẩm <= 75%
static float threshold_temp_on   = 32.0f;
static float threshold_temp_off  = 30.0f;
static float threshold_dust_on   = 50.0f;
static float threshold_dust_off  = 35.0f;

// ĐÃ ĐỔI SANG ĐƠN VỊ PPM: Lưu trực tiếp giá trị ppm làm chuẩn so sánh
static float threshold_mq7_warn  = 50.0f;  // Ngưỡng cảnh báo mặc định ban đầu (50 ppm)
static float threshold_mq7_safe  = 35.0f;  // Ngưỡng an toàn mặc định ban đầu (35 ppm)

/* ===================== ADC INIT ===================== */
static void adc_init(void)
{
    adc_oneshot_unit_init_cfg_t init_config = {
        .unit_id = ADC_UNIT_1,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&init_config, &adc1_handle));

    adc_oneshot_chan_cfg_t chan_config = {
        .bitwidth = ADC_BITWIDTH_12,
        .atten = ADC_ATTEN_DB_12,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc1_handle, MQ7_ADC_CHANNEL, &chan_config));
    ESP_ERROR_CHECK(adc_oneshot_config_channel(adc1_handle, GP2Y_ADC_CHANNEL, &chan_config));
}

/* ===================== MODULE INIT ===================== */
static void sensors_init(void)
{
    mq7_config_t mq7_cfg = {
        .adc_handle = adc1_handle,
        .channel = MQ7_ADC_CHANNEL,
        .divider_ratio = MQ7_DIVIDER_RATIO,
        .sample_count = MQ7_SAMPLE_COUNT,
    };
    ESP_ERROR_CHECK(mq7_init(&mq7_cfg));

    gp2y1010_config_t gp2y_cfg = {
        .adc_handle = adc1_handle,
        .channel = GP2Y_ADC_CHANNEL,
        .led_gpio = GP2Y_LED_GPIO,
        .led_active_low = true,
        .divider_ratio = GP2Y_DIVIDER_RATIO,
        .clean_air_voltage = GP2Y_CLEAN_AIR_VOLTAGE,
        .sample_count = GP2Y_SAMPLE_COUNT,
    };
    ESP_ERROR_CHECK(gp2y1010_init(&gp2y_cfg));
}

static void actuator_init(void)
{
    // Ánh xạ 4 chân LED vật lý từ sơ đồ mạch nguyên lý KiCad của bạn
    led_actuator_config_t led_cfg = {
        .led_den_gpio     = LED_HUMID_GPIO, // GPIO16 -> Đèn Độ ẩm D4
        .led_quat_gpio    = LED_TEMP_GPIO,  // GPIO17 -> Đèn Nhiệt độ D3
        .led_hutbui_gpio  = LED_DUST_GPIO,  // GPIO18 -> Đèn Bụi D2
        .led_dieuhoa_gpio = LED_CO_GPIO,    // GPIO19 -> Đèn Khí CO D1
    };
    ESP_ERROR_CHECK(led_actuator_init(&led_cfg));
}

/* ===================== CONTROL LOGIC (ĐÃ ĐỔI SANG THAM SỐ CO_PPM) ===================== */
static void update_actuator(float temp_c, float humid_f, bool dht_ok, float co_ppm, bool mq7_ok, float dust_ug_m3, bool gp2y_ok)
{
    // 1. Kiểm tra kích hoạt Đèn cảnh báo lỗi Độ ẩm (LED D4)
    if (dht_ok) {
        if (!led_humid_on && humid_f >= threshold_humid_on) {
            led_humid_on = true;
        } else if (led_humid_on && humid_f <= threshold_humid_off) {
            led_humid_on = false;
        }
    } else {
        led_humid_on = false;
    }

    // 2. Kiểm tra kích hoạt Đèn cảnh báo lỗi Nhiệt độ (LED D3)
    if (dht_ok) {
        if (!led_temp_on && temp_c >= threshold_temp_on) {
            led_temp_on = true;
        } else if (led_temp_on && temp_c <= threshold_temp_off) {
            led_temp_on = false;
        }
    } else {
        led_temp_on = false;
    }

    // 3. Kiểm tra kích hoạt Đèn cảnh báo ô nhiễm Bụi PM2.5 (LED D2)
    if (gp2y_ok) {
        if (!led_dust_on && dust_ug_m3 >= threshold_dust_on) {
            led_dust_on = true;
        } else if (led_dust_on && dust_ug_m3 <= threshold_dust_off) {
            led_dust_on = false;
        }
    } else {
        led_dust_on = false;
    }

    // 4. Kiểm tra kích hoạt Đèn cảnh báo độc hại khí CO (ĐÃ ĐỔI: ppm so sánh trực tiếp ppm)
    if (mq7_ok) {
        if (!led_co_on && co_ppm >= threshold_mq7_warn) {
            led_co_on = true;
        } else if (led_co_on && co_ppm <= threshold_mq7_safe) {
            led_co_on = false;
        }
    } else {
        led_co_on = false;
    }

    // Xuất lệnh điện áp điều khiển đồng loạt 4 chân LED vật lý trên mạch thật
    led_actuator_state_t state = {
        .den     = led_humid_on, // GPIO16
        .quat    = led_temp_on,  // GPIO17
        .hutbui  = led_dust_on,  // GPIO18
        .dieuhoa = led_co_on,    // GPIO19
    };
    led_actuator_set_all(&state);
}

/* ===================== MQTT EVENT HANDLER ===================== */
static void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = event_data;
    esp_mqtt_client_handle_t client = event->client;

    switch ((esp_mqtt_event_id_t)event_id) {
        case MQTT_EVENT_CONNECTED:
            ESP_LOGI(TAG, "MQTTS connected thành công tới HiveMQ Cloud!");
            mqtt_connected = true;
            esp_mqtt_client_subscribe(client, "threshold", 0);
            break;

        case MQTT_EVENT_DISCONNECTED:
            mqtt_connected = false;
            break;

        case MQTT_EVENT_DATA: {
            char *json_data = malloc(event->data_len + 1);
            memcpy(json_data, event->data, event->data_len);
            json_data[event->data_len] = '\0';

            cJSON *root = cJSON_Parse(json_data);
            if (root != NULL) {
                if (strncmp(event->topic, "threshold", event->topic_len) == 0) {
                    // ĐÃ SẮP XẾP THỨ TỰ: Nhận đối tượng JSON tuần tự từ mạng
                    cJSON *h_on = cJSON_GetObjectItem(root, "humid_on");
                    cJSON *h_off = cJSON_GetObjectItem(root, "humid_off");
                    cJSON *t_on = cJSON_GetObjectItem(root, "temp_on");
                    cJSON *t_off = cJSON_GetObjectItem(root, "temp_off");
                    cJSON *d_on = cJSON_GetObjectItem(root, "dust_on");
                    cJSON *d_off = cJSON_GetObjectItem(root, "dust_off");
                    cJSON *c_on = cJSON_GetObjectItem(root, "co_on");
                    cJSON *c_off = cJSON_GetObjectItem(root, "co_off");

                    if (h_on)  threshold_humid_on  = h_on->valuedouble;
                    if (h_off) threshold_humid_off = h_off->valuedouble;
                    if (t_on)  threshold_temp_on   = t_on->valuedouble;
                    if (t_off) threshold_temp_off  = t_off->valuedouble;
                    if (d_on)  threshold_dust_on   = d_on->valuedouble;
                    if (d_off) threshold_dust_off  = d_off->valuedouble;
                    
                    // ĐÃ SỬA: Nhận trực tiếp đơn vị ppm từ Web xuống mà không cần chia dải số phức tạp nữa
                    if (c_on)  threshold_mq7_warn  = c_on->valuedouble;
                    if (c_off) threshold_mq7_safe  = c_off->valuedouble;

                    ESP_LOGI(TAG, "Đã đồng bộ bộ thông số ngưỡng an toàn mới từ Web!");
                }
                cJSON_Delete(root);
            }
            free(json_data);
            break;
        }
        default:
            break;
    }
}

static void mqtt_app_start(void)
{
    esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.uri = "mqtts://2cc5d38b50db4a268312b237dad26bf5.s1.eu.hivemq.cloud:8883",
        .broker.verification.crt_bundle_attach = esp_crt_bundle_attach,
        .credentials.username = "ducnguyen",
        .credentials.authentication.password = "Ducnguyen281005",
    };

    mqtt_client = esp_mqtt_client_init(&mqtt_cfg);
    esp_mqtt_client_register_event(mqtt_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_mqtt_client_start(mqtt_client);
}

/* ===================== LOGGING & MQTT PUBLISH (ĐỒNG BỘ ĐƠN VỊ PPM) ===================== */
static void process_and_publish_data(float temperature, float humidity, bool dht_ok,
                                     float co_ppm, bool mq7_ok,
                                     float dust_val, bool gp2y_ok)
{
    char t_str[16] = "ERR", h_str[16] = "ERR", co_str[16] = "ERR", dust_str[16] = "ERR";
    if (dht_ok)  { snprintf(t_str, sizeof(t_str), "%.1f C", temperature); snprintf(h_str, sizeof(h_str), "%.1f %%", humidity); }
    // ĐÃ SỬA: Log định dạng in ra Terminal hiển thị chuẩn nhãn ppm thay vì Volt
    if (mq7_ok)  { snprintf(co_str, sizeof(co_str), "%.1f ppm", co_ppm); }
    if (gp2y_ok) { snprintf(dust_str, sizeof(dust_str), "%.1f ug/m3", dust_val); }

    // Log hiển thị rõ ràng logic bật tắt nhị phân của cả 4 đèn chỉ thị phần cứng
    ESP_LOGI(TAG, "T=%s | H=%s | MQ7=%s | GP2Y_Raw=%s | HARDWARE-LED [Humid=%d Temp=%d Dust=%d CO=%d]",
             t_str, h_str, co_str, dust_str,
             led_humid_on, led_temp_on, led_dust_on, led_co_on);

    if (mqtt_connected && mqtt_client != NULL) {
        if (dht_ok || mq7_ok || gp2y_ok) {
            cJSON *sensor_root = cJSON_CreateObject();
            // ĐÃ SẮP XẾP THỨ TỰ: Đẩy payload cảm biến lên Firebase theo cấu trúc tuần tự trực quan
            if (dht_ok) {
                cJSON_AddNumberToObject(sensor_root, "humidity", humidity);
                cJSON_AddNumberToObject(sensor_root, "temperature", temperature);
            }
            if (gp2y_ok) cJSON_AddNumberToObject(sensor_root, "dust", dust_val);
            // ĐÃ SỬA: Đẩy dữ liệu co_ppm thực tế lên Cloud thay vì điện áp Volt cũ để khớp giao diện Web
            if (mq7_ok)  cJSON_AddNumberToObject(sensor_root, "co", co_ppm);
            
            char *sensor_str = cJSON_PrintUnformatted(sensor_root);
            esp_mqtt_client_publish(mqtt_client, "sensor", sensor_str, 0, 1, 0);
            cJSON_Delete(sensor_root);
            free(sensor_str);
        }

        // ĐÃ SẮP XẾP THỨ TỰ: Đồng bộ hóa hoàn toàn Key JSON theo cụm từ khóa chuẩn hóa trên Web
        cJSON *state_root = cJSON_CreateObject();
        cJSON_AddNumberToObject(state_root, "humid_led", led_humid_on ? 1 : 0); // Đèn Độ ẩm D4
        cJSON_AddNumberToObject(state_root, "temp_led",  led_temp_on  ? 1 : 0); // Đèn Nhiệt độ D3
        cJSON_AddNumberToObject(state_root, "dust_led",  led_dust_on  ? 1 : 0); // Đèn Bụi PM2.5 D2
        cJSON_AddNumberToObject(state_root, "co_led",    led_co_on    ? 1 : 0); // Đèn Khí CO D1
        
        char *state_str = cJSON_PrintUnformatted(state_root);
        
        // Đẩy lên topic "state" qua MQTT để Gateway/Firebase cập nhật giao diện
        esp_mqtt_client_publish(mqtt_client, "state", state_str, 0, 1, 0);
        cJSON_Delete(state_root);
        free(state_str);
    }
}

/* ===================== APP MAIN ===================== */
void app_main(void)
{
    ESP_LOGI(TAG, "Khởi chạy hệ thống giám sát không khí...");

    wifi_conn_init();
    mqtt_app_start();
    adc_init();
    actuator_init();
    sensors_init();

    while (1) {
        float temperature = 0.0f;
        float humidity = 0.0f;
        mq7_data_t mq7 = {0};
        gp2y1010_data_t gp2y = {0};

        esp_err_t dht_ret = dht_read_float_data(DHT_TYPE_DHT11, DHT11_GPIO, &humidity, &temperature);
        esp_err_t mq7_ret = mq7_read(&mq7);
        esp_err_t gp2y_ret = gp2y1010_read(&gp2y);

        bool dht_ok  = (dht_ret == ESP_OK);
        bool mq7_ok  = (mq7_ret == ESP_OK);
        bool gp2y_ok = (gp2y_ret == ESP_OK);

        if (!dht_ok)  ESP_LOGW(TAG, "DHT11 read failed: %s", esp_err_to_name(dht_ret));
        if (!mq7_ok)  ESP_LOGW(TAG, "MQ7 read failed: %s", esp_err_to_name(mq7_ret));
        if (!gp2y_ok) ESP_LOGW(TAG, "GP2Y1010 read failed: %s", esp_err_to_name(gp2y_ret));

        // ĐÃ THÊM: Tính toán quy đổi trực tiếp từ Volt sang ppm trước khi đưa vào logic xử lý công việc
        float co_ppm = 0.0f;
        if (mq7_ok) {
            co_ppm = mq7.voltage_real * 35.0f; // Quy đổi tuyến tính từ tỉ lệ Web: 2.0V ứng với ~70ppm (tức là hệ số * 35)
        }

        // GIỮ NGUYÊN HOÀN TOÀN LOGIC CODE: Chỉ thay thế tham số mq7.voltage_real bằng biến co_ppm đã quy đổi đơn vị
        update_actuator(temperature, humidity, dht_ok, co_ppm, mq7_ok, gp2y.dust_ug_m3, gp2y_ok);
        process_and_publish_data(temperature, humidity, dht_ok, co_ppm, mq7_ok, gp2y.dust_ug_m3, gp2y_ok);

        vTaskDelay(pdMS_TO_TICKS(MAIN_LOOP_DELAY_MS));
    }
}