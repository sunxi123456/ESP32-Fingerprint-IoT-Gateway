idf_component_register(
    SRCS
        "src/fingerprint_service.c"
        "src/wifi_service.c"
        "src/mqtt_service.c"

    INCLUDE_DIRS
        "include"

    REQUIRES
        esp_common

    PRIV_REQUIRES
        drivers
        protocol
        freertos
        esp_timer
        log
        esp_wifi
        esp_event
        esp_netif
        nvs_flash
        mqtt
)