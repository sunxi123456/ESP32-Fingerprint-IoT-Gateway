#include "event_report_task.h"

#include "app_types.h"
#include "json_protocol.h"
#include "mqtt_service.h"

#include "esp_log.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

static const char *TAG = "EVENT_REPORT";

#define EVENT_TOPIC "fingerprint/event"

#define EVENT_JSON_SIZE 256


/* 将识别状态转换为字符串 */
static const char *get_status_string(
    fp_status_t status)
{
    switch (status) {

        case FP_STATUS_MATCHED:
            return "matched";

        case FP_STATUS_NOT_FOUND:
            return "not_found";

        case FP_STATUS_ERROR:
            return "error";

        default:
            return "unknown";
    }
}


/* 事件上报任务 */
void event_report_task(void *arg)
{
    QueueHandle_t report_queue =
        (QueueHandle_t)arg;

    fp_event_t event;

    char json_buffer[EVENT_JSON_SIZE];

    ESP_LOGI(TAG, "Event report task started");

    while (1) {

        /* 阻塞等待识别事件 */
        if (xQueueReceive(
                report_queue,
                &event,
                portMAX_DELAY
            ) != pdTRUE) {

            continue;
        }

        ESP_LOGI(TAG, "Fingerprint event received");

        /* MQTT断开时不影响本地门禁 */
        if (!mqtt_service_is_connected()) {

            ESP_LOGW(
                TAG,
                "MQTT offline, event dropped"
            );

            continue;
        }

        /* 将识别事件封装成JSON */
        int ret = json_build_fingerprint_event(
            get_status_string(event.status),
            event.user_id,
            event.score,
            event.error_code,
            event.timestamp_us,
            json_buffer,
            sizeof(json_buffer)
        );

        if (ret != 0) {

            ESP_LOGE(TAG, "JSON build failed");

            continue;
        }

        /* 通过MQTT发布识别事件 */
        int msg_id = mqtt_service_publish(
            EVENT_TOPIC,
            json_buffer
        );

        if (msg_id < 0) {

            ESP_LOGW(TAG, "Event publish failed");

        } else {

            ESP_LOGI(
                TAG,
                "Event queued for publish, msg_id=%d",
                msg_id
            );

            ESP_LOGI(
                TAG,
                "Event JSON: %s",
                json_buffer
            );
        }
    }
}