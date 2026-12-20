#include "PumpManager.h"

#include <math.h>

// ==========================================
// CONSTRUCTOR
// ==========================================

PumpManager::PumpManager(
    uint8_t relayPin,
    bool relayActiveLow
)
    : _relayPin(relayPin),
      _relayActiveLow(relayActiveLow),
      _mode(PumpMode::AUTO),
      _pumpOn(false),
      _manualRequestedOn(false),
      _emergencyStop(false),
      _runtimeLockout(false),
      _hasWaterSample(false),
      _waterValid(false),
      _waterLevelPercent(-1.0f),
      _lastWaterUpdateMs(0),
      _pumpStartedAt(0),
      _lastCommandId(0),
      _lastCommandAccepted(false),
      _reason(PumpReason::OFF_AT_BOOT)
{
}

// ==========================================
// INITIALIZE RELAY
// ==========================================

void PumpManager::begin()
{
    // Set output latch to OFF before enabling output.
    const uint8_t offLevel =
        _relayActiveLow ? HIGH : LOW;

    digitalWrite(_relayPin, offLevel);
    pinMode(_relayPin, OUTPUT);
    digitalWrite(_relayPin, offLevel);

    _pumpOn = false;
    _reason = PumpReason::OFF_AT_BOOT;

    Serial.println("[PUMP] PumpManager initialized.");
    Serial.println("[PUMP] Relay default state: OFF");
}

// ==========================================
// RELAY OUTPUT
// ==========================================

void PumpManager::writeRelay(bool on)
{
    const uint8_t onLevel =
        _relayActiveLow ? LOW : HIGH;

    const uint8_t offLevel =
        _relayActiveLow ? HIGH : LOW;

    digitalWrite(
        _relayPin,
        on ? onLevel : offLevel
    );
}

// ==========================================
// CHANGE PUMP STATE
// ==========================================

void PumpManager::setPump(
    bool on,
    uint32_t now,
    PumpReason reason
)
{
    if (_pumpOn == on)
    {
        _reason = reason;
        return;
    }

    _pumpOn = on;

    if (on)
    {
        _pumpStartedAt = now;
    }

    writeRelay(on);

    _reason = reason;

    Serial.printf(
        "[PUMP] State: %s | Reason: %s\n",
        on ? "ON" : "OFF",
        pumpReasonToString(reason)
    );
}

// ==========================================
// UPDATE SENSOR DATA
// ==========================================

void PumpManager::updateWater(
    const PumpWaterInput &input,
    uint32_t now
)
{
    _hasWaterSample = true;
    _lastWaterUpdateMs = now;

    _waterValid =
        input.valid &&
        isfinite(input.waterLevelCm) &&
        isfinite(input.tankHeightCm) &&
        input.tankHeightCm > 0.0f &&
        input.waterLevelCm >= 0.0f;

    if (!_waterValid)
    {
        _waterLevelPercent = -1.0f;
        return;
    }

    float percentage =
        (input.waterLevelCm / input.tankHeightCm) * 100.0f;

    if (percentage < 0.0f)
        percentage = 0.0f;

    if (percentage > 100.0f)
        percentage = 100.0f;

    _waterLevelPercent = percentage;
}

// ==========================================
// SENSOR VALIDATION
// ==========================================

bool PumpManager::isSensorFresh(uint32_t now) const
{
    if (!_hasWaterSample)
        return false;

    return (
        static_cast<uint32_t>(now - _lastWaterUpdateMs)
        <= PUMP_SENSOR_TIMEOUT_MS
    );
}

bool PumpManager::isSensorUsable(uint32_t now) const
{
    return isSensorFresh(now) && _waterValid;
}

bool PumpManager::isSafeToRun(uint32_t now) const
{
    return (
        isSensorUsable(now) &&
        _waterLevelPercent > PUMP_DRY_LIMIT_PERCENT &&
        !_emergencyStop &&
        !_runtimeLockout
    );
}

// ==========================================
// PROCESS COMMAND
// ==========================================

