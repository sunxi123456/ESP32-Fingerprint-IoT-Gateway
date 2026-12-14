idf_component_register(
    SRCS
        "src/uart_driver.c"
        "src/gpio_driver.c"

    INCLUDE_DIRS
        "include"

    REQUIRES
        esp_common

    PRIV_REQUIRES
        bsp
        esp_driver_uart
        esp_driver_gpio
        freertos
        log
)