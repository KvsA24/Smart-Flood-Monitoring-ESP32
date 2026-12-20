
#include "global.h"
#include "Sensor.h"
#include "TankConfig.h"
#include "ESPNow.h"
#include "ConfigManager.h"
#include "PumpManager.h"

#include <math.h>

#define SAMPLE_INTERVAL 500
#define MEDIAN_WINDOW 5
#define EMA_ALPHA 0.3f

// =====================================================
// EMA FILTER
// =====================================================

static float ema_filter(
    float alpha,
    float prev_value,
    float cur_value
)
{
    return alpha * cur_value +
           (1.0f - alpha) * prev_value;
}

// =====================================================
// MEDIAN FILTER
// =====================================================

static float median_filter(float samples[MEDIAN_WINDOW])
{
    float sorted[MEDIAN_WINDOW];

    for (int i = 0; i < MEDIAN_WINDOW; i++)
    {
        sorted[i] = samples[i];
    }

    for (int i = 0; i < MEDIAN_WINDOW; i++)
    {
        float key = sorted[i];

        int j = i - 1;

        while (j >= 0 && sorted[j] > key)
        {
            sorted[j + 1] = sorted[j];
            j--;
        }

        sorted[j + 1] = key;
    }

    return sorted[MEDIAN_WINDOW / 2];
}

// =====================================================
// PUBLISH INVALID DATA TO PUMP TASK
// =====================================================

static void publish_invalid_pump_data(
    QueueHandle_t pumpWaterQueue
)
{
    if (pumpWaterQueue == nullptr)
    {
        return;
    }

    PumpWaterInput input{};

    input.waterLevelCm = 0.0f;
    input.tankHeightCm = 0.0f;
    input.valid = false;

    xQueueOverwrite(
        pumpWaterQueue,
        &input
    );
}

// =====================================================
// APPLY TANK CONFIGURATION
// =====================================================

static bool apply_tank_config(
    const TankConfig &config,
    float &currentTankHeight
)
{
    if (
        !isfinite(config.tank_height) ||
        config.tank_height <= 0.0f
    )
    {
        Serial.println(
            "[SENSOR] Invalid tank configuration"
        );

        if (config.ack_required)
        {
            espnow_config_applied(
                config.sequence,
                false
            );
        }

        return false;
    }

    if (config.ack_required)
    {
        if (!save_tank_config(config.tank_height))
        {
            Serial.println(
                "[SENSOR] Failed to persist remote tank configuration"
            );

            espnow_config_applied(
                config.sequence,
                false
            );

            return false;
        }
    }

    currentTankHeight = config.tank_height;

    Serial.printf(
        "[SENSOR] Tank height applied: %.2f cm%s\n",
        currentTankHeight,
        config.ack_required
            ? " (persisted to NVS)"
            : " (loaded at boot)"
    );

    if (config.ack_required)
    {
        if (
            espnow_config_applied(
                config.sequence,
                true
            )
        )
        {
            Serial.printf(
                "[SENSOR] Config applied and persisted; ACK queued: seq=%lu\n",
                static_cast<unsigned long>(
                    config.sequence
                )
            );
        }
        else
        {
            Serial.println(
                "[SENSOR] Config persisted, but failed to queue ACK"
            );
        }
    }

    return true;
}

// =====================================================
// SENSOR TASK
// =====================================================

