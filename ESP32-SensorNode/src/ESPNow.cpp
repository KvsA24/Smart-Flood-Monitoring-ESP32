
#include "ESPNow.h"

#include "global.h"
#include "TankConfig.h"
#include "Protocol.h"
#include "PumpManager.h"

#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_arduino_version.h>

#include <math.h>
#include <string.h>

// =====================================================
// WIFI CONFIGURATION
// =====================================================

#ifndef GATEWAY_AP_SSID
#define GATEWAY_AP_SSID "FloodMonitor-ESP32"
#endif

#ifndef GATEWAY_AP_PASSWORD
#define GATEWAY_AP_PASSWORD "12345678"
#endif

#define GATEWAY_AP_CONNECT_TIMEOUT_MS 20000UL
#define GATEWAY_AP_RETRY_DELAY_MS       250UL

// =====================================================
// QUEUE CONFIGURATION
// =====================================================

#define ESPNOW_TX_QUEUE_LENGTH       1
#define ESPNOW_CONFIG_QUEUE_LENGTH   3
#define ESPNOW_ACK_QUEUE_LENGTH      3

// =====================================================
// GATEWAY MAC
// =====================================================

static uint8_t GATEWAY_MAC[6] = {0};

// =====================================================
// INTERNAL STRUCTURES
// =====================================================

struct EspNowAckRequest
{
    uint32_t sequence;
    uint8_t status;
};

// =====================================================
// INTERNAL QUEUES
// =====================================================

static QueueHandle_t espNowTxQueue = nullptr;

static QueueHandle_t espNowConfigRxQueue = nullptr;

static QueueHandle_t espNowAckQueue = nullptr;

// =====================================================
// EXTERNAL QUEUES
// =====================================================

static QueueHandle_t sensorConfigQueue = nullptr;

static QueueHandle_t pumpCommandQueueHandle = nullptr;

static QueueHandle_t pumpStatusQueueHandle = nullptr;

// =====================================================
// STATE
// =====================================================

static bool espNowReady = false;

static uint32_t txSequence = 0;

// =====================================================
// CHECK GATEWAY MAC
// =====================================================

static bool isGatewayMac(const uint8_t *mac)
{
    return mac != nullptr &&
           memcmp(mac, GATEWAY_MAC, 6) == 0;
}

// =====================================================
// PROCESS RECEIVED PACKET
// =====================================================

static void processReceivedPacket(
    const uint8_t *mac,
    const uint8_t *data,
    int len
)
{
    if (
        !isGatewayMac(mac) ||
        data == nullptr ||
        len <= 0
    )
    {
        return;
    }

    // =============================================
    // 1. TANK CONFIGURATION
    // =============================================

    if (len == sizeof(ConfigPacket))
    {
        ConfigPacket packet{};

        memcpy(
            &packet,
            data,
            sizeof(packet)
        );

        if (
            packet.magic != FLOOD_MAGIC ||
            packet.version != FLOOD_PROTOCOL ||
            packet.type != PACKET_CONFIG
        )
        {
            return;
        }

        if (espNowConfigRxQueue != nullptr)
        {
            if (
                xQueueSend(
                    espNowConfigRxQueue,
                    &packet,
                    0
                ) != pdTRUE
            )
            {
                Serial.println(
                    "[ESPNOW] Config RX queue full"
                );
            }
        }

        return;
    }

    // =============================================
    // 2. PUMP COMMAND
    // =============================================

    if (len == sizeof(PumpCommandPacket))
    {
        PumpCommandPacket packet{};

        memcpy(
            &packet,
            data,
            sizeof(packet)
        );

        if (
            packet.magic != FLOOD_MAGIC ||
            packet.version != FLOOD_PROTOCOL ||
            packet.type != PACKET_PUMP_COMMAND ||
            packet.commandId == 0 ||
            packet.action > PUMP_COMMAND_ACTION_SET_MODE ||
            packet.value > 1
        )
        {
            Serial.println(
                "[ESPNOW] Invalid pump command packet"
            );
            return;
        }

        if (pumpCommandQueueHandle == nullptr)
        {
            Serial.println(
                "[ESPNOW] Pump command queue unavailable"
            );
            return;
        }

        PumpCommand command{};
        command.commandId = packet.commandId;
        command.state = false;

        if (packet.action == PUMP_COMMAND_ACTION_SET_STATE)
        {
            command.type = PumpCommandType::SET_MANUAL_STATE;
            command.mode = PumpMode::MANUAL;
            command.state = packet.value != 0;
        }
        else // PUMP_COMMAND_ACTION_SET_MODE
        {
            command.type = PumpCommandType::SET_MODE;
            command.mode = packet.value == PUMP_MODE_AUTO
                ? PumpMode::AUTO
                : PumpMode::MANUAL;
        }

        // Callback chỉ chuyển command vào Queue.
        // PumpTask mới xử lý và điều khiển relay.
        if (xQueueSend(pumpCommandQueueHandle, &command, 0) != pdTRUE)
        {
            Serial.println(
                "[ESPNOW] Pump command queue full"
            );
            return;
        }

        if (packet.action == PUMP_COMMAND_ACTION_SET_MODE)
        {
            Serial.printf(
                "[ESPNOW] PUMP MODE COMMAND RECEIVED | id=%lu | mode=%s\n",
                static_cast<unsigned long>(command.commandId),
                command.mode == PumpMode::AUTO ? "AUTO" : "MANUAL"
            );
        }
        else
        {
            Serial.printf(
                "[ESPNOW] MANUAL PUMP COMMAND RECEIVED | id=%lu | state=%s\n",
                static_cast<unsigned long>(command.commandId),
                command.state ? "ON" : "OFF"
            );
        }

        return;
    }
}

