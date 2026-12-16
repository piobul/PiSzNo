#pragma once

#include <cstddef>
#include <cstdint>

namespace piszno::net {

// Multicast discovery parameters (docs/protocol.md section 2).
inline constexpr const char* kMulticastGroup = "239.255.42.99";
inline constexpr uint16_t kMulticastPort = 5555U;
inline constexpr uint16_t kDefaultTcpPort = 5555U;

// TLV wire framing constants: 1 byte Type + 2 bytes Length (Big-Endian).
inline constexpr size_t kTlvHeaderSize = 3U;
inline constexpr uint16_t kMaxFramePayload = 3276U;

enum class FrameType : uint8_t {
    MeasureGet = 0x01,
    MeasureReply = 0x02,
    HistoryGet = 0x03,
    HistoryReply = 0x04,
    ConfigGet = 0x05,
    ConfigReply = 0x06,
    ConfigSet = 0x07,
    Error = 0x08,
    Discover = 0x10,
    Announce = 0x11,
};

enum class SensorId : uint8_t {
    Dht11Temp = 0x01,    // int32_t, 0.01 C
    Dht11Hum = 0x02,     // int32_t, 0.01 %RH
    Ds18b20Temp = 0x03,  // int32_t, 0.01 C
    Bmp280Press = 0x04,  // int32_t, 0.01 hPa (Pa)
};

enum class ConfigKey : uint8_t {
    MeasureIntervalMs = 0x01,  // uint32_t: 500..60000 ms (default 2000)
    TempMaxX100 = 0x02,        // int32_t: 0.01 C (default 3000 = 30.00 C)
    TempMinX100 = 0x03,        // int32_t: 0.01 C (default 500 = 5.00 C)
    PressMinX100 = 0x04,       // uint32_t: 0.01 hPa (default 98000 = 980.00 hPa)
    HumMaxX100 = 0x05,         // uint32_t: 0.01 %RH (default 8000 = 80.00 %)
};

enum class ErrorCode : uint8_t {
    ErrInvalidFrame = 0x01,
    ErrUnknownConfigKey = 0x02,
    ErrInvalidConfigValue = 0x03,
    ErrNoData = 0x04,
};

// Shared configuration limits & defaults (docs/protocol.md section 2).
inline constexpr uint32_t kMinMeasureIntervalMs = 500U;
inline constexpr uint32_t kMaxMeasureIntervalMs = 60000U;
inline constexpr uint32_t kDefaultMeasureIntervalMs = 2000U;
inline constexpr int32_t kDefaultTempMaxX100 = 3000;
inline constexpr int32_t kDefaultTempMinX100 = 500;
inline constexpr uint32_t kDefaultPressMinX100 = 98000U;
inline constexpr uint32_t kDefaultHumMaxX100 = 8000U;

// Validity bitmask flags for an internal MeasurementSnapshot.
inline constexpr uint8_t kValidDht11Temp = 0x01U;
inline constexpr uint8_t kValidDht11Hum = 0x02U;
inline constexpr uint8_t kValidDs18b20Temp = 0x04U;
inline constexpr uint8_t kValidBmp280Press = 0x08U;

// Single sensor reading record transmitted inside MEASURE_REPLY and HISTORY_REPLY.
struct SensorRecord {
    SensorId sensorId = SensorId::Dht11Temp;
    int32_t valueX100 = 0;
    uint32_t timestamp = 0U;
};

// Single configuration entry transmitted inside CONFIG_REPLY and CONFIG_SET.
struct ConfigEntry {
    ConfigKey key = ConfigKey::MeasureIntervalMs;
    uint32_t value = 0U;
};

// Aggreagated snapshot stored in SharedState ring buffer (one per UART line).
struct MeasurementSnapshot {
    uint32_t timestamp = 0U;  // Unix epoch seconds from Linux server
    uint8_t validMask = 0U;   // Bitmask of kValid* flags
    int32_t dht11TempX100 = 0;
    int32_t dht11HumX100 = 0;
    int32_t ds18b20TempX100 = 0;
    int32_t bmp280PressPa = 0;
};

// Typed view of the 5 shared configuration parameters.
struct SharedConfigData {
    uint32_t measureIntervalMs = kDefaultMeasureIntervalMs;
    int32_t tempMaxX100 = kDefaultTempMaxX100;
    int32_t tempMinX100 = kDefaultTempMinX100;
    uint32_t pressMinX100 = kDefaultPressMinX100;
    uint32_t humMaxX100 = kDefaultHumMaxX100;
};

// Wire record/field sizes (bytes) defined in docs/protocol.md.
inline constexpr size_t kSensorRecordWireSize = 9U;  // u8 sensor_id + i32 value + u32 timestamp
inline constexpr size_t kConfigEntryWireSize = 5U;   // u8 key + u32 value
inline constexpr size_t kHistoryGetWireSize = 6U;    // u32 since_ts + u16 max_snapshots
inline constexpr size_t kErrorWireSize = 1U;         // u8 code
inline constexpr size_t kAnnounceWireSize = 2U;      // u16 tcp_port

}  // namespace piszno::net