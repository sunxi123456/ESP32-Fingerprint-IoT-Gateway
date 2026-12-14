#include "gpio_driver.h"
#include "board_config.h"

#include "driver/gpio.h"
#include "esp_log.h"

static const char *TAG = "GPIO_DRIVER";

// ==================== GPIO初始化 ====================

esp_err_t fp_gpio_init(void)
{
    gpio_config_t config = {
        .pin_bit_mask = (1ULL << FP_TOUCH_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };

    esp_err_t ret = gpio_config(&config);

    if (ret != ESP_OK)
        return ret;

    ESP_LOGI(TAG, "GPIO initialized");

    return ESP_OK;
}

// ==================== 读取触摸状态 ====================

bool fp_gpio_read_touch(void)
{
    return gpio_get_level(FP_TOUCH_PIN)
           == FP_TOUCH_ACTIVE;
}

// ==================== 注册中断 ====================

esp_err_t fp_gpio_register_isr(
    void (*handler)(void *),
    void *arg)
{
    if (handler == NULL)
        return ESP_ERR_INVALID_ARG;

    // 安装GPIO中断服务
    esp_err_t ret = gpio_install_isr_service(0);

    // 如果其他GPIO已经安装过中断服务，
    // 不需要重复安装
    if (ret != ESP_OK &&
        ret != ESP_ERR_INVALID_STATE)
    {
        return ret;
    }

    // 设置上升沿触发
    ret = gpio_set_intr_type(
        FP_TOUCH_PIN,
        GPIO_INTR_POSEDGE
    );

    if (ret != ESP_OK)
        return ret;

    // 注册指定GPIO的中断回调
    ret = gpio_isr_handler_add(
        FP_TOUCH_PIN,
        handler,
        arg
    );

    if (ret != ESP_OK)
        return ret;

    ESP_LOGI(TAG, "GPIO ISR registered");

    return ESP_OK;
}

// ==================== 使能中断 ====================

esp_err_t fp_gpio_enable_interrupt(void)
{
    return gpio_intr_enable(FP_TOUCH_PIN);
}

// ==================== 禁用中断 ====================

esp_err_t fp_gpio_disable_interrupt(void)
{
    return gpio_intr_disable(FP_TOUCH_PIN);
}