#ifndef WIFI_CONN_H
#define WIFI_CONN_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Khởi tạo NVS Flash và tiến hành quét, kết nối Wi-Fi STA
 */
void wifi_conn_init(void);

#ifdef __cplusplus
}
#endif

#endif // WIFI_CONN_H