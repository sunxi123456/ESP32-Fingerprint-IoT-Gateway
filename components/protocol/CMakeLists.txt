idf_component_register(
    SRCS
        "src/zw111_protocol.c"
        "src/json_protocol.c"

    INCLUDE_DIRS
        "include"

    PRIV_REQUIRES
        drivers
        esp_timer
        log
        json
)