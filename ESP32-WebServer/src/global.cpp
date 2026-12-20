#include "global.h"

#include <math.h>
#include <stdint.h>

// =====================================================
// SENSOR NODE MAC ADDRESS
// =====================================================

uint8_t SENSOR_MAC[6] = {
    // 0x68, 0xEE, 0x8F, 0x4D, 0xD4, 0xD8
    //Your sensor node MAC address here
};

// =====================================================
// SYSTEM STATE
// =====================================================

SystemState systemState = {
    0.0f,
    0.0f,
    DEFAULT_TANK_HEIGHT,
    0,
    0,
    false,
    false,
    ALARM_SENSOR_ERROR
};

// =====================================================
// FREERTOS QUEUES
// =====================================================

QueueHandle_t floodQueue = nullptr;

QueueHandle_t ackQueue = nullptr;

QueueHandle_t configQueue = nullptr;

// =====================================================
// GLOBAL OBJECTS
// =====================================================

Preferences preferences;

WebServer server(80);

portMUX_TYPE stateMux =
    portMUX_INITIALIZER_UNLOCKED;

// =====================================================
// CALCULATE ALARM LEVEL
// =====================================================

uint8_t calculateAlarmLevel(
    float waterLevel,
    float tankHeight
) {
    if (!isfinite(waterLevel) ||
        !isfinite(tankHeight) ||
        tankHeight < MIN_TANK_HEIGHT ||
        tankHeight > MAX_TANK_HEIGHT ||
        waterLevel < 0.0f ||
        waterLevel > tankHeight) {

        return ALARM_SENSOR_ERROR;
    }

    float percentage =
        waterLevel / tankHeight * 100.0f;

    // ALARM_WATCH is retained as the legacy enum value in global.h,
    // but it now represents the DRY state (water level <= 5%).
    if (percentage <= 5.0f) {
        return ALARM_WATCH;
    }

    // More than 5% and up to 60% is NORMAL.
    if (percentage <= 60.0f) {
        return ALARM_NORMAL;
    }

    // DANGER starts at 85%; the range above 60% and below 85% is WARNING.
    if (percentage >= 85.0f) {
        return ALARM_DANGER;
    }

    return ALARM_WARNING;
}

// =====================================================
// GET ALARM TEXT
// =====================================================

const char *getAlarmText(uint8_t level)
{
    switch (level) {

        case ALARM_NORMAL:
            return "NORMAL";

        // Legacy enum value now represents the DRY status.
        case ALARM_WATCH:
            return "DRY";

        case ALARM_WARNING:
            return "WARNING";

        case ALARM_DANGER:
            return "DANGER";

        default:
            return "SENSOR_ERROR";
    }
}

// =====================================================
// UPDATE SYSTEM STATE
// =====================================================

void updateSystemState(
    const FloodDataPacket &packet
) {
    // ---------------------------------------------
    // 1. CHECK BASIC VALUES
    // ---------------------------------------------

    bool distanceFinite =
        isfinite(packet.distanceCm);

    portENTER_CRITICAL(&stateMux);

    // Đã nhận được packet hợp lệ về protocol.
    systemState.espNowConnected = true;

    systemState.lastUpdateMs = millis();

    systemState.sequence = packet.sequence;

    const float tankHeight =
        systemState.tankHeightCm;

    // ---------------------------------------------
    // 2. VALIDATE SENSOR MEASUREMENT
    // ---------------------------------------------

    bool valid =
        packet.valid == 1 &&
        distanceFinite &&
        isfinite(tankHeight) &&
        tankHeight >= MIN_TANK_HEIGHT &&
        tankHeight <= MAX_TANK_HEIGHT &&
        packet.distanceCm >= 0.0f &&
        packet.distanceCm <= tankHeight;

    if (valid) {

        // -----------------------------------------
        // 3. GATEWAY CALCULATES WATER LEVEL
        // -----------------------------------------

        const float waterLevel =
            tankHeight - packet.distanceCm;

        if (isfinite(waterLevel) &&
            waterLevel >= 0.0f &&
            waterLevel <= tankHeight) {

            systemState.distanceCm =
                packet.distanceCm;

            systemState.waterLevelCm =
                waterLevel;

            systemState.sensorValid = true;

            systemState.alarmLevel =
                calculateAlarmLevel(
                    waterLevel,
                    tankHeight
                );

        } else {

            systemState.sensorValid = false;

            systemState.alarmLevel =
                ALARM_SENSOR_ERROR;
        }

    } else {

        systemState.sensorValid = false;

        systemState.alarmLevel =
            ALARM_SENSOR_ERROR;
    }

    portEXIT_CRITICAL(&stateMux);
}

// =====================================================
// GET SYSTEM STATE SNAPSHOT
// =====================================================

SystemState getSystemStateSnapshot()
{
    SystemState snapshot = {};

    // ---------------------------------------------
    // COPY SHARED STATE
    // ---------------------------------------------

    portENTER_CRITICAL(&stateMux);

    snapshot = systemState;

    portEXIT_CRITICAL(&stateMux);

    // ---------------------------------------------
    // CHECK SENSOR TIMEOUT
    // ---------------------------------------------

    const uint32_t currentTime = millis();

    if (snapshot.lastUpdateMs == 0 ||
        static_cast<uint32_t>(
            currentTime - snapshot.lastUpdateMs
        ) > SENSOR_TIMEOUT_MS) {

        snapshot.sensorValid = false;

        snapshot.espNowConnected = false;

        snapshot.alarmLevel =
            ALARM_SENSOR_ERROR;
    }

    return snapshot;
}