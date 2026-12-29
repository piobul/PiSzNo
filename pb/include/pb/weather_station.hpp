#pragma once

#include <stddef.h>
#include <stdint.h>

#include "pb/ring_buffer.hpp"
#include "pb/sensor.hpp"

namespace pb {

/**
 * @brief Aggregated weather measurement snapshot using fixed-point x100 integer units.
 */
struct WeatherSample {
    static constexpr int32_t kInvalidValue = pb::kInvalidValue;

    int32_t ds18b20TempCentiC = kInvalidValue;  ///< DS18B20 probe temperature in 0.01 C (e.g. 2605).
    int32_t dht11TempCentiC = kInvalidValue;    ///< DHT11 air temperature in 0.01 C (e.g. 2400).
    int32_t humidityCentiPct = kInvalidValue;   ///< Relative humidity in 0.01 %RH (e.g. 5500).
    int32_t pressurePa = kInvalidValue;         ///< Barometric pressure in Pa / 0.01 hPa (e.g. 111306).

    bool hasDs18b20Temperature() const noexcept { return ds18b20TempCentiC != kInvalidValue; }
    bool hasDht11Temperature() const noexcept { return dht11TempCentiC != kInvalidValue; }
    bool hasTemperature() const noexcept { return hasDs18b20Temperature() || hasDht11Temperature(); }
    bool hasHumidity() const noexcept { return humidityCentiPct != kInvalidValue; }
    bool hasPressure() const noexcept { return pressurePa != kInvalidValue; }
    bool isValid() const noexcept { return hasTemperature() || hasHumidity() || hasPressure(); }

    /**
     * @brief Returns primary temperature in 0.01 C (DS18B20 preferred, DHT11 fallback).
     */
    int32_t primaryTemperatureCentiC() const noexcept {
        if (hasDs18b20Temperature()) {
            return ds18b20TempCentiC;
        }
        return dht11TempCentiC;
    }
};

/**
 * @brief Summary statistics computed over valid samples in the history ring buffer.
 */
struct ChannelStats {
    int32_t min = pb::kInvalidValue;
    int32_t max = pb::kInvalidValue;
    int32_t avg = pb::kInvalidValue;
    size_t validCount = 0;

    bool isValid() const noexcept { return validCount > 0; }
};

/**
 * @brief Central weather station coordinator combining 1-Wire and I2C sensors with RingBuffer history.
 *
 * Uses zero dynamic memory allocation so it runs identically on 8-bit AVR microcontrollers
 * and in host unit tests.
 */
class WeatherStation {
   public:
    static constexpr int32_t kInvalidValue = pb::kInvalidValue;
    #if defined(__AVR__)
        static constexpr size_t kHistoryCapacity = 2;
    #else
        static constexpr size_t kHistoryCapacity = 16;
    #endif
    /** @brief Fixed-width stream length: 4 (temp) + 4 (humidity) + 6 (pressure) + NUL = 15 bytes. */
    static constexpr size_t kFixedStreamBufferSize = 15;

    /**
     * @brief Constructs a weather station with a 1-Wire sensor only (DS18B20 and/or DHT11).
     *
     * @param oneWireSensor Reference to the primary temperature/humidity sensor.
     */
    explicit WeatherStation(Sensor& oneWireSensor) noexcept;

    /**
     * @brief Constructs a weather station with both a 1-Wire sensor and an I2C barometer.
     *
     * @param oneWireSensor Reference to the temperature/humidity sensor (3-slot readings).
     * @param barometerSensor Reference to the barometric pressure sensor (1-slot pressure in Pa).
     */
    WeatherStation(Sensor& oneWireSensor, Sensor& barometerSensor) noexcept;

    /**
     * @brief Resets history and initializes all attached sensors.
     *
     * @return true if at least one attached sensor initialized successfully.
     */
    bool init();

    /**
     * @brief Polls attached sensors, combines measurements, and pushes a sample into RingBuffer.
     *
     * @return true if at least one valid channel was obtained and stored in history.
     */
    bool sample();

    /**
     * @brief Clears all stored historical samples.
     */
    void clearHistory() noexcept;

    /**
     * @brief Returns the most recent valid weather sample (all channels invalid before first sample).
     */
    const WeatherSample& latest() const noexcept { return latest_; }

    /**
     * @brief Returns the number of samples currently stored in the history RingBuffer.
     */
    size_t historyCount() const noexcept { return history_.size(); }

    /**
     * @brief Returns the maximum number of samples retained in the history RingBuffer.
     */
    static constexpr size_t historyCapacity() noexcept { return kHistoryCapacity; }

    /**
     * @brief Retrieves a historical sample ordered from newest (ageIndex = 0) to oldest.
     *
     * @param ageIndex Zero-based age offset (0 = latest sample).
     * @param out Destination structure receiving the requested sample.
     * @return true if @p ageIndex is within [0, historyCount() - 1].
     */
    bool historyAt(size_t ageIndex, WeatherSample& out) const noexcept;

    /** @brief Computes min, max, and average primary temperature (0.01 C) across valid history entries. */
    ChannelStats temperatureStats() const noexcept;

    /** @brief Computes min, max, and average humidity (0.01 %RH) across valid history entries. */
    ChannelStats humidityStats() const noexcept;

    /** @brief Computes min, max, and average pressure (Pa / 0.01 hPa) across valid history entries. */
    ChannelStats pressureStats() const noexcept;

    /**
     * @brief Computes barometric pressure change (newest valid minus oldest valid) in Pa.
     *
     * @return Pressure delta in Pa (positive = rising), or 0 if fewer than 2 valid samples exist.
     */
    int32_t pressureTrendPa() const noexcept;

    /**
     * @brief Formats the latest sample as a 14-char fixed-width x100 stream (TTTT + HHHH + PPPPPP).
     *
     * Example: 26.05 C, 55.00 %RH, 1113.06 hPa -> "26055500111306". Invalid channels use '-' characters.
     *
     * @param buffer Output character buffer.
     * @param bufferSize Size of @p buffer (must be at least kFixedStreamBufferSize = 15).
     * @return true if formatted successfully, false if buffer is null or too small.
     */
    bool formatFixedStream(char* buffer, size_t bufferSize) const noexcept;

   private:
    enum class Channel : uint8_t {
        PrimaryTemperature,
        Humidity,
        Pressure,
    };

    static int32_t extractChannel(const WeatherSample& sample, Channel channel) noexcept;
    static void formatFixedField(int32_t value, char* dst, size_t width) noexcept;
    ChannelStats computeStats(Channel channel) const noexcept;

    Sensor* oneWireSensor_ = nullptr;
    Sensor* barometerSensor_ = nullptr;
    RingBuffer<WeatherSample, kHistoryCapacity> history_{};
    WeatherSample latest_{};
};

}  // namespace pb