#include "remote_command_task.h"

#include "mqtt_service.h"
#include "json_protocol.h"
#include "fingerprint_service.h"

#include "esp_log.h"
#include "esp_timer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

static const char *TAG = "REMOTE_CMD";

#define RESPONSE_TOPIC       "fingerprint/response"
#define REMOTE_ERR_BUSY      -200

#define MUTEX_TIMEOUT_MS     3000
#define FINGER_RELEASE_MS    30000
#define RESPONSE_BUFFER_SIZE 256

// ==================== 发布响应 ====================

static void publish_response(const char *data)
{
    int ret = mqtt_service_publish(
        RESPONSE_TOPIC,
        data
    );

    if (ret < 0) {

        ESP_LOGW(TAG, "Response publish failed");

    } else {

        ESP_LOGI(TAG, "Response: %s", data);
    }
}

// ==================== 等待手指移开 ====================

static void wait_finger_release(void)
{
    int64_t deadline =
        esp_timer_get_time() +
        (int64_t)FINGER_RELEASE_MS * 1000;

    while (fingerprint_touch()) {

        if (esp_timer_get_time() >= deadline) {

            ESP_LOGW(TAG, "Finger release timeout");

            return;
        }

        vTaskDelay(pdMS_TO_TICKS(50));
    }

    vTaskDelay(pdMS_TO_TICKS(200));
}

// ==================== 发布管理结果 ====================

static void publish_manage_result(
    const char *cmd,
    uint16_t id,
    int ret)
{
    char response[RESPONSE_BUFFER_SIZE];

    int json_ret = json_build_manage_response(
        cmd,
        id,
        ret == 0,
        ret,
        response,
        sizeof(response)
    );

    if (json_ret == 0) {

        publish_response(response);

    } else {

        ESP_LOGE(TAG, "JSON build failed");
    }
}

// ==================== 查询指纹数量 ====================

static void handle_count(
    SemaphoreHandle_t fp_mutex)
{
    uint16_t count = 0;
    int ret;

    char response[RESPONSE_BUFFER_SIZE];

    if (xSemaphoreTake(
            fp_mutex,
            pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)
        ) != pdTRUE) {

        ret = REMOTE_ERR_BUSY;

    } else {

        ESP_LOGI(TAG, "Query fingerprint count");

        ret = fingerprint_get_count(&count);

        xSemaphoreGive(fp_mutex);
    }

    int json_ret = json_build_count_response(
        ret == 0,
        count,
        ret,
        response,
        sizeof(response)
    );

    if (json_ret == 0) {

        publish_response(response);

    } else {

        ESP_LOGE(TAG, "JSON build failed");
    }
}

// ==================== 远程录入指纹 ====================

static void handle_enroll(
    SemaphoreHandle_t fp_mutex,
    uint16_t id)
{
    if (xSemaphoreTake(
            fp_mutex,
            pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)
        ) != pdTRUE) {

        ESP_LOGW(TAG, "Fingerprint module busy");

        publish_manage_result(
            "enroll",
            id,
            REMOTE_ERR_BUSY
        );

        return;
    }

    ESP_LOGI(
        TAG,
        "Remote enroll started, ID=%u",
        (unsigned int)id
    );

    // 通知电脑录入流程已经开始
    publish_response(
        "{\"cmd\":\"enroll\","
        "\"status\":\"started\"}"
    );

    // 执行两次指纹采集与模板存储
    int ret = fingerprint_enroll(id);

    // 等待手指移开，避免录入结束后立即触发识别
    wait_finger_release();

    // 释放指纹模块互斥锁
    xSemaphoreGive(fp_mutex);

    if (ret == 0) {

        ESP_LOGI(
            TAG,
            "Remote enroll successful, ID=%u",
            (unsigned int)id
        );

    } else {

        ESP_LOGW(
            TAG,
            "Remote enroll failed: %d",
            ret
        );
    }

    // 发布最终录入结果
    publish_manage_result(
        "enroll",
        id,
        ret
    );
}

// ==================== 远程删除指纹 ====================

static void handle_delete(
    SemaphoreHandle_t fp_mutex,
    uint16_t id)
{
    if (xSemaphoreTake(
            fp_mutex,
            pdMS_TO_TICKS(MUTEX_TIMEOUT_MS)
        ) != pdTRUE) {

        ESP_LOGW(TAG, "Fingerprint module busy");

        publish_manage_result(
            "delete",
            id,
            REMOTE_ERR_BUSY
        );

        return;
    }

    ESP_LOGI(
        TAG,
        "Remote delete started, ID=%u",
        (unsigned int)id
    );

    int ret = fingerprint_delete(id);

    xSemaphoreGive(fp_mutex);

    if (ret == 0) {

        ESP_LOGI(
            TAG,
            "Remote delete successful, ID=%u",
            (unsigned int)id
        );

    } else {

        ESP_LOGW(
            TAG,
            "Remote delete failed: %d",
            ret
        );
    }

    publish_manage_result(
        "delete",
        id,
        ret
    );
}

// ==================== 远程命令处理任务 ====================

void remote_command_task(void *arg)
{
    SemaphoreHandle_t fp_mutex =
        (SemaphoreHandle_t)arg;

    mqtt_message_t message;

    ESP_LOGI(TAG, "Remote command task V2 started");

    while (1) {

        if (!mqtt_service_receive(&message, 1000)) {

            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        ESP_LOGI(
            TAG,
            "Command received: %s",
            message.data
        );

        // 初始化命令结构体
        remote_cmd_t cmd = {0};

        // 解析JSON
        int ret = json_parse_command(
            message.data,
            &cmd
        );

        // 新增：打印解析结果
        ESP_LOGI(
            TAG,
            "DEBUG: ret=%d, type=%d, id=%u",
            ret,
            (int)cmd.type,
            (unsigned int)cmd.id
        );

        // 新增：打印枚举值
        ESP_LOGI(
            TAG,
            "ENUM: COUNT=%d, ENROLL=%d, DELETE=%d",
            (int)REMOTE_CMD_COUNT,
            (int)REMOTE_CMD_ENROLL,
            (int)REMOTE_CMD_DELETE
        );

        if (ret != 0) {

            ESP_LOGW(
                TAG,
                "Invalid command: %d",
                ret
            );

            publish_response(
                "{\"success\":false,"
                "\"error\":\"invalid_command\"}"
            );

            continue;
        }

        switch (cmd.type) {

            case REMOTE_CMD_COUNT:

                ESP_LOGI(TAG, "Enter COUNT branch");

                handle_count(fp_mutex);

                break;

            case REMOTE_CMD_ENROLL:

                ESP_LOGI(TAG, "Enter ENROLL branch");

                handle_enroll(fp_mutex, cmd.id);

                break;

            case REMOTE_CMD_DELETE:

                ESP_LOGI(TAG, "Enter DELETE branch");

                handle_delete(fp_mutex, cmd.id);

                break;

            default:

                ESP_LOGW(
                    TAG,
                    "Unknown command, type=%d",
                    (int)cmd.type
                );

                break;
        }
    }
}