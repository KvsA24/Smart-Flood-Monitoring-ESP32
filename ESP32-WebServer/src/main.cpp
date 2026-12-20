#include "global.h"
#include "ESPNow.h"
#include "mainserver.h"
#include "AlertManager.h"
#include "WiFiManager.h"

#include <esp_wifi.h>
#include <math.h>
#include <string.h>
#include <ESPmDNS.h>

// =====================================================
// TASK CONFIGURATION
// =====================================================

#define ESPNOW_TASK_STACK       4096
#define WEB_TASK_STACK          8192
#define ALERT_TASK_STACK        12288
#define WIFI_MANAGER_STACK      6144
#define WIFI_MONITOR_STACK      3072

#define ESPNOW_TASK_PRIORITY    3
#define WEB_TASK_PRIORITY       2
#define ALERT_TASK_PRIORITY     1
#define WIFI_MANAGER_PRIORITY   2
#define WIFI_MONITOR_PRIORITY   1

#define WIFI_MONITOR_INTERVAL_MS 10000UL

// Chỉ dùng khi Gateway chưa kết nối router.
// Khi STA kết nối, ESP32 AP+STA tự đồng bộ SoftAP theo channel của router.
#define WIFI_AP_FALLBACK_CHANNEL 6

// =====================================================
// WIFI AP INITIALIZATION
// =====================================================

void init_mdns()
{
    if (MDNS.begin("yolouno"))
    {
        MDNS.addService("http", "tcp", 80);

        Serial.println("[mDNS] Started successfully");
        Serial.println("[mDNS] URL: http://yolouno.local");
    }
    else
    {
        Serial.println("[mDNS] Failed to start");
    }
}

static void setup_wifi()
{
    WiFi.persistent(false);

    WiFi.mode(WIFI_AP_STA);

    WiFi.setSleep(false);

    // WiFiManagerTask tự quản lý STA.
    WiFi.setAutoReconnect(false);

    // AP luôn hoạt động để truy cập Web Server.

    bool apStarted = WiFi.softAP(
        WIFI_AP_SSID,
        WIFI_AP_PASSWORD,
        WIFI_AP_FALLBACK_CHANNEL
    );

    if (apStarted) {

        Serial.println("[WIFI] Configuration AP started");

        Serial.print("[WIFI] AP IP: ");

        Serial.println(WiFi.softAPIP());

    } else {

        Serial.println("[WIFI] AP initialization failed");
    }

    Serial.print("[WIFI] AP SSID: ");

    Serial.println(WIFI_AP_SSID);

    Serial.printf(
        "[WIFI] Initial AP fallback channel: %u\n",
        WIFI_AP_FALLBACK_CHANNEL
    );

    Serial.print("[WIFI] Gateway STA MAC: ");

    Serial.println(WiFi.macAddress());
}

// =====================================================
// WIFI MONITOR TASK
// =====================================================

static void wifi_monitor_task(void *pvParameters)
{
    (void)pvParameters;

    bool previousConnected = false;

    uint32_t lastLogTime = 0;

    while (true) {

        WifiManagerStatus status =
            wifi_get_status();

        const bool connected =
            status.connected;

        if (connected && !previousConnected) {

            Serial.printf(
                "[WIFI MONITOR] Connected to %s\n",
                status.ssid
            );

            Serial.printf(
                "[WIFI MONITOR] IP: %s\n",
                status.ip
            );
        }

        else if (!connected && previousConnected) {

            Serial.println(
                "[WIFI MONITOR] Router disconnected"
            );
        }

        previousConnected = connected;

        // -----------------------------------------
        // PERIODIC STATUS
        // -----------------------------------------

        if (static_cast<uint32_t>(
                millis() - lastLogTime
            ) >= 30000UL) {

            lastLogTime = millis();

            uint8_t channel = 0;

            wifi_second_chan_t second =
                WIFI_SECOND_CHAN_NONE;

            esp_wifi_get_channel(
                &channel,
                &second
            );

            Serial.printf(
                "[WIFI MONITOR] STA=%s | "
                "Channel=%u | AP IP=%s\n",

                connected ? "CONNECTED" : "DISCONNECTED",

                channel,

                WiFi.softAPIP().toString().c_str()
            );
        }

        vTaskDelay(
            pdMS_TO_TICKS(
                WIFI_MONITOR_INTERVAL_MS
            )
        );
    }
}

// =====================================================
// CREATE TASK
// =====================================================

static bool createTask(
    TaskFunction_t task,
    const char *name,
    uint32_t stackSize,
    UBaseType_t priority
) {
    BaseType_t result = xTaskCreate(
        task,
        name,
        stackSize,
        nullptr,
        priority,
        nullptr
    );

    if (result != pdPASS) {

        Serial.printf(
            "[TASK] Failed: %s\n",
            name
        );

        return false;
    }

    Serial.printf(
        "[TASK] Started: %s\n",
        name
    );

    return true;
}

