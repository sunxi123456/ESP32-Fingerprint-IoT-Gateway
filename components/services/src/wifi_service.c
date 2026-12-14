#include "wifi_service.h"

#include <stdio.h>
#include <string.h>

#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "nvs_flash.h"

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

static const char *TAG = "WIFI_SERVICE";

// ==================== Wi-Fi配置 ====================

// 修改为你自己的Wi-Fi名称和密码
#define WIFI_SSID       "wifiname"
#define WIFI_PASSWORD   "pwdceshi"

#define WIFI_RETRY_MS   3000

// ==================== 事件组 ====================

#define WIFI_CONNECTED_BIT     BIT0
#define WIFI_DISCONNECTED_BIT  BIT1

static EventGroupHandle_t wifi_event_group = NULL;

static esp_netif_t *wifi_netif = NULL;

static esp_timer_handle_t reconnect_timer = NULL;

// ==================== 自动重连 ====================

static void schedule_reconnect(void)
{
    if (esp_timer_is_active(reconnect_timer))
    {
        return;
    }

    esp_err_t err = esp_timer_start_once(
        reconnect_timer,
        (uint64_t)WIFI_RETRY_MS * 1000
    );

    if (err != ESP_OK)
    {
        ESP_LOGW(TAG,
            "Schedule reconnect failed: %s",
            esp_err_to_name(err));
    }
}

static void reconnect_timer_callback(void *arg)
{
    if (wifi_service_is_connected())
    {
        return;
    }

    ESP_LOGI(TAG, "Reconnecting Wi-Fi...");

    esp_err_t err = esp_wifi_connect();

    if (err != ESP_OK)
    {
        ESP_LOGW(TAG,
            "Reconnect failed: %s",
            esp_err_to_name(err));

        schedule_reconnect();
    }
}

// ==================== Wi-Fi事件回调 ====================

static void wifi_event_handler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data)
{
    // Wi-Fi驱动启动
    if (event_base == WIFI_EVENT &&
        event_id == WIFI_EVENT_STA_START)
    {
        ESP_LOGI(TAG, "Wi-Fi STA started");

        esp_err_t err = esp_wifi_connect();

        if (err != ESP_OK)
        {
            schedule_reconnect();
        }
    }

    // 成功连接路由器
    else if (event_base == WIFI_EVENT &&
             event_id == WIFI_EVENT_STA_CONNECTED)
    {
        ESP_LOGI(TAG,
            "Connected to access point");

        ESP_LOGI(TAG,
            "Waiting for IP address...");
    }

    // Wi-Fi断开
    else if (event_base == WIFI_EVENT &&
             event_id == WIFI_EVENT_STA_DISCONNECTED)
    {
        wifi_event_sta_disconnected_t *event =
            (wifi_event_sta_disconnected_t *)event_data;

        ESP_LOGW(TAG,
            "Wi-Fi disconnected, reason: %u",
            event->reason);

        // 清除已连接状态
        xEventGroupClearBits(
            wifi_event_group,
            WIFI_CONNECTED_BIT
        );

        // 设置断开状态
        xEventGroupSetBits(
            wifi_event_group,
            WIFI_DISCONNECTED_BIT
        );

        ESP_LOGI(TAG,
            "Retry after %d ms",
            WIFI_RETRY_MS);

        schedule_reconnect();
    }

    // DHCP获取IP成功
    else if (event_base == IP_EVENT &&
             event_id == IP_EVENT_STA_GOT_IP)
    {
        ip_event_got_ip_t *event =
            (ip_event_got_ip_t *)event_data;

        ESP_LOGI(TAG,
            "Got IP: " IPSTR,
            IP2STR(&event->ip_info.ip));

        ESP_LOGI(TAG,
            "Gateway: " IPSTR,
            IP2STR(&event->ip_info.gw));

        // 停止可能存在的重连定时器
        if (esp_timer_is_active(reconnect_timer))
        {
            esp_timer_stop(reconnect_timer);
        }

        // 清除断开状态
        xEventGroupClearBits(
            wifi_event_group,
            WIFI_DISCONNECTED_BIT
        );

        // 设置连接成功状态
        xEventGroupSetBits(
            wifi_event_group,
            WIFI_CONNECTED_BIT
        );

        ESP_LOGI(TAG, "Network ready");
    }

    // IP地址丢失
    else if (event_base == IP_EVENT &&
             event_id == IP_EVENT_STA_LOST_IP)
    {
        ESP_LOGW(TAG, "IP address lost");

        xEventGroupClearBits(
            wifi_event_group,
            WIFI_CONNECTED_BIT
        );

        xEventGroupSetBits(
            wifi_event_group,
            WIFI_DISCONNECTED_BIT
        );
    }
}

// ==================== 初始化Wi-Fi ====================

