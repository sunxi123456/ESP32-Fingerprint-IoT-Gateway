#include "mqtt_service.h"
#include "wifi_service.h"

#include <string.h>

#include "mqtt_client.h"
#include "esp_log.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"

static const char *TAG = "MQTT_SERVICE";

/* MQTT服务器配置 */
#define MQTT_BROKER_URI "mqtt://192.168.3.18:1883"

/* MQTT主题 */
#define MQTT_TOPIC_CMD      "fingerprint/cmd"
#define MQTT_TOPIC_RESPONSE "fingerprint/response"
#define MQTT_TOPIC_STATUS   "fingerprint/status"

/* MQTT连接状态位 */
#define MQTT_CONNECTED_BIT BIT0

/* MQTT接收队列长度 */
#define MQTT_QUEUE_LENGTH 8

/* MQTT客户端句柄 */
static esp_mqtt_client_handle_t mqtt_client = NULL;

/* MQTT事件组 */
static EventGroupHandle_t mqtt_event_group = NULL;

/* MQTT消息接收队列 */
static QueueHandle_t mqtt_rx_queue = NULL;


/* 查询MQTT连接状态 */
bool mqtt_service_is_connected(void)
{
    if (mqtt_event_group == NULL) {
        return false;
    }

    EventBits_t bits =
        xEventGroupGetBits(mqtt_event_group);

    return (bits & MQTT_CONNECTED_BIT) != 0;
}


/* 发布MQTT消息 */
int mqtt_service_publish(const char *topic,
                         const char *data)
{
    if (topic == NULL || data == NULL) {
        return -1;
    }

    if (!mqtt_service_is_connected()) {
        ESP_LOGW(TAG, "MQTT not connected");
        return -1;
    }

    return esp_mqtt_client_enqueue(
        mqtt_client,
        topic,
        data,
        0,
        1,
        0,
        true
    );
}


/* 订阅MQTT主题 */
int mqtt_service_subscribe(const char *topic)
{
    if (topic == NULL ||
        !mqtt_service_is_connected()) {
        return -1;
    }

    return esp_mqtt_client_subscribe(
        mqtt_client,
        topic,
        1
    );
}


/* 从MQTT接收队列读取消息 */
bool mqtt_service_receive(
    mqtt_message_t *message,
    uint32_t timeout_ms)
{
    if (mqtt_rx_queue == NULL ||
        message == NULL) {
        return false;
    }

    TickType_t ticks = pdMS_TO_TICKS(timeout_ms);

    if (timeout_ms > 0 && ticks == 0) {
        ticks = 1;
    }

    return xQueueReceive(
        mqtt_rx_queue,
        message,
        ticks
    ) == pdTRUE;
}


/* MQTT事件回调 */
static void mqtt_event_handler(
    void *handler_args,
    esp_event_base_t base,
    int32_t event_id,
    void *event_data)
{
    esp_mqtt_event_handle_t event = event_data;

    switch ((esp_mqtt_event_id_t)event_id) {

        /* MQTT连接成功 */
        case MQTT_EVENT_CONNECTED:

            ESP_LOGI(TAG, "MQTT connected");

            xEventGroupSetBits(
                mqtt_event_group,
                MQTT_CONNECTED_BIT
            );

            /* 订阅远程命令主题 */
            if (mqtt_service_subscribe(
                    MQTT_TOPIC_CMD) < 0) {

                ESP_LOGE(TAG, "Subscribe failed");
            }

            /* 上报设备在线状态 */
            mqtt_service_publish(
                MQTT_TOPIC_STATUS,
                "online"
            );

            break;


        /* MQTT连接断开 */
        case MQTT_EVENT_DISCONNECTED:

            ESP_LOGW(TAG, "MQTT disconnected");

            xEventGroupClearBits(
                mqtt_event_group,
                MQTT_CONNECTED_BIT
            );

            break;


        /* 订阅成功 */
        case MQTT_EVENT_SUBSCRIBED:

            ESP_LOGI(
                TAG,
                "Subscribed, msg_id=%d",
                event->msg_id
            );

            break;


        /* 发布成功 */
        case MQTT_EVENT_PUBLISHED:

            ESP_LOGI(
                TAG,
                "Published, msg_id=%d",
                event->msg_id
            );

            break;


        /* 接收到MQTT消息 */
        case MQTT_EVENT_DATA:
        {
            /* 检查是否为完整消息 */
            if (event->current_data_offset != 0 ||
                event->data_len != event->total_data_len) {

                ESP_LOGW(
                    TAG,
                    "Fragmented message ignored"
                );

                break;
            }

            /* 检查是否为远程命令主题 */
            if (event->topic == NULL ||
                event->topic_len != strlen(MQTT_TOPIC_CMD) ||
                memcmp(
                    event->topic,
                    MQTT_TOPIC_CMD,
                    event->topic_len
                ) != 0) {

                break;
            }

            /* 检查消息长度 */
            if (event->data == NULL ||
                event->data_len <= 0 ||
                event->data_len >= MQTT_MESSAGE_MAX) {

                ESP_LOGW(
                    TAG,
                    "Invalid message length"
                );

                break;
            }

            /* 拒绝包含内部结束符的文本消息 */
            if (memchr(
                    event->data,
                    '\0',
                    event->data_len
                ) != NULL) {

                ESP_LOGW(TAG, "Invalid text message");

                break;
            }

            /* 检查接收队列 */
            if (mqtt_rx_queue == NULL) {

                ESP_LOGE(TAG, "MQTT queue not initialized");

                break;
            }

            /* 创建消息结构体 */
            mqtt_message_t message = {0};

            /* 复制MQTT消息 */
            memcpy(
                message.data,
                event->data,
                event->data_len
            );

            /* 添加字符串结束符 */
            message.data[event->data_len] = '\0';

            ESP_LOGI(
                TAG,
                "Received: %s",
                message.data
            );

            /* 将消息发送到接收队列 */
            if (xQueueSend(
                    mqtt_rx_queue,
                    &message,
                    0
                ) != pdTRUE) {

                ESP_LOGW(
                    TAG,
                    "MQTT command queue full"
                );

            } else {

                ESP_LOGI(
                    TAG,
                    "Command queued successfully"
                );
            }

            break;
        }


        /* MQTT通信异常 */
        case MQTT_EVENT_ERROR:

            ESP_LOGE(TAG, "MQTT connection error");

            break;


        default:
            break;
    }
}


