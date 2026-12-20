#include "AlertManager.h"

#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <math.h>
#include <string.h>

// =====================================================
// TELEGRAM CONFIGURATION
// =====================================================

#define TELEGRAM_BOT_TOKEN "9050713103:AAGHys95pyF8LDjMQwwlEwS7n_Wrhj9Kxfk"
#define TELEGRAM_CHAT_ID   "8597789905"

#define REPORT_INTERVAL_MS       300000UL
#define ALERT_CHECK_INTERVAL_MS  1000UL
#define TELEGRAM_TIMEOUT_MS      7000

namespace {

// =====================================================
// CHECK TELEGRAM CREDENTIALS
// =====================================================

bool telegramCredentialsConfigured()
{
    const bool tokenConfigured =
        TELEGRAM_BOT_TOKEN[0] != '\0' &&
        strcmp(
            TELEGRAM_BOT_TOKEN,
            "YOUR_BOT_TOKEN"
        ) != 0;

    const bool chatIdConfigured =
        TELEGRAM_CHAT_ID[0] != '\0' &&
        strcmp(
            TELEGRAM_CHAT_ID,
            "YOUR_CHAT_ID"
        ) != 0;

    return tokenConfigured && chatIdConfigured;
}

// =====================================================
// URL ENCODING
// =====================================================

String urlEncode(const String &input)
{
    String encoded;

    encoded.reserve(
        input.length() * 3 + 1
    );

    char hex[4];

    for (size_t i = 0; i < input.length(); i++) {

        uint8_t c =
            static_cast<uint8_t>(input[i]);

        if ((c >= 'a' && c <= 'z') ||
            (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') ||
            c == '-' ||
            c == '_' ||
            c == '.' ||
            c == '~') {

            encoded += static_cast<char>(c);

        } else {

            snprintf(
                hex,
                sizeof(hex),
                "%%%02X",
                c
            );

            encoded += hex;
        }
    }

    return encoded;
}

// =====================================================
// CALCULATE WATER PERCENTAGE
// =====================================================

float getWaterPercentage(
    const SystemState &state
) {
    if (!isfinite(state.waterLevelCm) ||
        !isfinite(state.tankHeightCm) ||
        state.tankHeightCm <= 0.0f) {

        return 0.0f;
    }

    const float percentage =
        state.waterLevelCm /
        state.tankHeightCm * 100.0f;

    if (!isfinite(percentage)) {
        return 0.0f;
    }

    return constrain(
        percentage,
        0.0f,
        100.0f
    );
}

// =====================================================
// CHECK CRITICAL ALARM
// =====================================================

bool isCriticalAlarm(AlarmLevel level)
{
    return level == ALARM_WARNING ||
           level == ALARM_DANGER;
}

// =====================================================
// BUILD PERIODIC REPORT
// =====================================================

String buildReportMessage(
    const SystemState &state
) {
    String message;

    message.reserve(320);

    message += "SMART FLOOD MONITORING\n";
    message += "========================\n";

    if (!state.sensorValid) {

        message += "STATUS: SENSOR ERROR\n";

        message +=
            "Khong nhan duoc du lieu cam bien hop le.\n";

        message += "ESP-NOW: ";

        message += state.espNowConnected
            ? "CONNECTED"
            : "DISCONNECTED";

        return message;
    }

    message += "PERIODIC WATER REPORT\n\n";

    message += "Water Level: ";

    message += String(
        state.waterLevelCm,
        1
    );

    message += " cm\n";

    message += "Sensor Distance: ";

    message += String(
        state.distanceCm,
        1
    );

    message += " cm\n";

    message += "Tank Height: ";

    message += String(
        state.tankHeightCm,
        1
    );

    message += " cm\n";

    message += "Water Percentage: ";

    message += String(
        getWaterPercentage(state),
        1
    );

    message += "%\n\n";

    message += "Alarm: ";

    message += getAlarmText(
        state.alarmLevel
    );

    return message;
}

// =====================================================
// BUILD ALARM MESSAGE
// =====================================================

String buildAlarmMessage(
    const SystemState &state,
    AlarmLevel level
) {
    String message;

    message.reserve(300);

    if (level == ALARM_WARNING) {

        message +=
            "WARNING: HIGH WATER LEVEL!\n\n";

    } else if (level == ALARM_DANGER) {

        message +=
            "DANGER: FLOOD ALERT!\n\n";

    } else {

        message +=
            "WATER LEVEL STATUS CHANGED\n\n";
    }

    message += "Water Level: ";

    message += String(
        state.waterLevelCm,
        1
    );

    message += " cm\n";

    message += "Sensor Distance: ";

    message += String(
        state.distanceCm,
        1
    );

    message += " cm\n";

    message += "Tank Height: ";

    message += String(
        state.tankHeightCm,
        1
    );

    message += " cm\n";

    message += "Water Percentage: ";

    message += String(
        getWaterPercentage(state),
        1
    );

    message += "%\n";

    message += "Current Status: ";

    message += getAlarmText(level);

    return message;
}

// =====================================================
// BUILD RECOVERY MESSAGE
// =====================================================

String buildRecoveryMessage(
    const SystemState &state,
    bool sensorRecovered
) {
    String message;

    message.reserve(260);

    if (sensorRecovered) {

        message +=
            "SENSOR CONNECTION RESTORED\n\n";

    } else {

        message +=
            "WATER LEVEL RECOVERED\n\n";
    }

    message += "Water Level: ";

    message += String(
        state.waterLevelCm,
        1
    );

    message += " cm\n";

    message += "Tank Height: ";

    message += String(
        state.tankHeightCm,
        1
    );

    message += " cm\n";

    message += "Water Percentage: ";

    message += String(
        getWaterPercentage(state),
        1
    );

    message += "%\n";

    message += "Current Status: ";

    message += getAlarmText(
        state.alarmLevel
    );

    return message;
}

} // namespace

// =====================================================
// SEND TELEGRAM MESSAGE
// =====================================================

void sendTelegramMessage(
    const String &message
) {
    // ---------------------------------------------
    // CHECK CREDENTIALS
    // ---------------------------------------------

    if (!telegramCredentialsConfigured()) {

        Serial.println(
            "[TELEGRAM] Bot Token or Chat ID not configured"
        );

        return;
    }

    // ---------------------------------------------
    // CHECK WIFI
    // ---------------------------------------------

    if (WiFi.status() != WL_CONNECTED) {

        Serial.println(
            "[TELEGRAM] Router disconnected"
        );

        return;
    }

    // ---------------------------------------------
    // HTTPS CLIENT
    // ---------------------------------------------

    WiFiClientSecure client;

    // Dùng cho thử nghiệm.
    // Khi triển khai nên xác thực CA certificate.

    client.setInsecure();

    HTTPClient https;

    https.setTimeout(
        TELEGRAM_TIMEOUT_MS
    );

    String url =
        "https://api.telegram.org/bot";

    url += TELEGRAM_BOT_TOKEN;

    url += "/sendMessage";

    if (!https.begin(client, url)) {

        Serial.println(
            "[TELEGRAM] HTTPS begin failed"
        );

        return;
    }

    https.addHeader(
        "Content-Type",
        "application/x-www-form-urlencoded"
    );

    // ---------------------------------------------
    // BUILD PAYLOAD
    // ---------------------------------------------

    String payload;

    payload.reserve(
        message.length() * 3 + 100
    );

    payload += "chat_id=";

    payload += urlEncode(
        String(TELEGRAM_CHAT_ID)
    );

    payload += "&text=";

    payload += urlEncode(message);

    // ---------------------------------------------
    // SEND MESSAGE
    // ---------------------------------------------

    const int httpCode =
        https.POST(payload);

    if (httpCode <= 0) {

        Serial.printf(
            "[TELEGRAM] Request failed: %s\n",
            https.errorToString(httpCode).c_str()
        );

        https.end();

        return;
    }

    // ---------------------------------------------
    // READ RESPONSE
    // ---------------------------------------------

    String responseBody =
        https.getString();

    https.end();

    if (httpCode != HTTP_CODE_OK) {

        Serial.printf(
            "[TELEGRAM] HTTP error: %d\n",
            httpCode
        );

        Serial.println(responseBody);

        return;
    }

    // ---------------------------------------------
    // VERIFY TELEGRAM RESPONSE
    // ---------------------------------------------

    StaticJsonDocument<256> responseDoc;

    DeserializationError error =
        deserializeJson(
            responseDoc,
            responseBody
        );

    if (error) {

        Serial.println(
            "[TELEGRAM] Invalid JSON response"
        );

        return;
    }

    bool accepted =
        responseDoc["ok"] | false;

    if (!accepted) {

        Serial.println(
            "[TELEGRAM] Telegram rejected message"
        );

        return;
    }

    Serial.println(
        "[TELEGRAM] Message sent successfully"
    );
}

// =====================================================
// ALERT TASK
// =====================================================

void alert_task(void *pvParameters)
{
    (void)pvParameters;

    uint32_t lastReportTime = millis();

    AlarmLevel previousAlarm =
        ALARM_SENSOR_ERROR;

    bool firstCheck = true;

    bool hasSeenValidSensor = false;

    bool sensorLostAfterValid = false;

    Serial.println(
        "[ALERT] AlertTask started"
    );

    while (true) {

        // -----------------------------------------
        // GET SYSTEM STATE
        // -----------------------------------------

        const SystemState state =
            getSystemStateSnapshot();

        const AlarmLevel currentAlarm =
            static_cast<AlarmLevel>(
                state.alarmLevel
            );

        // -----------------------------------------
        // INITIAL STATE
        // -----------------------------------------

        if (firstCheck) {

            previousAlarm = currentAlarm;

            firstCheck = false;

            if (state.sensorValid) {

                hasSeenValidSensor = true;

                if (isCriticalAlarm(currentAlarm)) {

                    sendTelegramMessage(
                        buildAlarmMessage(
                            state,
                            currentAlarm
                        )
                    );
                }
            }
        }

        else {

            // -------------------------------------
            // SENSOR LOST
            // -------------------------------------

            if (!state.sensorValid) {

                if (hasSeenValidSensor &&
                    !sensorLostAfterValid) {

                    sendTelegramMessage(
                        "SMART FLOOD MONITORING\n\n"
                        "WARNING: SENSOR DATA LOST!"
                    );

                    sensorLostAfterValid = true;
                }
            }

            // -------------------------------------
            // SENSOR RECOVERED
            // -------------------------------------

            else {

                if (sensorLostAfterValid) {

                    sendTelegramMessage(
                        buildRecoveryMessage(
                            state,
                            true
                        )
                    );

                    sensorLostAfterValid = false;
                }

                hasSeenValidSensor = true;

                // ---------------------------------
                // ALARM STATE CHANGED
                // ---------------------------------

                if (currentAlarm != previousAlarm) {

                    Serial.printf(
                        "[ALERT] State changed: %s -> %s\n",

                        getAlarmText(previousAlarm),

                        getAlarmText(currentAlarm)
                    );

                    // WARNING / DANGER

                    if (isCriticalAlarm(currentAlarm)) {

                        sendTelegramMessage(
                            buildAlarmMessage(
                                state,
                                currentAlarm
                            )
                        );
                    }

                    // WATER LEVEL RECOVERED

                    else if (
                        isCriticalAlarm(previousAlarm) &&
                        (
                            currentAlarm == ALARM_NORMAL ||
                            currentAlarm == ALARM_WATCH
                        )
                    ) {

                        sendTelegramMessage(
                            buildRecoveryMessage(
                                state,
                                false
                            )
                        );
                    }
                }
            }
        }

        previousAlarm = currentAlarm;

        // -----------------------------------------
        // PERIODIC REPORT
        // -----------------------------------------

        if (static_cast<uint32_t>(
                millis() - lastReportTime
            ) >= REPORT_INTERVAL_MS) {

            lastReportTime = millis();

            SystemState reportState =
                getSystemStateSnapshot();

            sendTelegramMessage(
                buildReportMessage(reportState)
            );

            Serial.println(
                "[ALERT] Periodic report processed"
            );
        }

        // -----------------------------------------
        // TASK DELAY
        // -----------------------------------------

        vTaskDelay(
            pdMS_TO_TICKS(
                ALERT_CHECK_INTERVAL_MS
            )
        );
    }
}