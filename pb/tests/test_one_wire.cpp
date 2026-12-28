#undef NDEBUG
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "mock_buses.hpp"
#include "pb/one_wire.hpp"

namespace {

constexpr size_t kDhtFramePulseCount = 82;

void buildDhtPulses(uint8_t humInt, uint8_t humDec, uint8_t tempInt, uint8_t tempDec, uint8_t checksum,
                    uint32_t outPulses[kDhtFramePulseCount]) {
    size_t idx = 0;
    // Response handshake: ~80 us LOW + ~80 us HIGH
    outPulses[idx++] = 80U;
    outPulses[idx++] = 80U;

    const uint8_t bytes[5] = {humInt, humDec, tempInt, tempDec, checksum};
    for (size_t b = 0; b < 5; ++b) {
        for (int bit = 7; bit >= 0; --bit) {
            outPulses[idx++] = 50U;
            const bool isOne = ((bytes[b] >> static_cast<uint8_t>(bit)) & 0x01U) != 0U;
            outPulses[idx++] = isOne ? 70U : 27U;
        }
    }
}

void buildDs18b20Scratchpad(uint16_t rawTempWord, uint8_t out[9]) {
    out[0] = static_cast<uint8_t>(rawTempWord & 0xFFU);
    out[1] = static_cast<uint8_t>((rawTempWord >> 8U) & 0xFFU);
    out[2] = 0x4B;  // TH
    out[3] = 0x46;  // TL
    out[4] = 0x7F;  // 12-bit resolution config
    out[5] = 0xFF;
    out[6] = 0x0C;
    out[7] = 0x10;
    out[8] = pb::OneWire::crc8Dallas(out, 8);
}

void testCrc8AndDs18b20OnlyThreeSlots() {
    // 64-bit ROM example: family 0x28 + 6 serial bytes -> CRC8
    const uint8_t rom[7] = {0x28, 0xFF, 0x64, 0x1E, 0x82, 0x16, 0x03};
    const uint8_t crc = pb::OneWire::crc8Dallas(rom, 7);
    uint8_t romWithCrc[8]{};
    memcpy(romWithCrc, rom, 7);
    romWithCrc[7] = crc;
    assert(pb::OneWire::crc8Dallas(romWithCrc, 8) == 0);

    pb::test::MockOneWireBus bus;
    pb::OneWire sensor(bus);
    assert(strcmp(sensor.name(), "OneWire") == 0);
    assert(!sensor.hasDht11());

    bus.setPresent(false);
    assert(!sensor.init());

    bus.setPresent(true);
    assert(sensor.init());

    // Datasheet Table 2: +25.0625 C = 0x0191 -> 2506 (25.06 C)
    uint8_t rxPos[11]{};
    rxPos[0] = 0x00;  // busy poll #1
    rxPos[1] = 0x01;  // conversion done
    buildDs18b20Scratchpad(0x0191, &rxPos[2]);
    bus.setReadData(rxPos, sizeof(rxPos));

    pb::Sensor& poly = sensor;
    assert(poly.read());

    pb::Measurement<int32_t> out[3];
    assert(poly.readings(nullptr, 3) == 0);
    assert(poly.readings(out, 0) == 0);
    assert(poly.readings(out, 3) == 3);
    assert(out[0].value() == 2506);
    assert(out[1].value() == pb::OneWire::kInvalidValue);
    assert(out[2].value() == pb::OneWire::kInvalidValue);
    assert(poly.readings(out, 2) == 2);
    assert(poly.readings(out, 1) == 1);

    // Datasheet Table 2: -10.125 C = 0xFF5E -> -1013 (-10.13 C)
    uint8_t rxNeg[10]{};
    rxNeg[0] = 0x01;
    buildDs18b20Scratchpad(0xFF5E, &rxNeg[1]);
    bus.setReadData(rxNeg, sizeof(rxNeg));

    int32_t negTemp = 0;
    assert(sensor.readDs18b20Temperature(negTemp));
    assert(negTemp == -1013);
}

void testDs18b20RejectsBadCrc() {
    pb::test::MockOneWireBus bus;
    bus.setPresent(true);

    pb::OneWire sensor(bus);
    assert(sensor.init());

    uint8_t rx[10]{};
    rx[0] = 0x01;
    buildDs18b20Scratchpad(0x0550, &rx[1]);  // +85.00 C
    rx[9] ^= 0xFFU;                          // corrupt CRC byte
    bus.setReadData(rx, sizeof(rx));

    assert(!sensor.read());
}

void testCombinedDs18b20AndDht11ThreeSlots() {
    pb::test::MockOneWireBus bus;
    bus.setPresent(true);

    pb::test::MockDigitalPin dhtPin;
    pb::OneWire sensor(bus, dhtPin);
    assert(sensor.hasDht11());
    assert(sensor.init());
    assert(dhtPin.isReleased());

    // DS18B20: +23.50 C (0x0178 = 376 -> 376 * 100 / 16 = 2350)
    uint8_t rx[10]{};
    rx[0] = 0x01;
    buildDs18b20Scratchpad(0x0178, &rx[1]);
    bus.setReadData(rx, sizeof(rx));

    // DHT11: 58.00 %RH, 24.00 C (checksum = 58 + 0 + 24 + 0 = 82)
    uint32_t pulses[kDhtFramePulseCount]{};
    buildDhtPulses(58, 0, 24, 0, 82, pulses);
    dhtPin.setPulses(pulses, kDhtFramePulseCount);

    assert(sensor.read());
    assert(dhtPin.wasLowDriven());
    assert(dhtPin.totalDelayUs() == 18030U);

    pb::Measurement<int32_t> out[3];
    assert(sensor.readings(out, 3) == 3);
    assert(out[0].value() == 2350);  // DS18B20 temp
    assert(out[1].value() == 2400);  // DHT11 temp
    assert(out[2].value() == 5800);  // DHT11 humidity
}

void testPartialFailuresAndChecksumError() {
    pb::test::MockOneWireBus bus;
    bus.setPresent(false);  // DS18B20 disconnected

    pb::test::MockDigitalPin dhtPin;
    pb::OneWire sensor(bus, dhtPin);

    // 1) DS18B20 fails, DHT11 succeeds -> out[0] = kInvalidValue, out[1] = 2100, out[2] = 6200
    uint32_t pulsesOk[kDhtFramePulseCount]{};
    buildDhtPulses(62, 0, 21, 0, 83, pulsesOk);
    dhtPin.setPulses(pulsesOk, kDhtFramePulseCount);
    assert(sensor.read());

    pb::Measurement<int32_t> out[3];
    assert(sensor.readings(out, 3) == 3);
    assert(out[0].value() == pb::OneWire::kInvalidValue);
    assert(out[1].value() == 2100);
    assert(out[2].value() == 6200);

    // 2) DS18B20 succeeds (+19.25 C = 0x0134), DHT11 checksum fails -> out[1..2] = kInvalidValue
    bus.setPresent(true);
    uint8_t rx[10]{};
    rx[0] = 0x01;
    buildDs18b20Scratchpad(0x0134, &rx[1]);
    bus.setReadData(rx, sizeof(rx));

    uint32_t pulsesBadCrc[kDhtFramePulseCount]{};
    buildDhtPulses(62, 0, 21, 0, 99, pulsesBadCrc);
    dhtPin.setPulses(pulsesBadCrc, kDhtFramePulseCount);

    assert(sensor.read());
    assert(sensor.readings(out, 3) == 3);
    assert(out[0].value() == 1925);
    assert(out[1].value() == pb::OneWire::kInvalidValue);
    assert(out[2].value() == pb::OneWire::kInvalidValue);

    // 3) Both fail -> read() returns false
    bus.setPresent(false);
    dhtPin.setPulses(pulsesBadCrc, kDhtFramePulseCount);
    assert(!sensor.read());
}

}  // namespace

int main() {
    testCrc8AndDs18b20OnlyThreeSlots();
    testDs18b20RejectsBadCrc();
    testCombinedDs18b20AndDht11ThreeSlots();
    testPartialFailuresAndChecksumError();
    return 0;
}