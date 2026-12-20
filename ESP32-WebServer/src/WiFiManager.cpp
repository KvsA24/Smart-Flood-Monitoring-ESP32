#include "WiFiManager.h"
#include "global.h"

#include <WiFi.h>
#include <Preferences.h>

#include <esp_wifi.h>
#include <esp_err.h>

#include <math.h>
#include <string.h>

// =====================================================
// AP FALLBACK / STA RECONNECT POLICY
// =====================================================

// Keep this value identical to WIFI_AP_FALLBACK_CHANNEL in main.cpp.
#ifndef WIFI_AP_FALLBACK_CHANNEL
#define WIFI_AP_FALLBACK_CHANNEL 6
#endif

// Retry saved router credentials with exponential backoff.
// A failed connection never disables the local SoftAP.
#ifndef WIFI_STA_RECONNECT_INITIAL_MS
#define WIFI_STA_RECONNECT_INITIAL_MS 15000UL
#endif

#ifndef WIFI_STA_RECONNECT_MAX_MS
#define WIFI_STA_RECONNECT_MAX_MS 120000UL
#endif

#ifndef WIFI_STA_FAILURE_GRACE_MS
#define WIFI_STA_FAILURE_GRACE_MS 2500UL
#endif

// =====================================================
// PRIVATE OBJECTS
// =====================================================