// =====================================================
// RECEIVE CALLBACK
// =====================================================

#if ESP_ARDUINO_VERSION_MAJOR >= 3

static void onDataReceived(
    const esp_now_recv_info_t *info,
    const uint8_t *data,
    int len
)
{
    if (info == nullptr)
    {
        return;
    }

    processReceivedPacket(
        info->src_addr,
        data,
        len
    );
}

#else

static void onDataReceived(
    const uint8_t *mac,
    const uint8_t *data,
    int len
)
{
    processReceivedPacket(
        mac,
        data,
        len
    );
}

#endif

// =====================================================
// SEND CALLBACK
// =====================================================

#if ESP_ARDUINO_VERSION_MAJOR >= 3

static void onDataSent(
    const wifi_tx_info_t *txInfo,
    esp_now_send_status_t status
)
{
    if (status == ESP_NOW_SEND_SUCCESS)
    {
        Serial.println(
            "[ESPNOW] MAC delivery success"
        );
    }
    else
    {
        Serial.println(
            "[ESPNOW] MAC delivery failed"
        );
    }
}

#else

static void onDataSent(
    const uint8_t *mac,
    esp_now_send_status_t status
)
{
    if (status == ESP_NOW_SEND_SUCCESS)
    {
        Serial.println(
            "[ESPNOW] MAC delivery success"
        );
    }
    else
    {
        Serial.println(
            "[ESPNOW] MAC delivery failed"
        );
    }
}

#endif

// =====================================================
// SEND FLOOD DATA
// =====================================================

static void sendFloodData(
    const WaterData &data
)
{
    if (!espNowReady)
    {
        return;
    }

    FloodDataPacket packet{};

    packet.magic = FLOOD_MAGIC;

    packet.version = FLOOD_PROTOCOL;

    packet.type = PACKET_FLOOD_DATA;

    packet.sequence = txSequence++;

    packet.distanceCm =
        data.sensor_distance_cm;

    packet.waterLevelCm =
        data.water_level_cm;

    packet.tankHeightCm =
        data.tank_height_cm;

    packet.valid =
        data.valid ? 1 : 0;

    esp_err_t result = esp_now_send(
        GATEWAY_MAC,

        reinterpret_cast<const uint8_t *>(&packet),

        sizeof(packet)
    );

    if (result != ESP_OK)
    {
        Serial.printf(
            "[ESPNOW] DATA send failed: %s\n",
            esp_err_to_name(result)
        );
    }
    else
    {
        Serial.printf(
            "[ESPNOW] DATA sent: seq=%lu\n",
            static_cast<unsigned long>(
                packet.sequence
            )
        );
    }
}

// =====================================================
// SEND CONFIGURATION ACK
// =====================================================

