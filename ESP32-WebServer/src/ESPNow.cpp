
#include "ESPNow.h"

#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include <esp_arduino_version.h>

#include <math.h>
#include <string.h>
#include "Protocol.h"

// =====================================================
// CONFIGURATION
// =====================================================

#define CONFIG_ACK_TIMEOUT_MS       1500UL
#define CONFIG_MAX_ATTEMPTS         4

#define PUMP_ACK_TIMEOUT_MS         1500UL
#define PUMP_MAX_ATTEMPTS           3

#define PUMP_STATUS_TIMEOUT_MS      2500UL

#define ESPNOW_WAIT_MS              20

#define PUMP_COMMAND_QUEUE_LENGTH   4

namespace {

// =====================================================
// PENDING CONFIGURATION
// =====================================================

struct PendingConfig
{
    ConfigPacket packet;

    uint8_t attempts;

    uint32_t lastAttemptMs;

    bool active;
};

static PendingConfig pendingConfig = {};

static uint32_t configSequence = 0;

// =====================================================
// PUMP COMMAND REQUEST
// =====================================================

struct PumpCommandRequest
{
    uint8_t action;
    uint8_t value;
    uint32_t commandId;
};

// =====================================================
// PENDING PUMP COMMAND
// =====================================================

struct PendingPumpCommand
{
    PumpCommandPacket packet;

    uint8_t attempts;

    uint32_t lastAttemptMs;

