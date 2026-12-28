#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <string.h>

#include "mock_buses.hpp"
#include "pb/i2c.hpp"

namespace {

// Sample trimming parameters from Bosch BMP280 datasheet section 3.12 (registers 0x88..0x9F, little-endian).
constexpr uint8_t kDatasheetCalib[24] = {
    0x70, 0x6B,  // dig_T1 = 27504
    0x43, 0x67,  // dig_T2 = 26435
    0x18, 0xFC,  // dig_T3 = -1000
    0x7D, 0x8E,  // dig_P1 = 36477
    0x43, 0xD6,  // dig_P2 = -10685
    0xD0, 0x0B,  // dig_P3 = 3024
    0x27, 0x0B,  // dig_P4 = 2855
    0x8C, 0x00,  // dig_P5 = 140
    0xF9, 0xFF,  // dig_P6 = -7
    0x8C, 0x3C,  // dig_P7 = 15500
    0xF8, 0xC6,  // dig_P8 = -14600
    0x70, 0x17   // dig_P9 = 6000
};

// Sample raw ADC values from Bosch BMP280 datasheet section 3.12 (registers 0xF7..0xFC):
// UP (adc_P) = 415148 (0x655AC), UT (adc_T) = 519888 (0x7EED0).
constexpr uint8_t kDatasheetRaw[6] = {0x65, 0x5A, 0xC0, 0x7E, 0xED, 0x00};

void testAddressValidation() {
    pb::test::MockI2cBus bus;
    pb::I2c defaultSensor(bus);
    assert(defaultSensor.address() == 0x76);
    assert(strcmp(defaultSensor.name(), "BMP280") == 0);

    pb::I2c altSensor(bus, 0x77);
    assert(altSensor.address() == 0x77);

    // Invalid address in constructor falls back to 0x76
    pb::I2c invalidAddrSensor(bus, 0x50);
    assert(invalidAddrSensor.address() == 0x76);

    assert(!altSensor.setAddress(0x12));
    assert(altSensor.address() == 0x77);

    assert(altSensor.setAddress(0x76));
    assert(altSensor.address() == 0x76);
}

void testInitRejectsWrongChipIdAndBusError() {
    pb::test::MockI2cBus bus;
    bus.setRegister(0xD0, 0x60);  // BME280 chip ID instead of BMP280 (0x58)

    pb::I2c sensor(bus);
    assert(!sensor.init());
    assert(!sensor.read());

    bus.setRegister(0xD0, 0x58);
    bus.setFailNext(true);
    assert(!sensor.init());
}

void testDatasheetCompensation() {
    pb::test::MockI2cBus bus;
    bus.setRegister(0xD0, 0x58);
    bus.setRegisters(0x88, kDatasheetCalib, sizeof(kDatasheetCalib));
    bus.setRegisters(0xF7, kDatasheetRaw, sizeof(kDatasheetRaw));

    pb::I2c bmp(bus);
    pb::Sensor& sensor = bmp;

    assert(sensor.init());
    assert(sensor.read());

    pb::Measurement<int32_t> out[2];
    assert(sensor.readings(out, 2) == 1);
    assert(out[0].value() == 100656);

    int32_t directPa = 0;
    assert(bmp.readBmp280Pressure(directPa));
    assert(directPa == 100656);
}

}  // namespace

int main() {
    testAddressValidation();
    testInitRejectsWrongChipIdAndBusError();
    testDatasheetCompensation();
    return 0;
}