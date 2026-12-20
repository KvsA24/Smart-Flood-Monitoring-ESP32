#pragma once

#include "global.h"

bool espnow_init();
void espnow_task(void *pvParameters);

bool requestTankConfig(float height);


#pragma once

#include <Arduino.h>

struct PumpGatewayStatus
{
    bool known;
    bool connected;

    bool pumpOn;
    bool pending;
    bool requestFailed;

    bool lastCommandAccepted;

    bool sensorValid;
    bool sensorFresh;

    bool emergencyStop;
    bool runtimeLockout;

    uint8_t mode;
    uint8_t reason;

    float waterLevelPercent;

    uint32_t commandId;
    uint32_t lastUpdateMs;
    uint32_t runTimeMs;
};

// Request chỉ đưa vào Queue.
// ESPNowTask mới thực hiện esp_now_send().
bool requestPumpState(
    bool turnOn,
    uint32_t &commandId
);

// Chuyển chế độ điều khiển từ Gateway.
// autoMode=true -> AUTO; false -> MANUAL.
bool requestPumpMode(
    bool autoMode,
    uint32_t &commandId
);

// Lấy trạng thái gần nhất từ Sensor Node.
PumpGatewayStatus getPumpGatewayStatus();

const char* pumpModeText(uint8_t mode);

const char* pumpReasonText(uint8_t reason);
