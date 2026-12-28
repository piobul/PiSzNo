#include "tlv.hpp"

#include <cerrno>
#include <unistd.h>

namespace piszno::net {

namespace {

bool isKnownFrameType(uint8_t raw) noexcept {
    switch (static_cast<FrameType>(raw)) {
        case FrameType::MeasureGet:
        case FrameType::MeasureReply:
        case FrameType::HistoryGet:
        case FrameType::HistoryReply:
        case FrameType::ConfigGet:
        case FrameType::ConfigReply:
        case FrameType::ConfigSet:
        case FrameType::Error:
        case FrameType::Discover:
        case FrameType::Announce:
            return true;
    }
    return false;
}

bool isKnownSensorId(uint8_t raw) noexcept {
    switch (static_cast<SensorId>(raw)) {
        case SensorId::Dht11Temp:
        case SensorId::Dht11Hum:
        case SensorId::Ds18b20Temp:
        case SensorId::Bmp280Press:
            return true;
    }
    return false;
}

bool isKnownConfigKey(uint8_t raw) noexcept {
    switch (static_cast<ConfigKey>(raw)) {
        case ConfigKey::MeasureIntervalMs:
        case ConfigKey::TempMaxX100:
        case ConfigKey::TempMinX100:
        case ConfigKey::PressMinX100:
        case ConfigKey::HumMaxX100:
            return true;
    }
    return false;
}

bool isKnownErrorCode(uint8_t raw) noexcept {
    switch (static_cast<ErrorCode>(raw)) {
        case ErrorCode::ErrInvalidFrame:
        case ErrorCode::ErrUnknownConfigKey:
        case ErrorCode::ErrInvalidConfigValue:
        case ErrorCode::ErrNoData:
            return true;
    }
    return false;
}

void serializeSensorRecord(const SensorRecord& rec, uint8_t* dst) noexcept {
    dst[0] = static_cast<uint8_t>(rec.sensorId);
    writeI32Be(&dst[1], rec.valueX100);
    writeU32Be(&dst[5], rec.timestamp);
}

bool deserializeSensorRecord(const uint8_t* src, SensorRecord& out) noexcept {
    if (!isKnownSensorId(src[0])) {
        return false;
    }
    out.sensorId = static_cast<SensorId>(src[0]);
    out.valueX100 = readI32Be(&src[1]);
    out.timestamp = readU32Be(&src[5]);
    return true;
}

}  // namespace

void writeU16Be(uint8_t* dst, uint16_t val) noexcept {
    dst[0] = static_cast<uint8_t>((val >> 8U) & 0xFFU);
    dst[1] = static_cast<uint8_t>(val & 0xFFU);
}

void writeU32Be(uint8_t* dst, uint32_t val) noexcept {
    dst[0] = static_cast<uint8_t>((val >> 24U) & 0xFFU);
    dst[1] = static_cast<uint8_t>((val >> 16U) & 0xFFU);
    dst[2] = static_cast<uint8_t>((val >> 8U) & 0xFFU);
    dst[3] = static_cast<uint8_t>(val & 0xFFU);
}

void writeI32Be(uint8_t* dst, int32_t val) noexcept {
    writeU32Be(dst, static_cast<uint32_t>(val));
}

uint16_t readU16Be(const uint8_t* src) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(src[0]) << 8U) |
                                 static_cast<uint16_t>(src[1]));
}

uint32_t readU32Be(const uint8_t* src) noexcept {
    return (static_cast<uint32_t>(src[0]) << 24U) | (static_cast<uint32_t>(src[1]) << 16U) |
           (static_cast<uint32_t>(src[2]) << 8U) | static_cast<uint32_t>(src[3]);
}

int32_t readI32Be(const uint8_t* src) noexcept {
    return static_cast<int32_t>(readU32Be(src));
}

bool encodeFrame(FrameType type, const std::vector<uint8_t>& payload,
                 std::vector<uint8_t>& outWire) {
    if (payload.size() > kMaxFramePayload) {
        return false;
    }

    outWire.resize(kTlvHeaderSize + payload.size());
    outWire[0] = static_cast<uint8_t>(type);
    writeU16Be(&outWire[1], static_cast<uint16_t>(payload.size()));
    for (size_t i = 0; i < payload.size(); ++i) {
        outWire[kTlvHeaderSize + i] = payload[i];
    }
    return true;
}

