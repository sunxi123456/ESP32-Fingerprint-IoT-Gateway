#include <stdio.h>

#include "esp_err.h"
#include "esp_log.h"

#include "fingerprint_app.h"
#include "wifi_service.h"
#include "mqtt_service.h"

static const char *TAG = "MAIN";

void app_main(void)
{
    printf("============================\n");
    printf("Intelligent Fingerprint Gateway\n");
    printf("============================\n");

    /* 启动本地指纹门禁系统 */
    ESP_ERROR_CHECK(fingerprint_app_start());

    /* 启动Wi-Fi服务 */
    esp_err_t ret = wifi_service_init();

    if (ret != ESP_OK) {

        ESP_LOGE(
            TAG,
            "Wi-Fi init failed: %s",
            esp_err_to_name(ret)
        );

    } else {

        /* 启动MQTT服务 */
        ret = mqtt_service_init();

        if (ret != ESP_OK) {

            ESP_LOGE(
                TAG,
                "MQTT init failed: %s",
                esp_err_to_name(ret)
            );
        }
    }

    ESP_LOGI(TAG, "System startup finished");
}