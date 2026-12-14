#pragma once

#include <stddef.h>
#include <stdint.h>

#include "pb/sensor.hpp"

namespace pb {

/**
 * @brief Aggregated weather measurement snapshot using fixed-point integer units.
 */
struct WeatherSample {
    static constexpr int32_t kInvalidValue = INT32_MIN;

    int32_t temperatureCentiC = kInvalidValue;  ///< Temperature in 0.01 C (e.g. 2350 = 23.50 C).
    int32_t humidityCentiPct = kInvalidValue;   ///< Relative humidity in 0.01 %RH (e.g. 5800 = 58.00 %).
    int32_t pressurePa = kInvalidValue;         ///< Barometric pressure in Pa / 0.01 hPa (e.g. 101325).

    bool hasTemperature() const noexcept { return temperatureCentiC != kInvalidValue; }
    bool hasHumidity() const noexcept { return humidityCentiPct != kInvalidValue; }
    bool hasPressure() const noexcept { return pressurePa != kInvalidValue; }
    bool isValid() const noexcept { return hasTemperature() || hasHumidity() || hasPressure(); }
};

/**
 * @brief Summary statistics computed over valid samples in the history ring buffer.
 */
struct ChannelStats {
    int32_t min = WeatherSample::kInvalidValue;
    int32_t max = WeatherSample::kInvalidValue;
    int32_t avg = WeatherSample::kInvalidValue;
    size_t validCount = 0;

    bool isValid() const noexcept { return validCount > 0; }
};

/**
 * @brief Central weather station coordinator combining 1-Wire and I2C sensors with history stats.
 *
 * Uses zero dynamic memory allocation so it runs identically on 8-bit AVR microcontrollers
 * and in host unit tests.
 */
class WeatherStation {
   public:
    static constexpr int32_t kInvalidValue = WeatherSample::kInvalidValue;
    static constexpr size_t kHistoryCapacity = 16;

    /**
     * @brief Constructs a weather station with a 1-Wire sensory only (DS18B20 and/or DHT11)
     *
     * @param oneWireSensor Reference to the primary temperature/humidity sensor.
     */
    explicit WeatherStation(Sensor& oneWireSensor) noexcept;

    /**
     * @brief Constructs a weather station with both a 1-Wire sensor and an I2C barometer.
     *
     * @param oneWireSensor Reference to the primary temperature/humidity sensor.
     * @param barometerSensor Reference to the barometric pressure/backup temperature sensor.
     */
    WeatherStation(Sensor& oneWireSensor, Sensor& barometerSensor) noexcept;

    /**
     * @brief Resets history and initializes all attached sensors.
     *
     * @return true if at least one attached sensor initialized successfully.
     */
    bool init();

    /**
     * @brief Polls attached sensors, fuses measurements with fallback, and records a sample.
     *
     * Temperature priority: valid 1-Wire temperature first, falling back to barometer temperature.
     *
     * @return true if at least one valid channel was obtained and stored in history.
     */
    bool sample();

    /**
     * @brief Clears all stored historical samples.
     */
    void clearHistory() noexcept;

    /**
     * @brief Returns the most recent calid weather sample (all channels invalid before first sample).
     */
    const WeatherSample& latest() const noexcept { return latest_; }

    /**
     * @brief Returns the number of samples currently stored in the circular history buffer.
     */
    size_t historyCount() const noexcept { return count_; }

    /**
     * @brief Returns the maximum number of samples retained in the circular history buffer.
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

    /** @brief Computes min, max, and average temperature (0.01 C) across valid history entries. */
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

   private:
    enum class Channel : uint8_t {
        Temperature,
        Humidity,
        Pressure,
    };

    static int32_t extractChannel(const WeatherSample& sample, Channel channel) noexcept;
    ChannelStats computeStats(Channel channel) const noexcept;
    void pushHistory(const WeatherSample& sample) noexcept;

    Sensor* oneWireSensor_ = nullptr;
    Sensor* barometerSensor_ = nullptr;
    WeatherSample history_[kHistoryCapacity]{};
    WeatherSample latest_{};
    size_t head_ = 0;   // Next write position in circular buffer.
    size_t count_ = 0;  // Number of valid entries currently stored.
};

}  // namespace pb