// =====================================================
// SETUP
// =====================================================

void setup()
{
    Serial.begin(115200);

    delay(500);

    Serial.println();

    Serial.println(
        "========================================"
    );

    Serial.println(
        "       SMART FLOOD MONITORING"
    );

    Serial.println(
        "             GATEWAY NODE"
    );

    Serial.println(
        "========================================"
    );

    // =================================================
    // 1. CREATE QUEUES
    // =================================================

    floodQueue = xQueueCreate(
        1,
        sizeof(FloodDataPacket)
    );

    ackQueue = xQueueCreate(
        1,
        sizeof(ConfigAckPacket)
    );

    configQueue = xQueueCreate(
        1,
        sizeof(ConfigRequest)
    );

    if (floodQueue == nullptr ||
        ackQueue == nullptr ||
        configQueue == nullptr) {

        Serial.println(
            "[FATAL] Cannot create ESP-NOW queues"
        );

        while (true) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    // =================================================
    // 2. INITIALIZE SYSTEM PREFERENCES
    // =================================================

    if (!preferences.begin("flood", false)) {

        Serial.println(
            "[FATAL] Cannot initialize NVS"
        );

        while (true) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    float savedHeight = preferences.getFloat(
        "tank_h",
        DEFAULT_TANK_HEIGHT
    );

    if (!isfinite(savedHeight) ||
        savedHeight < MIN_TANK_HEIGHT ||
        savedHeight > MAX_TANK_HEIGHT) {

        savedHeight = DEFAULT_TANK_HEIGHT;

        preferences.putFloat(
            "tank_h",
            savedHeight
        );
    }

    // =================================================
    // 3. INITIALIZE SYSTEM STATE
    // =================================================

    portENTER_CRITICAL(&stateMux);

    systemState.tankHeightCm = savedHeight;

    portEXIT_CRITICAL(&stateMux);

    Serial.printf(
        "[CONFIG] Tank height: %.1f cm\n",
        savedHeight
    );

    // =================================================
    // 4. INITIALIZE WIFI AP
    // =================================================

    setup_wifi();

    // =================================================
    // 5. INITIALIZE WIFI MANAGER
    // =================================================

    if (!wifi_manager_init()) {

        Serial.println(
            "[FATAL] WiFiManager initialization failed"
        );

        while (true) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }


    // =================================================
    // 6. INITIALIZE ESP-NOW
    // =================================================

    bool espnowReady = espnow_init();

    if (!espnowReady) {

        Serial.println(
            "[ESPNOW] Initialization failed"
        );

    } else {

        Serial.println(
            "[ESPNOW] Initialization successful"
        );
    }

    // =================================================
    // 7. CREATE ESPNOW TASK
    // =================================================

    bool espnowTaskOK = createTask(
        espnow_task,
        "ESPNowTask",
        ESPNOW_TASK_STACK,
        ESPNOW_TASK_PRIORITY
    );

    // Initial configuration.

    if (espnowReady && espnowTaskOK) {

        requestTankConfig(savedHeight);
    }

    // =================================================
    // 8. CREATE WIFI MANAGER TASK
    // =================================================

    bool wifiManagerOK = createTask(
        wifi_manager_task,
        "WiFiManagerTask",
        WIFI_MANAGER_STACK,
        WIFI_MANAGER_PRIORITY
    );

    // =================================================
    // 9. CREATE WEB SERVER TASK
    // =================================================

    bool webTaskOK = createTask(
        webserver_task,
        "WebServerTask",
        WEB_TASK_STACK,
        WEB_TASK_PRIORITY
    );

    // =================================================
    // 10. CREATE ALERT TASK
    // =================================================

    bool alertTaskOK = createTask(
        alert_task,
        "AlertTask",
        ALERT_TASK_STACK,
        ALERT_TASK_PRIORITY
    );

    // =================================================
    // 11. CREATE WIFI MONITOR TASK
    // =================================================

    bool wifiMonitorOK = createTask(
        wifi_monitor_task,
        "WiFiMonitorTask",
        WIFI_MONITOR_STACK,
        WIFI_MONITOR_PRIORITY
    );

    // =================================================
    // 12. SYSTEM STATUS
    // =================================================

    if (espnowTaskOK &&
        wifiManagerOK &&
        webTaskOK &&
        alertTaskOK &&
        wifiMonitorOK) {

        Serial.println();

        Serial.println(
            "[SYSTEM] All tasks started successfully"
        );

    } else {

        Serial.println(
            "[SYSTEM] WARNING: Task initialization incomplete"
        );
    }
}

// =====================================================
// LOOP
// =====================================================

void loop()
{
    vTaskDelay(portMAX_DELAY);
}