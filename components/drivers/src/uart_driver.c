#include "uart_driver.h"
#include "board_config.h"

#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "esp_log.h"

static const char *TAG = "UART_DRIVER";

esp_err_t fp_uart_init(void)
{
    uart_config_t config = {
        .baud_rate = FP_UART_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT
    };

    esp_err_t ret;

    // 配置UART参数
    ret = uart_param_config(
        FP_UART_PORT,
        &config
    );

    if (ret != ESP_OK)
        return ret;

    // 配置UART引脚
    ret = uart_set_pin(
        FP_UART_PORT,
        FP_UART_TX,
        FP_UART_RX,
        UART_PIN_NO_CHANGE,
        UART_PIN_NO_CHANGE
    );

    if (ret != ESP_OK)
        return ret;

    // 安装UART驱动
    ret = uart_driver_install(
        FP_UART_PORT,
        FP_UART_RX_BUF,
        0,
        0,
        NULL,
        0
    );

    if (ret != ESP_OK)
        return ret;

    ESP_LOGI(TAG, "UART initialized");

    return ESP_OK;
}

int fp_uart_send(
    const uint8_t *data,
    size_t len)
{
    if (data == NULL || len == 0)
        return -1;

    return uart_write_bytes(
        FP_UART_PORT,
        (const char *)data,
        len
    );
}

int fp_uart_receive(
    uint8_t *data,
    size_t len,
    uint32_t timeout_ms)
{
    if (data == NULL || len == 0)
        return -1;

    TickType_t ticks = pdMS_TO_TICKS(timeout_ms);

    if (timeout_ms > 0 && ticks == 0)
        ticks = 1;

    return uart_read_bytes(
        FP_UART_PORT,
        data,
        len,
        ticks
    );
}

esp_err_t fp_uart_flush(void)
{
    return uart_flush_input(FP_UART_PORT);
}