static void sendConfigAck(
    const EspNowAckRequest &request
)
{
    if (!espNowReady)
    {
        return;
    }

    ConfigAckPacket ack{};

    ack.magic = FLOOD_MAGIC;

    ack.version = FLOOD_PROTOCOL;

    ack.type = PACKET_CONFIG_ACK;

    ack.sequence = request.sequence;

    ack.status = request.status;

    esp_err_t result = esp_now_send(
        GATEWAY_MAC,

        reinterpret_cast<const uint8_t *>(&ack),

        sizeof(ack)
    );

    if (result != ESP_OK)
    {
        Serial.printf(
            "[ESPNOW] ACK send failed: %s\n",
            esp_err_to_name(result)
        );
    }
    else
    {
        Serial.printf(
            "[ESPNOW] ACK sent: seq=%lu status=%u\n",

            static_cast<unsigned long>(
                ack.sequence
            ),

            ack.status
        );
    }
}

// =====================================================
// SEND PUMP STATUS
// =====================================================

static void sendPumpStatus(
    const PumpStatus &status
)
{
    if (!espNowReady)
    {
        return;
    }

    PumpStatusPacket packet{};

    packet.magic = FLOOD_MAGIC;

    packet.version = FLOOD_PROTOCOL;

    packet.type = PACKET_PUMP_STATUS;

    packet.commandId =
        status.lastCommandId;

    packet.pumpOn =
        status.pumpOn ? 1 : 0;

    packet.mode =
        static_cast<uint8_t>(status.mode);

    packet.sensorValid =
        status.sensorValid ? 1 : 0;

    packet.sensorFresh =
        status.sensorFresh ? 1 : 0;

    packet.accepted =
        status.lastCommandAccepted ? 1 : 0;

    packet.reason =
        static_cast<uint8_t>(status.reason);

    packet.emergencyStop =
        status.emergencyStop ? 1 : 0;

    packet.runtimeLockout =
        status.runtimeLockout ? 1 : 0;

    packet.waterLevelPercent =
        status.waterLevelPercent;

    packet.runTimeMs =
        status.runTimeMs;

    esp_err_t result = esp_now_send(
        GATEWAY_MAC,

        reinterpret_cast<const uint8_t *>(&packet),

        sizeof(packet)
    );

    if (result != ESP_OK)
    {
        Serial.printf(
            "[ESPNOW] PUMP STATUS send failed: %s\n",
            esp_err_to_name(result)
        );
    }
    else
    {
        Serial.printf(
            "[ESPNOW] PUMP STATUS | "
            "id=%lu | "
            "pump=%s | "
            "mode=%u | "
            "accepted=%u | "
            "reason=%u\n",

            static_cast<unsigned long>(
                packet.commandId
            ),

            packet.pumpOn
                ? "ON"
                : "OFF",

            packet.mode,

            packet.accepted,

            packet.reason
        );
    }
}

// =====================================================
// PROCESS CONFIGURATION FROM GATEWAY
// =====================================================

static void processReceivedConfig(
    const ConfigPacket &packet
)
{
    if (
        !isfinite(packet.tankHeightCm) ||
        packet.tankHeightCm <= 0.0f
    )
    {
        Serial.println(
            "[ESPNOW] Invalid tank height"
        );

        espnow_config_applied(
            packet.sequence,
            false
        );

        return;
    }

    TankConfig config{};

    config.tank_height =
        packet.tankHeightCm;

    config.sequence =
        packet.sequence;

    config.ack_required = true;

    if (
        xQueueOverwrite(
            sensorConfigQueue,
            &config
        ) != pdPASS
    )
    {
        Serial.println(
            "[ESPNOW] Failed to forward configuration"
        );

        espnow_config_applied(
            packet.sequence,
            false
        );

        return;
    }

    Serial.printf(
        "[ESPNOW] Config forwarded: %.2f cm | seq=%lu\n",

        config.tank_height,

        static_cast<unsigned long>(
            config.sequence
        )
    );
}

// =====================================================
// CONNECT TO YOLOUNO SOFTAP
// =====================================================

