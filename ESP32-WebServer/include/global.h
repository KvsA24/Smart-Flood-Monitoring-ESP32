#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#include "Protocol.h"

// Wi-Fi Access Point
#define WIFI_AP_SSID            "FloodMonitor-ESP32"
#define WIFI_AP_PASSWORD        "12345678"
#define WIFI_CHANNEL            6
#define ESP_NOW_FIXED_CHANNEL   6

// Router Wi-Fi: cần Internet để gửi Telegram
#define ROUTER_SSID        ""
#define ROUTER_PASSWORD    ""

// Tank configuration
#define DEFAULT_TANK_HEIGHT 30.0f
#define MIN_TANK_HEIGHT     5.0f
#define MAX_TANK_HEIGHT     500.0f

// Timing
#define SENSOR_TIMEOUT_MS   3000UL
#define REPORT_INTERVAL_MS  300000UL

// Telegram
#define TELEGRAM_BOT_TOKEN  "YOUR_BOT_TOKEN"
#define TELEGRAM_CHAT_ID    "YOUR_CHAT_ID"

// MAC STA của ESP32-S3
extern uint8_t SENSOR_MAC[6];

enum AlarmLevel : uint8_t {
    ALARM_NORMAL = 0,
    ALARM_WATCH,
    ALARM_WARNING,
    ALARM_DANGER,
    ALARM_SENSOR_ERROR
};

struct SystemState {
    float distanceCm;
    float waterLevelCm;
    float tankHeightCm;

    uint32_t sequence;
    uint32_t lastUpdateMs;

    bool sensorValid;
    bool espNowConnected;

    uint8_t alarmLevel;
};

struct ConfigRequest {
    float tankHeightCm;
    uint32_t sequence;
};

extern SystemState systemState;

extern QueueHandle_t floodQueue;
extern QueueHandle_t ackQueue;
extern QueueHandle_t configQueue;

extern Preferences preferences;
extern WebServer server;

extern portMUX_TYPE stateMux;

void updateSystemState(const FloodDataPacket &packet);
SystemState getSystemStateSnapshot();

uint8_t calculateAlarmLevel(float waterLevel, float tankHeight);
const char *getAlarmText(uint8_t level);