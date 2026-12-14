#pragma once

#include <stddef.h>
#include <stdint.h>

#include "pb/bus.hpp"
#include "pb/sensor.hpp"

namespace pb {

/**
 * @brief I2C sensor driver for the Bosch BMP280 barometric pressure sensor.
 *
 * Uses 32-bit integer compensation forumlas from the Bosch BMP280 datasheet
 * to produce atmospheric pressure in Pascals (Pa) without floating-point math.
 * For example, 101325 corresponds to 1013.25 hPa.
 */
class I2c : public Sensor {
   public:
    /** @brief Default 7-bit I2C address when SDO is connected to GND. */
    static constexpr uint8_t kDefaultAddress = 0x76;

    /** @brief Alternative 7-bit I2C address when SDO is connected to VDDIO. */
    static constexpr uint8_t kSecondaryAddress = 0x77;

    /**
     * @brief Constructs a BMP280 driver using the default I2C address (0x76).
     *
     * @param bus Reference to the I2C bus interface.
     */
    explicit I2c(I2cBus& bus) noexcept;

    /**
     * @brief Constructs a BMP280 driver using the given I2C address (0x76 or 0x77).
     *
     * If @p address is neither 0x76 nor 0x77, falls back to kDefaultAddress.
     *
     * @param bus Reference to the I2C bus interface.
     * @param address 7-bit I2C slave address (0x76 or 0x77).
     */
    I2c(I2cBus& bus, uint8_t address) noexcept;

    /**
     * @brief Sets the 7-bit I2C address used to communicate with the sensor.
     *
     * @param address New 7-bit I2C address (must be 0x76 or 0x77).
     * @return true if the address is valid and was updated, false otherwise.
     */
    bool setAddress(uint8_t address) noexcept;

    /**
     * @brief Returns the currently configured 7-bit I2C slave address.
     *
     * @return 7-bit I2C address.
     */
    uint8_t address() const noexcept { return address_; }

    /**
     * @brief Verifies BMP280 chip ID (0x58), loads calibration words, and configures sampling.
     *
     * @return true if the sensor responded with chip ID 0x58 and calibration succeeded.
     */
    bool init() override;

    /**
     * @brief Triggers a pressure readout and caches the compensated value in Pascals.
     *
     * @return true if the sensor is initialized and the I2C transfer succeeded.
     */
    bool read() override;

    /**
     * @brief Reads raw ADC register and computes compensated pressure in Pascals.
     *
     * @param pressurePa Reference where the compensated pressure in Pa is written on success.
     * @return true if the sensor is initialized and the pressure was read successfully.
     */
    bool readBmp280Pressure(int32_t& pressurePa);

    /**
     * @brief Copies the last measured atmospheric pressure (in Pa) into @p out.
     *
     * Output order: out[0] = atmospheric pressure in Pa (101325 = 1013.25 hPa).
     *
     * @param out Pointer to the destination array of measurements.
     * @param capacity Maximum number of elements that can be written to @p out.
     * @return 1 if a valid reading is available and capacity >= 1, otherwise 0.
     */
    size_t readings(Measurement<int32_t>* out, size_t capacity) const override;

   private:
    struct CalibrationData {
        uint16_t digT1 = 0;
        int16_t digT2 = 0;
        int16_t digT3 = 0;
        uint16_t digP1 = 0;
        int16_t digP2 = 0;
        int16_t digP3 = 0;
        int16_t digP4 = 0;
        int16_t digP5 = 0;
        int16_t digP6 = 0;
        int16_t digP7 = 0;
        int16_t digP8 = 0;
        int16_t digP9 = 0;
    };

    int32_t compensatePressurePa(int32_t adcT, int32_t adcP) const noexcept;

    I2cBus& bus_;
    uint8_t address_ = kDefaultAddress;
    CalibrationData calib_{};
    int32_t lastPressurePa_ = 0;
    bool initialized_ = false;
    bool hasReading_ = false;
};

}  // namespace pb