bool decodeFrame(const uint8_t* wireData, size_t wireLen, TlvFrame& outFrame,
                 size_t* bytesConsumed) {
    if (wireData == nullptr || wireLen < kTlvHeaderSize) {
        return false;
    }
    if (!isKnownFrameType(wireData[0])) {
        return false;
    }

    const uint16_t payloadLen = readU16Be(&wireData[1]);
    if (payloadLen > kMaxFramePayload) {
        return false;
    }

    const size_t totalLen = kTlvHeaderSize + static_cast<size_t>(payloadLen);
    if (wireLen < totalLen) {
        return false;
    }

    outFrame.type = static_cast<FrameType>(wireData[0]);
    outFrame.value.assign(wireData + kTlvHeaderSize, wireData + totalLen);
    if (bytesConsumed != nullptr) {
        *bytesConsumed = totalLen;
    }
    return true;
}

std::vector<SensorRecord> snapshotToRecords(const MeasurementSnapshot& snapshot) {
    std::vector<SensorRecord> records;
    records.reserve(4U);

    if ((snapshot.validMask & kValidDht11Temp) != 0U) {
        records.push_back(SensorRecord{SensorId::Dht11Temp, snapshot.dht11TempX100, snapshot.timestamp});
    }
    if ((snapshot.validMask & kValidDht11Hum) != 0U) {
        records.push_back(SensorRecord{SensorId::Dht11Hum, snapshot.dht11HumX100, snapshot.timestamp});
    }
    if ((snapshot.validMask & kValidDs18b20Temp) != 0U) {
        records.push_back(
            SensorRecord{SensorId::Ds18b20Temp, snapshot.ds18b20TempX100, snapshot.timestamp});
    }
    if ((snapshot.validMask & kValidBmp280Press) != 0U) {
        records.push_back(
            SensorRecord{SensorId::Bmp280Press, snapshot.bmp280PressPa, snapshot.timestamp});
    }
    return records;
}

TlvFrame makeEmptyFrame(FrameType type) {
    return TlvFrame{type, {}};
}

TlvFrame makeAnnounceFrame(uint16_t tcpPort) {
    TlvFrame frame{FrameType::Announce, std::vector<uint8_t>(kAnnounceWireSize, 0U)};
    writeU16Be(frame.value.data(), tcpPort);
    return frame;
}

bool parseAnnouncePayload(const std::vector<uint8_t>& payload, uint16_t& outTcpPort) {
    if (payload.size() != kAnnounceWireSize) {
        return false;
    }
    outTcpPort = readU16Be(payload.data());
    return outTcpPort != 0U;
}

TlvFrame makeErrorFrame(ErrorCode code) {
    return TlvFrame{FrameType::Error, std::vector<uint8_t>{static_cast<uint8_t>(code)}};
}

bool parseErrorPayload(const std::vector<uint8_t>& payload, ErrorCode& outCode) {
    if (payload.size() != kErrorWireSize || !isKnownErrorCode(payload[0])) {
        return false;
    }
    outCode = static_cast<ErrorCode>(payload[0]);
    return true;
}

TlvFrame makeHistoryGetFrame(uint32_t sinceTs, uint16_t maxSnapshots) {
    TlvFrame frame{FrameType::HistoryGet, std::vector<uint8_t>(kHistoryGetWireSize, 0U)};
    writeU32Be(&frame.value[0], sinceTs);
    writeU16Be(&frame.value[4], maxSnapshots);
    return frame;
}

bool parseHistoryGetPayload(const std::vector<uint8_t>& payload, uint32_t& outSinceTs,
                            uint16_t& outMaxSnapshots) {
    if (payload.empty()) {
        outSinceTs = 0U;
        outMaxSnapshots = 0U;
        return true;
    }
    if (payload.size() != kHistoryGetWireSize) {
        return false;
    }
    outSinceTs = readU32Be(&payload[0]);
    outMaxSnapshots = readU16Be(&payload[4]);
    return true;
}

TlvFrame makeMeasureReplyFrame(const std::vector<SensorRecord>& records) {
    const size_t count = (records.size() > 255U) ? 255U : records.size();
    TlvFrame frame{FrameType::MeasureReply,
                   std::vector<uint8_t>(1U + count * kSensorRecordWireSize, 0U)};
    frame.value[0] = static_cast<uint8_t>(count);
    for (size_t i = 0; i < count; ++i) {
        serializeSensorRecord(records[i], &frame.value[1U + i * kSensorRecordWireSize]);
    }
    return frame;
}

