#include "fingerprint_app.h"
#include "fingerprint_service.h"
#include "gpio_driver.h"

#include "app_types.h"
#include "door_task.h"
#include "monitor_task.h"
#include "command_task.h"
#include "remote_command_task.h"
#include "event_report_task.h"

#include "esp_log.h"
#include "esp_timer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"

static const char *TAG = "FP_APP";

// ==================== 任务配置 ====================

#define FP_TASK_STACK_SIZE       4096
#define FP_TASK_PRIORITY         5

#define DOOR_TASK_STACK_SIZE     4096
#define DOOR_TASK_PRIORITY       4

#define COMMAND_TASK_STACK_SIZE  6144
#define COMMAND_TASK_PRIORITY    3

#define REMOTE_TASK_STACK_SIZE   4096
#define REMOTE_TASK_PRIORITY     3

#define REPORT_TASK_STACK_SIZE   4096
#define REPORT_TASK_PRIORITY     3

#define MONITOR_TASK_STACK_SIZE  4096
#define MONITOR_TASK_PRIORITY    2

#define FP_QUEUE_LENGTH          8
#define REPORT_QUEUE_LENGTH      8

// ==================== RTOS资源 ====================

// 触摸事件信号量
static SemaphoreHandle_t touch_sem = NULL;

// 指纹模块互斥锁
static SemaphoreHandle_t fp_mutex = NULL;

// 本地门禁事件队列
static QueueHandle_t fp_event_queue = NULL;

// MQTT事件上报队列
static QueueHandle_t fp_report_queue = NULL;

// 任务句柄
static TaskHandle_t fp_task_handle = NULL;
static TaskHandle_t door_task_handle = NULL;
static TaskHandle_t command_task_handle = NULL;
static TaskHandle_t remote_task_handle = NULL;
static TaskHandle_t report_task_handle = NULL;
static TaskHandle_t monitor_task_handle = NULL;

// 任务上下文
static monitor_context_t monitor_context;
static command_context_t command_context;

// ==================== GPIO中断 ====================

static void touch_isr_handler(void *arg)
{
    BaseType_t higher_priority_task_woken =
        pdFALSE;

    xSemaphoreGiveFromISR(
        touch_sem,
        &higher_priority_task_woken
    );

    if (higher_priority_task_woken == pdTRUE)
    {
        portYIELD_FROM_ISR();
    }
}

// ==================== 等待手指移开 ====================