static bool connectToGatewaySoftAP()
{
    Serial.println(
        "[WIFI] Connecting Sensor Node to YoloUNO SoftAP..."
    );

    Serial.printf(
        "[WIFI] Gateway AP SSID: %s\n",
        GATEWAY_AP_SSID
    );

    WiFi.persistent(false);

    WiFi.mode(WIFI_STA);

    WiFi.setSleep(false);

    WiFi.setAutoReconnect(true);

    const bool alreadyConnected =
        WiFi.status() == WL_CONNECTED &&
        WiFi.SSID() == String(GATEWAY_AP_SSID);

    if (!alreadyConnected)
    {
        WiFi.disconnect(false, false);

        vTaskDelay(
            pdMS_TO_TICKS(150)
        );

        WiFi.begin(
            GATEWAY_AP_SSID,
            GATEWAY_AP_PASSWORD
        );
    }

    const uint32_t startedAt = millis();

    while (
        WiFi.status() != WL_CONNECTED &&
        static_cast<uint32_t>(
            millis() - startedAt
        ) < GATEWAY_AP_CONNECT_TIMEOUT_MS
    )
    {
        vTaskDelay(
            pdMS_TO_TICKS(
                GATEWAY_AP_RETRY_DELAY_MS
            )
        );
    }

    if (WiFi.status() != WL_CONNECTED)
    {
        Serial.println(
            "[WIFI] Cannot connect to YoloUNO SoftAP (timeout)"
        );

        return false;
    }

    const uint8_t *gatewayBssid =
        WiFi.BSSID();

    if (gatewayBssid == nullptr)
    {
        Serial.println(
            "[WIFI] Cannot read Gateway SoftAP BSSID"
        );

        return false;
    }

    memcpy(
        GATEWAY_MAC,
        gatewayBssid,
        sizeof(GATEWAY_MAC)
    );

    uint8_t currentChannel = WiFi.channel();

    wifi_second_chan_t secondChannel =
        WIFI_SECOND_CHAN_NONE;

    if (
        esp_wifi_get_channel(
            &currentChannel,
            &secondChannel
        ) != ESP_OK ||
        currentChannel == 0
    )
    {
        Serial.println(
            "[WIFI] Cannot determine current channel"
        );

        return false;
    }

    Serial.println(
        "[WIFI] Connected to YoloUNO SoftAP"
    );

    Serial.printf(
        "[WIFI] Sensor STA MAC: %s\n",
        WiFi.macAddress().c_str()
    );

    Serial.printf(
        "[WIFI] Gateway AP BSSID: "
        "%02X:%02X:%02X:%02X:%02X:%02X\n",

        GATEWAY_MAC[0],
        GATEWAY_MAC[1],
        GATEWAY_MAC[2],
        GATEWAY_MAC[3],
        GATEWAY_MAC[4],
        GATEWAY_MAC[5]
    );

    Serial.printf(
        "[WIFI] Shared channel: %u\n",
        currentChannel
    );

    Serial.printf(
        "[WIFI] Sensor IP: %s\n",
        WiFi.localIP().toString().c_str()
    );

    return true;
}

// =====================================================
// INITIALIZATION
// =====================================================

bool espnow_init(
    QueueHandle_t configQueue,
    QueueHandle_t pumpCommandQueue,
    QueueHandle_t pumpStatusQueue
)
{
    if (espNowReady)
    {
        return true;
    }

    if (
        configQueue == nullptr ||
        pumpCommandQueue == nullptr ||
        pumpStatusQueue == nullptr
    )
    {
        Serial.println(
            "[ESPNOW] Invalid external queue"
        );

        return false;
    }

    sensorConfigQueue =
        configQueue;

    pumpCommandQueueHandle =
        pumpCommandQueue;

    pumpStatusQueueHandle =
        pumpStatusQueue;

    // =============================================
    // CREATE INTERNAL QUEUES
    // =============================================

    espNowTxQueue = xQueueCreate(
        ESPNOW_TX_QUEUE_LENGTH,
        sizeof(WaterData)
    );

    espNowConfigRxQueue = xQueueCreate(
        ESPNOW_CONFIG_QUEUE_LENGTH,
        sizeof(ConfigPacket)
    );

    espNowAckQueue = xQueueCreate(
        ESPNOW_ACK_QUEUE_LENGTH,
        sizeof(EspNowAckRequest)
    );

    if (
        espNowTxQueue == nullptr ||
        espNowConfigRxQueue == nullptr ||
        espNowAckQueue == nullptr
    )
    {
        Serial.println(
            "[ESPNOW] Internal queue creation failed"
        );

        return false;
    }

    // =============================================
    // CONNECT TO GATEWAY
    // =============================================

    if (!connectToGatewaySoftAP())
    {
        return false;
    }

    const uint8_t zeroMac[6] =
        {0, 0, 0, 0, 0, 0};

    if (
        memcmp(
            GATEWAY_MAC,
            zeroMac,
            sizeof(GATEWAY_MAC)
        ) == 0
    )
    {
        Serial.println(
            "[ESPNOW] Gateway MAC unavailable"
        );

        return false;
    }

    // =============================================
    // INITIALIZE ESP-NOW
    // =============================================

    esp_err_t result = esp_now_init();

    if (result != ESP_OK)
    {
        Serial.printf(
            "[ESPNOW] Init failed: %s\n",
            esp_err_to_name(result)
        );

        return false;
    }

    // =============================================
    // REGISTER CALLBACKS
    // =============================================

    result = esp_now_register_send_cb(
        onDataSent
    );

    if (result != ESP_OK)
    {
        Serial.println(
            "[ESPNOW] Send callback registration failed"
        );

        esp_now_deinit();

        return false;
    }

    result = esp_now_register_recv_cb(
        onDataReceived
    );

    if (result != ESP_OK)
    {
        Serial.println(
            "[ESPNOW] Receive callback registration failed"
        );

        esp_now_deinit();

        return false;
    }

    // =============================================
    // ADD GATEWAY PEER
    // =============================================

    esp_now_peer_info_t peer{};

    memcpy(
        peer.peer_addr,
        GATEWAY_MAC,
        6
    );

    peer.channel = 0;

    peer.ifidx = WIFI_IF_STA;

    peer.encrypt = false;

    if (esp_now_is_peer_exist(GATEWAY_MAC))
    {
        esp_now_del_peer(GATEWAY_MAC);
    }

    result = esp_now_add_peer(&peer);

    if (result != ESP_OK)
    {
        Serial.printf(
            "[ESPNOW] Add peer failed: %s\n",
            esp_err_to_name(result)
        );

        esp_now_deinit();

        return false;
    }

    espNowReady = true;

    Serial.printf(
        "[ESPNOW] Ready on channel %u\n",
        WiFi.channel()
    );

    Serial.println(
        "[ESPNOW] Initialization successful"
    );

    return true;
}