esp_err_t wifi_service_init(void)
{
    if (wifi_event_group != NULL)
    {
        return ESP_ERR_INVALID_STATE;
    }

    // 1. 初始化NVS
    esp_err_t ret = nvs_flash_init();

    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG,
            "NVS init failed: %s",
            esp_err_to_name(ret));

        return ret;
    }

    // 2. 创建FreeRTOS事件组
    wifi_event_group = xEventGroupCreate();

    if (wifi_event_group == NULL)
    {
        return ESP_ERR_NO_MEM;
    }

    xEventGroupSetBits(
        wifi_event_group,
        WIFI_DISCONNECTED_BIT
    );

    ESP_LOGI(TAG, "EventGroup created");

    // 3. 初始化TCP/IP网络接口
    ESP_ERROR_CHECK(esp_netif_init());

    // 4. 创建默认事件循环
    ESP_ERROR_CHECK(
        esp_event_loop_create_default()
    );

    // 5. 创建STA网络接口
    wifi_netif =
        esp_netif_create_default_wifi_sta();

    if (wifi_netif == NULL)
    {
        return ESP_FAIL;
    }

    // 6. 初始化Wi-Fi驱动
    wifi_init_config_t cfg =
        WIFI_INIT_CONFIG_DEFAULT();

    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    // 7. 创建重连定时器
    const esp_timer_create_args_t timer_args = {
        .callback = reconnect_timer_callback,
        .name = "wifi_reconnect"
    };

    ESP_ERROR_CHECK(
        esp_timer_create(
            &timer_args,
            &reconnect_timer
        )
    );

    // 8. 注册Wi-Fi事件
    ESP_ERROR_CHECK(
        esp_event_handler_register(
            WIFI_EVENT,
            ESP_EVENT_ANY_ID,
            wifi_event_handler,
            NULL
        )
    );

    // 9. 注册获取IP事件
    ESP_ERROR_CHECK(
        esp_event_handler_register(
            IP_EVENT,
            IP_EVENT_STA_GOT_IP,
            wifi_event_handler,
            NULL
        )
    );

    ESP_ERROR_CHECK(
        esp_event_handler_register(
            IP_EVENT,
            IP_EVENT_STA_LOST_IP,
            wifi_event_handler,
            NULL
        )
    );

    // 10. 配置Wi-Fi账号密码
    wifi_config_t wifi_config = {0};

    snprintf(
        (char *)wifi_config.sta.ssid,
        sizeof(wifi_config.sta.ssid),
        "%s",
        WIFI_SSID
    );

    snprintf(
        (char *)wifi_config.sta.password,
        sizeof(wifi_config.sta.password),
        "%s",
        WIFI_PASSWORD
    );

    wifi_config.sta.threshold.authmode =
        WIFI_AUTH_WPA2_PSK;

    // 11. 配置为STA模式
    ESP_ERROR_CHECK(
        esp_wifi_set_mode(WIFI_MODE_STA)
    );

    // 当前Wi-Fi配置只保存在RAM中
    ESP_ERROR_CHECK(
        esp_wifi_set_storage(WIFI_STORAGE_RAM)
    );

    ESP_ERROR_CHECK(
        esp_wifi_set_config(
            WIFI_IF_STA,
            &wifi_config
        )
    );

    // 12. 启动Wi-Fi
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(TAG, "Wi-Fi service initialized");

    ESP_LOGI(TAG,
        "Connecting to SSID: %s",
        WIFI_SSID);

    return ESP_OK;
}

// ==================== 查询连接状态 ====================

bool wifi_service_is_connected(void)
{
    if (wifi_event_group == NULL)
    {
        return false;
    }

    EventBits_t bits =
        xEventGroupGetBits(wifi_event_group);

    return (bits & WIFI_CONNECTED_BIT) != 0;
}

// ==================== 等待网络就绪 ====================

bool wifi_service_wait_connected(
    uint32_t timeout_ms)
{
    if (wifi_event_group == NULL)
    {
        return false;
    }

    TickType_t ticks =
        pdMS_TO_TICKS(timeout_ms);

    if (timeout_ms > 0 && ticks == 0)
    {
        ticks = 1;
    }

    EventBits_t bits = xEventGroupWaitBits(
        wifi_event_group,
        WIFI_CONNECTED_BIT,
        pdFALSE,
        pdTRUE,
        ticks
    );

    return (bits & WIFI_CONNECTED_BIT) != 0;
}

// ==================== 获取IP地址 ====================

esp_err_t wifi_service_get_ip(
    char *buffer,
    size_t buffer_size)
{
    if (buffer == NULL || buffer_size < 16)
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (!wifi_service_is_connected())
    {
        return ESP_ERR_INVALID_STATE;
    }

    esp_netif_ip_info_t ip_info;

    esp_err_t ret = esp_netif_get_ip_info(
        wifi_netif,
        &ip_info
    );

    if (ret != ESP_OK)
    {
        return ret;
    }

    snprintf(
        buffer,
        buffer_size,
        IPSTR,
        IP2STR(&ip_info.ip)
    );

    return ESP_OK;
}

// ==================== 获取信号强度 ====================

esp_err_t wifi_service_get_rssi(int *rssi)
{
    if (rssi == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }

    if (!wifi_service_is_connected())
    {
        return ESP_ERR_INVALID_STATE;
    }

    wifi_ap_record_t ap_info;

    esp_err_t ret =
        esp_wifi_sta_get_ap_info(&ap_info);

    if (ret != ESP_OK)
    {
        return ret;
    }

    *rssi = ap_info.rssi;

    return ESP_OK;
}