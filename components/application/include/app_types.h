#ifndef APP_TYPES_H
#define APP_TYPES_H

#include <stdint.h>

// 指纹识别状态
typedef enum
{
    FP_STATUS_MATCHED,
    FP_STATUS_NOT_FOUND,
    FP_STATUS_ERROR

} fp_status_t;

// 指纹识别事件
typedef struct
{
    fp_status_t status;

    uint16_t user_id;

    uint16_t score;

    int error_code;

    int64_t timestamp_us;

} fp_event_t;

// 门禁状态
typedef enum
{
    DOOR_LOCKED,
    DOOR_UNLOCKED

} door_state_t;

#endif