    bool active;
};

static PendingPumpCommand pendingPump = {};

// =====================================================
// INTERNAL QUEUES
// =====================================================

static QueueHandle_t pumpStatusRxQueue = nullptr;

static QueueHandle_t pumpCommandTxQueue = nullptr;

// =====================================================
// PUMP STATUS SNAPSHOT
// =====================================================

static PumpGatewayStatus pumpGatewayStatus = {};

static portMUX_TYPE pumpStatusMux =
    portMUX_INITIALIZER_UNLOCKED;

static uint32_t pumpCommandSequence = 0;

// =====================================================
// ESP-NOW STATE
// =====================================================

static bool espNowReady = false;

// =====================================================
// CHECK SENSOR MAC
// =====================================================

static bool isSensorMac(const uint8_t *mac)
{
    return mac != nullptr &&
           memcmp(mac, SENSOR_MAC, 6) == 0;
}

// =====================================================
// PROCESS RECEIVED PACKET
// =====================================================

static void processReceivedPacket(
    const uint8_t *mac,
    const uint8_t *incomingData,
    int len
)
{
    if (
        !isSensorMac(mac) ||
        incomingData == nullptr ||
        len <= 0
    )
    {
        return;
    }

    // =============================================
    // 1. FLOOD DATA
    // =============================================

    if (len == sizeof(FloodDataPacket))
    {
        FloodDataPacket packet{};

        memcpy(
            &packet,
            incomingData,
            sizeof(packet)
        );

        if (
            packet.magic != FLOOD_MAGIC ||
            packet.version != FLOOD_PROTOCOL ||
            packet.type != PACKET_FLOOD_DATA
        )
        {
            return;
        }

        if (floodQueue != nullptr)
        {
            xQueueOverwrite(
                floodQueue,
                &packet
            );
        }

        return;
    }

    // =============================================
    // 2. CONFIGURATION ACK
    // =============================================

    if (len == sizeof(ConfigAckPacket))
    {
        ConfigAckPacket ack{};

        memcpy(
            &ack,
            incomingData,
            sizeof(ack)
        );

        if (
            ack.magic != FLOOD_MAGIC ||
            ack.version != FLOOD_PROTOCOL ||
            ack.type != PACKET_CONFIG_ACK
        )
        {
            return;
        }

        if (ackQueue != nullptr)
        {
            xQueueOverwrite(
                ackQueue,
                &ack
            );
        }

        return;
    }

    // =============================================
    // 3. PUMP STATUS
    // =============================================

    if (len == sizeof(PumpStatusPacket))
    {
        PumpStatusPacket packet{};

        memcpy(
            &packet,
            incomingData,
            sizeof(packet)
        );

        if (
            packet.magic != FLOOD_MAGIC ||
            packet.version != FLOOD_PROTOCOL ||
            packet.type != PACKET_PUMP_STATUS
        )
        {
            return;
        }

        if (
            packet.pumpOn > 1 ||
            packet.sensorValid > 1 ||
            packet.sensorFresh > 1 ||
            packet.accepted > 1 ||
            packet.emergencyStop > 1 ||
            packet.runtimeLockout > 1 ||
            packet.mode > PUMP_MODE_MANUAL ||
            packet.reason > PUMP_REASON_RUNTIME_LOCKOUT ||
            !isfinite(packet.waterLevelPercent) ||
            packet.waterLevelPercent < -1.0f ||
            packet.waterLevelPercent > 100.0f
        )
        {
            return;
        }

        if (pumpStatusRxQueue != nullptr)
        {
            // Queue length = 1.
            // Keep the newest pump status.
            xQueueOverwrite(
                pumpStatusRxQueue,
                &packet
            );
        }
    }
}

// =====================================================
// RECEIVE CALLBACK - ESP32 CORE 3.x
// =====================================================

#if ESP_ARDUINO_VERSION_MAJOR >= 3

static void onDataReceived(
    const esp_now_recv_info_t *info,
    const uint8_t *incomingData,
    int len
)
{
    if (info == nullptr)
    {
        return;
    }

    processReceivedPacket(
        info->src_addr,
        incomingData,
        len
    );
}

// =====================================================
// RECEIVE CALLBACK - ESP32 CORE 2.x
// =====================================================

#else

static void onDataReceived(
    const uint8_t *mac,
    const uint8_t *incomingData,
    int len
)
{
    processReceivedPacket(
        mac,
        incomingData,
        len
    );
}

#endif

// =====================================================
// SEND CONFIGURATION
// =====================================================

static void sendPendingConfig()
{
    if (!pendingConfig.active)
    {
        return;
    }

    esp_err_t result = esp_now_send(
        SENSOR_MAC,

        reinterpret_cast<const uint8_t *>(
            &pendingConfig.packet
        ),

        sizeof(ConfigPacket)
    );

    pendingConfig.attempts++;

    pendingConfig.lastAttemptMs = millis();

    Serial.printf(
        "[ESPNOW] CONFIG | "
        "height=%.1f cm | "
        "seq=%lu | "
        "attempt=%u/%u | result=%d\n",

        pendingConfig.packet.tankHeightCm,

        static_cast<unsigned long>(
            pendingConfig.packet.sequence
        ),

        pendingConfig.attempts,

        CONFIG_MAX_ATTEMPTS,

        static_cast<int>(result)
    );
}

// =====================================================
// HANDLE CONFIGURATION ACK
// =====================================================

static void handleConfigAck(
    const ConfigAckPacket &ack
)
{
    if (!pendingConfig.active)
    {
        return;
    }

    if (
        ack.sequence !=
        pendingConfig.packet.sequence
    )
    {
        Serial.println(
            "[ESPNOW] Old configuration ACK ignored"
        );

        return;
    }

    if (ack.status == CONFIG_OK)
    {
        Serial.printf(
            "[ESPNOW] CONFIG APPLIED: %.1f cm\n",
            pendingConfig.packet.tankHeightCm
        );
    }
    else
    {
        Serial.printf(
            "[ESPNOW] CONFIG REJECTED: status=%u\n",
            static_cast<unsigned int>(ack.status)
        );
    }

    pendingConfig.active = false;
}

// =====================================================
// START CONFIGURATION REQUEST
// =====================================================

static void startConfigRequest(
    const ConfigRequest &request
)
{
    if (
        !isfinite(request.tankHeightCm) ||
        request.tankHeightCm < MIN_TANK_HEIGHT ||
        request.tankHeightCm > MAX_TANK_HEIGHT
    )
    {
        Serial.println(
            "[ESPNOW] Invalid configuration request"
        );

        return;
    }

    if (pendingConfig.active)
    {
        Serial.println(
            "[ESPNOW] Replacing previous configuration request"
        );
    }

    ConfigPacket packet{};

    packet.magic = FLOOD_MAGIC;
    packet.version = FLOOD_PROTOCOL;
    packet.type = PACKET_CONFIG;

    ++configSequence;

    if (configSequence == 0)
    {
        ++configSequence;
    }

    packet.sequence = configSequence;

    packet.tankHeightCm =
        request.tankHeightCm;

    pendingConfig.packet = packet;

    pendingConfig.attempts = 0;

    pendingConfig.lastAttemptMs = 0;

    pendingConfig.active = true;

    Serial.printf(
        "[ESPNOW] New tank configuration: %.1f cm\n",
        request.tankHeightCm
    );

    sendPendingConfig();
}

// =====================================================
// CONFIGURATION RETRY
// =====================================================

static void handleConfigRetry()
{
    if (!pendingConfig.active)
    {
        return;
    }

    const uint32_t elapsed =
        millis() - pendingConfig.lastAttemptMs;

    if (elapsed < CONFIG_ACK_TIMEOUT_MS)
    {
        return;
    }

    if (
        pendingConfig.attempts >=
        CONFIG_MAX_ATTEMPTS
    )
    {
        Serial.printf(
            "[ESPNOW] CONFIG FAILED: seq=%lu\n",
            static_cast<unsigned long>(
                pendingConfig.packet.sequence
            )
        );

        pendingConfig.active = false;

        return;
    }

    Serial.println(
        "[ESPNOW] Configuration ACK timeout. Retrying..."
    );

    sendPendingConfig();
}

// =====================================================
// SEND PUMP COMMAND
// =====================================================

static void sendPendingPumpCommand()
{
    if (!pendingPump.active)
    {
        return;
    }

    const esp_err_t result = esp_now_send(
        SENSOR_MAC,

        reinterpret_cast<const uint8_t *>(
            &pendingPump.packet
        ),

        sizeof(PumpCommandPacket)
    );

    pendingPump.attempts++;

    pendingPump.lastAttemptMs = millis();

    const char *actionText =
        pendingPump.packet.action == PUMP_COMMAND_ACTION_SET_MODE
            ? "SET_MODE"
            : "SET_MANUAL_STATE";

    const char *valueText = "INVALID";
    if (pendingPump.packet.action == PUMP_COMMAND_ACTION_SET_MODE)
    {
        valueText = pendingPump.packet.value == PUMP_MODE_AUTO
            ? "AUTO"
            : "MANUAL";
    }
    else if (pendingPump.packet.action == PUMP_COMMAND_ACTION_SET_STATE)
    {
        valueText = pendingPump.packet.value ? "ON" : "OFF";
    }

    Serial.printf(
        "[ESPNOW] PUMP COMMAND | action=%s | value=%s | "
        "id=%lu | attempt=%u/%u | result=%d\n",
        actionText,
        valueText,
        static_cast<unsigned long>(pendingPump.packet.commandId),
        pendingPump.attempts,
        PUMP_MAX_ATTEMPTS,
        static_cast<int>(result)
    );
}

// =====================================================
// PROCESS PUMP STATUS
// =====================================================

static void processPumpStatus(
    const PumpStatusPacket &packet
)
{
    portENTER_CRITICAL(&pumpStatusMux);

    pumpGatewayStatus.known = true;

    pumpGatewayStatus.pumpOn =
        packet.pumpOn != 0;

    pumpGatewayStatus.mode =
        packet.mode;

    pumpGatewayStatus.sensorValid =
        packet.sensorValid != 0;

    pumpGatewayStatus.sensorFresh =
        packet.sensorFresh != 0;

    pumpGatewayStatus.lastCommandAccepted =
        packet.accepted != 0;

    pumpGatewayStatus.emergencyStop =
        packet.emergencyStop != 0;

    pumpGatewayStatus.runtimeLockout =
        packet.runtimeLockout != 0;

    pumpGatewayStatus.reason =
        packet.reason;

    pumpGatewayStatus.waterLevelPercent =
        packet.waterLevelPercent;

    pumpGatewayStatus.runTimeMs =
        packet.runTimeMs;

    pumpGatewayStatus.commandId =
        packet.commandId;

    pumpGatewayStatus.lastUpdateMs =
        millis();

    pumpGatewayStatus.requestFailed = false;

    // =============================================
    // CHECK COMMAND RESPONSE
    // =============================================

    if (
        pendingPump.active &&
        packet.commandId ==
        pendingPump.packet.commandId
    )
    {
        pumpGatewayStatus.pending = false;

        pumpGatewayStatus.lastCommandAccepted =
            packet.accepted != 0;

        pendingPump.active = false;

        Serial.printf(
            "[ESPNOW] PUMP COMMAND RESULT | "
            "id=%lu | accepted=%s | pump=%s\n",

            static_cast<unsigned long>(
                packet.commandId
            ),

            packet.accepted
                ? "YES"
                : "NO",

            packet.pumpOn
                ? "ON"
                : "OFF"
        );
    }

    portEXIT_CRITICAL(&pumpStatusMux);
}

// =====================================================
// PUMP COMMAND RETRY
// =====================================================

static void handlePumpCommandRetry()
{
    if (!pendingPump.active)
    {
        return;
    }

    const uint32_t elapsed =
        millis() - pendingPump.lastAttemptMs;

    if (elapsed < PUMP_ACK_TIMEOUT_MS)
    {
        return;
    }

    if (
        pendingPump.attempts >=
        PUMP_MAX_ATTEMPTS
    )
    {
        Serial.printf(
            "[ESPNOW] PUMP COMMAND FAILED: id=%lu\n",
            static_cast<unsigned long>(
                pendingPump.packet.commandId
            )
        );

        pendingPump.active = false;

        portENTER_CRITICAL(&pumpStatusMux);

        pumpGatewayStatus.pending = false;

        pumpGatewayStatus.requestFailed = true;

        pumpGatewayStatus.lastCommandAccepted = false;

        portEXIT_CRITICAL(&pumpStatusMux);

        return;
    }

    Serial.println(
        "[ESPNOW] Pump status timeout. Retrying command..."
    );

    sendPendingPumpCommand();
}

// =====================================================
// START PUMP COMMAND
// =====================================================

static void startPumpCommand(
    const PumpCommandRequest &request
)
{
    if (!espNowReady)
    {
        return;
    }

    if (pendingPump.active)
    {
        Serial.println(
            "[ESPNOW] Another pump command is pending"
        );

        return;
    }

    PumpCommandPacket packet{};

    packet.magic = FLOOD_MAGIC;

    packet.version = FLOOD_PROTOCOL;

    packet.type = PACKET_PUMP_COMMAND;

    packet.commandId = request.commandId;
    packet.action = request.action;
    packet.value = request.value;

    pendingPump.packet = packet;

    pendingPump.attempts = 0;

    pendingPump.lastAttemptMs = 0;

    pendingPump.active = true;

    sendPendingPumpCommand();
}

// Shared enqueue path for MANUAL state commands and mode changes.
static bool enqueuePumpCommand(
    uint8_t action,
    uint8_t value,
    uint32_t &commandId
)
{
    if (!espNowReady || pumpCommandTxQueue == nullptr)
    {
        return false;
    }

    const bool validStateCommand =
        action == PUMP_COMMAND_ACTION_SET_STATE && value <= 1;
    const bool validModeCommand =
        action == PUMP_COMMAND_ACTION_SET_MODE && value <= PUMP_MODE_MANUAL;

    if (!validStateCommand && !validModeCommand)
    {
        return false;
    }

    PumpCommandRequest request{};

    portENTER_CRITICAL(&pumpStatusMux);

    if (pumpGatewayStatus.pending)
    {
        portEXIT_CRITICAL(&pumpStatusMux);
        return false;
    }

    ++pumpCommandSequence;
    if (pumpCommandSequence == 0)
    {
        ++pumpCommandSequence;
    }

    request.action = action;
    request.value = value;
    request.commandId = pumpCommandSequence;

    pumpGatewayStatus.pending = true;
    pumpGatewayStatus.requestFailed = false;
    pumpGatewayStatus.lastCommandAccepted = false;
    pumpGatewayStatus.commandId = request.commandId;

    portEXIT_CRITICAL(&pumpStatusMux);

    if (xQueueSend(pumpCommandTxQueue, &request, 0) != pdTRUE)
    {
        portENTER_CRITICAL(&pumpStatusMux);
        if (pumpGatewayStatus.commandId == request.commandId)
        {
            pumpGatewayStatus.pending = false;
            pumpGatewayStatus.requestFailed = true;
        }
        portEXIT_CRITICAL(&pumpStatusMux);
        return false;
    }

    commandId = request.commandId;

    Serial.printf(
        "[ESPNOW] Pump request queued: action=%u value=%u id=%lu\n",
        static_cast<unsigned int>(action),
        static_cast<unsigned int>(value),
        static_cast<unsigned long>(commandId)
    );

    return true;
}

} // namespace