void PumpManager::handleCommand(
    const PumpCommand &command,
    uint32_t now
)
{
    _lastCommandId = command.commandId;
    _lastCommandAccepted = false;

    switch (command.type)
    {
        // ----------------------------------
        // CHANGE MODE
        // ----------------------------------

        case PumpCommandType::SET_MODE:
        {
            _mode = command.mode;
            _manualRequestedOn = false;

            _lastCommandAccepted = true;

            Serial.printf(
                "[PUMP] Mode changed: %s\n",
                _mode == PumpMode::AUTO
                    ? "AUTO"
                    : "MANUAL"
            );

            break;
        }

        // ----------------------------------
        // MANUAL ON / OFF
        // ----------------------------------

        case PumpCommandType::SET_MANUAL_STATE:
        {
            // Manual state command also selects MANUAL mode.
            _mode = PumpMode::MANUAL;

            if (!command.state)
            {
                _manualRequestedOn = false;

                setPump(
                    false,
                    now,
                    PumpReason::MANUAL_OFF
                );

                _lastCommandAccepted = true;
                break;
            }

            if (!isSensorUsable(now))
            {
                _manualRequestedOn = false;

                _reason = !_hasWaterSample
                    ? PumpReason::WAITING_FOR_SENSOR
                    : (!isSensorFresh(now)
                        ? PumpReason::SENSOR_STALE
                        : PumpReason::SENSOR_INVALID);

                break;
            }

            if (_waterLevelPercent <= PUMP_DRY_LIMIT_PERCENT)
            {
                _manualRequestedOn = false;
                _reason = PumpReason::WATER_TOO_LOW;
                break;
            }

            if (_emergencyStop)
            {
                _reason = PumpReason::EMERGENCY_STOP;
                break;
            }

            if (_runtimeLockout)
            {
                _reason = PumpReason::RUNTIME_LOCKOUT;
                break;
            }

            _manualRequestedOn = true;
            _lastCommandAccepted = true;

            break;
        }

        // ----------------------------------
        // EMERGENCY STOP
        // ----------------------------------

        case PumpCommandType::EMERGENCY_STOP:
        {
            _emergencyStop = true;
            _manualRequestedOn = false;

            setPump(
                false,
                now,
                PumpReason::EMERGENCY_STOP
            );

            _lastCommandAccepted = true;
            break;
        }

        // ----------------------------------
        // CLEAR EMERGENCY STOP
        // ----------------------------------

        case PumpCommandType::CLEAR_EMERGENCY_STOP:
        {
            if (!isSensorUsable(now))
            {
                break;
            }

            _emergencyStop = false;
            _lastCommandAccepted = true;

            break;
        }

        // ----------------------------------
        // CLEAR RUNTIME LOCKOUT
        // ----------------------------------

        case PumpCommandType::CLEAR_RUNTIME_LOCKOUT:
        {
            if (
                !_pumpOn &&
                isSafeToRun(now)
            )
            {
                _runtimeLockout = false;
                _lastCommandAccepted = true;
            }

            break;
        }

        default:
        {
            break;
        }
    }
}

// ==========================================
// CONTROL LOOP
// ==========================================

