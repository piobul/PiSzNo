#pragma once

#include <stddef.h>
#include <stdint.h>

#include "pb/measurement.hpp"

namespace pb {

/** @brief Shared sentinel value indicating an unavailable or invalid fixed-point reading. */
inline constexpr int32_t kInvalidValue = INT32_MIN;

/**
 * @brief Abstract base class representing a generic sensor device.
 *
 * Provides a uniform polymorphic interface for initializing hardware,
 * triggering measurements, and retrieving scaled integer readings without
 * dynamic memory allocation or floating-point arithmetic.
 */
class Sensor {
   public:
    /** @brief Virtual destructor for safe polymorphic cleanup. */
    virtual ~Sensor() = default;

    /**
     * @brief Initializes the sensor hardware and reads calibration data if required.
     *
     * @return true if the sensor responded and was configured properly, false otherwise.
     */
    virtual bool init() = 0;

    /**
     * @brief Triggers a new measurement and updates the internally cached readings.
     *
     * @return true if a valid sample was acquired and verified, false on bus or checksum error.
     */
    virtual bool read() = 0;

    /**
     * @brief Copies the most recent valid measurements into an output array.
     *
     * The order of elements written to @p out is documented by each concrete subclass.
     *
     * @param out Pointer to the destination array of measurements.
     * @param capacity Maximum number of elements that can be written to @p out.
     * @return Number of measurements actually copied into @p out (0 if none available).
     */
    virtual size_t readings(Measurement<int32_t>* out, size_t capacity) const = 0;

    /**
     * @brief Returns a human-readable identifier of the sensor.
     *
     * @return Null-terminated sensor name string (never nullptr).
     */
    virtual const char* name() const noexcept { return name_ != nullptr ? name_ : ""; }

   protected:
    /** @brief Constructs a sensor with a default generic name. */
    constexpr Sensor() noexcept = default;

    /**
     * @brief Constructs a sensor with a custom static name.
     *
     * @param name Pointer to a null-terminated string literal identifying the sensor.
     */
    constexpr explicit Sensor(const char* name) noexcept : name_(name) {}

   private:
    const char* name_ = "Sensor";
};

}  // namespace pb