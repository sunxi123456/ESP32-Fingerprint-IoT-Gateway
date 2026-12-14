#include "monitor_task.h"
#include "wifi_service.h"

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"

static const char *TAG = "MONITOR_TASK";

#define MONITOR_INTERVAL_MS 10000

void monitor_task(void *arg)
{
    monitor_context_t *context =
        (monitor_context_t *)arg;

    ESP_LOGI(TAG, "Monitor task started");

    TickType_t last_wake_time =
        xTaskGetTickCount();

    while (1)
    {
        vTaskDelayUntil(
            &last_wake_time,
            pdMS_TO_TICKS(MONITOR_INTERVAL_MS)
        );

        uint32_t free_heap =
            esp_get_free_heap_size();

        uint32_t min_free_heap =
            esp_get_minimum_free_heap_size();

        int64_t uptime =
            esp_timer_get_time() / 1000000;

        UBaseType_t fp_stack =
            uxTaskGetStackHighWaterMark(
                context->fingerprint_handle
            );

        UBaseType_t door_stack =
            uxTaskGetStackHighWaterMark(
                context->door_handle
            );

        UBaseType_t monitor_stack =
            uxTaskGetStackHighWaterMark(NULL);

        ESP_LOGI(TAG,
            "========== System Monitor ==========");

        ESP_LOGI(TAG,
            "Uptime: %lld s",
            (long long)uptime);

        ESP_LOGI(TAG,
            "Free heap: %lu bytes",
            (unsigned long)free_heap);

        ESP_LOGI(TAG,
            "Minimum free heap: %lu bytes",
            (unsigned long)min_free_heap);

        ESP_LOGI(TAG,
            "Fingerprint stack HWM: %u bytes",
            (unsigned int)fp_stack);

        ESP_LOGI(TAG,
            "Door stack HWM: %u bytes",
            (unsigned int)door_stack);

        ESP_LOGI(TAG,
            "Monitor stack HWM: %u bytes",
            (unsigned int)monitor_stack);

        // ==================== 网络状态 ====================

        if (wifi_service_is_connected())
        {
            char ip[16];

            int rssi;

            ESP_LOGI(TAG, "Wi-Fi: CONNECTED");

            if (wifi_service_get_ip(
                    ip,
                    sizeof(ip)) == ESP_OK)
            {
                ESP_LOGI(TAG,
                    "IP address: %s", ip);
            }

            if (wifi_service_get_rssi(
                    &rssi) == ESP_OK)
            {
                ESP_LOGI(TAG,
                    "RSSI: %d dBm", rssi);
            }
        }
        else
        {
            ESP_LOGW(TAG,
                "Wi-Fi: DISCONNECTED");
        }

        ESP_LOGI(TAG,
            "====================================");
    }
}