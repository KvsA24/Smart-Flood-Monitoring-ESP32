
#pragma once

#include <stdint.h>

#define FLOOD_MAGIC    0xF100AA55UL
#define FLOOD_PROTOCOL 2

// =====================================================
// PACKET TYPES
// =====================================================

enum PacketType : uint8_t
{
    PACKET_FLOOD_DATA    = 1,
    PACKET_CONFIG        = 2,
    PACKET_CONFIG_ACK    = 3,
    PACKET_PUMP_COMMAND  = 4,
    PACKET_PUMP_STATUS   = 5
};

enum ConfigStatus : uint8_t
{
    CONFIG_OK = 0,
    CONFIG_INVALID = 1
};

enum PumpModeCode : uint8_t
{
    PUMP_MODE_AUTO = 0,
    PUMP_MODE_MANUAL = 1
};

// Pump command action. The value field is interpreted according to action.
enum PumpCommandActionCode : uint8_t
{
    PUMP_COMMAND_ACTION_SET_STATE = 0, // value: 0 = OFF, 1 = ON; selects MANUAL
    PUMP_COMMAND_ACTION_SET_MODE  = 1  // value: 0 = AUTO, 1 = MANUAL
};

// Phải giữ thứ tự giống PumpReason trong PumpManager.h.
enum PumpReasonCode : uint8_t
{
    PUMP_REASON_OFF_AT_BOOT = 0,
    PUMP_REASON_WAITING_FOR_SENSOR,
    PUMP_REASON_SENSOR_INVALID,
    PUMP_REASON_SENSOR_STALE,
    PUMP_REASON_WATER_TOO_LOW,
    PUMP_REASON_AUTO_START,
    PUMP_REASON_AUTO_RUNNING,
    PUMP_REASON_AUTO_STOP,
    PUMP_REASON_AUTO_STANDBY,
    PUMP_REASON_MANUAL_ON,
    PUMP_REASON_MANUAL_OFF,
    PUMP_REASON_EMERGENCY_STOP,
    PUMP_REASON_MAX_RUNTIME,
    PUMP_REASON_RUNTIME_LOCKOUT
};

// =====================================================
// PACKET STRUCTURES
// =====================================================

#pragma pack(push, 1)

struct FloodDataPacket
{
    uint32_t magic;
    uint8_t version;
    uint8_t type;
    uint32_t sequence;

    float distanceCm;
    float waterLevelCm;
    float tankHeightCm;

    uint8_t valid;
};

struct ConfigPacket
{
    uint32_t magic;
    uint8_t version;
    uint8_t type;
    uint32_t sequence;

    float tankHeightCm;
};

struct ConfigAckPacket
{
    uint32_t magic;
    uint8_t version;
    uint8_t type;
    uint32_t sequence;

    uint8_t status;
};

// YoloUNO -> Sensor Node
struct PumpCommandPacket
{
    uint32_t magic;
    uint8_t version;
    uint8_t type;

    uint32_t commandId;

    // PUMP_COMMAND_ACTION_SET_STATE or PUMP_COMMAND_ACTION_SET_MODE.
    uint8_t action;

    // SET_STATE: 0 = OFF, 1 = ON.
    // SET_MODE:  0 = AUTO, 1 = MANUAL.
    uint8_t value;
};

// Sensor Node -> YoloUNO
struct PumpStatusPacket
{
    uint32_t magic;
    uint8_t version;
    uint8_t type;

    uint32_t commandId;

    uint8_t pumpOn;
    uint8_t mode;

    uint8_t sensorValid;
    uint8_t sensorFresh;

    uint8_t accepted;
    uint8_t reason;

    uint8_t emergencyStop;
    uint8_t runtimeLockout;

    float waterLevelPercent;

    uint32_t runTimeMs;
};

#pragma pack(pop)

// =====================================================
// PACKET SIZE VALIDATION
// =====================================================

static_assert(
    sizeof(FloodDataPacket) == 23,
    "Invalid FloodDataPacket size"
);

static_assert(
    sizeof(ConfigPacket) == 14,
    "Invalid ConfigPacket size"
);

static_assert(
    sizeof(ConfigAckPacket) == 11,
    "Invalid ConfigAckPacket size"
);

static_assert(
    sizeof(PumpCommandPacket) == 12,
    "Invalid PumpCommandPacket size"
);

static_assert(
    sizeof(PumpStatusPacket) == 26,
    "Invalid PumpStatusPacket size"
);