TlvFrame makeMeasureReplyFrame(const MeasurementSnapshot& snapshot) {
    return makeMeasureReplyFrame(snapshotToRecords(snapshot));
}

bool parseMeasureReplyPayload(const std::vector<uint8_t>& payload,
                              std::vector<SensorRecord>& outRecords) {
    if (payload.empty()) {
        return false;
    }
    const size_t count = static_cast<size_t>(payload[0]);
    const size_t expectedSize = 1U + count * kSensorRecordWireSize;
    if (payload.size() != expectedSize) {
        return false;
    }

    std::vector<SensorRecord> parsed(count);
    for (size_t i = 0; i < count; ++i) {
        if (!deserializeSensorRecord(&payload[1U + i * kSensorRecordWireSize], parsed[i])) {
            return false;
        }
    }
    outRecords = std::move(parsed);
    return true;
}

TlvFrame makeHistoryReplyFrame(const std::vector<SensorRecord>& records) {
    const size_t maxRecords = (static_cast<size_t>(kMaxFramePayload) - 2U) / kSensorRecordWireSize;
    const size_t count = (records.size() > maxRecords) ? maxRecords : records.size();

    TlvFrame frame{FrameType::HistoryReply,
                   std::vector<uint8_t>(2U + count * kSensorRecordWireSize, 0U)};
    writeU16Be(frame.value.data(), static_cast<uint16_t>(count));
    for (size_t i = 0; i < count; ++i) {
        serializeSensorRecord(records[i], &frame.value[2U + i * kSensorRecordWireSize]);
    }
    return frame;
}

TlvFrame makeHistoryReplyFrame(const std::vector<MeasurementSnapshot>& snapshots) {
    std::vector<SensorRecord> allRecords;
    allRecords.reserve(snapshots.size() * 4U);
    for (const auto& snap : snapshots) {
        const auto snapRecords = snapshotToRecords(snap);
        allRecords.insert(allRecords.end(), snapRecords.begin(), snapRecords.end());
    }
    return makeHistoryReplyFrame(allRecords);
}

bool parseHistoryReplyPayload(const std::vector<uint8_t>& payload,
                              std::vector<SensorRecord>& outRecords) {
    if (payload.size() < 2U) {
        return false;
    }
    const size_t count = static_cast<size_t>(readU16Be(payload.data()));
    const size_t expectedSize = 2U + count * kSensorRecordWireSize;
    if (payload.size() != expectedSize) {
        return false;
    }

    std::vector<SensorRecord> parsed(count);
    for (size_t i = 0; i < count; ++i) {
        if (!deserializeSensorRecord(&payload[2U + i * kSensorRecordWireSize], parsed[i])) {
            return false;
        }
    }
    outRecords = std::move(parsed);
    return true;
}

TlvFrame makeConfigReplyFrame(const std::vector<ConfigEntry>& entries) {
    const size_t count = (entries.size() > 255U) ? 255U : entries.size();
    TlvFrame frame{FrameType::ConfigReply,
                   std::vector<uint8_t>(1U + count * kConfigEntryWireSize, 0U)};
    frame.value[0] = static_cast<uint8_t>(count);
    for (size_t i = 0; i < count; ++i) {
        const size_t offset = 1U + i * kConfigEntryWireSize;
        frame.value[offset] = static_cast<uint8_t>(entries[i].key);
        writeU32Be(&frame.value[offset + 1U], entries[i].value);
    }
    return frame;
}

TlvFrame makeConfigReplyFrame(const SharedConfigData& config) {
    const std::vector<ConfigEntry> entries = {
        {ConfigKey::MeasureIntervalMs, config.measureIntervalMs},
        {ConfigKey::TempMaxX100, static_cast<uint32_t>(config.tempMaxX100)},
        {ConfigKey::TempMinX100, static_cast<uint32_t>(config.tempMinX100)},
        {ConfigKey::PressMinX100, config.pressMinX100},
        {ConfigKey::HumMaxX100, config.humMaxX100},
    };
    return makeConfigReplyFrame(entries);
}

bool parseConfigReplyPayload(const std::vector<uint8_t>& payload,
                             std::vector<ConfigEntry>& outEntries) {
    if (payload.empty()) {
        return false;
    }
    const size_t count = static_cast<size_t>(payload[0]);
    const size_t expectedSize = 1U + count * kConfigEntryWireSize;
    if (payload.size() != expectedSize) {
        return false;
    }

    std::vector<ConfigEntry> parsed(count);
    for (size_t i = 0; i < count; ++i) {
        const size_t offset = 1U + i * kConfigEntryWireSize;
        if (!isKnownConfigKey(payload[offset])) {
            return false;
        }
        parsed[i].key = static_cast<ConfigKey>(payload[offset]);
        parsed[i].value = readU32Be(&payload[offset + 1U]);
    }
    outEntries = std::move(parsed);
    return true;
}

