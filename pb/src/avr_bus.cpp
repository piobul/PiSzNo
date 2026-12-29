#include "pb/avr_bus.hpp"

#if defined(__AVR__)

#ifndef F_CPU
#define F_CPU 16000000UL
#endif

#include <avr/interrupt.h>
#include <avr/io.h>
#include <util/delay.h>

#if defined(TWCR) && defined(TWBR) && defined(TWSR) && defined(TWDR)
#define PB_TWCR TWCR
#define PB_TWBR TWBR
#define PB_TWSR TWSR
#define PB_TWDR TWDR
#elif defined(TWCR0) && defined(TWBR0) && defined(TWSR0) && defined(TWDR0)
#define PB_TWCR TWCR0
#define PB_TWBR TWBR0
#define PB_TWSR TWSR0
#define PB_TWDR TWDR0
#endif

namespace pb {

namespace {

// Standard TWI master status codes (PB_TWSR masked with 0xF8).
constexpr uint8_t kTwStatusMask = 0xF8U;
constexpr uint8_t kTwStart = 0x08U;
constexpr uint8_t kTwRepStart = 0x10U;
constexpr uint8_t kTwMtSlaAck = 0x18U;
constexpr uint8_t kTwMtDataAck = 0x28U;
constexpr uint8_t kTwMrSlaAck = 0x40U;
constexpr uint8_t kTwMrDataAck = 0x50U;
constexpr uint8_t kTwMrDataNack = 0x58U;

inline void delayOneMicrosecondCalibrated() noexcept {
    constexpr uint32_t kCyclesPerUs = F_CPU / 1000000UL;
    constexpr uint32_t kLoopOverheadCycles = 12UL;
    if (kCyclesPerUs > kLoopOverheadCycles) {
        __builtin_avr_delay_cycles(kCyclesPerUs - kLoopOverheadCycles);
    } else {
        __builtin_avr_delay_cycles(1UL);
    }
}

}  // namespace

// ---------------------------------------------------------------------------
// AvrI2cBus
// ---------------------------------------------------------------------------

AvrI2cBus::AvrI2cBus(uint32_t fCpuHz, uint32_t sclHz) noexcept {
#if defined(PB_TWCR) && defined(PB_TWBR) && defined(PB_TWSR)
    PB_TWSR = 0x00U;  // Prescaler = 1
    if (sclHz > 0UL && fCpuHz > (16UL * sclHz)) {
        const uint32_t twbrVal = ((fCpuHz / sclHz) - 16UL) / 2UL;
        PB_TWBR = (twbrVal > 255UL) ? 255U : static_cast<uint8_t>(twbrVal);
    } else {
        PB_TWBR = 72U;  // Fallback: 100 kHz @ 16 MHz
    }
    PB_TWCR = static_cast<uint8_t>(1U << TWEN);
#else
    (void)fCpuHz;
    (void)sclHz;
#endif
}

bool AvrI2cBus::waitTwint() noexcept {
#if defined(PB_TWCR)
    uint16_t loops = kTimeoutLoops;
    while ((PB_TWCR & static_cast<uint8_t>(1U << TWINT)) == 0U) {
        if (--loops == 0U) {
            return false;
        }
    }
    return true;
#else
    return false;
#endif
}

bool AvrI2cBus::sendStart() noexcept {
#if defined(PB_TWCR) && defined(PB_TWSR)
    PB_TWCR = static_cast<uint8_t>((1U << TWINT) | (1U << TWSTA) | (1U << TWEN));
    if (!waitTwint()) {
        return false;
    }
    const uint8_t status = static_cast<uint8_t>(PB_TWSR & kTwStatusMask);
    return (status == kTwStart) || (status == kTwRepStart);
#else
    return false;
#endif
}

void AvrI2cBus::sendStop() noexcept {
#if defined(PB_TWCR)
    PB_TWCR = static_cast<uint8_t>((1U << TWINT) | (1U << TWSTO) | (1U << TWEN));
    uint16_t loops = kTimeoutLoops;
    while ((PB_TWCR & static_cast<uint8_t>(1U << TWSTO)) != 0U) {
        if (--loops == 0U) {
            break;
        }
    }
#endif
}

bool AvrI2cBus::sendByte(uint8_t data, uint8_t expectedStatus) noexcept {
#if defined(PB_TWCR) && defined(PB_TWDR) && defined(PB_TWSR)
    PB_TWDR = data;
    PB_TWCR = static_cast<uint8_t>((1U << TWINT) | (1U << TWEN));
    if (!waitTwint()) {
        return false;
    }
    return (static_cast<uint8_t>(PB_TWSR & kTwStatusMask)) == expectedStatus;
#else
    (void)data;
    (void)expectedStatus;
    return false;
#endif
}

bool AvrI2cBus::receiveByte(bool sendAck, uint8_t& outByte) noexcept {
#if defined(PB_TWCR) && defined(PB_TWDR) && defined(PB_TWSR)
    const uint8_t ackBit = sendAck ? static_cast<uint8_t>(1U << TWEA) : 0U;
    PB_TWCR = static_cast<uint8_t>((1U << TWINT) | (1U << TWEN) | ackBit);
    if (!waitTwint()) {
        return false;
    }
    const uint8_t expected = sendAck ? kTwMrDataAck : kTwMrDataNack;
    if ((static_cast<uint8_t>(PB_TWSR & kTwStatusMask)) != expected) {
        return false;
    }
    outByte = PB_TWDR;
    return true;
#else
    (void)sendAck;
    (void)outByte;
    return false;
#endif
}

bool AvrI2cBus::writeRegister(uint8_t address, uint8_t reg, uint8_t value) {
    const uint8_t slaW = static_cast<uint8_t>(address << 1U);
    if (!sendStart() || !sendByte(slaW, kTwMtSlaAck) || !sendByte(reg, kTwMtDataAck) ||
        !sendByte(value, kTwMtDataAck)) {
        sendStop();
        return false;
    }
    sendStop();
    return true;
}

bool AvrI2cBus::readRegisters(uint8_t address, uint8_t startReg, uint8_t* buffer, size_t length) {
    if (buffer == nullptr || length == 0U) {
        return false;
    }

    const uint8_t slaW = static_cast<uint8_t>(address << 1U);
    const uint8_t slaR = static_cast<uint8_t>((address << 1U) | 0x01U);

    if (!sendStart() || !sendByte(slaW, kTwMtSlaAck) || !sendByte(startReg, kTwMtDataAck) || !sendStart() ||
        !sendByte(slaR, kTwMrSlaAck)) {
        sendStop();
        return false;
    }

    for (size_t i = 0; i < length; ++i) {
        const bool isLast = (i + 1U == length);
        if (!receiveByte(!isLast, buffer[i])) {
            sendStop();
            return false;
        }
    }

    sendStop();
    return true;
}

// ---------------------------------------------------------------------------
// AvrOneWireBus
// ---------------------------------------------------------------------------

AvrOneWireBus::AvrOneWireBus(volatile uint8_t& ddr, volatile uint8_t& port, volatile uint8_t& pin,
                             uint8_t bitIndex) noexcept
    : ddr_(&ddr), port_(&port), pin_(&pin), mask_(static_cast<uint8_t>(1U << (bitIndex & 0x07U))) {
    release();
}

void AvrOneWireBus::writeLow() noexcept {
    *port_ = static_cast<uint8_t>(*port_ & static_cast<uint8_t>(~mask_));
    *ddr_ = static_cast<uint8_t>(*ddr_ | mask_);
}

void AvrOneWireBus::release() noexcept {
    *ddr_ = static_cast<uint8_t>(*ddr_ & static_cast<uint8_t>(~mask_));
    *port_ = static_cast<uint8_t>(*port_ | mask_);
}

bool AvrOneWireBus::readPin() const noexcept { return ((*pin_) & mask_) != 0U; }

bool AvrOneWireBus::reset() {
    writeLow();
    _delay_us(480);

    const uint8_t sreg = SREG;
    cli();
    release();
    _delay_us(70);
    const bool present = !readPin();
    SREG = sreg;

    _delay_us(410);
    return present;
}

void AvrOneWireBus::writeBit(bool bit) noexcept {
    const uint8_t sreg = SREG;
    cli();
    writeLow();
    if (bit) {
        _delay_us(6);
        release();
        SREG = sreg;
        _delay_us(64);
    } else {
        _delay_us(60);
        release();
        SREG = sreg;
        _delay_us(10);
    }
}

bool AvrOneWireBus::readBit() noexcept {
    const uint8_t sreg = SREG;
    cli();
    writeLow();
    _delay_us(3);
    release();
    _delay_us(10);
    const bool bit = readPin();
    SREG = sreg;
    _delay_us(55);
    return bit;
}

void AvrOneWireBus::writeByte(uint8_t value) {
    for (uint8_t i = 0; i < 8U; ++i) {
        writeBit(((value >> i) & 0x01U) != 0U);
    }
}

uint8_t AvrOneWireBus::readByte() {
    uint8_t result = 0;
    for (uint8_t i = 0; i < 8U; ++i) {
        if (readBit()) {
            result = static_cast<uint8_t>(result | static_cast<uint8_t>(1U << i));
        }
    }
    return result;
}

// ---------------------------------------------------------------------------
// AvrDigitalPin
// ---------------------------------------------------------------------------

AvrDigitalPin::AvrDigitalPin(volatile uint8_t& ddr, volatile uint8_t& port, volatile uint8_t& pin,
                             uint8_t bitIndex) noexcept
    : ddr_(&ddr), port_(&port), pin_(&pin), mask_(static_cast<uint8_t>(1U << (bitIndex & 0x07U))) {
    release();
}

void AvrDigitalPin::writeLow() {
    *port_ = static_cast<uint8_t>(*port_ & static_cast<uint8_t>(~mask_));
    *ddr_ = static_cast<uint8_t>(*ddr_ | mask_);
}

void AvrDigitalPin::release() {
    *ddr_ = static_cast<uint8_t>(*ddr_ & static_cast<uint8_t>(~mask_));
    *port_ = static_cast<uint8_t>(*port_ & static_cast<uint8_t>(~mask_));
}

bool AvrDigitalPin::readPin() const noexcept { return ((*pin_) & mask_) != 0U; }

void AvrDigitalPin::delayUs(uint32_t microseconds) {
    while (microseconds >= 10UL) {
        _delay_us(10);
        microseconds -= 10UL;
    }
    while (microseconds > 0UL) {
        _delay_us(1);
        --microseconds;
    }
}

uint32_t AvrDigitalPin::measurePulseUs(bool level, uint32_t timeoutUs) {
    volatile uint8_t* const pin = pin_;
    const uint8_t mask = mask_;
    const uint8_t expected = level ? mask : 0U;
    const uint16_t maxTicks = (timeoutUs > 65535UL) ? 65535U : static_cast<uint16_t>(timeoutUs);

    uint16_t waitTicks = 0U;
    while ((*pin & mask) != expected) {
        if (waitTicks >= maxTicks) {
            return 0U;
        }
        delayOneMicrosecondCalibrated();
        ++waitTicks;
    }

    uint16_t pulseTicks = 0U;
    while ((*pin & mask) == expected) {
        if (pulseTicks >= maxTicks) {
            return 0U;
        }
        delayOneMicrosecondCalibrated();
        ++pulseTicks;
    }

    return (pulseTicks == 0U) ? 1U : pulseTicks;
}

}  // namespace pb

#endif  // defined(__AVR__)