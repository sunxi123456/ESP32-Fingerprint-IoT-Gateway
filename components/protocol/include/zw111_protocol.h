#ifndef ZW111_PROTOCOL_H
#define ZW111_PROTOCOL_H

#include <stdint.h>
#include <stddef.h>

// 协议基本参数
#define ZW111_HEADER       0xEF01
#define ZW111_ADDRESS      0xFFFFFFFF
#define ZW111_CMD_PACKET   0x01
#define ZW111_ACK_PACKET   0x07

#define ZW111_PACKET_MAX   128

// 握手指令
#define ZW111_CMD_HANDSHAKE 0x53

// 协议层错误码
#define ZW111_ERR_PARAM     -1
#define ZW111_ERR_SEND      -2
#define ZW111_ERR_TIMEOUT   -3
#define ZW111_ERR_PACKET    -4
#define ZW111_ERR_CHECKSUM  -5

// 应答数据结构
typedef struct
{
    uint8_t code;

    uint8_t data[ZW111_PACKET_MAX - 12];

    uint16_t data_len;

} zw111_response_t;

// 发送命令
int zw111_send_cmd(
    uint8_t cmd,
    const uint8_t *params,
    uint16_t param_len
);

// 接收应答
int zw111_recv_response(
    zw111_response_t *response,
    uint32_t timeout_ms
);

#endif