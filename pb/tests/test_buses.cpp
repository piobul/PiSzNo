#undef NDEBUG

#include <assert.h>
#include <stdint.h>

#include "mock_buses.hpp"

namespace {

void testMockI2cBus() {
    const uint8_t initBytes[2] = {0x58, 0x00};
    pb::test::MockI2cBus i2c(0xD0, initBytes, 2);
    pb::I2cBus& bus = i2c;

    uint8_t id = 0;
    assert(bus.writeRegister(0x76, 0xF4, 0x27));
    assert(i2c.lastWrittenReg() == 0xF4);
    assert(i2c.lastWrittenVal() == 0x27);

    i2c.setFailNext(true);
    assert(!bus.readRegisters(0x76, 0xD0, &id, 1));
}

void testMockOneWireBus() {
    const uint8_t scratchpad[2] = {0x50, 0x05};
    pb::test::MockOneWireBus ow(scratchpad, 2);
    pb::OneWireBus& bus = ow;

    assert(bus.reset());
    bus.writeByte(0xCC);
    bus.writeByte(0xBE);
    assert(ow.txCount() == 2);
    assert(ow.txByte(0) == 0xCC);
    assert(ow.txByte(1) == 0xBE);

    assert(bus.readByte() == 0x50);
    assert(bus.readByte() == 0x05);
    assert(bus.readByte() == 0xFF);
}

void testMockDigitalPin() {
    const uint32_t recorded[3] = {80, 27, 70};
    pb::test::MockDigitalPin pin(recorded, 3);
    pb::DigitalPin& line = pin;

    line.writeLow();
    line.delayUs(18000);
    line.release();
    assert(pin.wasLowDriven());
    assert(pin.isReleased());
    assert(pin.totalDelayUs() == 18000);

    assert(line.measurePulseUs(false, 100) == 80);
    assert(line.measurePulseUs(true, 100) == 27);
    assert(line.measurePulseUs(true, 50) == 0);  // timeout when pulse > timeoutUs
}

}  // namespace

int main() {
    testMockI2cBus();
    testMockOneWireBus();
    testMockDigitalPin();
    return 0;
}