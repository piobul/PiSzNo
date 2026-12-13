#ifndef PB_TESTS_MOCK_BUSES_HPP
#define PB_TESTS_MOCK_BUSES_HPP

#include <stddef.h>
#include <stdint.h>

#include "pb/bus.hpp"

namespace pb {
namespace test {

/**
 * @brief In-memory I2C bus stub simulating a 256-byte register map for unit tests.
 */
class MockI2cBus : public I2cBus {
   public:
    /** @brief Constructs an I2C mock with zero-initialized registers. */
    MockI2cBus() = default;

    /**
     * @brief Constructs an I2C mock preloaded with an initial register block.
     *
     * @param startReg Starting register address for the initial data.
     * @param data Pointer to initial register bytes.
     * @param length Number of bytes to preload.
     */
    MockI2cBus(uint8_t startReg, const uint8_t* data, size_t length) { setRegisters(startReg, data, length); }

    bool writeRegister(uint8_t address, uint8_t reg, uint8_t value) override {
        if (failNext_) {
            return false;
        }
        lastAddress_ = address;
        lastWrittenReg_ = reg;
        lastWrittenVal_ = value;
        registers_[reg] = value;
        ++writeCount_;
        return true;
    }

    bool readRegisters(uint8_t address, uint8_t startReg, uint8_t* buffer, size_t length) override {
        if (failNext_ || buffer == nullptr || static_cast<size_t>(startReg) + length > 256U) {
            return false;
        }
        lastAddress_ = address;
        for (size_t i = 0; i < length; ++i) {
            buffer[i] = registers_[startReg + i];
        }
        return true;
    }

    /** @brief Sets a single simulated register value */
    void setRegister(uint8_t reg, uint8_t value) { registers_[reg] = value; }

    /** @brief Copies a block of bytes into the simulated register map. */
    void setRegisters(uint8_t startReg, const uint8_t* data, size_t length) {
        if (data == nullptr) {
            return;
        }
        for (size_t i = 0; i < length && (static_cast<size_t>(startReg) + i) < 256U; ++i) {
            registers_[startReg + i] = data[i];
        }
    }

    /** @brief Forces subsequent bus calls to fail when set to true. */
    void setFailNext(bool fail) { failNext_ = fail; }

    uint8_t lastAddress() const { return lastAddress_; }
    uint8_t lastWrittenReg() const { return lastWrittenReg_; }
    uint8_t lastWrittenVal() const { return lastWrittenVal_; }
    size_t writeCount() const { return writeCount_; }

   private:
    uint8_t registers_[256]{};
    uint8_t lastAddress_ = 0;
    uint8_t lastWrittenReg_ = 0;
    uint8_t lastWrittenVal_ = 0;
    size_t writeCount_ = 0;
    bool failNext_ = false;
};

/**
 * @brief In-memory Dallas 1-Wire bus stub with scripted RX bytes and TX log.
 */
class MockOneWireBus : public OneWireBus {
   public:
    /** @brief Constructs a 1-Wire mock with presence detection enabled. */
    MockOneWireBus() = default;

    /**
     * @brief Constructs a 1-Wire mock preloaded with bytes to be read by the sensor.
     *
     * @param rxData Array of bytes returned sequentially by readByte().
     * @param length Number of valid bytes in rxData.
     */
    MockOneWireBus(const uint8_t* rxData, size_t length) { setReadData(rxData, length); }

    bool reset() override {
        ++resetCount_;
        return present_;
    }

    void writeByte(uint8_t value) override {
        if (txCount_ < kMaxBytes) {
            txLog_[txCount_++] = value;
        }
    }

    uint8_t readByte() override {
        if (rxIndex_ < rxLength_) {
            return rxData_[rxIndex_++];
        }
        return 0xFF;
    }

    /** @brief Configures whether reset() detects a device presence pulse. */
    void setPresent(bool present) { present_ = present; }

    /** @brief Loads bytes to be returned by subsequent readByte() calls. */
    void setReadData(const uint8_t* data, size_t length) {
        rxIndex_ = 0;
        rxLength_ = 0;
        if (data == nullptr) {
            return;
        }
        for (size_t i = 0; i < length && i < kMaxBytes; ++i) {
            rxData_[i] = data[i];
            ++rxLength_;
        }
    }

    size_t resetCount() const { return resetCount_; }
    size_t txCount() const { return txCount_; }
    uint8_t txByte(size_t index) const { return (index < txCount_) ? txLog_[index] : 0; }

   private:
    static constexpr size_t kMaxBytes = 32;
    uint8_t rxData_[kMaxBytes]{};
    size_t rxLength_ = 0;
    size_t rxIndex_ = 0;
    uint8_t txLog_[kMaxBytes]{};
    size_t txCount_ = 0;
    size_t resetCount_ = 0;
    bool present_ = true;
};

/**
 * @brief Digital GPIO stub plating back recorded pulse widths in microseconds.
 */
class MockDigitalPin : public DigitalPin {
   public:
    /** @brief Constructs an idle digital pin mock. */
    MockDigitalPin() = default;

    /**
     * @brief Constructs a digital pin mock preloaded with recorded pulse durations.
     *
     * @param pulses Array of pulse durations in microseconds.
     * @param count Number of pulse entries in the array.
     */
    MockDigitalPin(const uint32_t* pulses, size_t count) { setPulses(pulses, count); }

    void writeLow() override {
        lowDriven_ = true;
        released_ = false;
    }

    void release() override { released_ = true; }

    void delayUs(uint32_t microseconds) override { totalDelayUs_ += microseconds; }

    uint32_t measurePulseUs(bool level, uint32_t timeoutUs) override {
        (void)level;
        if (pulseIndex_ >= pulseCount_) {
            return 0;
        }
        const uint32_t width = pulses_[pulseIndex_++];
        if (width > timeoutUs) {
            return 0;
        }
        return width;
    }

    /** @brief Loads a sequence of recorded pulse durations in microseconds. */
    void setPulses(const uint32_t* pulses, size_t count) {
        pulseIndex_ = 0;
        pulseCount_ = 0;
        if (pulses == nullptr) {
            return;
        }
        for (size_t i = 0; i < count && i < kMaxPulses; ++i) {
            pulses_[i] = pulses[i];
            ++pulseCount_;
        }
    }

    bool wasLowDriven() const { return lowDriven_; }
    bool isReleased() const { return released_; }
    uint32_t totalDelayUs() const { return totalDelayUs_; }

   private:
    static constexpr size_t kMaxPulses = 128;
    uint32_t pulses_[kMaxPulses]{};
    size_t pulseCount_ = 0;
    size_t pulseIndex_ = 0;
    uint32_t totalDelayUs_ = 0;
    bool lowDriven_ = false;
    bool released_ = false;
};

}  // namespace test
}  // namespace pb

#endif  // PB_TESTS_MOCK_BUSES_HPP