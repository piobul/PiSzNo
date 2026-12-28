#undef NDEBUG
#include <cassert>
#include <cstdint>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

#include "../common/tlv.hpp"

namespace {

void testEndianAndFraming() {
    uint8_t buf[4]{};
    piszno::net::writeU16Be(buf, 0x1234U);
    assert(buf[0] == 0x12U && buf[1] == 0x34U);
    assert(piszno::net::readU16Be(buf) == 0x1234U);

    piszno::net::writeI32Be(buf, -123456);
    assert(piszno::net::readI32Be(buf) == -123456);

    const piszno::net::TlvFrame ann = piszno::net::makeAnnounceFrame(5556U);
    std::vector<uint8_t> wire;
    assert(piszno::net::encodeFrame(ann.type, ann.value, wire));
    assert(wire.size() == 5U);
    assert(wire[0] == static_cast<uint8_t>(piszno::net::FrameType::Announce));
    assert(wire[1] == 0x00U && wire[2] == 0x02U);

    piszno::net::TlvFrame decoded;
    size_t consumed = 0U;
    assert(piszno::net::decodeFrame(wire.data(), wire.size(), decoded, &consumed));
    assert(consumed == 5U);
    assert(decoded.type == piszno::net::FrameType::Announce);

    uint16_t port = 0U;
    assert(piszno::net::parseAnnouncePayload(decoded.value, port));
    assert(port == 5556U);

    // Truncated wire buffer must fail cleanly
    assert(!piszno::net::decodeFrame(wire.data(), 4U, decoded));
}

void testProtocolPayloadsRoundTrip() {
    // 1) MEASURE_REPLY: count (u8) + count * [sensor_id (u8), value (i32), timestamp (u32)]
    piszno::net::MeasurementSnapshot snap{};
    snap.timestamp = 1734300000U;
    snap.validMask = piszno::net::kValidDht11Temp | piszno::net::kValidDs18b20Temp |
                     piszno::net::kValidBmp280Press;
    snap.dht11TempX100 = 2300;
    snap.ds18b20TempX100 = -425;
    snap.bmp280PressPa = 101325;

    const auto mFrame = piszno::net::makeMeasureReplyFrame(snap);
    assert(mFrame.value.size() == 1U + 3U * 9U);

    std::vector<piszno::net::SensorRecord> parsedMeasure;
    assert(piszno::net::parseMeasureReplyPayload(mFrame.value, parsedMeasure));
    assert(parsedMeasure.size() == 3U);
    assert(parsedMeasure[0].sensorId == piszno::net::SensorId::Dht11Temp);
    assert(parsedMeasure[0].valueX100 == 2300);
    assert(parsedMeasure[0].timestamp == 1734300000U);
    assert(parsedMeasure[1].sensorId == piszno::net::SensorId::Ds18b20Temp);
    assert(parsedMeasure[1].valueX100 == -425);
    assert(parsedMeasure[2].sensorId == piszno::net::SensorId::Bmp280Press);
    assert(parsedMeasure[2].valueX100 == 101325);

    // 2) HISTORY_REPLY: count (u16) + count * 9 B
    piszno::net::MeasurementSnapshot snap2{};
    snap2.timestamp = 1734300002U;
    snap2.validMask = piszno::net::kValidBmp280Press;
    snap2.bmp280PressPa = 101350;

    const auto hFrame = piszno::net::makeHistoryReplyFrame(std::vector{snap, snap2});
    assert(hFrame.value.size() == 2U + 4U * 9U);

    std::vector<piszno::net::SensorRecord> parsedHistory;
    assert(piszno::net::parseHistoryReplyPayload(hFrame.value, parsedHistory));
    assert(parsedHistory.size() == 4U);
    assert(parsedHistory[3].sensorId == piszno::net::SensorId::Bmp280Press);
    assert(parsedHistory[3].valueX100 == 101350);
    assert(parsedHistory[3].timestamp == 1734300002U);

    // 3) CONFIG_REPLY: count (u8) + count * [key (u8), value (u32)]
    piszno::net::SharedConfigData cfg{};
    cfg.measureIntervalMs = 5000U;
    cfg.tempMinX100 = -1000;
    const auto cFrame = piszno::net::makeConfigReplyFrame(cfg);
    assert(cFrame.value.size() == 1U + 5U * 5U);

    piszno::net::SharedConfigData parsedCfg{};
    assert(piszno::net::parseConfigReplyPayload(cFrame.value, parsedCfg));
    assert(parsedCfg.measureIntervalMs == 5000U);
    assert(parsedCfg.tempMinX100 == -1000);

    // 4) CONFIG_SET: key (u8) + value (u32)
    const auto setFrame =
        piszno::net::makeConfigSetFrame(piszno::net::ConfigKey::TempMaxX100, 3250U);
    piszno::net::ConfigKey parsedKey{};
    uint32_t parsedVal = 0U;
    assert(piszno::net::parseConfigSetPayload(setFrame.value, parsedKey, parsedVal));
    assert(parsedKey == piszno::net::ConfigKey::TempMaxX100);
    assert(parsedVal == 3250U);

    // 5) ERROR: 1 byte ErrorCode
    const auto errFrame = piszno::net::makeErrorFrame(piszno::net::ErrorCode::ErrNoData);
    assert(errFrame.value.size() == 1U);
    piszno::net::ErrorCode parsedErr{};
    assert(piszno::net::parseErrorPayload(errFrame.value, parsedErr));
    assert(parsedErr == piszno::net::ErrorCode::ErrNoData);
}

void testSocketPairStreamIo() {
    int fds[2]{-1, -1};
    assert(::socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);

    const auto req = piszno::net::makeHistoryGetFrame(1700000000U, 100U);
    assert(piszno::net::sendFrame(fds[0], req.type, req.value) == piszno::net::IoStatus::Ok);
    ::close(fds[0]);

    piszno::net::TlvFrame received;
    assert(piszno::net::recvFrame(fds[1], received) == piszno::net::IoStatus::Ok);
    assert(received.type == piszno::net::FrameType::HistoryGet);

    uint32_t sinceTs = 0U;
    uint16_t maxSnapshots = 0U;
    assert(piszno::net::parseHistoryGetPayload(received.value, sinceTs, maxSnapshots));
    assert(sinceTs == 1700000000U);
    assert(maxSnapshots == 100U);

    assert(piszno::net::recvFrame(fds[1], received) == piszno::net::IoStatus::Eof);
    ::close(fds[1]);
}

}  // namespace

int main() {
    testEndianAndFraming();
    testProtocolPayloadsRoundTrip();
    testSocketPairStreamIo();
    return 0;
}