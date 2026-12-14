#ifndef WIFI_SERVICE_H
#define WIFI_SERVICE_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include "esp_err.h"

// 初始化Wi-Fi服务
esp_err_t wifi_service_init(void);

// 判断是否已经获取IP
bool wifi_service_is_connected(void);

// 等待网络连接成功
bool wifi_service_wait_connected(
    uint32_t timeout_ms
);

// 获取本机IP地址
esp_err_t wifi_service_get_ip(
    char *buffer,
    size_t buffer_size
);

// 获取Wi-Fi信号强度
esp_err_t wifi_service_get_rssi(
    int *rssi
);

#endif