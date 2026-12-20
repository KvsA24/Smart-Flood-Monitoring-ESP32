#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <Arduino.h>

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

// =====================================================
// ESPNOW CHANNEL
// =====================================================

// Phải đồng bộ với channel ESP32-S3.

#ifndef ESPNOW_FIXED_CHANNEL
#define ESPNOW_FIXED_CHANNEL 1
#endif

// =====================================================
// WIFI CONFIGURATION
// =====================================================

#define WIFI_SSID_MAX_LENGTH       32
#define WIFI_PASSWORD_MAX_LENGTH   64

#define WIFI_SCAN_MAX_NETWORKS     20

#define WIFI_CONNECT_TIMEOUT_MS    20000UL

#define WIFI_RECONNECT_INTERVAL_MS 30000UL

// =====================================================
// WIFI MANAGER STATE
// =====================================================

enum WifiManagerState : uint8_t {

    WIFI_MGR_IDLE = 0,

    WIFI_MGR_SCANNING,

    WIFI_MGR_CONNECTING,

    WIFI_MGR_CONNECTED,

    WIFI_MGR_FAILED,

    WIFI_MGR_CHANNEL_MISMATCH
};

// =====================================================
// WIFI COMMAND
// =====================================================

enum WifiCommandType : uint8_t {

    WIFI_CMD_SCAN = 0,

    WIFI_CMD_CONNECT
};

struct WifiCommand {

    WifiCommandType type;

    char ssid[WIFI_SSID_MAX_LENGTH + 1];

    char password[WIFI_PASSWORD_MAX_LENGTH + 1];

    uint8_t channel;
};

// =====================================================
// WIFI NETWORK INFORMATION
// =====================================================

struct WifiNetworkInfo {

    char ssid[WIFI_SSID_MAX_LENGTH + 1];

    int32_t rssi;

    uint8_t channel;

    bool secured;
};

// =====================================================
// WIFI STATUS
// =====================================================

struct WifiManagerStatus {

    WifiManagerState state;

    bool connected;

    bool scanning;

    char ssid[WIFI_SSID_MAX_LENGTH + 1];

    char ip[16];

    int32_t rssi;

    uint8_t channel;

    uint16_t networkCount;

    char message[100];
};

// =====================================================
// WIFI MANAGER API
// =====================================================

bool wifi_manager_init();

void wifi_manager_task(void *pvParameters);

bool wifi_request_scan();

bool wifi_request_connect(
    const char *ssid,
    const char *password,
    uint8_t channel
);

WifiManagerStatus wifi_get_status();

uint16_t wifi_copy_scan_results(
    WifiNetworkInfo *output,
    uint16_t maxItems
);

#endif