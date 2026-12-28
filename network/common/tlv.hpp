#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "protocol_defs.hpp"

namespace piszno::net {

struct TlvFrame {
    FrameType type = FrameType::Error;
    std::vector<uint8_t> value{};
};

enum class IoStatus {
    Ok,
    Eof,
    Error,
};

// Portable Big-Endian (network byte order) helpers without strict-aliasing UB.
void writeU16Be(uint8_t* dst, uint16_t val) noexcept;
void writeU32Be(uint8_t* dst, uint32_t val) noexcept;
void writeI32Be(uint8_t* dst, int32_t val) noexcept;

uint16_t readU16Be(const uint8_t* src) noexcept;
uint32_t readU32Be(const uint8_t* src) noexcept;
int32_t readI32Be(const uint8_t* src) noexcept;

// Frame encoding & decoding.
bool encodeFrame(FrameType type, const std::vector<uint8_t>& payload,
                 std::vector<uint8_t>& outWire);
bool decodeFrame(const uint8_t* wireData, size_t wireLen, TlvFrame& outFrame,
                 size_t* bytesConsumed = nullptr);

// Snapshot <-> SensorRecord conversion helpers.
std::vector<SensorRecord> snapshotToRecords(const MeasurementSnapshot& snapshot);

// Payload builders & parsers matching docs/protocol.md.
TlvFrame makeEmptyFrame(FrameType type);

TlvFrame makeAnnounceFrame(uint16_t tcpPort);
bool parseAnnouncePayload(const std::vector<uint8_t>& payload, uint16_t& outTcpPort);

TlvFrame makeErrorFrame(ErrorCode code);
bool parseErrorPayload(const std::vector<uint8_t>& payload, ErrorCode& outCode);

TlvFrame makeHistoryGetFrame(uint32_t sinceTs = 0U, uint16_t maxSnapshots = 0U);
bool parseHistoryGetPayload(const std::vector<uint8_t>& payload, uint32_t& outSinceTs,
                            uint16_t& outMaxSnapshots);

TlvFrame makeMeasureReplyFrame(const std::vector<SensorRecord>& records);
TlvFrame makeMeasureReplyFrame(const MeasurementSnapshot& snapshot);
bool parseMeasureReplyPayload(const std::vector<uint8_t>& payload,
                              std::vector<SensorRecord>& outRecords);

TlvFrame makeHistoryReplyFrame(const std::vector<SensorRecord>& records);
TlvFrame makeHistoryReplyFrame(const std::vector<MeasurementSnapshot>& snapshots);
bool parseHistoryReplyPayload(const std::vector<uint8_t>& payload,
                              std::vector<SensorRecord>& outRecords);

TlvFrame makeConfigReplyFrame(const std::vector<ConfigEntry>& entries);
TlvFrame makeConfigReplyFrame(const SharedConfigData& config);
bool parseConfigReplyPayload(const std::vector<uint8_t>& payload,
                             std::vector<ConfigEntry>& outEntries);
bool parseConfigReplyPayload(const std::vector<uint8_t>& payload, SharedConfigData& outConfig);

TlvFrame makeConfigSetFrame(ConfigKey key, uint32_t value);
bool parseConfigSetPayload(const std::vector<uint8_t>& payload, ConfigKey& outKey,
                           uint32_t& outValue);

// Blocking/timed POSIX file-descriptor helpers handling EINTR and partial reads/writes.
IoStatus writeAll(int fd, const uint8_t* data, size_t length);
IoStatus readExact(int fd, uint8_t* buffer, size_t length);
IoStatus sendFrame(int fd, FrameType type, const std::vector<uint8_t>& payload);
IoStatus recvFrame(int fd, TlvFrame& outFrame);

}  // namespace piszno::net