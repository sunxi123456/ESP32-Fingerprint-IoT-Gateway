#include "command_task.h"
#include "fingerprint_service.h"

#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "CMD_TASK";

#define COMMAND_BUFFER_SIZE 128
#define MUTEX_TIMEOUT_MS    3000
#define FINGER_RELEASE_MS   30000
#define MAX_USER_ID         49

// ==================== 帮助信息 ====================

static void print_help(void)
{
    printf("\n========== Commands ==========\n");

    printf("help       - Show commands\n");
    printf("enroll ID  - Enroll fingerprint\n");
    printf("delete ID  - Delete fingerprint\n");
    printf("count      - Fingerprint count\n");
    printf("status     - System status\n");

    printf("Valid ID: 0 - 49\n");
    printf("==============================\n");
}

// ==================== 系统状态 ====================

static void print_status(void)
{
    printf("\n========== System Status ==========\n");

    printf("Uptime: %lld s\n",
        (long long)(
            esp_timer_get_time() / 1000000
        ));

    printf("Free heap: %lu bytes\n",
        (unsigned long)
        esp_get_free_heap_size());

    printf("Minimum free heap: %lu bytes\n",
        (unsigned long)
        esp_get_minimum_free_heap_size());

    printf("Command stack HWM: %u bytes\n",
        (unsigned int)
        uxTaskGetStackHighWaterMark(NULL));

    printf("\n---------- Network ----------\n");

    if (wifi_service_is_connected())
    {
        char ip[16];

        int rssi;

        printf("Wi-Fi: CONNECTED\n");

        if (wifi_service_get_ip(
                ip,
                sizeof(ip)) == ESP_OK)
        {
            printf("IP address: %s\n", ip);
        }

        if (wifi_service_get_rssi(
                &rssi) == ESP_OK)
        {
            printf("RSSI: %d dBm\n", rssi);
        }
    }
    else
    {
        printf("Wi-Fi: DISCONNECTED\n");
    }

    printf("===================================\n");
}
// ==================== 获取互斥锁 ====================

static bool lock_fingerprint(
    command_context_t *context)
{
    if (xSemaphoreTake(
            context->fp_mutex,
            pdMS_TO_TICKS(MUTEX_TIMEOUT_MS))
            != pdTRUE)
    {
        printf("Fingerprint module busy\n");

        return false;
    }

    return true;
}

// ==================== 等待手指移开 ====================

static void wait_finger_release(void)
{
    int64_t deadline =
        esp_timer_get_time()
        + (int64_t)FINGER_RELEASE_MS * 1000;

    while (fingerprint_touch())
    {
        if (esp_timer_get_time() >= deadline)
        {
            ESP_LOGW(TAG,
                "Finger release timeout");

            break;
        }

        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

// ==================== 录入指纹 ====================

static void command_enroll(
    command_context_t *context,
    uint16_t id)
{
    if (!lock_fingerprint(context))
        return;

    ESP_LOGI(TAG,
        "Fingerprint mutex acquired");

    printf("\nEnrollment mode, ID: %u\n", id);

    // 完整录入过程受到互斥锁保护
    int ret = fingerprint_enroll(id);

    if (ret == 0)
    {
        printf("Enrollment successful, ID: %u\n",
            id);
    }
    else
    {
        printf("Enrollment failed: %d\n", ret);
    }

    // 避免录入结束时立即触发识别
    wait_finger_release();

    // 无论录入成功还是失败，都释放锁
    xSemaphoreGive(context->fp_mutex);

    ESP_LOGI(TAG,
        "Fingerprint mutex released");
}

// ==================== 删除指纹 ====================

static void command_delete(
    command_context_t *context,
    uint16_t id)
{
    if (!lock_fingerprint(context))
        return;

    int ret = fingerprint_delete(id);

    xSemaphoreGive(context->fp_mutex);

    if (ret == 0)
    {
        printf("Delete successful, ID: %u\n", id);
    }
    else
    {
        printf("Delete failed: %d\n", ret);
    }
}

// ==================== 查询数量 ====================

static void command_count(
    command_context_t *context)
{
    if (!lock_fingerprint(context))
        return;

    uint16_t count = 0;

    int ret = fingerprint_get_count(&count);

    xSemaphoreGive(context->fp_mutex);

    if (ret == 0)
    {
        printf("Fingerprint count: %u\n", count);
    }
    else
    {
        printf("Count failed: %d\n", ret);
    }
}

// ==================== 命令解析 ====================

static void process_command(
    command_context_t *context,
    const char *line)
{
    char command[32];
    char extra[2];

    int id;

    if (strcmp(line, "help") == 0)
    {
        print_help();
        return;
    }

    if (strcmp(line, "status") == 0)
    {
        print_status();
        return;
    }

    if (strcmp(line, "count") == 0)
    {
        command_count(context);
        return;
    }

    // 解析命令及用户ID
    int fields = sscanf(
        line,
        "%31s %d %1s",
        command,
        &id,
        extra
    );

    if (fields == 2)
    {
        if (id < 0 || id > MAX_USER_ID)
        {
            printf("Invalid ID: use 0 - 49\n");
            return;
        }

        if (strcmp(command, "enroll") == 0)
        {
            command_enroll(
                context,
                (uint16_t)id
            );

            return;
        }

        if (strcmp(command, "delete") == 0)
        {
            command_delete(
                context,
                (uint16_t)id
            );

            return;
        }
    }

    printf("Unknown command. Type help\n");
}

// ==================== 串口命令任务 ====================

void command_task(void *arg)
{
    command_context_t *context =
        (command_context_t *)arg;

    char buffer[COMMAND_BUFFER_SIZE];

    size_t index = 0;

    bool overflow = false;

    ESP_LOGI(TAG, "Command task started");

    print_help();

    printf("cmd> ");
    fflush(stdout);

    while (1)
    {
        int ch = getchar();

        // 当前没有串口输入
        if (ch == EOF)
        {
            clearerr(stdin);

            vTaskDelay(pdMS_TO_TICKS(20));

            continue;
        }

        // 回车或换行
        if (ch == '\r' || ch == '\n')
        {
            if (overflow)
            {
                printf("\nCommand too long\n");

                overflow = false;
                index = 0;

                printf("cmd> ");
                fflush(stdout);
            }
            else if (index > 0)
            {
                buffer[index] = '\0';

                printf("\n");

                process_command(
                    context,
                    buffer
                );

                index = 0;

                printf("\ncmd> ");
                fflush(stdout);
            }

            continue;
        }

        // 退格键
        if (ch == 8 || ch == 127)
        {
            if (!overflow && index > 0)
            {
                index--;

                printf("\b \b");
                fflush(stdout);
            }

            continue;
        }

        if (ch >= 32 && ch <= 126)
        {
            if (index < sizeof(buffer) - 1 &&
                !overflow)
            {
                buffer[index++] = (char)ch;

                putchar(ch);
                fflush(stdout);
            }
            else
            {
                overflow = true;
            }
        }
    }
}