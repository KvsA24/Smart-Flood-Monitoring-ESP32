
#pragma once

#include <Arduino.h>

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "PumpManager.h"

// =====================================================
// INITIALIZATION
// =====================================================
struct WaterData;

bool espnow_init(
    QueueHandle_t configQueue,
    QueueHandle_t pumpCommandQueue,
    QueueHandle_t pumpStatusQueue
);

// =====================================================
// STATUS
// =====================================================

bool espnow_is_ready();

// =====================================================
// PUBLISH WATER DATA
// =====================================================

bool espnow_publish_water_data(
    const WaterData &data
);

// =====================================================
// CONFIGURATION ACK
// =====================================================

bool espnow_config_applied(
    uint32_t sequence,
    bool success
);

// =====================================================
// FREERTOS TASK
// =====================================================

void espnow_task(void *pvParameters);
