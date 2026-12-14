#ifndef UART_DRIVER_H
#define UART_DRIVER_H

#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

// UART初始化
esp_err_t fp_uart_init(void);

// UART发送
int fp_uart_send(
    const uint8_t *data,
    size_t len
);

// UART接收
int fp_uart_receive(
    uint8_t *data,
    size_t len,
    uint32_t timeout_ms
);

// 清空接收缓冲区
esp_err_t fp_uart_flush(void);

#endif