static void wait_finger_release(void)
{
    while (fingerprint_touch())
    {
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    vTaskDelay(pdMS_TO_TICKS(200));
}

// ==================== 发送识别事件 ====================

static void send_fingerprint_event(
    int ret,
    const fingerprint_result_t *result)
{
    fp_event_t event = {0};

    event.timestamp_us =
        esp_timer_get_time();

    event.error_code = ret;

    if (ret == 0)
    {
        event.status = FP_STATUS_MATCHED;

        event.user_id = result->id;
        event.score = result->score;
    }
    else if (ret == 0x09 ||
             ret == 0x23)
    {
        event.status = FP_STATUS_NOT_FOUND;
    }
    else
    {
        event.status = FP_STATUS_ERROR;
    }

    // 1. 优先发送给本地门禁任务
    if (xQueueSend(
            fp_event_queue,
            &event,
            pdMS_TO_TICKS(100)) != pdTRUE)
    {
        ESP_LOGE(TAG,
            "Fingerprint event queue full");
    }
    else
    {
        ESP_LOGI(TAG,
            "Fingerprint event sent");
    }

    // 2. 将同一个事件发送给MQTT上报任务
    // 网络上报不能阻塞本地识别
    if (xQueueSend(
            fp_report_queue,
            &event,
            0) != pdTRUE)
    {
        ESP_LOGW(TAG,
            "Report queue full, event dropped");
    }
    else
    {
        ESP_LOGI(TAG,
            "Fingerprint report event sent");
    }
}

// ==================== 指纹识别任务 ====================

static void fingerprint_task(void *arg)
{
    ESP_LOGI(TAG,
        "Fingerprint task started");

    while (1)
    {
        ESP_LOGI(TAG,
            "Waiting for touch event");

        if (xSemaphoreTake(
                touch_sem,
                portMAX_DELAY) != pdTRUE)
        {
            continue;
        }

        ESP_LOGI(TAG,
            "Touch event received");

        fp_gpio_disable_interrupt();

        // 尝试获取指纹模块互斥锁
        if (xSemaphoreTake(
                fp_mutex,
                0) == pdTRUE)
        {
            ESP_LOGI(TAG,
                "Fingerprint mutex acquired");

            if (fingerprint_touch())
            {
                fingerprint_result_t result = {0};

                // 指纹识别流程受到Mutex保护
                int ret = fingerprint_search(
                    &result
                );

                // 先释放互斥锁，再分发识别事件
                xSemaphoreGive(fp_mutex);

                ESP_LOGI(TAG,
                    "Fingerprint mutex released");

                send_fingerprint_event(
                    ret,
                    &result
                );
            }
            else
            {
                xSemaphoreGive(fp_mutex);
            }
        }
        else
        {
            ESP_LOGW(TAG,
                "Module busy, recognition skipped");
        }

        wait_finger_release();

        // 清除残留触摸事件
        xSemaphoreTake(touch_sem, 0);

        fp_gpio_enable_interrupt();

        // 防止遗漏新的触摸事件
        if (fingerprint_touch())
        {
            xSemaphoreGive(touch_sem);
        }
    }
}

// ==================== 应用启动 ====================

esp_err_t fingerprint_app_start(void)
{
    if (touch_sem != NULL)
    {
        return ESP_ERR_INVALID_STATE;
    }

    // 1. 初始化指纹模块
    int ret = fingerprint_init();

    if (ret != 0)
    {
        ESP_LOGE(TAG,
            "Fingerprint init failed: %d",
            ret);

        return ESP_FAIL;
    }

    // 2. 创建二值信号量
    touch_sem = xSemaphoreCreateBinary();

    if (touch_sem == NULL)
    {
        return ESP_ERR_NO_MEM;
    }

    // 3. 创建互斥锁
    fp_mutex = xSemaphoreCreateMutex();

    if (fp_mutex == NULL)
    {
        vSemaphoreDelete(touch_sem);
        touch_sem = NULL;

        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG,
        "Fingerprint mutex created");

    // 4. 创建本地门禁事件队列
    fp_event_queue = xQueueCreate(
        FP_QUEUE_LENGTH,
        sizeof(fp_event_t)
    );

    if (fp_event_queue == NULL)
    {
        vSemaphoreDelete(fp_mutex);
        vSemaphoreDelete(touch_sem);

        fp_mutex = NULL;
        touch_sem = NULL;

        return ESP_ERR_NO_MEM;
    }

    // 5. 创建MQTT事件上报队列
    fp_report_queue = xQueueCreate(
        REPORT_QUEUE_LENGTH,
        sizeof(fp_event_t)
    );

    if (fp_report_queue == NULL)
    {
        vQueueDelete(fp_event_queue);
        vSemaphoreDelete(fp_mutex);
        vSemaphoreDelete(touch_sem);

        fp_event_queue = NULL;
        fp_mutex = NULL;
        touch_sem = NULL;

        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG,
        "Fingerprint report queue created");

    // 6. 创建门禁任务
    if (xTaskCreate(
            door_task,
            "door_task",
            DOOR_TASK_STACK_SIZE,
            fp_event_queue,
            DOOR_TASK_PRIORITY,
            &door_task_handle) != pdPASS)
    {
        ESP_LOGE(TAG,
            "Create door task failed");

        return ESP_ERR_NO_MEM;
    }

    // 7. 创建事件上报任务
    if (xTaskCreate(
            event_report_task,
            "event_report",
            REPORT_TASK_STACK_SIZE,
            fp_report_queue,
            REPORT_TASK_PRIORITY,
            &report_task_handle) != pdPASS)
    {
        ESP_LOGE(TAG,
            "Create event report task failed");

        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG,
        "Event report task created");

    // 8. 创建指纹识别任务
    if (xTaskCreate(
            fingerprint_task,
            "fingerprint_task",
            FP_TASK_STACK_SIZE,
            NULL,
            FP_TASK_PRIORITY,
            &fp_task_handle) != pdPASS)
    {
        ESP_LOGE(TAG,
            "Create fingerprint task failed");

        return ESP_ERR_NO_MEM;
    }

    // 9. 创建本地命令管理任务
    command_context.fp_mutex = fp_mutex;

    if (xTaskCreate(
            command_task,
            "command_task",
            COMMAND_TASK_STACK_SIZE,
            &command_context,
            COMMAND_TASK_PRIORITY,
            &command_task_handle) != pdPASS)
    {
        ESP_LOGE(TAG,
            "Create command task failed");

        return ESP_ERR_NO_MEM;
    }

    // 10. 创建远程命令管理任务
    if (xTaskCreate(
            remote_command_task,
            "remote_cmd",
            REMOTE_TASK_STACK_SIZE,
            fp_mutex,
            REMOTE_TASK_PRIORITY,
            &remote_task_handle) != pdPASS)
    {
        ESP_LOGE(TAG,
            "Create remote command task failed");

        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG,
        "Remote command task created");

    // 11. 创建监控任务
    monitor_context.fingerprint_handle =
        fp_task_handle;

    monitor_context.door_handle =
        door_task_handle;

    if (xTaskCreate(
            monitor_task,
            "monitor_task",
            MONITOR_TASK_STACK_SIZE,
            &monitor_context,
            MONITOR_TASK_PRIORITY,
            &monitor_task_handle) != pdPASS)
    {
        ESP_LOGE(TAG,
            "Create monitor task failed");

        return ESP_ERR_NO_MEM;
    }

    // 12. 注册GPIO中断
    esp_err_t err = fp_gpio_register_isr(
        touch_isr_handler,
        NULL
    );

    if (err != ESP_OK)
    {
        ESP_LOGE(TAG,
            "Register GPIO interrupt failed");

        return err;
    }

    // 13. 使能GPIO中断
    err = fp_gpio_enable_interrupt();

    if (err != ESP_OK)
    {
        ESP_LOGE(TAG,
            "Enable GPIO interrupt failed");

        return err;
    }

    // 检查启动时是否已经存在触摸
    if (fingerprint_touch())
    {
        xSemaphoreGive(touch_sem);
    }

    ESP_LOGI(TAG,
        "All application tasks started");

    return ESP_OK;
}