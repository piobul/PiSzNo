#pragma once

#include <stddef.h>
#include <stdint.h>

#include "pb/bus.hpp"
#include "pb/sensor.hpp"

namespace pb {

/**
 * @brief Sensor driver for Dallas DS18B20 (1-Wire thermometer) and DHT11 (humidity & temperature).
 *
 * All valid values are scaled by 100 using fixed-point integer math (e.g. 2350 = 23.50 C,
 * 5500 = 55.00 %RH). readings() uses a fixed three-slot layout:
 * - out[0]: DS18B20 probe temperature in 0.01 C (or kInvalidValue)
 * - out[1]: DHT11 air temperature in 0.01 C (or kInvalidValue)
 * - out[2]: DHT11 relative humidity in 0.01 %RH (or kInvalidValue)
 *
 * @note DHT11 requires at least 1 second between consecutive reads. On AVR targets, the
 * DigitalPin implementation must sample bit pulse widths with interrupts disabled.
 */
class OneWire : public Sensor {
   public:
    /** @brief Sentinel value placed in a slot when its measurement is unavailable or invalid. */
    static constexpr int32_t kInvalidValue = pb::kInvalidValue;

    /**
     * @brief Constructs a drivber managing a single DS18B20 sensor on a 1-Wire bus.
     *
     * @param bus Reference to the 1-Wire bus interface.
     */
    explicit OneWire(OneWireBus& bus) noexcept;

    /**
     * @brief Constructs a driver managing both a DS18B20 and a DHT11 sensor.
     *
     * @param bus Reference to the 1-Wire bus interface for DS18B20.
     * @param dhtPin Reference to the digital GPIO interface for DHT11.
     */
    OneWire(OneWireBus& bus, DigitalPin& dhtPin) noexcept;

    /**
     * @brief Returns true if a DHT11 GPIO pin was configured.
     */
    bool hasDht11() const noexcept { return dhtPin_ != nullptr; }

    /**
     * @brief Verifies presence of the DS18B20 sensor and configures the DHT11 pin if attached.
     *
     * @return true if the DS18B20 presence pulse was detected on the 1-Wire bus
     */
    bool init() override;

    /**
     * @brief Reads configured sensors and caches temperature and/or humidity (x100).
     *
     * @return true if at least one sensor produced a valid reading.
     */
    bool read() override;

    /**
     * @brief Reads temperature from DS18B20 in centi-degrees Celsius (x100).
     *
     * @param tempCentiC Output temperature in 0.01 C units (e.g. 2506 = 25.06 C).
     * @return true if conversion completed and the scratchpad CRC8 matched.
     */
    bool readDs18b20Temperature(int32_t& tempCentiC);

    /**
     * @brief Reads temperature (x100) and relative humidity (x100) from DHT11.
     *
     * @param tempCentiC Output temperature in 0.01 C units (e.g. 2400 = 24.00 C).
     * @param humidityCentiPct Output relative humidity in 0.01 %RH units (e.g. 5500 = 55.00 %RH).
     * @return true if DHT11 responded with 40 valid bits matching its 8bit checksum.
     */
    bool readDht11(int32_t& tempCentiC, int32_t& humidityCentiPct);

    /**
     * @brief Copies the fixed two-slot measurements into @p out.
     *
     * Always writes out[0] = temperature (x100) and, if capacity >= 2, out[1] = humidity (x100).
     * Any unavailable slot contains kInvalidValue.
     *
     * @param out Pointer to the destination array of measurements.
     * @param capacity Maximum number of elements that can be written to @p out.
     * @return Number of slots written (2 when capacity >= 2 and read() succeeded, 1 if capacity == 1, 0 otherwise).
     */
    size_t readings(Measurement<int32_t>* out, size_t capacity) const override;

    /**
     * @brief Computes Dallas/Maxim 1-Wire CRC8 (polynomial X^8 + X^5 + X^4 + 1, reflected 0x8C).
     *
     * @param data Pointer to input byte buffer.
     * @param length Number of bytes to process.
     * @return Computed 8-bit CRC value.
     */
    static uint8_t crc8Dallas(const uint8_t* data, size_t length) noexcept;

   private:
    OneWireBus& bus_;
    DigitalPin* dhtPin_ = nullptr;
    int32_t lastDs18b20TempCentiC_ = kInvalidValue;
    int32_t lastDht11TempCentiC_ = kInvalidValue;
    int32_t lastHumidityCentiPct_ = kInvalidValue;
    bool hasReading_ = false;
};

}  // namespace pb