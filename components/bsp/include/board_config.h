#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

// UART硬件配置
#define FP_UART_PORT       1
#define FP_UART_TX         17
#define FP_UART_RX         18
#define FP_UART_BAUD_RATE  57600

// UART接收缓冲区
#define FP_UART_RX_BUF     1024

// 指纹触摸检测引脚
#define FP_TOUCH_PIN       16

// 触摸有效电平
#define FP_TOUCH_ACTIVE    1

#endif