void PumpManager::tick(uint32_t now)
{
    // --------------------------------------
    // 1. SENSOR FRESHNESS
    // --------------------------------------

    if (!_hasWaterSample)
    {
        _manualRequestedOn = false;

        setPump(
            false,
            now,
            PumpReason::WAITING_FOR_SENSOR
        );

        return;
    }

    if (!isSensorFresh(now))
    {
        _manualRequestedOn = false;

        setPump(
            false,
            now,
            PumpReason::SENSOR_STALE
        );

        return;
    }

    if (!_waterValid)
    {
        _manualRequestedOn = false;

        setPump(
            false,
            now,
            PumpReason::SENSOR_INVALID
        );

        return;
    }

    // --------------------------------------
    // 2. DRY PROTECTION
    // --------------------------------------

    if (_waterLevelPercent <= PUMP_DRY_LIMIT_PERCENT)
    {
        _manualRequestedOn = false;

        // Auto lockout can be cleared once
        // the water is already below stop threshold.
        if (
            _mode == PumpMode::AUTO &&
            _waterLevelPercent <= PUMP_AUTO_STOP_PERCENT
        )
        {
            _runtimeLockout = false;
        }

        setPump(
            false,
            now,
            PumpReason::WATER_TOO_LOW
        );

        return;
    }

    // --------------------------------------
    // 3. EMERGENCY STOP
    // --------------------------------------

    if (_emergencyStop)
    {
        setPump(
            false,
            now,
            PumpReason::EMERGENCY_STOP
        );

        return;
    }

    // --------------------------------------
    // 4. MAXIMUM CONTINUOUS RUNTIME
    // --------------------------------------

    if (
        _pumpOn &&
        static_cast<uint32_t>(now - _pumpStartedAt)
            >= PUMP_MAX_RUNTIME_MS
    )
    {
        _manualRequestedOn = false;
        _runtimeLockout = true;

        setPump(
            false,
            now,
            PumpReason::MAX_RUNTIME
        );

        return;
    }

    // --------------------------------------
    // 5. RUNTIME LOCKOUT
    // --------------------------------------

    if (_runtimeLockout)
    {
        // AUTO mode can recover after water
        // decreases to the normal stop threshold.
        if (
            _mode == PumpMode::AUTO &&
            _waterLevelPercent <= PUMP_AUTO_STOP_PERCENT
        )
        {
            _runtimeLockout = false;
        }
        else
        {
            setPump(
                false,
                now,
                PumpReason::RUNTIME_LOCKOUT
            );

            return;
        }
    }

    // --------------------------------------
    // 6. AUTO MODE
    // --------------------------------------

    if (_mode == PumpMode::AUTO)
    {
        _manualRequestedOn = false;

        if (_pumpOn)
        {
            if (
                _waterLevelPercent <= PUMP_AUTO_STOP_PERCENT
            )
            {
                setPump(
                    false,
                    now,
                    PumpReason::AUTO_STOP
                );
            }
            else
            {
                _reason = PumpReason::AUTO_RUNNING;
            }
        }
        else
        {
            if (
                _waterLevelPercent >= PUMP_AUTO_START_PERCENT
            )
            {
                setPump(
                    true,
                    now,
                    PumpReason::AUTO_START
                );
            }
            else
            {
                _reason = PumpReason::AUTO_STANDBY;
            }
        }

        return;
    }

    // --------------------------------------
    // 7. MANUAL MODE
    // --------------------------------------

    if (_mode == PumpMode::MANUAL)
    {
        if (_manualRequestedOn)
        {
            if (isSafeToRun(now))
            {
                setPump(
                    true,
                    now,
                    PumpReason::MANUAL_ON
                );
            }
            else
            {
                _manualRequestedOn = false;

                setPump(
                    false,
                    now,
                    PumpReason::WATER_TOO_LOW
                );
            }
        }
        else
        {
            setPump(
                false,
                now,
                PumpReason::MANUAL_OFF
            );
        }
    }
}

// ==========================================
// GET STATUS
// ==========================================

PumpStatus PumpManager::getStatus(uint32_t now) const
{
    PumpStatus status{};

    status.pumpOn = _pumpOn;
    status.mode = _mode;

    status.sensorValid = _waterValid;
    status.sensorFresh = isSensorFresh(now);

    status.waterLevelPercent =
        _waterValid ? _waterLevelPercent : -1.0f;

    status.emergencyStop = _emergencyStop;
    status.runtimeLockout = _runtimeLockout;

    status.runTimeMs = _pumpOn
        ? static_cast<uint32_t>(now - _pumpStartedAt)
        : 0;

    status.lastCommandId = _lastCommandId;
    status.lastCommandAccepted = _lastCommandAccepted;

    status.reason = _reason;

    return status;
}

// ==========================================
// REASON TO STRING
// ==========================================

const char* pumpReasonToString(PumpReason reason)
{
    switch (reason)
    {
        case PumpReason::OFF_AT_BOOT:
            return "OFF_AT_BOOT";

        case PumpReason::WAITING_FOR_SENSOR:
            return "WAITING_FOR_SENSOR";

        case PumpReason::SENSOR_INVALID:
            return "SENSOR_INVALID";

        case PumpReason::SENSOR_STALE:
            return "SENSOR_STALE";

        case PumpReason::WATER_TOO_LOW:
            return "WATER_TOO_LOW";

        case PumpReason::AUTO_START:
            return "AUTO_START";

        case PumpReason::AUTO_RUNNING:
            return "AUTO_RUNNING";

        case PumpReason::AUTO_STOP:
            return "AUTO_STOP";

        case PumpReason::AUTO_STANDBY:
            return "AUTO_STANDBY";

        case PumpReason::MANUAL_ON:
            return "MANUAL_ON";

        case PumpReason::MANUAL_OFF:
            return "MANUAL_OFF";

        case PumpReason::EMERGENCY_STOP:
            return "EMERGENCY_STOP";

        case PumpReason::MAX_RUNTIME:
            return "MAX_RUNTIME";

        case PumpReason::RUNTIME_LOCKOUT:
            return "RUNTIME_LOCKOUT";

        default:
            return "UNKNOWN";
    }
}