void sensor_task(void *pvParameters)
{
    SensorTaskParams *params =
        static_cast<SensorTaskParams *>(pvParameters);

    if (
        params == nullptr ||
        params->waterQueue == nullptr ||
        params->configQueue == nullptr ||
        params->pumpWaterQueue == nullptr
    )
    {
        Serial.println(
            "[SENSOR] Invalid task parameters"
        );

        vTaskDelete(nullptr);
        return;
    }

    QueueHandle_t waterQueue =
        params->waterQueue;

    QueueHandle_t configQueue =
        params->configQueue;

    QueueHandle_t pumpWaterQueue =
        params->pumpWaterQueue;

    // =================================================
    // INITIAL CONFIGURATION
    // =================================================

    float currentTankHeight =
        DEFAULT_TANK_HEIGHT;

    TankConfig config{};

    if (
        xQueueReceive(
            configQueue,
            &config,
            portMAX_DELAY
        ) == pdTRUE
    )
    {
        apply_tank_config(
            config,
            currentTankHeight
        );
    }

    Serial.printf(
        "[SENSOR] Initial tank height: %.2f cm\n",
        currentTankHeight
    );

    // =================================================
    // FILTER VARIABLES
    // =================================================

    float samples[MEDIAN_WINDOW] = {0};

    uint8_t count = 0;

    uint8_t samples_index = 0;

    float ema_distance = 0.0f;

    bool ema_init = false;

    // =================================================
    // MAIN LOOP
    // =================================================

    while (true)
    {
        // =============================================
        // CHECK NEW TANK CONFIGURATION
        // =============================================

        while (
            xQueueReceive(
                configQueue,
                &config,
                0
            ) == pdTRUE
        )
        {
            apply_tank_config(
                config,
                currentTankHeight
            );
        }

        // =============================================
        // TRIGGER SENSOR
        // =============================================

        digitalWrite(SENSOR_RX, LOW);

        delayMicroseconds(2);

        digitalWrite(SENSOR_RX, HIGH);

        delayMicroseconds(10);

        digitalWrite(SENSOR_RX, LOW);

        // =============================================
        // READ ECHO
        // =============================================

        unsigned long duration = pulseIn(
            SENSOR_TX,
            HIGH,
            60000UL
        );

        if (duration == 0)
        {
            Serial.println(
                "[SENSOR] Invalid measurement"
            );

            publish_invalid_pump_data(
                pumpWaterQueue
            );

            vTaskDelay(
                pdMS_TO_TICKS(SAMPLE_INTERVAL)
            );

            continue;
        }

        float distance =
            duration * 0.0343f / 2.0f;

        if (
            !isfinite(distance) ||
            distance < 2.0f
        )
        {
            Serial.println(
                "[SENSOR] Invalid or blind-zone measurement"
            );

            publish_invalid_pump_data(
                pumpWaterQueue
            );

            vTaskDelay(
                pdMS_TO_TICKS(SAMPLE_INTERVAL)
            );

            continue;
        }

        // =============================================
        // MEDIAN FILTER
        // =============================================

        samples[samples_index] = distance;

        samples_index =
            (samples_index + 1) % MEDIAN_WINDOW;

        if (count < MEDIAN_WINDOW)
        {
            count++;
        }

        // Wait for five valid samples.
        if (count < MEDIAN_WINDOW)
        {
            publish_invalid_pump_data(
                pumpWaterQueue
            );

            vTaskDelay(
                pdMS_TO_TICKS(SAMPLE_INTERVAL)
            );

            continue;
        }

        float median_value =
            median_filter(samples);

        // =============================================
        // EMA FILTER
        // =============================================

        if (!ema_init)
        {
            ema_init = true;

            ema_distance = median_value;
        }
        else
        {
            ema_distance = ema_filter(
                EMA_ALPHA,
                ema_distance,
                median_value
            );
        }

        // =============================================
        // CALCULATE WATER LEVEL
        // =============================================

        float waterLevel =
            currentTankHeight - ema_distance;

        if (waterLevel < 0.0f)
        {
            waterLevel = 0.0f;
        }

        if (waterLevel > currentTankHeight)
        {
            waterLevel = currentTankHeight;
        }

        // =============================================
        // CREATE WATER DATA
        // =============================================

        WaterData data{};

        data.sensor_distance_cm = ema_distance;

        data.tank_height_cm = currentTankHeight;

        data.water_level_cm = waterLevel;

        data.valid = true;

        // =============================================
        // SEND TO DISPLAY QUEUE
        // =============================================

        xQueueOverwrite(
            waterQueue,
            &data
        );

        // =============================================
        // SEND FILTERED DATA TO PUMP TASK
        // =============================================

        PumpWaterInput pumpInput{};

        pumpInput.waterLevelCm =
            data.water_level_cm;

        pumpInput.tankHeightCm =
            data.tank_height_cm;

        pumpInput.valid =
            data.valid;

        if (
            xQueueOverwrite(
                pumpWaterQueue,
                &pumpInput
            ) != pdPASS
        )
        {
            Serial.println(
                "[SENSOR] Failed to publish pump water data"
            );
        }

        // =============================================
        // PUBLISH TO ESPNOW TX QUEUE
        // =============================================

        if (!espnow_publish_water_data(data))
        {
            Serial.println(
                "[SENSOR] Failed to publish ESP-NOW data"
            );
        }

        // =============================================
        // LOG
        // =============================================

        Serial.printf(
            "[SENSOR] Height: %.1f cm | Water: %.1f cm | Distance: %.1f cm\n",
            currentTankHeight,
            waterLevel,
            ema_distance
        );

        Serial.printf(
            "[SENSOR] Duration: %lu us\n",
            duration
        );

        vTaskDelay(
            pdMS_TO_TICKS(SAMPLE_INTERVAL)
        );
    }
}
