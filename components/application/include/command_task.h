#ifndef COMMAND_TASK_H
#define COMMAND_TASK_H

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "wifi_service.h"

typedef struct
{
    SemaphoreHandle_t fp_mutex;

} command_context_t;

void command_task(void *arg);

#endif