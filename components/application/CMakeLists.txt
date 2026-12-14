idf_component_register(
    SRCS
        "src/fingerprint_app.c"
        "src/door_task.c"
        "src/monitor_task.c"
        "src/command_task.c"
        "src/remote_command_task.c"
        "src/event_report_task.c"

    INCLUDE_DIRS
        "include"

    REQUIRES
        esp_common
        freertos

    PRIV_REQUIRES
        services
        drivers
        protocol
        esp_timer
        esp_system
        log
)