// =====================================================
// INITIALIZE ESP-NOW
// =====================================================

bool espnow_init()
{
    if (espNowReady)
    {
        return true;
    }

    wifi_mode_t wifiMode = WIFI_MODE_NULL;

    esp_err_t modeResult =
        esp_wifi_get_mode(&wifiMode);

    if (
        modeResult != ESP_OK ||
        (wifiMode & WIFI_MODE_AP) == 0
    )
    {
        Serial.println(
            "[ESPNOW] SoftAP is not active"
        );

        return false;
    }

    uint8_t activeChannel = 0;

    wifi_second_chan_t activeSecondChannel =
        WIFI_SECOND_CHAN_NONE;

    if (
        esp_wifi_get_channel(
            &activeChannel,
            &activeSecondChannel
        ) != ESP_OK ||
        activeChannel == 0
    )
    {
        Serial.println(
            "[ESPNOW] Cannot determine AP channel"
        );

        return false;
    }

    Serial.printf(
        "[ESPNOW] YoloUNO AP MAC: %s\n",
        WiFi.softAPmacAddress().c_str()
    );

    Serial.printf(
        "[ESPNOW] Initial channel: %u\n",
        activeChannel
    );

    // =============================================
    // INITIALIZE ESP-NOW
    // =============================================

    esp_err_t result = esp_now_init();

    if (result != ESP_OK)
    {
        Serial.printf(
            "[ESPNOW] Init failed: %d\n",
            static_cast<int>(result)
        );

        return false;
    }

    // =============================================
    // CREATE PUMP QUEUES
    // =============================================

    pumpStatusRxQueue = xQueueCreate(
        1,
        sizeof(PumpStatusPacket)
    );

    pumpCommandTxQueue = xQueueCreate(
        PUMP_COMMAND_QUEUE_LENGTH,
        sizeof(PumpCommandRequest)
    );

    if (
        pumpStatusRxQueue == nullptr ||
        pumpCommandTxQueue == nullptr
    )
    {
        Serial.println(
            "[ESPNOW] Pump queue creation failed"
        );

        esp_now_deinit();

        return false;
    }

    // =============================================
    // REGISTER RECEIVE CALLBACK
    // =============================================

    result = esp_now_register_recv_cb(
        onDataReceived
    );

    if (result != ESP_OK)
    {
        Serial.println(
            "[ESPNOW] Callback registration failed"
        );

        esp_now_deinit();

        return false;
    }

    // =============================================
    // ADD SENSOR NODE PEER
    // =============================================

    esp_now_peer_info_t peer{};

    memcpy(
        peer.peer_addr,
        SENSOR_MAC,
        6
    );

    peer.channel = 0;

    peer.ifidx = WIFI_IF_AP;

    peer.encrypt = false;

    if (esp_now_is_peer_exist(SENSOR_MAC))
    {
        esp_now_del_peer(SENSOR_MAC);
    }

    result = esp_now_add_peer(&peer);

    if (result != ESP_OK)
    {
        Serial.printf(
            "[ESPNOW] Add peer failed: %d\n",
            static_cast<int>(result)
        );

        esp_now_deinit();

        return false;
    }

    // =============================================
    // CHECK CHANNEL
    // =============================================

    uint8_t primaryChannel = 0;

    wifi_second_chan_t secondaryChannel =
        WIFI_SECOND_CHAN_NONE;

    if (
        esp_wifi_get_channel(
            &primaryChannel,
            &secondaryChannel
        ) == ESP_OK
    )
    {
        Serial.printf(
            "[ESPNOW] Initialized on channel %u\n",
            primaryChannel
        );
    }

    espNowReady = true;

    Serial.println(
        "[ESPNOW] Initialization successful"
    );

    return true;
}