bool parseConfigReplyPayload(const std::vector<uint8_t>& payload, SharedConfigData& outConfig) {
    std::vector<ConfigEntry> entries;
    if (!parseConfigReplyPayload(payload, entries)) {
        return false;
    }

    SharedConfigData cfg{};
    for (const auto& entry : entries) {
        switch (entry.key) {
            case ConfigKey::MeasureIntervalMs:
                cfg.measureIntervalMs = entry.value;
                break;
            case ConfigKey::TempMaxX100:
                cfg.tempMaxX100 = static_cast<int32_t>(entry.value);
                break;
            case ConfigKey::TempMinX100:
                cfg.tempMinX100 = static_cast<int32_t>(entry.value);
                break;
            case ConfigKey::PressMinX100:
                cfg.pressMinX100 = entry.value;
                break;
            case ConfigKey::HumMaxX100:
                cfg.humMaxX100 = entry.value;
                break;
        }
    }
    outConfig = cfg;
    return true;
}

TlvFrame makeConfigSetFrame(ConfigKey key, uint32_t value) {
    TlvFrame frame{FrameType::ConfigSet, std::vector<uint8_t>(kConfigEntryWireSize, 0U)};
    frame.value[0] = static_cast<uint8_t>(key);
    writeU32Be(&frame.value[1], value);
    return frame;
}

bool parseConfigSetPayload(const std::vector<uint8_t>& payload, ConfigKey& outKey,
                           uint32_t& outValue) {
    if (payload.size() != kConfigEntryWireSize || !isKnownConfigKey(payload[0])) {
        return false;
    }
    outKey = static_cast<ConfigKey>(payload[0]);
    outValue = readU32Be(&payload[1]);
    return true;
}

IoStatus writeAll(int fd, const uint8_t* data, size_t length) {
    if (fd < 0 || (data == nullptr && length > 0U)) {
        return IoStatus::Error;
    }

    size_t sentTotal = 0U;
    while (sentTotal < length) {
        const ssize_t rc = ::write(fd, data + sentTotal, length - sentTotal);
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            return IoStatus::Error;
        }
        if (rc == 0) {
            return IoStatus::Error;
        }
        sentTotal += static_cast<size_t>(rc);
    }
    return IoStatus::Ok;
}

IoStatus readExact(int fd, uint8_t* buffer, size_t length) {
    if (fd < 0 || (buffer == nullptr && length > 0U)) {
        return IoStatus::Error;
    }

    size_t readTotal = 0U;
    while (readTotal < length) {
        const ssize_t rc = ::read(fd, buffer + readTotal, length - readTotal);
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            return IoStatus::Error;
        }
        if (rc == 0) {
            return (readTotal == 0U) ? IoStatus::Eof : IoStatus::Error;
        }
        readTotal += static_cast<size_t>(rc);
    }
    return IoStatus::Ok;
}

IoStatus sendFrame(int fd, FrameType type, const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> wire;
    if (!encodeFrame(type, payload, wire)) {
        return IoStatus::Error;
    }
    return writeAll(fd, wire.data(), wire.size());
}

IoStatus recvFrame(int fd, TlvFrame& outFrame) {
    uint8_t header[kTlvHeaderSize]{};
    const IoStatus hdrStatus = readExact(fd, header, kTlvHeaderSize);
    if (hdrStatus != IoStatus::Ok) {
        return hdrStatus;
    }

    if (!isKnownFrameType(header[0])) {
        return IoStatus::Error;
    }

    const uint16_t payloadLen = readU16Be(&header[1]);
    if (payloadLen > kMaxFramePayload) {
        return IoStatus::Error;
    }

    outFrame.type = static_cast<FrameType>(header[0]);
    outFrame.value.resize(payloadLen);
    if (payloadLen > 0U) {
        const IoStatus bodyStatus = readExact(fd, outFrame.value.data(), payloadLen);
        if (bodyStatus != IoStatus::Ok) {
            return bodyStatus;
        }
    }
    return IoStatus::Ok;
}

}  // namespace piszno::net