#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "PumpManager.h"

struct PumpTaskParams
{
    QueueHandle_t pumpWaterQueue;
    QueueHandle_t pumpCommandQueue;
    QueueHandle_t pumpStatusQueue;

    uint8_t relayPin;
    bool relayActiveLow;
};

void pump_task(void *pvParameters);