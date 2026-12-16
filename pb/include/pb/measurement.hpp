#pragma once

#include <stdint.h>

namespace pb {

/**
 *  @brief One measurement value with an optional timestamp
 *
 *  The class is a small value type: it is created once and then only read
 *
 *  @tparam T number type of the value, for example int32_t (fixed point) or float
 */

template <typename T>
class Measurement {
   public:
    /** @brief Creates a measurement with value 0 and timestamp 0 */
    constexpr Measurement() = default;

    /**
     *  @brief Creates a measurement with the given value and timestamp 0
     *  @param value measured value
     */
    constexpr explicit Measurement(T value) : value_(value) {}

    /**
     *  @brief Creates a measurement with the given value and timestamp
     *  @param value measured value
     *  @param timestamp time of the measurement
     */
    constexpr Measurement(T value, uint32_t timestamp) : value_(value), timestamp_(timestamp) {}

    /** @brief Returns the measured value */
    constexpr T value() const { return value_; }

    /** @brief Returns the timestamp */
    constexpr uint32_t timestamp() const { return timestamp_; }

    /**
     * @brief Checks equality with another measurement
     *
     * Timestamp is ignored, because we need to check values only
     */
    constexpr bool operator==(const Measurement& other) const { return value_ == other.value_; }

    /** @brief Checks inequality with another measurement */
    constexpr bool operator!=(const Measurement& other) const { return value_ != other.value_; }

    /** @brief Compares measured values (less than) */
    constexpr bool operator<(const Measurement& other) const { return value_ < other.value_; }

    /** @brief Compares measured values (more than) */
    constexpr bool operator>(const Measurement& other) const { return value_ > other.value_; }

    /** @brief Compares measured values (less than or equal to) */
    constexpr bool operator<=(const Measurement& other) const { return value_ <= other.value_; }

    /** @brief Compares measured values (more than or equal to) */
    constexpr bool operator>=(const Measurement& other) const { return value_ >= other.value_; }

   private:
    T value_{};
    uint32_t timestamp_{0};
};

}  // namespace pb