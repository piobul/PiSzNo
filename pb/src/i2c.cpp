#include "pb/i2c.hpp"

namespace pb {

namespace {

constexpr uint8_t kRegCalibStart = 0x88;
constexpr size_t kCalibLength = 24;
constexpr uint8_t kRegChipId = 0xD0;
constexpr uint8_t kExpectedBmp280ChipId = 0x58;
constexpr uint8_t kExpectedBme280ChipId = 0x60;
constexpr uint8_t kRegCtrlMeas = 0xF4;
constexpr uint8_t kRegConfig = 0xF5;
constexpr uint8_t kRegDataStart = 0xF7;
constexpr size_t kDataLength = 6;

// Oversampling x1 for temperature and pressure, normal power mode (001_001_11b).
constexpr uint8_t kCtrlMeasNormal1x = 0x27;
// Standby 0.5 ms, IIR filter off, 4-wire/I2C mode.
constexpr uint8_t kConfigDefault = 0x00;

uint16_t readUint16Le(const uint8_t* data, size_t offset) noexcept {
    const uint16_t lsb = static_cast<uint16_t>(data[offset]);
    const uint16_t msb = static_cast<uint16_t>(data[offset + 1]);
    return static_cast<uint16_t>(lsb | static_cast<uint16_t>(msb << 8U));
}

int16_t readInt16Le(const uint8_t* data, size_t offset) noexcept {
    return static_cast<int16_t>(readUint16Le(data, offset));
}

}  // namespace

I2c::I2c(I2cBus& bus) noexcept : Sensor("BMP280"), bus_(bus), address_(kDefaultAddress) {}

I2c::I2c(I2cBus& bus, uint8_t address) noexcept : Sensor("BMP280"), bus_(bus) {
    if (!setAddress(address)) {
        address_ = kDefaultAddress;
    }
}

bool I2c::setAddress(uint8_t address) noexcept {
    if (address != kDefaultAddress && address != kSecondaryAddress) {
        return false;
    }
    address_ = address;
    return true;
}

bool I2c::init() {
    initialized_ = false;
    hasReading_ = false;

    uint8_t chipId = 0;
    if (!bus_.readRegisters(address_, kRegChipId, &chipId, 1)) {
        return false;
    }
    if (chipId != kExpectedBmp280ChipId && chipId != kExpectedBme280ChipId) {
        return false;
    }

    uint8_t calibBytes[kCalibLength]{};
    if (!bus_.readRegisters(address_, kRegCalibStart, calibBytes, kCalibLength)) {
        return false;
    }

    calib_.digT1 = readUint16Le(calibBytes, 0);
    calib_.digT2 = readInt16Le(calibBytes, 2);
    calib_.digT3 = readInt16Le(calibBytes, 4);
    calib_.digP1 = readUint16Le(calibBytes, 6);
    calib_.digP2 = readInt16Le(calibBytes, 8);
    calib_.digP3 = readInt16Le(calibBytes, 10);
    calib_.digP4 = readInt16Le(calibBytes, 12);
    calib_.digP5 = readInt16Le(calibBytes, 14);
    calib_.digP6 = readInt16Le(calibBytes, 16);
    calib_.digP7 = readInt16Le(calibBytes, 18);
    calib_.digP8 = readInt16Le(calibBytes, 20);
    calib_.digP9 = readInt16Le(calibBytes, 22);

    // Write config while device is in sleep mode after POR, then enter normal mode.
    if (!bus_.writeRegister(address_, kRegConfig, kConfigDefault)) {
        return false;
    }
    if (!bus_.writeRegister(address_, kRegCtrlMeas, kCtrlMeasNormal1x)) {
        return false;
    }

    initialized_ = true;
    return true;
}

bool I2c::read() {
    int32_t pressurePa = 0;
    if (!readBmp280Pressure(pressurePa)) {
        return false;
    }
    lastPressurePa_ = pressurePa;
    hasReading_ = true;
    return true;
}

bool I2c::readBmp280Pressure(int32_t& pressurePa) {
    if (!initialized_) {
        return false;
    }

    uint8_t raw[kDataLength]{};
    if (!bus_.readRegisters(address_, kRegDataStart, raw, kDataLength)) {
        return false;
    }

    const int32_t adcP = (static_cast<int32_t>(raw[0]) << 12) | (static_cast<int32_t>(raw[1]) << 4) |
                         (static_cast<int32_t>(raw[2]) >> 4);
    const int32_t adcT = (static_cast<int32_t>(raw[3]) << 12) | (static_cast<int32_t>(raw[4]) << 4) |
                         (static_cast<int32_t>(raw[5]) >> 4);

    if (adcP == 0x80000 || adcT == 0x80000) {
        return false;
    }

    const int32_t compensated = compensatePressurePa(adcT, adcP);
    if (compensated == kInvalidValue) {
        return false;
    }
    pressurePa = compensated;
    return true;
}

size_t I2c::readings(Measurement<int32_t>* out, size_t capacity) const {
    if (!hasReading_ || out == nullptr || capacity == 0) {
        return 0;
    }
    out[0] = Measurement<int32_t>(lastPressurePa_);
    return 1;
}

int32_t I2c::compensatePressurePa(int32_t adcT, int32_t adcP) const noexcept {
    // Step 1: Fine temperature 'tFine' (Bosch BMP280 datasheet section 8.2).
    const int32_t tVar1 =
        ((((adcT >> 3) - (static_cast<int32_t>(calib_.digT1) << 1))) * static_cast<int32_t>(calib_.digT2)) >> 11;
    const int32_t tDiff = (adcT >> 4) - static_cast<int32_t>(calib_.digT1);
    const int32_t tVar2 = (((tDiff * tDiff) >> 12) * static_cast<int32_t>(calib_.digT3)) >> 14;
    const int32_t tFine = tVar1 + tVar2;

    // Step 2: Pressure compensation in Pascals (32-bit fixed-point formula).
    int32_t var1 = (tFine >> 1) - static_cast<int32_t>(64000);
    int32_t var2 = (((var1 >> 2) * (var1 >> 2)) >> 11) * static_cast<int32_t>(calib_.digP6);
    var2 = var2 + ((var1 * static_cast<int32_t>(calib_.digP5)) << 1);
    var2 = (var2 >> 2) + (static_cast<int32_t>(calib_.digP4) << 16);
    var1 = (((static_cast<int32_t>(calib_.digP3) * (((var1 >> 2) * (var1 >> 2)) >> 13)) >> 3) +
            ((static_cast<int32_t>(calib_.digP2) * var1) >> 1)) >>
           18;
    var1 = ((static_cast<int32_t>(32768) + var1) * static_cast<int32_t>(calib_.digP1)) >> 15;
    if (var1 == 0) {
        return kInvalidValue;
    }

    uint32_t p =
        (static_cast<uint32_t>(static_cast<int32_t>(1048576) - adcP) - static_cast<uint32_t>(var2 >> 12)) * 3125U;
    if (p < 0x80000000U) {
        p = (p << 1) / static_cast<uint32_t>(var1);
    } else {
        p = (p / static_cast<uint32_t>(var1)) * 2U;
    }

    var1 = (static_cast<int32_t>(calib_.digP9) * static_cast<int32_t>(((p >> 3) * (p >> 3)) >> 13)) >> 12;
    var2 = (static_cast<int32_t>(p >> 2) * static_cast<int32_t>(calib_.digP8)) >> 13;
    p = static_cast<uint32_t>(static_cast<int32_t>(p) + ((var1 + var2 + static_cast<int32_t>(calib_.digP7)) >> 4));
    return static_cast<int32_t>(p);
}

}  // namespace pb