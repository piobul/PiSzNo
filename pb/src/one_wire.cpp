#if defined(__AVR__)
#include <avr/interrupt.h>
#endif

#include "pb/one_wire.hpp"

namespace pb {

namespace {

class CriticalSection {
  public:
#if defined(__AVR__)
    CriticalSection() noexcept : sreg_(SREG) { cli(); }
    ~CriticalSection() noexcept { SREG = sreg_; }
    CriticalSection(const CriticalSection&) = delete;
    CriticalSection& operator=(const CriticalSection&) = delete;

  private:
    uint8_t sreg_;
#else
    CriticalSection() noexcept = default;
    ~CriticalSection() noexcept = default;
#endif
};

// DS18B20 ROM & memory function commands (datasheet Table 4).
constexpr uint8_t kCmdSkipRom = 0xCC;
constexpr uint8_t kCmdConvertT = 0x44;
constexpr uint8_t kCmdReadScratchpad = 0xBE;
constexpr size_t kScratchpadLength = 9;
// 12-bit conversion takes up to 750 ms (datasheet Table 3).
constexpr uint16_t kMaxConversionPolls = 2000;

// DHT11 timing thresholds in microseconds (datasheet sections 5.2 & 5.3).
constexpr uint32_t kDhtStartLowUs = 18000;
constexpr uint32_t kDhtStartReleaseUs = 30;
constexpr uint32_t kDhtResponseTimeoutUs = 300;
constexpr uint32_t kDhtBitTimeoutUs = 200;

}  // namespace

OneWire::OneWire(OneWireBus& bus) noexcept : Sensor("OneWire"), bus_(bus), dhtPin_(nullptr) {}

OneWire::OneWire(OneWireBus& bus, DigitalPin& dhtPin) noexcept : Sensor("OneWire"), bus_(bus), dhtPin_(&dhtPin) {}

bool OneWire::init() {
    lastDs18b20TempCentiC_ = kInvalidValue;
    lastDht11TempCentiC_ = kInvalidValue;
    lastHumidityCentiPct_ = kInvalidValue;
    hasReading_ = false;

    if (dhtPin_ != nullptr) {
        dhtPin_->release();
    }

    return bus_.reset();
}

bool OneWire::read() {
    int32_t dsTemp = 0;
    const bool dsOk = readDs18b20Temperature(dsTemp);

    int32_t dhtTemp = 0;
    int32_t dhtHumidity = 0;
    const bool dhtOk = (dhtPin_ != nullptr) ? readDht11(dhtTemp, dhtHumidity) : false;

    if (!dsOk && !dhtOk) {
        return false;
    }

    lastDs18b20TempCentiC_ = dsOk ? dsTemp : kInvalidValue;
    lastDht11TempCentiC_ = dhtOk ? dhtTemp : kInvalidValue;
    lastHumidityCentiPct_ = dhtOk ? dhtHumidity : kInvalidValue;
    hasReading_ = true;
    return true;
}

bool OneWire::readDs18b20Temperature(int32_t& tempCentiC) {
    if (!bus_.reset()) {
        return false;
    }
    bus_.writeByte(kCmdSkipRom);
    bus_.writeByte(kCmdConvertT);

    // Poll until DS18B20 releases the bus (outputs '1' when conversion finishes).
    uint16_t poll = 0;
    while (poll < kMaxConversionPolls) {
        if (bus_.readByte() != 0x00U) {
            break;
        }
        ++poll;
    }
    if (poll == kMaxConversionPolls) {
        return false;
    }

    if (!bus_.reset()) {
        return false;
    }
    bus_.writeByte(kCmdSkipRom);
    bus_.writeByte(kCmdReadScratchpad);

    uint8_t scratchpad[kScratchpadLength]{};
    for (size_t i = 0; i < kScratchpadLength; ++i) {
        scratchpad[i] = bus_.readByte();
    }

    if (crc8Dallas(scratchpad, kScratchpadLength - 1) != scratchpad[kScratchpadLength - 1]) {
        return false;
    }

    const uint16_t lowByte = static_cast<uint16_t>(scratchpad[0]);
    const uint16_t highByte = static_cast<uint16_t>(scratchpad[1]);
    const uint16_t rawUnsigned = static_cast<uint16_t>(lowByte | static_cast<uint16_t>(highByte << 8U));
    const int16_t rawSigned = static_cast<int16_t>(rawUnsigned);

    // DS18B20 12-bit resolution is 1/16 C = 0.0625 C per LSB.
    const int32_t scaled = static_cast<int32_t>(rawSigned) * static_cast<int32_t>(100);
    tempCentiC = (scaled >= 0) ? ((scaled + 8) / 16) : ((scaled - 8) / 16);
    return true;
}

bool OneWire::readDht11(int32_t& tempCentiC, int32_t& humidityCentiPct) {
    if (dhtPin_ == nullptr) {
        return false;
    }

    // Host start signal: drive LOW for >= 18 ms (interrupts stay enabled for Timer0).
    dhtPin_->writeLow();
    dhtPin_->delayUs(kDhtStartLowUs);

    uint8_t bytes[5]{};
    {
        CriticalSection guard;
        (void)guard;

        dhtPin_->release();
        dhtPin_->delayUs(kDhtStartReleaseUs);

        // DHT11 response: ~80 us LOW followed by ~80 us HIGH.
        if (dhtPin_->measurePulseUs(false, kDhtResponseTimeoutUs) == 0U) {
            return false;
        }
        if (dhtPin_->measurePulseUs(true, kDhtResponseTimeoutUs) == 0U) {
            return false;
        }

        for (uint8_t bitIdx = 0; bitIdx < 40U; ++bitIdx) {
            const uint32_t lowUs = dhtPin_->measurePulseUs(false, kDhtBitTimeoutUs);
            if (lowUs == 0U) {
                return false;
            }
            const uint32_t highUs = dhtPin_->measurePulseUs(true, kDhtBitTimeoutUs);
            if (highUs == 0U) {
                return false;
            }

            const uint8_t byteIdx = static_cast<uint8_t>(bitIdx / 8U);
            bytes[byteIdx] = static_cast<uint8_t>(bytes[byteIdx] << 1U);
            if (highUs > lowUs) {
                bytes[byteIdx] = static_cast<uint8_t>(bytes[byteIdx] | 0x01U);
            }
        }
    }

    const uint8_t checksum = static_cast<uint8_t>(static_cast<uint16_t>(bytes[0]) + static_cast<uint16_t>(bytes[1]) +
                                                  static_cast<uint16_t>(bytes[2]) + static_cast<uint16_t>(bytes[3]));
    if (bytes[4] != checksum) {
        return false;
    }
    if (bytes[0] == 0U && bytes[1] == 0U && bytes[2] == 0U && bytes[3] == 0U) {
        return false;
    }

    const int32_t humDec = (bytes[1] < 10U) ? (static_cast<int32_t>(bytes[1]) * static_cast<int32_t>(10)) : 0;
    const int32_t tempDec = (bytes[3] < 10U) ? (static_cast<int32_t>(bytes[3]) * static_cast<int32_t>(10)) : 0;
    humidityCentiPct = static_cast<int32_t>(bytes[0]) * static_cast<int32_t>(100) + humDec;
    tempCentiC = static_cast<int32_t>(bytes[2]) * static_cast<int32_t>(100) + tempDec;
    return true;
}

size_t OneWire::readings(Measurement<int32_t>* out, size_t capacity) const {
    if (!hasReading_ || out == nullptr || capacity == 0) {
        return 0;
    }

    out[0] = Measurement<int32_t>(lastDs18b20TempCentiC_);
    if (capacity == 1) {
        return 1;
    }
    out[1] = Measurement<int32_t>(lastDht11TempCentiC_);
    if (capacity == 2) {
        return 2;
    }
    out[2] = Measurement<int32_t>(lastHumidityCentiPct_);
    return 3;
}

uint8_t OneWire::crc8Dallas(const uint8_t* data, size_t length) noexcept {
    if (data == nullptr) {
        return 0;
    }

    uint8_t crc = 0;
    for (size_t i = 0; i < length; ++i) {
        uint8_t inByte = data[i];
        for (uint8_t bit = 0; bit < 8U; ++bit) {
            const uint8_t mix = static_cast<uint8_t>((crc ^ inByte) & 0x01U);
            crc = static_cast<uint8_t>(crc >> 1U);
            if (mix != 0U) {
                crc = static_cast<uint8_t>(crc ^ 0x8CU);
            }
            inByte = static_cast<uint8_t>(inByte >> 1U);
        }
    }
    return crc;
}

}  // namespace pb