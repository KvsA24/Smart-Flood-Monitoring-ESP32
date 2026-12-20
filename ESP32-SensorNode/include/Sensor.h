
#pragma once

#include <Arduino.h>

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

// =====================================================
// SENSOR TASK PARAMETERS
// =====================================================

struct SensorTaskParams
{
    QueueHandle_t waterQueue;
    QueueHandle_t configQueue;

    // Dedicated queue for PumpTask.
    QueueHandle_t pumpWaterQueue;
};

void sensor_task(void *pvParameters);
