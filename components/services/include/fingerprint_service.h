#ifndef FINGERPRINT_SERVICE_H
#define FINGERPRINT_SERVICE_H

#include <stdint.h>
#include <stdbool.h>

#define FP_ERR_HANDSHAKE  -100
#define FP_ERR_RESPONSE   -101
#define FP_ERR_PARAM      -102
#define FP_ERR_TIMEOUT    -103

typedef struct
{
    uint16_t id;
    uint16_t score;

} fingerprint_result_t;

// 初始化
int fingerprint_init(void);

// 握手
int fingerprint_handshake(void);

// 触摸检测
bool fingerprint_touch(void);

// 录入指纹
int fingerprint_enroll(uint16_t id);

// 搜索指纹
int fingerprint_search(
    fingerprint_result_t *result
);

// 删除指定指纹
int fingerprint_delete(uint16_t id);

// 查询指纹数量
int fingerprint_get_count(uint16_t *count);

#endif