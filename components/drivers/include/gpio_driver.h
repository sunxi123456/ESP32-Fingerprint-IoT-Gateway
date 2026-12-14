#ifndef GPIO_DRIVER_H
#define GPIO_DRIVER_H

#include <stdbool.h>
#include "esp_err.h"

// GPIO初始化
esp_err_t fp_gpio_init(void);

// 读取触摸状态
bool fp_gpio_read_touch(void);

// 注册中断回调函数
esp_err_t fp_gpio_register_isr(
    void (*handler)(void *),
    void *arg
);

// 使能中断
esp_err_t fp_gpio_enable_interrupt(void);

// 禁用中断
esp_err_t fp_gpio_disable_interrupt(void);

#endif