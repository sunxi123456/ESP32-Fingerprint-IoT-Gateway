#include "zw111_protocol.h"
#include "uart_driver.h"

#include <stdbool.h>
#include <string.h>

#include "esp_timer.h"
#include "esp_log.h"

static const char *TAG = "ZW111_PROTOCOL";

// ==================== 校验和计算 ====================

static uint16_t calculate_checksum(
    const uint8_t *data,
    size_t len)
{
    uint16_t checksum = 0;

    for (size_t i = 0; i < len; i++)
    {
        checksum += data[i];
    }

    return checksum;
}

// ==================== 发送指令 ====================

int zw111_send_cmd(
    uint8_t cmd,
    const uint8_t *params,
    uint16_t param_len)
{
    uint8_t packet[ZW111_PACKET_MAX];

    // 参数合法性检查
    if (param_len > ZW111_PACKET_MAX - 12)
        return ZW111_ERR_PARAM;

    if (param_len > 0 && params == NULL)
        return ZW111_ERR_PARAM;

    uint16_t length = param_len + 3;

    // 包头
    packet[0] = 0xEF;
    packet[1] = 0x01;

    // 设备地址
    packet[2] = 0xFF;
    packet[3] = 0xFF;
    packet[4] = 0xFF;
    packet[5] = 0xFF;

    // 命令包标识
    packet[6] = ZW111_CMD_PACKET;

    // 包长度
    packet[7] = length >> 8;
    packet[8] = length & 0xFF;

    // 指令码
    packet[9] = cmd;

    // 指令参数
    if (param_len > 0)
    {
        memcpy(&packet[10], params, param_len);
    }

    // 计算校验和
    uint16_t checksum = calculate_checksum(
        &packet[6],
        param_len + 4
    );

    packet[10 + param_len] = checksum >> 8;
    packet[11 + param_len] = checksum & 0xFF;

    size_t total_len = param_len + 12;

    // 打印发送的数据包
    ESP_LOGI(TAG, "Send command: 0x%02X", cmd);

    ESP_LOG_BUFFER_HEX(TAG, packet, total_len);

    // 清除旧的接收数据
    if (fp_uart_flush() != ESP_OK)
        return ZW111_ERR_SEND;

    // 调用驱动层发送
    int sent = fp_uart_send(packet, total_len);

    if (sent != (int)total_len)
        return ZW111_ERR_SEND;

    return 0;
}

// ==================== 定长数据接收 ====================

static bool read_exact(
    uint8_t *data,
    size_t len,
    int64_t deadline)
{
    size_t received = 0;

    while (received < len)
    {
        int64_t remain =
            deadline - esp_timer_get_time();

        if (remain <= 0)
            return false;

        uint32_t timeout_ms =
            (uint32_t)((remain + 999) / 1000);

        int n = fp_uart_receive(
            data + received,
            len - received,
            timeout_ms
        );

        if (n < 0)
            return false;

        received += n;
    }

    return true;
}

// ==================== 接收并解析应答 ====================

int zw111_recv_response(
    zw111_response_t *response,
    uint32_t timeout_ms)
{
    if (response == NULL)
        return ZW111_ERR_PARAM;

    memset(response, 0, sizeof(*response));

    uint8_t packet[ZW111_PACKET_MAX];

    int64_t deadline =
        esp_timer_get_time()
        + (int64_t)timeout_ms * 1000;

    uint8_t byte;
    bool found_ef = false;

    // 1. 寻找包头 EF 01
    while (1)
    {
        if (!read_exact(&byte, 1, deadline))
            return ZW111_ERR_TIMEOUT;

        if (found_ef && byte == 0x01)
        {
            packet[0] = 0xEF;
            packet[1] = 0x01;
            break;
        }

        found_ef = (byte == 0xEF);
    }

    // 2. 接收地址、包标识和长度
    if (!read_exact(&packet[2], 7, deadline))
        return ZW111_ERR_TIMEOUT;

    uint16_t length =
        ((uint16_t)packet[7] << 8)
        | packet[8];

    // 3. 检查长度是否合法
    if (length < 3 ||
        length > ZW111_PACKET_MAX - 9)
    {
        ESP_LOGE(TAG, "Invalid packet length");

        return ZW111_ERR_PACKET;
    }

    // 4. 接收剩余数据
    if (!read_exact(&packet[9], length, deadline))
        return ZW111_ERR_TIMEOUT;

    size_t total_len = length + 9;

    ESP_LOG_BUFFER_HEX(TAG, packet, total_len);

    // 5. 检查设备地址
    if (packet[2] != 0xFF ||
        packet[3] != 0xFF ||
        packet[4] != 0xFF ||
        packet[5] != 0xFF)
    {
        ESP_LOGE(TAG, "Invalid device address");

        return ZW111_ERR_PACKET;
    }

    // 6. 检查包类型
    if (packet[6] != ZW111_ACK_PACKET)
    {
        ESP_LOGE(TAG, "Invalid packet type");

        return ZW111_ERR_PACKET;
    }

    // 7. 计算校验和
    uint16_t checksum = calculate_checksum(
        &packet[6],
        total_len - 8
    );

    uint16_t received_checksum =
        ((uint16_t)packet[total_len - 2] << 8)
        | packet[total_len - 1];

    if (checksum != received_checksum)
    {
        ESP_LOGE(TAG, "Checksum mismatch");

        return ZW111_ERR_CHECKSUM;
    }

    // 8. 提取确认码
    response->code = packet[9];

    // 9. 提取附加数据
    response->data_len = length - 3;

    if (response->data_len > 0)
    {
        memcpy(
            response->data,
            &packet[10],
            response->data_len
        );
    }

    ESP_LOGI(
        TAG,
        "Response code: 0x%02X, data length: %u",
        response->code,
        response->data_len
    );

    return 0;
}