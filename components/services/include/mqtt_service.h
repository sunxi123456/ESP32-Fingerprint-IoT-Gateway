#ifndef MQTT_SERVICE_H
#define MQTT_SERVICE_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

/* MQTT消息缓冲区大小 */
#define MQTT_MESSAGE_MAX 256

/* MQTT消息结构体 */
typedef struct {

    char data[MQTT_MESSAGE_MAX];

} mqtt_message_t;


/* 初始化MQTT服务 */
esp_err_t mqtt_service_init(void);


/* 查询MQTT连接状态 */
bool mqtt_service_is_connected(void);


/* 发布MQTT消息 */
int mqtt_service_publish(
    const char *topic,
    const char *data
);


/* 订阅MQTT主题 */
int mqtt_service_subscribe(
    const char *topic
);


/* 从接收队列读取消息 */
bool mqtt_service_receive(
    mqtt_message_t *message,
    uint32_t timeout_ms
);

#endif