// =====================================================
// REQUEST TANK CONFIGURATION
// =====================================================

bool requestTankConfig(float height)
{
    if (
        configQueue == nullptr ||
        !isfinite(height) ||
        height < MIN_TANK_HEIGHT ||
        height > MAX_TANK_HEIGHT
    )
    {
        return false;
    }

    ConfigRequest request{};

    request.tankHeightCm = height;

    request.sequence = 0;

    return xQueueOverwrite(
        configQueue,
        &request
    ) == pdPASS;
}

// =====================================================
// REQUEST PUMP STATE
// =====================================================

bool requestPumpState(
    bool turnOn,
    uint32_t &commandId
)
{
    return enqueuePumpCommand(
        PUMP_COMMAND_ACTION_SET_STATE,
        turnOn ? 1 : 0,
        commandId
    );
}

// =====================================================
// REQUEST PUMP MODE
// =====================================================

bool requestPumpMode(
    bool autoMode,
    uint32_t &commandId
)
{
    return enqueuePumpCommand(
        PUMP_COMMAND_ACTION_SET_MODE,
        autoMode ? PUMP_MODE_AUTO : PUMP_MODE_MANUAL,
        commandId
    );
}

// =====================================================
// GET PUMP STATUS SNAPSHOT
// =====================================================