// =====================================================
// CHECK READY
// =====================================================

bool espnow_is_ready()
{
    return espNowReady;
}

// =====================================================
// PUBLISH WATER DATA
// =====================================================

bool espnow_publish_water_data(
    const WaterData &data
)
{
    if (
        !espNowReady ||
        espNowTxQueue == nullptr
    )
    {
        return false;
    }

    return xQueueOverwrite(
        espNowTxQueue,
        &data
    ) == pdPASS;
}

// =====================================================
// CONFIGURATION RESULT
// =====================================================

bool espnow_config_applied(
    uint32_t sequence,
    bool success
)
{
    if (espNowAckQueue == nullptr)
    {
        return false;
    }

    EspNowAckRequest request{};

    request.sequence = sequence;

    request.status =
        success ? CONFIG_OK : CONFIG_INVALID;

    return xQueueSend(
        espNowAckQueue,
        &request,
        0
    ) == pdTRUE;
}

// =====================================================
// ESP-NOW FREERTOS TASK
// =====================================================

void espnow_task(void *pvParameters)
{
    (void)pvParameters;

    if (!espNowReady)
    {
        Serial.println(
            "[ESPNOW TASK] ESP-NOW is not ready"
        );

        vTaskDelete(nullptr);
        return;
    }

    Serial.println(
        "[ESPNOW TASK] Started"
    );

    WaterData txData{};

    ConfigPacket receivedConfig{};

    EspNowAckRequest ackRequest{};

    PumpStatus pumpStatus{};

    while (true)
    {
        // =============================================
        // 1. RECEIVE CONFIGURATION
        // =============================================

        while (
            xQueueReceive(
                espNowConfigRxQueue,
                &receivedConfig,
                0
            ) == pdTRUE
        )
        {
            processReceivedConfig(
                receivedConfig
            );
        }

        // =============================================
        // 2. SEND CONFIGURATION ACK
        // =============================================

        while (
            xQueueReceive(
                espNowAckQueue,
                &ackRequest,
                0
            ) == pdTRUE
        )
        {
            sendConfigAck(
                ackRequest
            );
        }

        // =============================================
        // 3. SEND PUMP STATUS
        // =============================================

        if (
            pumpStatusQueueHandle != nullptr &&
            xQueueReceive(
                pumpStatusQueueHandle,
                &pumpStatus,
                0
            ) == pdTRUE
        )
        {
            sendPumpStatus(
                pumpStatus
            );
        }

        // =============================================
        // 4. SEND SENSOR DATA
        // =============================================

        if (
            xQueueReceive(
                espNowTxQueue,
                &txData,
                pdMS_TO_TICKS(20)
            ) == pdTRUE
        )
        {
            sendFloodData(
                txData
            );
        }
    }
}