/* MQTT启动任务 */
static void mqtt_start_task(void *arg)
{
    ESP_LOGI(TAG, "Waiting for Wi-Fi...");

    /* 等待Wi-Fi连接成功 */
    while (!wifi_service_wait_connected(10000)) {

        ESP_LOGW(TAG, "Wi-Fi not ready");

        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    ESP_LOGI(TAG, "Wi-Fi ready, starting MQTT");

    /* MQTT客户端配置 */
    esp_mqtt_client_config_t mqtt_cfg = {

        .broker.address.uri = MQTT_BROKER_URI,

        .credentials.client_id = "fingerprint_001",

        .session.keepalive = 30,

        .network.reconnect_timeout_ms = 3000
    };

    /* 初始化MQTT客户端 */
    mqtt_client = esp_mqtt_client_init(&mqtt_cfg);

    if (mqtt_client == NULL) {

        ESP_LOGE(TAG, "MQTT client init failed");

        vTaskDelete(NULL);

        return;
    }

    /* 注册MQTT事件回调 */
    esp_err_t ret = esp_mqtt_client_register_event(
        mqtt_client,
        ESP_EVENT_ANY_ID,
        mqtt_event_handler,
        NULL
    );

    /* 启动MQTT客户端 */
    if (ret == ESP_OK) {

        ret = esp_mqtt_client_start(mqtt_client);
    }

    if (ret != ESP_OK) {

        ESP_LOGE(
            TAG,
            "MQTT start failed: %s",
            esp_err_to_name(ret)
        );

        esp_mqtt_client_destroy(mqtt_client);

        mqtt_client = NULL;

    } else {

        ESP_LOGI(
            TAG,
            "MQTT client started: %s",
            MQTT_BROKER_URI
        );
    }

    /* 启动完成，删除临时任务 */
    vTaskDelete(NULL);
}


/* MQTT服务初始化 */
esp_err_t mqtt_service_init(void)
{
    /* 防止重复初始化 */
    if (mqtt_event_group != NULL) {

        return ESP_ERR_INVALID_STATE;
    }

    /* 创建MQTT事件组 */
    mqtt_event_group = xEventGroupCreate();

    if (mqtt_event_group == NULL) {

        ESP_LOGE(TAG, "Create event group failed");

        return ESP_ERR_NO_MEM;
    }

    /* 创建MQTT消息接收队列 */
    mqtt_rx_queue = xQueueCreate(
        MQTT_QUEUE_LENGTH,
        sizeof(mqtt_message_t)
    );

    if (mqtt_rx_queue == NULL) {

        ESP_LOGE(TAG, "Create MQTT queue failed");

        vEventGroupDelete(mqtt_event_group);

        mqtt_event_group = NULL;

        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(
        TAG,
        "MQTT receive queue created, length=%d",
        MQTT_QUEUE_LENGTH
    );

    /* 创建MQTT启动任务 */
    BaseType_t ret = xTaskCreate(
        mqtt_start_task,
        "mqtt_start",
        4096,
        NULL,
        3,
        NULL
    );

    if (ret != pdPASS) {

        ESP_LOGE(TAG, "Create MQTT start task failed");

        vQueueDelete(mqtt_rx_queue);

        mqtt_rx_queue = NULL;

        vEventGroupDelete(mqtt_event_group);

        mqtt_event_group = NULL;

        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "MQTT service initialized");

    return ESP_OK;
}