#ifndef PB_BUS_HPP
#define PB_BUS_HPP

#include <stddef.h>
#include <stdint.h>

namespace pb {

/**
 * @brief Abstract interface for register-oriented I2C master communication.
 *
 * Decouples I2C sensor drivers (such as BMP280) from platform-specific TWI/I2C
 * hardware registers so the same driver code runs on AVR and in PC unit tests.
 */
class I2cBus {
   public:
    /** @brief Virtual destructor for safe polymorphic deletion. */
    virtual ~I2cBus() = default;

    /**
     * @brief Writes a single byte to a device register over I2C.
     *
     * @param address 7-bit I2C slave device address.
     * @param reg Target register address inside the slave device.
     * @param value Byte value to write into the register.
     * @return true if the slave acknowledged the transfer, false on bus error.
     */
    virtual bool writeRegister(uint8_t address, uint8_t reg, uint8_t value) = 0;

    /**
     * @brief Reads one or more consecutive registers from an I2C device.
     *
     * @param address 7-bit I2C slave device address.
     * @param startReg First register address to read from.
     * @param buffer Destination buffer where read bytes will be stored.
     * @param length Number of consecutive bytes to read.
     * @return true if all bytes were read successfully, false on bus error.
     */
    virtual bool readRegisters(uint8_t address, uint8_t startReg, uint8_t* buffer, size_t length) = 0;
};

/**
 * @brief Abstract interface for Dallas/Maxim 1-Wire bus operations.
 *
 * Provides the low-level reset/presence check and byte-level transfers needed
 * by 1-Wire sensors such as the DS18B20 digital thermometer.
 */
class OneWireBus {
   public:
    /** @brief Virtual destructor for safe polymorphic deletion. */
    virtual ~OneWireBus() = default;

    /**
     * @brief Issues a 1-Wire reset pulse and checks for a device presence pulse.
     *
     * @return true if at least one slave device pulled the line low in response.
     */
    virtual bool reset() = 0;

    /**
     * @brief Transmits a single byte (LSB first) onto the 1-Wire bus.
     *
     * @param value Byte to transmit.
     */
    virtual void writeByte(uint8_t value) = 0;

    /**
     * @brief Reads a single byte (LSB first) from the 1-Wire bus.
     *
     * @return Byte received from the slave device.
     */
    virtual uint8_t readByte() = 0;
};

/**
 * @brief Abstract interface for a single-wire digital GPIO line with pulse timing.
 *
 * Used by proprietary single-wire protocols such as DHT11, where the host drives
 * a start pulse and then meaasures the duration of high/low response pulses in
 * microseconds.
 */

class DigitalPin {
   public:
    /** @brief Virtual destructor for safe polymorphic deletion. */
    virtual ~DigitalPin() = default;

    /** @brief Drives the open-drain data line low. */
    virtual void writeLow() = 0;

    /**
     * @brief Releases the data line so the external pull-up resistor pulls it high.
     */
    virtual void release() = 0;

    /**
     * @brief Blocks execution for the specified number of microseconds.
     *
     * @param microseconds Delay duration in microseconds.
     */
    virtual void delayUs(uint32_t microseconds) = 0;

    /**
     * @brief Measures how long the pin stays at the expected logic level.
     *
     * @param level Expected logic level (true for HIGH, false for LOW).
     * @param timeoutUs Maximum wait time in microseconds before aborting.
     * @return Measured pulse width in microseconds, or 0 if a timeout occured.
     */
    virtual uint32_t measurePulseUs(bool level, uint32_t timeoutUs) = 0;
};

}  // namespace pb

#endif  // PB_BUS_HPP