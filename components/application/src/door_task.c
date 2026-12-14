#include "door_task.h"
#include "app_types.h"

#include "esp_log.h"
#include "esp_timer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

static const char *TAG = "DOOR_TASK";

// 开锁持续时间
#define DOOR_UNLOCK_TIME_MS 5000

// ==================== 门禁状态 ====================

static door_state_t door_state = DOOR_LOCKED;

// 自动关锁时间
static int64_t lock_deadline_us = 0;

// ==================== 模拟开锁 ====================

static void door_unlock(uint16_t user_id)
{
    if (door_state == DOOR_LOCKED)
    {
        door_state = DOOR_UNLOCKED;

        ESP_LOGI(TAG, "DOOR UNLOCKED");
    }

    // 每次成功识别，重新计时5秒
    lock_deadline_us =
        esp_timer_get_time()
        + (int64_t)DOOR_UNLOCK_TIME_MS * 1000;

    ESP_LOGI(TAG,
        "Access granted, user ID: %u",
        user_id);

    ESP_LOGI(TAG,
        "Auto lock after %d ms",
        DOOR_UNLOCK_TIME_MS);
}

// ==================== 模拟关锁 ====================

static void door_lock(void)
{
    door_state = DOOR_LOCKED;

    lock_deadline_us = 0;

    ESP_LOGI(TAG, "DOOR LOCKED");
}

// ==================== 处理识别事件 ====================

static void process_event(
    const fp_event_t *event)
{
    switch (event->status)
    {
        case FP_STATUS_MATCHED:

            ESP_LOGI(TAG,
                "Matched ID: %u, score: %u",
                event->user_id,
                event->score);

            door_unlock(event->user_id);

            break;

        case FP_STATUS_NOT_FOUND:

            ESP_LOGW(TAG,
                "ACCESS DENIED: unknown fingerprint");

            break;

        case FP_STATUS_ERROR:

            ESP_LOGE(TAG,
                "Fingerprint error: %d",
                event->error_code);

            break;

        default:

            ESP_LOGW(TAG, "Unknown event");

            break;
    }
}

// ==================== 门禁任务 ====================

void door_task(void *arg)
{
    QueueHandle_t event_queue =
        (QueueHandle_t)arg;

    fp_event_t event;

    ESP_LOGI(TAG, "Door control task started");

    door_lock();

    while (1)
    {
        TickType_t wait_ticks = portMAX_DELAY;

        // 开锁状态下计算剩余时间
        if (door_state == DOOR_UNLOCKED)
        {
            int64_t remaining_us =
                lock_deadline_us
                - esp_timer_get_time();

            if (remaining_us <= 0)
            {
                door_lock();

                continue;
            }

            uint32_t remaining_ms =
                (uint32_t)((remaining_us + 999) / 1000);

            wait_ticks =
                pdMS_TO_TICKS(remaining_ms);

            if (wait_ticks == 0)
            {
                wait_ticks = 1;
            }
        }

        // 等待指纹识别事件
        if (xQueueReceive(
                event_queue,
                &event,
                wait_ticks) == pdTRUE)
        {
            // 处理事件前检查是否已经到期
            if (door_state == DOOR_UNLOCKED &&
                esp_timer_get_time() >= lock_deadline_us)
            {
                door_lock();
            }

            process_event(&event);
        }

        // 检查自动关锁时间
        if (door_state == DOOR_UNLOCKED &&
            esp_timer_get_time() >= lock_deadline_us)
        {
            door_lock();
        }
    }
}