
#include <Arduino.h>
#include <lvgl.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>

#include "Display.h"
#include "UI.h"
#include "Sensor.h"
#include "global.h"

#include "ConfigManager.h"
#include "TankConfig.h"
#include "ESPNow.h"
#include "PumpTask.h"

// =====================================================
// CONFIGURATION
// =====================================================

#define LVGL_TASK_STACK       8192
#define SENSOR_TASK_STACK     4096
#define ESPNOW_TASK_STACK     4096
#define PUMP_TASK_STACK       4096

#define LVGL_TASK_PRIORITY    2
#define SENSOR_TASK_PRIORITY  1
#define ESPNOW_TASK_PRIORITY  2
#define PUMP_TASK_PRIORITY    2

#define LVGL_TASK_DELAY_MS    5

#define PUMP_RELAY_PIN        6
#define PUMP_RELAY_ACTIVE_LOW false

// =====================================================
// QUEUES
// =====================================================

static QueueHandle_t waterQueue = nullptr;

static QueueHandle_t tankConfigQueue = nullptr;



// Keep task parameters alive
static SensorTaskParams sensorParams{};

static PumpTaskParams pumpTaskParams{};

// =====================================================
// LVGL TICK
// =====================================================

static uint32_t lvgl_tick()
{
    return millis();
}

// =====================================================
// LVGL TASK
// =====================================================

static void lvgl_task(void *pvParameters)
{
    lv_init();

    lv_tick_set_cb(lvgl_tick);

    if (!display_init()) {

        Serial.println("[LVGL] Display initialization failed");

        vTaskDelete(nullptr);
        return;
    }

    ui_init();

    WaterData data{};

    while (true) {

        if (xQueueReceive(
                waterQueue,
                &data,
                0
            ) == pdTRUE) {

            if (data.valid &&
                data.tank_height_cm > 0.0f) {

                Serial.printf(
                    "[LVGL] Updating water level: %.1f cm\n",
                    data.water_level_cm
                );

                ui_update_tank(
                    data.water_level_cm,
                    data.tank_height_cm,
                    data.sensor_distance_cm
                );
            }
        }

        lv_timer_handler();

        vTaskDelay(
            pdMS_TO_TICKS(LVGL_TASK_DELAY_MS)
        );
    }
}

// =====================================================
// SETUP
// =====================================================

void setup()
{
    Serial.begin(115200);


    Serial.println();
    Serial.println("===== FLOOD MONITORING SYSTEM =====");

    // ================================================
    // SENSOR GPIO
    // ================================================

    pinMode(SENSOR_RX, OUTPUT);

    pinMode(SENSOR_TX, INPUT);

    digitalWrite(SENSOR_RX, LOW);

    // ================================================
    // CREATE QUEUES
    // ================================================
    pumpWaterQueue = xQueueCreate(
        1,
        sizeof(PumpWaterInput)
    );
    pumpCommandQueue = xQueueCreate(
        8,
        sizeof(PumpCommand)
    );
    pumpStatusQueue = xQueueCreate(
        1,
        sizeof(PumpStatus)
    );
    if(pumpWaterQueue == nullptr ||
       pumpCommandQueue == nullptr ||
       pumpStatusQueue == nullptr) {

        Serial.println("[MAIN] FAILED TO CREATE PUMP QUEUES");

        while (true) {
            delay(1000);
        }
    }
    pumpTaskParams.pumpWaterQueue = pumpWaterQueue;
    pumpTaskParams.pumpCommandQueue = pumpCommandQueue;
    pumpTaskParams.pumpStatusQueue = pumpStatusQueue;
    pumpTaskParams.relayPin = PUMP_RELAY_PIN;
    pumpTaskParams.relayActiveLow = PUMP_RELAY_ACTIVE_LOW;

    tankConfigQueue = xQueueCreate(
        1,
        sizeof(TankConfig)
    );

    waterQueue = xQueueCreate(
        1,
        sizeof(WaterData)
    );

    if (tankConfigQueue == nullptr ||
        waterQueue == nullptr) {

        Serial.println("[MAIN] FAILED TO CREATE QUEUES");

        while (true) {
            delay(1000);
        }
    }

    // ================================================
    // LOAD SAVED CONFIGURATION
    // ================================================

    TankConfig initialConfig{};

    if (!load_tank_config(initialConfig)) {

        Serial.println("[MAIN] USING DEFAULT HEIGHT");

        initialConfig.tank_height = DEFAULT_TANK_HEIGHT;
        initialConfig.sequence = 0;
        initialConfig.ack_required = false;
    }

    xQueueOverwrite(
        tankConfigQueue,
        &initialConfig
    );

    // ================================================
    // SENSOR TASK PARAMETERS
    // ================================================

    sensorParams.configQueue = tankConfigQueue;
    sensorParams.waterQueue = waterQueue;
    sensorParams.pumpWaterQueue = pumpWaterQueue;

    // ================================================
    // INITIALIZE ESPNOW
    // ================================================

    bool espnowStarted = espnow_init(
        tankConfigQueue,
        pumpCommandQueue,
        pumpStatusQueue
    );

    if (espnowStarted) {

        Serial.println("[MAIN] ESP-NOW initialized");

    } else {

        Serial.println("[MAIN] ESP-NOW initialization failed");
        Serial.println("[MAIN] Sensor and display will continue");
    }

    // ================================================
    // CREATE LVGL TASK
    // ================================================

    BaseType_t result = xTaskCreate(
        lvgl_task,
        "LVGL_Task",
        LVGL_TASK_STACK,
        nullptr,
        LVGL_TASK_PRIORITY,
        nullptr
    );

    if (result != pdPASS) {

        Serial.println("[ERROR] LVGL Task creation failed");

        while (true) {
            delay(1000);
        }
    }

    // ================================================
    // CREATE ESPNOW TASK
    // ================================================

    if (espnow_is_ready()) {

        result = xTaskCreate(
            espnow_task,
            "ESPNow_Task",
            ESPNOW_TASK_STACK,
            nullptr,
            ESPNOW_TASK_PRIORITY,
            nullptr
        );

        if (result != pdPASS) {
            Serial.println("[ERROR] ESP-NOW Task creation failed");
        }
    }

    // ================================================
    // CREATE SENSOR TASK
    // ================================================

    result = xTaskCreate(
        sensor_task,
        "Sensor_Task",
        SENSOR_TASK_STACK,
        &sensorParams,
        SENSOR_TASK_PRIORITY,
        nullptr
    );

    if (result != pdPASS) {

        Serial.println("[ERROR] Sensor Task creation failed");

        while (true) {
            delay(1000);
        }
    }

    Serial.println("[MAIN] All tasks created");

    // ================================================
    // CREATE PUMP TASK
    // ================================================

    result = xTaskCreate(
        pump_task,
        "Pump_Task",
        PUMP_TASK_STACK,
        &pumpTaskParams,
        PUMP_TASK_PRIORITY,
        nullptr
    );
    if(result != pdPASS) {

        Serial.println("[ERROR] Pump Task creation failed");

        while(true) {
            delay(1000);
        }
    }
}

// =====================================================
// LOOP
// =====================================================

void loop()
{
    //vTaskDelay(pdMS_TO_TICKS(1000));
}
