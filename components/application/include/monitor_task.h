#ifndef MONITOR_TASK_H
#define MONITOR_TASK_H

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

typedef struct
{
    TaskHandle_t fingerprint_handle;

    TaskHandle_t door_handle;

} monitor_context_t;

void monitor_task(void *arg);

#endif