PumpGatewayStatus getPumpGatewayStatus()
{
    PumpGatewayStatus snapshot{};

    portENTER_CRITICAL(&pumpStatusMux);

    snapshot = pumpGatewayStatus;

    portEXIT_CRITICAL(&pumpStatusMux);

    // Sensor Node gửi status định kỳ 500ms.
    // Nếu quá timeout thì coi như mất kết nối.

    const uint32_t now = millis();

    snapshot.connected =
        espNowReady &&
        snapshot.known &&
        snapshot.lastUpdateMs != 0 &&
        static_cast<uint32_t>(
            now - snapshot.lastUpdateMs
        ) <= PUMP_STATUS_TIMEOUT_MS;

    return snapshot;
}

// =====================================================
// PUMP MODE TEXT
// =====================================================

const char* pumpModeText(uint8_t mode)
{
    switch (mode)
    {
        case PUMP_MODE_AUTO:
            return "AUTO";

        case PUMP_MODE_MANUAL:
            return "MANUAL";

        default:
            return "UNKNOWN";
    }
}

// =====================================================
// PUMP REASON TEXT
// =====================================================

const char* pumpReasonText(uint8_t reason)
{
    switch (reason)
    {
        case PUMP_REASON_OFF_AT_BOOT:
            return "OFF_AT_BOOT";

        case PUMP_REASON_WAITING_FOR_SENSOR:
            return "WAITING_FOR_SENSOR";

        case PUMP_REASON_SENSOR_INVALID:
            return "SENSOR_INVALID";

        case PUMP_REASON_SENSOR_STALE:
            return "SENSOR_STALE";

        case PUMP_REASON_WATER_TOO_LOW:
            return "WATER_TOO_LOW";

        case PUMP_REASON_AUTO_START:
            return "AUTO_START";

        case PUMP_REASON_AUTO_RUNNING:
            return "AUTO_RUNNING";

        case PUMP_REASON_AUTO_STOP:
            return "AUTO_STOP";

        case PUMP_REASON_AUTO_STANDBY:
            return "AUTO_STANDBY";

        case PUMP_REASON_MANUAL_ON:
            return "MANUAL_ON";

        case PUMP_REASON_MANUAL_OFF:
            return "MANUAL_OFF";

        case PUMP_REASON_EMERGENCY_STOP:
            return "EMERGENCY_STOP";

        case PUMP_REASON_MAX_RUNTIME:
            return "MAX_RUNTIME";

        case PUMP_REASON_RUNTIME_LOCKOUT:
            return "RUNTIME_LOCKOUT";

        default:
            return "UNKNOWN";
    }
}

