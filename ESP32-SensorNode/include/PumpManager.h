#pragma once

#include <Arduino.h>
#include <stdint.h>

// ==========================================
// PUMP CONFIGURATION
// ==========================================

static constexpr float PUMP_AUTO_START_PERCENT = 85.0f;
static constexpr float PUMP_AUTO_STOP_PERCENT  = 60.0f;
static constexpr float PUMP_DRY_LIMIT_PERCENT  = 5.0f;

static constexpr uint32_t PUMP_SENSOR_TIMEOUT_MS = 3000UL;
static constexpr uint32_t PUMP_MAX_RUNTIME_MS    = 120000UL;

// ==========================================
// ENUMS
// ==========================================

enum class PumpMode : uint8_t
{
    AUTO = 0,
    MANUAL
};

enum class PumpCommandType : uint8_t
{
    SET_MODE = 0,
    SET_MANUAL_STATE,
    EMERGENCY_STOP,
    CLEAR_EMERGENCY_STOP,
    CLEAR_RUNTIME_LOCKOUT
};

enum class PumpReason : uint8_t
{
    OFF_AT_BOOT = 0,
    WAITING_FOR_SENSOR,
    SENSOR_INVALID,
    SENSOR_STALE,
    WATER_TOO_LOW,
    AUTO_START,
    AUTO_RUNNING,
    AUTO_STOP,
    AUTO_STANDBY,
    MANUAL_ON,
    MANUAL_OFF,
    EMERGENCY_STOP,
    MAX_RUNTIME,
    RUNTIME_LOCKOUT
};

// ==========================================
// SENSOR INPUT
// ==========================================

struct PumpWaterInput
{
    float waterLevelCm;
    float tankHeightCm;
    bool valid;
};

// ==========================================
// COMMAND FROM ESP-NOW / OTHER TASK
// ==========================================

struct PumpCommand
{
    PumpCommandType type;
    PumpMode mode;

    bool state;

    uint32_t commandId;
};

// ==========================================
// PUMP STATUS
// ==========================================

struct PumpStatus
{
    bool pumpOn;
    PumpMode mode;

    bool sensorValid;
    bool sensorFresh;

    float waterLevelPercent;

    bool emergencyStop;
    bool runtimeLockout;

    uint32_t runTimeMs;

    uint32_t lastCommandId;
    bool lastCommandAccepted;

    PumpReason reason;
};

// ==========================================
// PUMP MANAGER
// ==========================================

class PumpManager
{
public:

    PumpManager(
        uint8_t relayPin,
        bool relayActiveLow
    );

    void begin();

    void updateWater(
        const PumpWaterInput &input,
        uint32_t now
    );

    void handleCommand(
        const PumpCommand &command,
        uint32_t now
    );

    void tick(uint32_t now);

    PumpStatus getStatus(uint32_t now) const;

private:

    uint8_t _relayPin;
    bool _relayActiveLow;

    PumpMode _mode;

    bool _pumpOn;
    bool _manualRequestedOn;

    bool _emergencyStop;
    bool _runtimeLockout;

    bool _hasWaterSample;
    bool _waterValid;

    float _waterLevelPercent;

    uint32_t _lastWaterUpdateMs;
    uint32_t _pumpStartedAt;

    uint32_t _lastCommandId;
    bool _lastCommandAccepted;

    PumpReason _reason;

    void writeRelay(bool on);

    void setPump(
        bool on,
        uint32_t now,
        PumpReason reason
    );

    bool isSensorFresh(uint32_t now) const;

    bool isSensorUsable(uint32_t now) const;

    bool isSafeToRun(uint32_t now) const;
};

const char* pumpReasonToString(PumpReason reason);