#include "ConfigManager.h"

#include <Preferences.h>
#include <math.h>

#define CONFIG_NAMESPACE "flood"
#define CONFIG_HEIGHT_KEY "tank_height"

namespace {

bool isValidTankHeight(float height)
{
    return isfinite(height) && height > 0.0f;
}

} // namespace

// Save the latest tank height to the Sensor Node's own NVS.
bool save_tank_config(float new_height)
{
    if (!isValidTankHeight(new_height)) {
        Serial.printf(
            "[NVS] Refuse to save invalid tank height: %.2f\n",
            new_height
        );
        return false;
    }

    Preferences pref;

    if (!pref.begin(CONFIG_NAMESPACE, false)) {
        Serial.println("[NVS] FAILED TO OPEN NVS FOR WRITE");
        return false;
    }

    const size_t written = pref.putFloat(
        CONFIG_HEIGHT_KEY,
        new_height
    );

    const bool keyExists = pref.isKey(CONFIG_HEIGHT_KEY);
    const float readBack = pref.getFloat(
        CONFIG_HEIGHT_KEY,
        DEFAULT_TANK_HEIGHT
    );

    pref.end();

    const bool saved =
        written == sizeof(float) &&
        keyExists &&
        isValidTankHeight(readBack) &&
        fabsf(readBack - new_height) < 0.01f;

    if (!saved) {
        Serial.printf(
            "[NVS] SAVE/VERIFY FAILED | written=%u | expected=%u | readBack=%.2f\n",
            static_cast<unsigned>(written),
            static_cast<unsigned>(sizeof(float)),
            readBack
        );
        return false;
    }

    Serial.printf(
        "[NVS] SAVED TANK HEIGHT = %.1f cm\n",
        readBack
    );

    return true;
}

// Load tank height from the Sensor Node's NVS.
// IMPORTANT: do not overwrite the loaded value with DEFAULT_TANK_HEIGHT.
bool load_tank_config(TankConfig &config)
{
    Preferences pref;

    if (!pref.begin(CONFIG_NAMESPACE, true)) {
        Serial.println("[NVS] FAILED TO OPEN NVS FOR READ");
        return false;
    }

    const bool keyExists = pref.isKey(CONFIG_HEIGHT_KEY);

    float height = pref.getFloat(
        CONFIG_HEIGHT_KEY,
        DEFAULT_TANK_HEIGHT
    );

    pref.end();

    if (!isValidTankHeight(height)) {
        Serial.printf(
            "[NVS] Stored height is invalid (%.2f). Using default %.1f cm\n",
            height,
            DEFAULT_TANK_HEIGHT
        );

        height = DEFAULT_TANK_HEIGHT;

        // Initialize/repair the NVS key so the next boot has a valid value.
        if (!save_tank_config(height)) {
            Serial.println("[NVS] WARNING: Could not initialize default value");
        }
    } else if (!keyExists) {
        Serial.printf(
            "[NVS] No saved key '%s'. Using default %.1f cm\n",
            CONFIG_HEIGHT_KEY,
            DEFAULT_TANK_HEIGHT
        );

        height = DEFAULT_TANK_HEIGHT;

        if (!save_tank_config(height)) {
            Serial.println("[NVS] WARNING: Could not initialize default value");
        }
    } else {
        Serial.printf(
            "[NVS] LOADED TANK HEIGHT = %.1f cm\n",
            height
        );
    }

    config.tank_height = height;
    return true;
}

// Persist the new value and enqueue it for SensorTask.
bool update_tank_config(
    float new_height,
    QueueHandle_t configQueue
)
{
    if (!isValidTankHeight(new_height)) {
        Serial.println("[CONFIG] INVALID TANK HEIGHT");
        return false;
    }

    if (configQueue == nullptr) {
        Serial.println("[CONFIG] INVALID QUEUE");
        return false;
    }

    if (!save_tank_config(new_height)) {
        Serial.println("[CONFIG] FAILED TO SAVE TANK HEIGHT TO NVS");
        return false;
    }

    TankConfig config{};
    config.tank_height = new_height;

    if (xQueueOverwrite(configQueue, &config) != pdPASS) {
        Serial.println("[CONFIG] FAILED TO UPDATE QUEUE");
        return false;
    }

    Serial.printf(
        "[CONFIG] UPDATE TANK HEIGHT = %.2f cm\n",
        new_height
    );

    return true;
}