namespace {

static Preferences wifiPreferences;

static QueueHandle_t wifiCommandQueue = nullptr;

static SemaphoreHandle_t wifiStatusMutex = nullptr;

static WifiManagerStatus wifiStatus = {};

static WifiNetworkInfo scanResults[
    WIFI_SCAN_MAX_NETWORKS
] = {};

static uint16_t scanResultCount = 0;

// =====================================================
// INTERNAL STATES
// =====================================================

static bool scanActive = false;

static bool scanRequestPending = false;

static bool connectionActive = false;

static bool saveCredentialsAfterConnect = false;

static bool credentialsAvailable = false;

// Khi người dùng chủ động mở chức năng quét Wi-Fi, tạm dừng
// auto-reconnect đến router đã lưu. Chỉ bỏ chế độ này khi người dùng
// chọn và kết nối router mới thành công.
static bool manualScanMode = false;

static bool wifiStorageReady = false;

static char activeSSID[
    WIFI_SSID_MAX_LENGTH + 1
] = {};

static char activePassword[
    WIFI_PASSWORD_MAX_LENGTH + 1
] = {};

static uint32_t connectionStartMs = 0;

// Retry deadline and exponential backoff state.
static uint32_t nextReconnectAtMs = 0;
static uint32_t reconnectBackoffMs = WIFI_STA_RECONNECT_INITIAL_MS;

// Tracks an established STA link so a physical router loss is handled once.
static bool staWasConnected = false;

static uint8_t activeSelectedChannel = 0;

static uint8_t lastObservedChannel = 0;

// =====================================================
// UPDATE WIFI STATUS
// =====================================================

void setWifiStatus(
    WifiManagerState state,
    const char *message
) {
    if (wifiStatusMutex == nullptr) {
        return;
    }

    if (xSemaphoreTake(
            wifiStatusMutex,
            pdMS_TO_TICKS(100)
        ) == pdTRUE) {

        wifiStatus.state = state;

        wifiStatus.connected =
            WiFi.status() == WL_CONNECTED;

        wifiStatus.scanning = scanActive;

        if (message != nullptr) {

            strlcpy(
                wifiStatus.message,
                message,
                sizeof(wifiStatus.message)
            );
        }

        xSemaphoreGive(wifiStatusMutex);
    }
}

// =====================================================
// UPDATE WIFI DETAILS
// =====================================================

void updateWifiDetails()
{
    if (wifiStatusMutex == nullptr) {
        return;
    }

    const bool connected = WiFi.status() == WL_CONNECTED;

    char currentSSID[WIFI_SSID_MAX_LENGTH + 1] = {};
    char currentIP[16] = {};
    int32_t currentRSSI = 0;

    // Trong AP+STA, radio/AP/ESP-NOW cùng dùng channel hiện tại.
    // Có thể đọc channel kể cả khi STA chưa kết nối router (AP fallback channel).
    uint8_t currentChannel = WiFi.channel();
    wifi_second_chan_t secondChannel = WIFI_SECOND_CHAN_NONE;

    const esp_err_t channelResult =
        esp_wifi_get_channel(&currentChannel, &secondChannel);

    if (channelResult != ESP_OK) {
        currentChannel = WiFi.channel();
    }

    if (connected) {
        WiFi.SSID().toCharArray(currentSSID, sizeof(currentSSID));
        WiFi.localIP().toString().toCharArray(currentIP, sizeof(currentIP));
        currentRSSI = WiFi.RSSI();
    }

    if (currentChannel > 0 && currentChannel != lastObservedChannel) {
        if (lastObservedChannel == 0) {
            Serial.printf("[WIFI] Active AP/ESP-NOW channel: %u\n", currentChannel);
        } else {
            Serial.printf(
                "[WIFI] Radio channel changed: %u -> %u. SoftAP and ESP-NOW follow this channel.\n",
                lastObservedChannel,
                currentChannel
            );
        }
        lastObservedChannel = currentChannel;
    }

    if (xSemaphoreTake(wifiStatusMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        wifiStatus.connected = connected;
        wifiStatus.channel = currentChannel;

        if (connected) {
            strlcpy(wifiStatus.ssid, currentSSID, sizeof(wifiStatus.ssid));
            strlcpy(wifiStatus.ip, currentIP, sizeof(wifiStatus.ip));
            wifiStatus.rssi = currentRSSI;
        } else {
            wifiStatus.ssid[0] = '\0';
            wifiStatus.ip[0] = '\0';
            wifiStatus.rssi = 0;
        }

        xSemaphoreGive(wifiStatusMutex);
    }
}

// =====================================================
// KEEP SOFTAP AVAILABLE
// =====================================================

static bool ensureSoftApStarted()
{
    wifi_mode_t mode = WIFI_MODE_NULL;

    if (esp_wifi_get_mode(&mode) != ESP_OK ||
        (mode & WIFI_MODE_AP) == 0 ||
        WiFi.softAPIP() == IPAddress(0, 0, 0, 0)) {

        Serial.println(
            "[WIFI] SoftAP is not active. Restoring WIFI_AP_STA + SoftAP..."
        );

        WiFi.mode(WIFI_AP_STA);
        WiFi.setSleep(false);
        WiFi.setAutoReconnect(false);

        const bool started = WiFi.softAP(
            WIFI_AP_SSID,
            WIFI_AP_PASSWORD,
            WIFI_AP_FALLBACK_CHANNEL
        );

        if (!started) {
            Serial.println("[WIFI] ERROR: failed to restore SoftAP");
            return false;
        }

        Serial.printf(
            "[WIFI] SoftAP restored: SSID=%s IP=%s channel=%u\n",
            WIFI_AP_SSID,
            WiFi.softAPIP().toString().c_str(),
            WIFI_AP_FALLBACK_CHANNEL
        );

        return true;
    }

    // AP+STA must remain active; do not switch to AP-only mode.
    if ((mode & WIFI_MODE_STA) == 0) {
        Serial.println("[WIFI] STA interface missing; restoring AP+STA mode");
        WiFi.mode(WIFI_AP_STA);
        WiFi.setSleep(false);
        WiFi.setAutoReconnect(false);
    }

    return true;
}

// =====================================================
// EXPONENTIAL BACKOFF FOR SAVED ROUTER CREDENTIALS
// =====================================================

static void scheduleNextReconnect(const char *reason)
{
    if (!credentialsAvailable ||
        manualScanMode ||
        activeSSID[0] == '\0') {
        nextReconnectAtMs = 0;
        return;
    }

    const uint32_t delayMs = reconnectBackoffMs;
    nextReconnectAtMs = millis() + delayMs;

    Serial.printf(
        "[WIFI] Next STA reconnect in %lu s (%s)\n",
        static_cast<unsigned long>(delayMs / 1000UL),
        reason != nullptr ? reason : "retry"
    );

    if (reconnectBackoffMs < WIFI_STA_RECONNECT_MAX_MS) {
        const uint64_t doubled =
            static_cast<uint64_t>(reconnectBackoffMs) * 2ULL;

        reconnectBackoffMs = doubled > WIFI_STA_RECONNECT_MAX_MS
            ? WIFI_STA_RECONNECT_MAX_MS
            : static_cast<uint32_t>(doubled);
    }
}

static bool reconnectDeadlineReached()
{
    return nextReconnectAtMs != 0 &&
           static_cast<int32_t>(millis() - nextReconnectAtMs) >= 0;
}

static void markStaConnected()
{
    staWasConnected = true;
    reconnectBackoffMs = WIFI_STA_RECONNECT_INITIAL_MS;
    nextReconnectAtMs = 0;
}

static void handleStaLinkTransition()
{
    const bool connected = WiFi.status() == WL_CONNECTED;

    if (connected) {
        if (!staWasConnected) {
            markStaConnected();
            Serial.println("[WIFI] STA link is up");
        }
        return;
    }

    if (staWasConnected) {
        staWasConnected = false;

        Serial.println(
            "[WIFI] Router link lost. Keeping SoftAP alive and retaining the current driver channel."
        );

        if (wifi_get_status().state == WIFI_MGR_CONNECTED) {
            setWifiStatus(
                WIFI_MGR_IDLE,
                "Router disconnected; local AP is still available"
            );
        }

        if (!connectionActive && !manualScanMode) {
            scheduleNextReconnect("router link lost");
        }
    }
}

// =====================================================
// START WIFI CONNECTION
// =====================================================

void startConnection(
    const char *ssid,
    const char *password,
    uint8_t channel,
    bool saveAfterSuccess
) {
    // ---------------------------------------------
    // CHECK INPUT
    // ---------------------------------------------

    if (ssid == nullptr ||
        password == nullptr ||
        strlen(ssid) == 0) {

        setWifiStatus(
            WIFI_MGR_FAILED,
            "Invalid Wi-Fi credentials"
        );

        return;
    }

    // Channel lấy từ kết quả scan chỉ dùng để tham khảo.
    // Không từ chối router khác channel: AP+STA sẽ đồng bộ SoftAP theo router.

    // ---------------------------------------------
    // COPY CREDENTIALS
    // ---------------------------------------------

    strlcpy(
        activeSSID,
        ssid,
        sizeof(activeSSID)
    );

    strlcpy(
        activePassword,
        password,
        sizeof(activePassword)
    );

    activeSelectedChannel = channel;

    saveCredentialsAfterConnect = saveAfterSuccess;

    // Manual connection:
    // Do not auto-retry an unverified password.

    if (saveAfterSuccess) {
        // A manually selected network owns the STA until it succeeds.
        // Do not retry the previous saved credentials in the background.
        credentialsAvailable = false;
        manualScanMode = true;
    }

    // A new connection attempt supersedes any scheduled retry.
    nextReconnectAtMs = 0;

    // ---------------------------------------------
    // DISCONNECT PREVIOUS STA
    // ---------------------------------------------

    Serial.printf(
        "[WIFI] Preparing connection to %s\n",
        activeSSID
    );

    WiFi.disconnect(false, false);

    vTaskDelay(
        pdMS_TO_TICKS(100)
    );

    // ---------------------------------------------
    // START CONNECTION
    // ---------------------------------------------

    WiFi.begin(
        activeSSID,
        activePassword
    );

    connectionStartMs = millis();

    connectionActive = true;

    setWifiStatus(
        WIFI_MGR_CONNECTING,
        "Connecting to Wi-Fi..."
    );

    Serial.printf(
        "[WIFI] Connection started. Scan channel=%u (informational only).\n",
        activeSelectedChannel
    );
}

// =====================================================
// START WIFI SCAN REQUEST
// =====================================================

void startWifiScan()
{
    if (scanActive || scanRequestPending) {

        Serial.println(
            "[WIFI] Scan already running or pending"
        );

        return;
    }

    // Người dùng đã chủ động yêu cầu quét: không để WiFiManager
    // tự khởi động lại kết nối đến SSID cũ sau khi scan kết thúc.
    manualScanMode = true;
    nextReconnectAtMs = 0;

    // Nếu đang trong một lần auto-connect/auto-reconnect nền, hủy lần đó
    // để không phải chờ timeout trước khi bắt đầu scan. Wi-Fi AP vẫn bật vì
    // disconnect(false, false) chỉ ngắt STA, không tắt radio/AP mode.
    if (connectionActive || WiFi.status() == WL_CONNECTED) {
        Serial.println(
            "[WIFI] Manual scan requested. Disconnecting STA temporarily; SoftAP remains available."
        );

        connectionActive = false;
        saveCredentialsAfterConnect = false;
        WiFi.disconnect(false, false);

        const uint32_t disconnectStartedMs = millis();
        while (WiFi.status() == WL_CONNECTED &&
               static_cast<uint32_t>(millis() - disconnectStartedMs) < 1000UL) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }

    // Do not force a channel change here. The AP/ESP-NOW radio stays under
    // the Wi-Fi driver's current channel policy. A scan may briefly interrupt
    // SoftAP traffic; Sensor Node should reconnect if the driver changes channel.

    scanRequestPending = true;

    Serial.println(
        "[WIFI] Auto-reconnect to saved router suspended until manual connection."
    );

    if (wifiStatusMutex != nullptr &&
        xSemaphoreTake(
            wifiStatusMutex,
            pdMS_TO_TICKS(100)
        ) == pdTRUE) {

        wifiStatus.state = WIFI_MGR_SCANNING;

        wifiStatus.scanning = true;

        strlcpy(
            wifiStatus.message,
            "Waiting for Wi-Fi operation to finish...",
            sizeof(wifiStatus.message)
        );

        xSemaphoreGive(wifiStatusMutex);
    }

    Serial.println(
        "[WIFI] Scan request queued"
    );
}

// =====================================================
// COLLECT SCAN RESULTS
// =====================================================

void collectScanResults(int16_t count)
{
    if (count < 0) {
        count = 0;
    }

    WifiNetworkInfo temporary[
        WIFI_SCAN_MAX_NETWORKS
    ] = {};

    uint16_t storedCount = 0;

    for (int16_t i = 0;
         i < count && storedCount < WIFI_SCAN_MAX_NETWORKS;
         i++) {

        String ssid;

        uint8_t encryptionType = WIFI_AUTH_OPEN;

        int32_t rssi = 0;

        uint8_t *bssid = nullptr;

        int32_t channel = 0;

        // Lấy thông tin từ cache do Arduino Wi-Fi Scan API quản lý.
        if (!WiFi.getNetworkInfo(
                static_cast<uint8_t>(i),
                ssid,
                encryptionType,
                rssi,
                bssid,
                channel
            )) {

            continue;
        }

        if (ssid.length() == 0) {
            continue;
        }

        WifiNetworkInfo &network =
            temporary[storedCount];

        ssid.toCharArray(
            network.ssid,
            sizeof(network.ssid)
        );

        network.rssi = rssi;

        network.channel = static_cast<uint8_t>(channel);

        network.secured =
            encryptionType != WIFI_AUTH_OPEN;

        Serial.printf(
            "[WIFI] %u: %s | RSSI: %d dBm | Channel: %u | %s\n",
            static_cast<unsigned>(storedCount + 1),
            network.ssid,
            network.rssi,
            network.channel,
            network.secured ? "[SECURED]" : "[OPEN]"
        );

        storedCount++;
    }

    // ---------------------------------------------
    // UPDATE SHARED RESULTS
    // ---------------------------------------------

    if (wifiStatusMutex != nullptr &&
        xSemaphoreTake(
            wifiStatusMutex,
            pdMS_TO_TICKS(200)
        ) == pdTRUE) {

        scanResultCount = storedCount;

        memset(
            scanResults,
            0,
            sizeof(scanResults)
        );

        memcpy(
            scanResults,
            temporary,
            sizeof(temporary)
        );

        wifiStatus.networkCount = storedCount;

        wifiStatus.scanning = false;

        wifiStatus.state =
            WiFi.status() == WL_CONNECTED
                ? WIFI_MGR_CONNECTED
                : WIFI_MGR_IDLE;

        strlcpy(
            wifiStatus.message,
            "Scan completed successfully",
            sizeof(wifiStatus.message)
        );

        xSemaphoreGive(wifiStatusMutex);
    }

    Serial.printf(
        "[WIFI] Stored %u networks\n",
        storedCount
    );
}

// =====================================================
// BEGIN WIFI SCAN USING ARDUINO WIFI API
// =====================================================

void beginWifiScan()
{
    if (scanActive || connectionActive) {
        return;
    }

    scanActive = true;

    setWifiStatus(
        WIFI_MGR_SCANNING,
        "Scanning Wi-Fi networks..."
    );

    Serial.println();

    Serial.println(
        "[WIFI] Starting Arduino Wi-Fi scan"
    );

    Serial.printf(
        "[WIFI] STA status: %d\n",
        static_cast<int>(WiFi.status())
    );

    // Xóa cache kết quả cũ của Arduino trước khi quét.
    WiFi.scanDelete();

    const uint32_t startTime = millis();

    Serial.println(
        "[WIFI] Calling WiFi.scanNetworks() in blocking mode..."
    );

    // Dùng Arduino Wi-Fi Scan API ở blocking mode trong WiFiManagerTask.
    // Dwell 150 ms/channel để giảm thời gian radio rời channel hiện tại.
    // SoftAP vẫn ở AP mode nhưng beacon/traffic có thể bị gián đoạn ngắn khi scan.
    // Hàm chặn riêng WiFiManagerTask, không chặn WebServerTask.
    const int16_t scanCount = WiFi.scanNetworks(
        false,
        false,
        false,
        150,  // Giảm thời gian radio rời channel SoftAP trên mỗi channel scan.
        0
    );

    const uint32_t elapsed = millis() - startTime;

    Serial.printf(
        "[WIFI] scanNetworks() result: %d\n",
        static_cast<int>(scanCount)
    );

    Serial.printf(
        "[WIFI] Scan duration: %lu ms\n",
        static_cast<unsigned long>(elapsed)
    );

    if (scanCount < 0) {

        Serial.println(
            "[WIFI] Arduino Wi-Fi scan failed"
        );

        // Xóa trạng thái/cache lỗi để lần scan sau có thể chạy lại.
        WiFi.scanDelete();

        scanActive = false;
        updateWifiDetails();

        setWifiStatus(
            WIFI_MGR_FAILED,
            "Wi-Fi scan failed. Local AP remains available; please retry."
        );

        return;
    }

    Serial.printf(
        "[WIFI] Scan completed. Arduino cache contains %d networks\n",
        static_cast<int>(scanCount)
    );

    // Đọc dữ liệu từ cache Arduino và copy sang scanResults riêng.
    collectScanResults(scanCount);

    // Chỉ xóa cache Arduino sau khi đã copy xong.
    WiFi.scanDelete();

    scanActive = false;

    // Keep the channel selected by the Wi-Fi driver. Do not force the AP back
    // to the fallback channel: this avoids an extra channel switch for ESP-NOW.
    updateWifiDetails();

    Serial.println(
        "[WIFI] Scan complete. Current AP/ESP-NOW channel is retained; saved-network reconnect remains paused until user selects a network."
    );

    if (wifiStatusMutex != nullptr &&
        xSemaphoreTake(
            wifiStatusMutex,
            pdMS_TO_TICKS(100)
        ) == pdTRUE) {

        wifiStatus.scanning = false;

        xSemaphoreGive(wifiStatusMutex);
    }

    Serial.println(
        "[WIFI] Scan task completed"
    );
}

// =====================================================
// HANDLE CONNECTION PROGRESS
// =====================================================

void handleConnectionProgress()
{
    if (!connectionActive) {
        return;
    }

    if (WiFi.status() == WL_CONNECTED) {
        uint8_t connectedChannel = WiFi.channel();
        wifi_second_chan_t secondChannel = WIFI_SECOND_CHAN_NONE;

        const esp_err_t channelResult =
            esp_wifi_get_channel(&connectedChannel, &secondChannel);

        if (channelResult != ESP_OK || connectedChannel == 0) {
            Serial.println(
                "[WIFI] Connected, but cannot read active Wi-Fi channel"
            );
            connectedChannel = WiFi.channel();
        }

        connectionActive = false;
        markStaConnected();

        // -----------------------------------------
        // SAVE CREDENTIALS AFTER MANUAL SUCCESS
        // -----------------------------------------

        bool storageOK = true;

        if (saveCredentialsAfterConnect) {
            if (wifiStorageReady) {
                wifiPreferences.putString("ssid", activeSSID);
                wifiPreferences.putString("pass", activePassword);
                wifiPreferences.putUChar("channel", connectedChannel);

                const String storedSSID = wifiPreferences.getString("ssid", "");
                const String storedPassword = wifiPreferences.getString("pass", "");

                storageOK = storedSSID == activeSSID &&
                            storedPassword == activePassword;
            } else {
                storageOK = false;
            }
        }

        credentialsAvailable = true;
        saveCredentialsAfterConnect = false;
        manualScanMode = false;

        updateWifiDetails();

        if (storageOK) {
            setWifiStatus(
                WIFI_MGR_CONNECTED,
                "Connected successfully; SoftAP remains active"
            );
            if (wifiStorageReady) {
                Serial.println("[WIFI] Wi-Fi credentials saved/verified");
            }
        } else {
            setWifiStatus(
                WIFI_MGR_CONNECTED,
                "Connected, but NVS storage failed"
            );
            Serial.println("[WIFI] WARNING: Cannot persist credentials");
        }

        Serial.printf("[WIFI] Connected to %s\n", activeSSID);
        Serial.print("[WIFI] STA IP: ");
        Serial.println(WiFi.localIP());
        Serial.printf("[WIFI] Router channel: %u\n", connectedChannel);
        Serial.printf(
            "[WIFI] SoftAP and ESP-NOW share router channel %u\n",
            connectedChannel
        );

        if (activeSelectedChannel != 0 &&
            activeSelectedChannel != connectedChannel) {
            Serial.printf(
                "[WIFI] Scan channel was %u, actual router channel is %u. Continuing normally.\n",
                activeSelectedChannel,
                connectedChannel
            );
        }

        return;
    }

    // ---------------------------------------------
    // EARLY FAILURE / CONNECTION TIMEOUT
    // ---------------------------------------------

    const uint32_t elapsed =
        static_cast<uint32_t>(millis() - connectionStartMs);

    const int wifiStatusCode = static_cast<int>(WiFi.status());

    const bool terminalFailure =
        (wifiStatusCode == static_cast<int>(WL_NO_SSID_AVAIL) ||
         wifiStatusCode == static_cast<int>(WL_CONNECT_FAILED)) &&
        elapsed >= WIFI_STA_FAILURE_GRACE_MS;

    const bool timedOut = elapsed >= WIFI_CONNECT_TIMEOUT_MS;

    if (terminalFailure || timedOut) {
        connectionActive = false;
        WiFi.disconnect(false, false);
        saveCredentialsAfterConnect = false;

        if (terminalFailure) {
            setWifiStatus(
                WIFI_MGR_FAILED,
                "Router not found or password rejected; local AP remains active"
            );
            Serial.printf(
                "[WIFI] STA connection failed early: status=%d, SSID=%s\n",
                wifiStatusCode,
                activeSSID
            );
        } else {
            setWifiStatus(
                WIFI_MGR_FAILED,
                "Connection timeout. Local AP remains active"
            );
            Serial.printf(
                "[WIFI] STA connection timeout: %s\n",
                activeSSID
            );
        }

        // Do not force a channel change after STA failure. Keep the SoftAP
        // and ESP-NOW on the channel currently selected by the Wi-Fi driver.

        // A saved configuration is retried with increasing delays.
        // A manually entered, unverified password is not retried automatically.
        scheduleNextReconnect(
            terminalFailure ? "SSID unavailable / authentication failed" : "connect timeout"
        );
    }
}

// =====================================================
// HANDLE WIFI COMMAND
// =====================================================

void handleWifiCommand(
    const WifiCommand &command
) {
    switch (command.type) {

        case WIFI_CMD_SCAN:

            startWifiScan();

            break;

        case WIFI_CMD_CONNECT:

            if (scanActive ||
                scanRequestPending) {

                setWifiStatus(
                    WIFI_MGR_FAILED,
                    "Wait until Wi-Fi scan completes"
                );

                return;
            }

            startConnection(
                command.ssid,
                command.password,
                command.channel,
                true
            );

            break;

        default:

            break;
    }
}

} // namespace

// =====================================================
// INITIALIZE WIFI MANAGER
// =====================================================

bool wifi_manager_init()
{
    // ---------------------------------------------
    // CREATE STATUS MUTEX
    // ---------------------------------------------

    wifiStatusMutex = xSemaphoreCreateMutex();

    if (wifiStatusMutex == nullptr) {

        Serial.println(
            "[WIFI] Cannot create status mutex"
        );

        return false;
    }

    // ---------------------------------------------
    // CREATE COMMAND QUEUE
    // ---------------------------------------------

    wifiCommandQueue = xQueueCreate(
        4,
        sizeof(WifiCommand)
    );

    if (wifiCommandQueue == nullptr) {

        Serial.println(
            "[WIFI] Cannot create command queue"
        );

        vSemaphoreDelete(wifiStatusMutex);

        wifiStatusMutex = nullptr;

        return false;
    }

    memset(
        &wifiStatus,
        0,
        sizeof(wifiStatus)
    );

    wifiStatus.state = WIFI_MGR_IDLE;

    strlcpy(
        wifiStatus.message,
        "Wi-Fi manager initialized",
        sizeof(wifiStatus.message)
    );

    Serial.println(
        "[WIFI] Manager initialized"
    );

    return true;
}

// =====================================================
// REQUEST WIFI SCAN
// =====================================================

bool wifi_request_scan()
{
    if (wifiCommandQueue == nullptr) {
        return false;
    }

    WifiCommand command = {};

    command.type = WIFI_CMD_SCAN;

    return xQueueSend(
        wifiCommandQueue,
        &command,
        0
    ) == pdPASS;
}

// =====================================================
// REQUEST WIFI CONNECTION
// =====================================================

bool wifi_request_connect(
    const char *ssid,
    const char *password,
    uint8_t channel
) {
    if (wifiCommandQueue == nullptr ||
        ssid == nullptr ||
        password == nullptr) {

        return false;
    }

    const size_t ssidLength = strlen(ssid);

    const size_t passwordLength = strlen(password);

    if (ssidLength == 0 ||
        ssidLength > WIFI_SSID_MAX_LENGTH ||
        passwordLength > WIFI_PASSWORD_MAX_LENGTH) {

        return false;
    }

    // Chấp nhận mọi channel Wi-Fi 2.4 GHz được scan thấy.
    // Channel thực tế sẽ được lấy sau khi STA kết nối.
    if (channel < 1 || channel > 13) {
        return false;
    }

    WifiCommand command = {};

    command.type = WIFI_CMD_CONNECT;

    strlcpy(
        command.ssid,
        ssid,
        sizeof(command.ssid)
    );

    strlcpy(
        command.password,
        password,
        sizeof(command.password)
    );

    command.channel = channel;

    return xQueueSend(
        wifiCommandQueue,
        &command,
        0
    ) == pdPASS;
}

// =====================================================
// GET WIFI STATUS SNAPSHOT
// =====================================================

WifiManagerStatus wifi_get_status()
{
    WifiManagerStatus snapshot = {};

    if (wifiStatusMutex == nullptr) {
        return snapshot;
    }

    if (xSemaphoreTake(
            wifiStatusMutex,
            pdMS_TO_TICKS(100)
        ) == pdTRUE) {

        snapshot = wifiStatus;

        xSemaphoreGive(wifiStatusMutex);
    }

    return snapshot;
}

// =====================================================
// COPY WIFI SCAN RESULTS
// =====================================================

uint16_t wifi_copy_scan_results(
    WifiNetworkInfo *output,
    uint16_t maxItems
) {
    if (output == nullptr ||
        maxItems == 0 ||
        wifiStatusMutex == nullptr) {

        return 0;
    }

    uint16_t copied = 0;

    if (xSemaphoreTake(
            wifiStatusMutex,
            pdMS_TO_TICKS(100)
        ) == pdTRUE) {

        copied = scanResultCount < maxItems
            ? scanResultCount
            : maxItems;

        memcpy(
            output,
            scanResults,
            copied * sizeof(WifiNetworkInfo)
        );

        xSemaphoreGive(wifiStatusMutex);
    }

    return copied;
}

// =====================================================
// WIFI MANAGER TASK
// =====================================================

void wifi_manager_task(void *pvParameters)
{
    (void)pvParameters;

    Serial.println(
        "[WIFI] WiFiManagerTask started"
    );

    // Main setup_wifi() phải bật AP+STA và start SoftAP trước khi task này chạy.
    wifi_mode_t currentMode = WIFI_MODE_NULL;
    if (esp_wifi_get_mode(&currentMode) != ESP_OK ||
        (currentMode & WIFI_MODE_AP) == 0 ||
        (currentMode & WIFI_MODE_STA) == 0) {

        Serial.println(
            "[WIFI] ERROR: YoloUNO must start in WIFI_AP_STA mode with SoftAP active"
        );
        setWifiStatus(
            WIFI_MGR_FAILED,
            "Gateway AP+STA mode is not initialized"
        );
    }

    // Ensure SoftAP is active at startup. Once running, do not force its
    // channel during STA disconnect/reconnect; the driver owns AP+STA channel
    // coordination and ESP-NOW peers use channel=0.
    ensureSoftApStarted();

    updateWifiDetails();

    // ---------------------------------------------
    // OPEN WIFI NVS
    // ---------------------------------------------

    wifiStorageReady =
        wifiPreferences.begin(
            "wifi_cfg",
            false
        );

    if (!wifiStorageReady) {

        Serial.println(
            "[WIFI] Cannot open Wi-Fi Preferences"
        );

        setWifiStatus(
            WIFI_MGR_FAILED,
            "Cannot open Wi-Fi NVS"
        );
    }

    // ---------------------------------------------
    // LOAD SAVED CREDENTIALS
    // ---------------------------------------------

    if (wifiStorageReady) {

        const String savedSSID =
            wifiPreferences.getString(
                "ssid",
                ""
            );

        const String savedPassword =
            wifiPreferences.getString(
                "pass",
                ""
            );

        const uint8_t savedChannel =
            wifiPreferences.getUChar(
                "channel",
                0
            );

        if (savedSSID.length() > 0 &&
            savedSSID.length() <= WIFI_SSID_MAX_LENGTH &&
            savedPassword.length() <= WIFI_PASSWORD_MAX_LENGTH) {

            Serial.printf(
                "[WIFI] Saved network found: %s | last channel=%u (not enforced)\n",
                savedSSID.c_str(),
                savedChannel
            );

            credentialsAvailable = true;

            startConnection(
                savedSSID.c_str(),
                savedPassword.c_str(),
                savedChannel,
                false
            );

        } else {

            setWifiStatus(
                WIFI_MGR_IDLE,
                "No saved Wi-Fi credentials"
            );

            Serial.println(
                "[WIFI] No saved credentials; SoftAP will remain available for setup"
            );
        }
    }

    // ---------------------------------------------
    // TASK LOOP
    // ---------------------------------------------

    WifiCommand command = {};

    while (true) {

        // -----------------------------------------
        // 1. RECEIVE COMMAND
        // -----------------------------------------

        if (xQueueReceive(
                wifiCommandQueue,
                &command,
                pdMS_TO_TICKS(100)
            ) == pdTRUE) {

            handleWifiCommand(command);
        }

        // -----------------------------------------
        // 2. HANDLE CONNECTION
        // -----------------------------------------

        handleConnectionProgress();

        // -----------------------------------------
        // 3. EXECUTE PENDING SCAN
        // -----------------------------------------

        if (scanRequestPending &&
            !connectionActive &&
            !scanActive) {

            Serial.println(
                "[WIFI] STA is ready. Starting pending scan."
            );

            scanRequestPending = false;

            beginWifiScan();
        }

        // -----------------------------------------
        // 4. TRACK STA LINK / KEEP LOCAL SOFTAP
        // -----------------------------------------

        handleStaLinkTransition();

        // Hybrid policy: never force a channel switch after STA loss.
        // Keep the SoftAP running and report the channel actually selected
        // by the Wi-Fi driver. ESP-NOW peers use channel=0.
        updateWifiDetails();

        // -----------------------------------------
        // 5. AUTO RECONNECT WITH EXPONENTIAL BACKOFF
        // -----------------------------------------

        if (!manualScanMode &&
            !connectionActive &&
            !scanActive &&
            !scanRequestPending &&
            credentialsAvailable &&
            activeSSID[0] != '\0' &&
            WiFi.status() != WL_CONNECTED &&
            reconnectDeadlineReached()) {

            Serial.printf(
                "[WIFI] Retrying saved router: %s\n",
                activeSSID
            );

            nextReconnectAtMs = 0;

            startConnection(
                activeSSID,
                activePassword,
                activeSelectedChannel,
                false
            );
        }

        // -----------------------------------------
        // 6. TASK DELAY
        // -----------------------------------------

        vTaskDelay(
            pdMS_TO_TICKS(100)
        );
    }
}