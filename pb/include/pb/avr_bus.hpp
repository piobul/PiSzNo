#pragma once

#include <stddef.h>
#include <stdint.h>

#include "pb/bus.hpp"

#if defined(__AVR__)

namespace pb {

/**
 * @brief Hardware TWI (I2C) master implementation for AVR microcontrollers.
 *
 * Uses the d edicated hardware TW peripherial (e.g. PC4/SDA and PC5/SCL on ATmega328P)
 * with bounded timeouts so a disconnected bus never hangs the MCU.
 */
class AvrI2cBus : public I2cBus {
   public:
    /**
     * @brief Initializes the hardware TWI peripherial at the requested SCL frequency.
     *
     * @param fCpuHz CPU clock frequency in Hz (e.g. 16000000UL).
     * @param sclHz Desired I2C clock frequency in Hz (default 100000UL = 100 kHz).
     */
    explicit AvrI2cBus(uint32_t fCpuHz, uint32_t sclHz = 100000UL) noexcept;

    bool writeRegister(uint8_t address, uint8_t reg, uint8_t value) override;
    bool readRegisters(uint8_t address, uint8_t startReg, uint8_t* buffer, size_t length) override;

   private:
    static constexpr uint16_t kTimeoutLoops = 10000U;

    bool waitTwint() noexcept;
    bool sendStart() noexcept;
    void sendStop() noexcept;
    bool sendByte(uint8_t data, uint8_t expectedStatus) noexcept;
    bool receiveByte(bool sendAck, uint8_t& outByte) noexcept;
};

/**
 * @brief Universal GPIO bit-banged Dallas/Maxim 1-Wire bus for AVR microcontrollers.
 *
 * Operates in open-drain mode using any AVR port registers (DDRx, PORTx, PINx) and pin bit,
 * protecting critical microsecond windows by preserving SREG and disabling interrupts briefly.
 */
class AvrOneWireBus : public OneWireBus {
   public:
    /**
     * @brief Constructs a 1-Wire bus driver bound to a specific AVR port and pin bit.
     *
     * @param ddr Data Direction Register reference (e.g. DDRB).
     * @param port Data Output Register reference (e.g. PORTB).
     * @param pin Input Pins Register reference (e.g. PINB).
     * @param bitIndex Pin bit number within the port (0..7, e.g. PB0).
     */
    AvrOneWireBus(volatile uint8_t& ddr, volatile uint8_t& port, volatile uint8_t& pin, uint8_t bitIndex) noexcept;

    bool reset() override;
    void writeByte(uint8_t value) override;
    uint8_t readByte() override;

   private:
    void writeLow() noexcept;
    void release() noexcept;
    bool readPin() const noexcept;
    void writeBit(bool bit) noexcept;
    bool readBit() noexcept;

    volatile uint8_t* ddr_;
    volatile uint8_t* port_;
    volatile uint8_t* pin_;
    uint8_t mask_;
};

/**
 * @brief Universal open-drain GPIO line with microsecond pulse measurement for AVR (e.g. DHT11).
 */
class AvrDigitalPin : public DigitalPin {
   public:
    /**
     * @brief Constructs a digital pin driver bound to a specific AVR port and pin bit.
     *
     * @param ddr Data Direction Register reference (e.g. DDRD).
     * @param port Data Output Register reference (e.g. PORTD).
     * @param pin Input Pins Register reference (e.g. PIND).
     * @param bitIndex Pin bit number within the port (0..7, e.g. PD2).
     */
    AvrDigitalPin(volatile uint8_t& ddr, volatile uint8_t& port, volatile uint8_t& pin, uint8_t bitIndex) noexcept;

    void writeLow() override;
    void release() override;
    void delayUs(uint32_t microseconds) override;
    uint32_t measurePulseUs(bool level, uint32_t timeoutUs) override;

   private:
    bool readPin() const noexcept;

    volatile uint8_t* ddr_;
    volatile uint8_t* port_;
    volatile uint8_t* pin_;
    uint8_t mask_;
};

}  // namespace pb

#endif  //   defined(__AVR__)