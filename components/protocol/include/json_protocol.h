#ifndef JSON_PROTOCOL_H
#define JSON_PROTOCOL_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

// ==================== 远程命令类型 ====================

typedef enum {
    REMOTE_CMD_UNKNOWN = 0,
    REMOTE_CMD_COUNT,
    REMOTE_CMD_ENROLL,
    REMOTE_CMD_DELETE
} remote_cmd_type_t;

// ==================== 远程命令结构体 ====================

typedef struct {
    remote_cmd_type_t type;
    uint16_t id;
} remote_cmd_t;

// ==================== 接口声明 ====================

/* 解析远程JSON命令 */
int json_parse_command(
    const char *data,
    remote_cmd_t *cmd
);

/* 构建指纹数量查询结果 */
int json_build_count_response(
    bool success,
    uint16_t count,
    int error_code,
    char *buffer,
    size_t buffer_size
);

/* 构建指纹管理命令响应 */
int json_build_manage_response(
    const char *cmd,
    uint16_t id,
    bool success,
    int error_code,
    char *buffer,
    size_t buffer_size
);

/* 构建指纹识别事件 */
int json_build_fingerprint_event(
    const char *status,
    uint16_t user_id,
    uint16_t score,
    int error_code,
    int64_t timestamp_us,
    char *buffer,
    size_t buffer_size
);

#endif