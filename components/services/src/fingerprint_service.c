#include "fingerprint_service.h"

#include "uart_driver.h"
#include "gpio_driver.h"
#include "zw111_protocol.h"

#include "esp_log.h"
#include "esp_timer.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "FP_SERVICE";

// ==================== 指令定义 ====================

#define CMD_GET_IMAGE    0x01
#define CMD_GEN_CHAR     0x02
#define CMD_SEARCH       0x04
#define CMD_REG_MODEL    0x05
#define CMD_STORE        0x06

// ==================== 确认码 ====================

#define ACK_SUCCESS      0x00
#define ACK_NO_FINGER    0x02
#define ACK_HANDSHAKE    0x55

// ==================== 参数配置 ====================

#define CHAR_BUFFER_1    0x01
#define CHAR_BUFFER_2    0x02

#define SEARCH_START_ID  0
#define SEARCH_COUNT     50

#define FINGER_TIMEOUT   30000
#define COMMAND_TIMEOUT  3000

// ==================== 通用命令执行 ====================

static int execute_command(
    uint8_t cmd,
    const uint8_t *params,
    uint16_t param_len,
    zw111_response_t *response)
{
    int ret = zw111_send_cmd(
        cmd,
        params,
        param_len
    );

    if (ret != 0)
        return ret;

    ret = zw111_recv_response(
        response,
        COMMAND_TIMEOUT
    );

    if (ret != 0)
        return ret;

    return response->code;
}

// ==================== 初始化 ====================

int fingerprint_init(void)
{
    esp_err_t ret;

    ret = fp_uart_init();

    if (ret != ESP_OK)
        return ret;

    ret = fp_gpio_init();

    if (ret != ESP_OK)
        return ret;

    vTaskDelay(pdMS_TO_TICKS(1000));

    ESP_LOGI(TAG, "Fingerprint service initialized");

    return fingerprint_handshake();
}

// ==================== 握手 ====================

int fingerprint_handshake(void)
{
    zw111_response_t response;

    int ret = execute_command(
        ZW111_CMD_HANDSHAKE,
        NULL,
        0,
        &response
    );

    if (ret < 0)
        return ret;

    if (ret != ACK_HANDSHAKE)
        return FP_ERR_HANDSHAKE;

    ESP_LOGI(TAG, "Handshake successful");

    return 0;
}

// ==================== 触摸检测 ====================

bool fingerprint_touch(void)
{
    return fp_gpio_read_touch();
}

// ==================== 等待手指移开 ====================

static int wait_finger_release(
    uint32_t timeout_ms)
{
    int64_t deadline =
        esp_timer_get_time()
        + (int64_t)timeout_ms * 1000;

    while (fingerprint_touch())
    {
        if (esp_timer_get_time() >= deadline)
            return FP_ERR_TIMEOUT;

        vTaskDelay(pdMS_TO_TICKS(50));
    }

    // 防止触摸信号短暂抖动
    vTaskDelay(pdMS_TO_TICKS(200));

    return 0;
}

// ==================== 采集指纹图像 ====================

static int capture_image(void)
{
    zw111_response_t response;

    return execute_command(
        CMD_GET_IMAGE,
        NULL,
        0,
        &response
    );
}

// ==================== 等待并采集图像 ====================

static int wait_capture(
    uint32_t timeout_ms)
{
    int64_t deadline =
        esp_timer_get_time()
        + (int64_t)timeout_ms * 1000;

    while (esp_timer_get_time() < deadline)
    {
        // GPIO检测到手指
        if (fingerprint_touch())
        {
            int ret = capture_image();

            if (ret == ACK_SUCCESS)
            {
                ESP_LOGI(TAG,
                    "Image capture successful");

                return 0;
            }

            if (ret != ACK_NO_FINGER)
                return ret;
        }

        vTaskDelay(pdMS_TO_TICKS(100));
    }

    return FP_ERR_TIMEOUT;
}

// ==================== 生成指纹特征 ====================

static int generate_character(
    uint8_t buffer_id)
{
    zw111_response_t response;

    uint8_t params[] = {
        buffer_id
    };

    int ret = execute_command(
        CMD_GEN_CHAR,
        params,
        sizeof(params),
        &response
    );

    if (ret == 0)
    {
        ESP_LOGI(TAG,
            "Feature generated in Buffer %u",
            buffer_id);
    }
    else
    {
        ESP_LOGE(TAG,
            "Generate feature failed: %d",
            ret);
    }

    return ret;
}

// ==================== 合成指纹模板 ====================

static int register_model(void)
{
    zw111_response_t response;

    int ret = execute_command(
        CMD_REG_MODEL,
        NULL,
        0,
        &response
    );

    if (ret == 0)
    {
        ESP_LOGI(TAG,
            "Fingerprint model generated");
    }
    else
    {
        ESP_LOGE(TAG,
            "Generate model failed: %d",
            ret);
    }

    return ret;
}

// ==================== 存储指纹模板 ====================

static int store_model(
    uint8_t buffer_id,
    uint16_t id)
{
    zw111_response_t response;

    uint8_t params[] = {
        buffer_id,
        (uint8_t)(id >> 8),
        (uint8_t)(id & 0xFF)
    };

    int ret = execute_command(
        CMD_STORE,
        params,
        sizeof(params),
        &response
    );

    if (ret == 0)
    {
        ESP_LOGI(TAG,
            "Fingerprint stored, ID: %u",
            id);
    }
    else
    {
        ESP_LOGE(TAG,
            "Store failed: %d",
            ret);
    }

    return ret;
}