// =====================================================
// ESP-NOW TASK
// =====================================================

void espnow_task(void *pvParameters)
{
    (void)pvParameters;

    if (!espNowReady)
    {
        Serial.println(
            "[ESPNOW] Task started while ESP-NOW is not ready"
        );

        vTaskDelete(nullptr);
        return;
    }

    Serial.println(
        "[ESPNOW] ESPNowTask started"
    );

    FloodDataPacket data{};

    ConfigAckPacket ack{};

    ConfigRequest configRequest{};

    PumpStatusPacket pumpStatus{};

    PumpCommandRequest pumpRequest{};

    while (true)
    {
        // =============================================
        // 1. RECEIVE SENSOR DATA
        // =============================================

        if (floodQueue != nullptr)
        {
            if (
                xQueueReceive(
                    floodQueue,
                    &data,
                    pdMS_TO_TICKS(ESPNOW_WAIT_MS)
                ) == pdTRUE
            )
            {
                updateSystemState(data);

                Serial.printf(
                    "[ESPNOW] DATA | "
                    "seq=%lu | "
                    "distance=%.1f cm | "
                    "water=%.1f cm | "
                    "tank=%.1f cm | valid=%u\n",

                    static_cast<unsigned long>(
                        data.sequence
                    ),

                    data.distanceCm,

                    data.waterLevelCm,

                    data.tankHeightCm,

                    static_cast<unsigned int>(
                        data.valid
                    )
                );
            }
        }
        else
        {
            vTaskDelay(
                pdMS_TO_TICKS(ESPNOW_WAIT_MS)
            );
        }

        // =============================================
        // 2. PROCESS CONFIGURATION ACK
        // =============================================

        if (
            ackQueue != nullptr &&
            xQueueReceive(
                ackQueue,
                &ack,
                0
            ) == pdTRUE
        )
        {
            handleConfigAck(ack);
        }

        // =============================================
        // 3. PROCESS TANK CONFIGURATION REQUEST
        // =============================================

        if (
            configQueue != nullptr &&
            xQueueReceive(
                configQueue,
                &configRequest,
                0
            ) == pdTRUE
        )
        {
            startConfigRequest(configRequest);
        }

        handleConfigRetry();

        // =============================================
        // 4. PROCESS PUMP STATUS FROM SENSOR NODE
        // =============================================

        while (
            pumpStatusRxQueue != nullptr &&
            xQueueReceive(
                pumpStatusRxQueue,
                &pumpStatus,
                0
            ) == pdTRUE
        )
        {
            processPumpStatus(pumpStatus);
        }

        // =============================================
        // 5. PROCESS PUMP COMMAND REQUEST
        // =============================================

        if (
            pumpCommandTxQueue != nullptr &&
            xQueueReceive(
                pumpCommandTxQueue,
                &pumpRequest,
                0
            ) == pdTRUE
        )
        {
            startPumpCommand(pumpRequest);
        }

        // =============================================
        // 6. PUMP COMMAND RETRY
        // =============================================

        handlePumpCommandRetry();
    }
}