// ==================== 完整指纹录入 ====================

int fingerprint_enroll(uint16_t id)
{
    if (id >= SEARCH_COUNT)
        return FP_ERR_PARAM;

    int ret;

    ESP_LOGI(TAG,
        "Start enrollment, ID: %u",
        id);

    // 确保开始时没有手指
    ESP_LOGI(TAG, "Remove your finger");

    ret = wait_finger_release(
        FINGER_TIMEOUT
    );

    if (ret != 0)
        return ret;

    // ---------- 第一次采集 ----------

    ESP_LOGI(TAG,
        "[1/2] Place your finger");

    ret = wait_capture(FINGER_TIMEOUT);

    if (ret != 0)
        return ret;

    // 生成特征并保存到Buffer1
    ret = generate_character(
        CHAR_BUFFER_1
    );

    if (ret != 0)
        return ret;

    ESP_LOGI(TAG,
        "First fingerprint captured");

    // ---------- 等待手指移开 ----------

    ESP_LOGI(TAG, "Lift your finger");

    ret = wait_finger_release(
        FINGER_TIMEOUT
    );

    if (ret != 0)
        return ret;

    // ---------- 第二次采集 ----------

    ESP_LOGI(TAG,
        "[2/2] Place the same finger again");

    ret = wait_capture(FINGER_TIMEOUT);

    if (ret != 0)
        return ret;

    // 生成特征并保存到Buffer2
    ret = generate_character(
        CHAR_BUFFER_2
    );

    if (ret != 0)
        return ret;

    ESP_LOGI(TAG,
        "Second fingerprint captured");

    // ---------- 合成模板 ----------

    ret = register_model();

    if (ret != 0)
        return ret;

    // ---------- 存储模板 ----------

    ret = store_model(
        CHAR_BUFFER_1,
        id
    );

    if (ret != 0)
        return ret;

    ESP_LOGI(TAG,
        "Enrollment successful, ID: %u",
        id);

    return 0;
}

// ==================== 完整指纹识别 ====================

int fingerprint_search(
    fingerprint_result_t *result)
{
    if (result == NULL)
        return FP_ERR_PARAM;

    result->id = 0;
    result->score = 0;

    int ret;

    // 1. 采集当前指纹图像
    ret = wait_capture(3000);

    if (ret != 0)
        return ret;

    // 2. 生成当前指纹特征
    ret = generate_character(
        CHAR_BUFFER_1
    );

    if (ret != 0)
        return ret;

    // 3. 搜索指纹库
    uint8_t params[] = {
        CHAR_BUFFER_1,

        (uint8_t)(SEARCH_START_ID >> 8),
        (uint8_t)(SEARCH_START_ID & 0xFF),

        (uint8_t)(SEARCH_COUNT >> 8),
        (uint8_t)(SEARCH_COUNT & 0xFF)
    };

    zw111_response_t response;

    ret = execute_command(
        CMD_SEARCH,
        params,
        sizeof(params),
        &response
    );

    if (ret != 0)
    {
        ESP_LOGW(TAG,
            "Search failed: %d",
            ret);

        return ret;
    }

    // 4. 检查返回数据长度
    if (response.data_len != 4)
    {
        ESP_LOGE(TAG,
            "Invalid search response length: %u",
            response.data_len);

        return FP_ERR_RESPONSE;
    }

    // 5. 解析匹配ID
    result->id =
        ((uint16_t)response.data[0] << 8)
        | response.data[1];

    // 6. 解析匹配得分
    result->score =
        ((uint16_t)response.data[2] << 8)
        | response.data[3];

    ESP_LOGI(TAG,
        "Matched ID: %u, score: %u",
        result->id,
        result->score);

    return 0;
}
// ==================== 删除指纹 ====================

int fingerprint_delete(uint16_t id)
{
    if (id >= SEARCH_COUNT)
    {
        return FP_ERR_PARAM;
    }

    zw111_response_t response;

    // 起始ID + 删除数量
    uint8_t params[] = {
        (uint8_t)(id >> 8),
        (uint8_t)(id & 0xFF),
        0x00,
        0x01
    };

    int ret = execute_command(
        0x0C,
        params,
        sizeof(params),
        &response
    );

    if (ret == 0)
    {
        ESP_LOGI(TAG,
            "Fingerprint deleted, ID: %u",
            id);
    }
    else
    {
        ESP_LOGE(TAG,
            "Delete failed: %d",
            ret);
    }

    return ret;
}

// ==================== 查询指纹数量 ====================

int fingerprint_get_count(uint16_t *count)
{
    if (count == NULL)
    {
        return FP_ERR_PARAM;
    }

    *count = 0;

    zw111_response_t response;

    int ret = execute_command(
        0x1D,
        NULL,
        0,
        &response
    );

    if (ret != 0)
    {
        return ret;
    }

    if (response.data_len != 2)
    {
        ESP_LOGE(TAG,
            "Invalid count response length: %u",
            response.data_len);

        return FP_ERR_RESPONSE;
    }

    *count =
        ((uint16_t)response.data[0] << 8)
        | response.data[1];

    ESP_LOGI(TAG,
        "Fingerprint count: %u",
        *count);

    return 0;
}