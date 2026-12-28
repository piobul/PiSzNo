#include "pb/weather_station.hpp"

namespace pb {

WeatherStation::WeatherStation(Sensor& oneWireSensor) noexcept
    : oneWireSensor_(&oneWireSensor), barometerSensor_(nullptr) {}

WeatherStation::WeatherStation(Sensor& oneWireSensor, Sensor& barometerSensor) noexcept
    : oneWireSensor_(&oneWireSensor), barometerSensor_(&barometerSensor) {}

bool WeatherStation::init() {
    clearHistory();

    bool anyInitialized = false;
    if (oneWireSensor_ != nullptr && oneWireSensor_->init()) {
        anyInitialized = true;
    }
    if (barometerSensor_ != nullptr && barometerSensor_->init()) {
        anyInitialized = true;
    }
    return anyInitialized;
}

bool WeatherStation::sample() {
    WeatherSample current{};

    if (oneWireSensor_ != nullptr && oneWireSensor_->read()) {
        Measurement<int32_t> slots[3];
        const size_t n = oneWireSensor_->readings(slots, 3);
        if (n >= 1 && slots[0].value() != kInvalidValue) {
            current.ds18b20TempCentiC = slots[0].value();
        }
        if (n >= 2 && slots[1].value() != kInvalidValue) {
            current.dht11TempCentiC = slots[1].value();
        }
        if (n >= 3 && slots[2].value() != kInvalidValue) {
            current.humidityCentiPct = slots[2].value();
        }
    }

    if (barometerSensor_ != nullptr && barometerSensor_->read()) {
        Measurement<int32_t> baroSlot;
        if (barometerSensor_->readings(&baroSlot, 1) >= 1 && baroSlot.value() != kInvalidValue) {
            current.pressurePa = baroSlot.value();
        }
    }

    if (!current.isValid()) {
        return false;
    }

    latest_ = current;
    history_.push(current);
    return true;
}

void WeatherStation::clearHistory() noexcept {
    history_ = RingBuffer<WeatherSample, kHistoryCapacity>{};
    latest_ = WeatherSample{};
}

bool WeatherStation::historyAt(size_t ageIndex, WeatherSample& out) const noexcept {
    const size_t count = history_.size();
    if (ageIndex >= count) {
        return false;
    }

    // RingBuffer stores oldest at index 0 and newest at index (count - 1).
    const size_t ringIndex = (count - 1U) - ageIndex;
    return history_.get(ringIndex, out);
}

ChannelStats WeatherStation::temperatureStats() const noexcept { return computeStats(Channel::PrimaryTemperature); }

ChannelStats WeatherStation::humidityStats() const noexcept { return computeStats(Channel::Humidity); }

ChannelStats WeatherStation::pressureStats() const noexcept { return computeStats(Channel::Pressure); }

int32_t WeatherStation::pressureTrendPa() const noexcept {
    int32_t newestPressure = kInvalidValue;
    int32_t oldestPressure = kInvalidValue;
    const size_t count = history_.size();

    for (size_t age = 0; age < count; ++age) {
        WeatherSample item{};
        if (historyAt(age, item) && item.hasPressure()) {
            if (newestPressure == kInvalidValue) {
                newestPressure = item.pressurePa;
            }
            oldestPressure = item.pressurePa;
        }
    }

    if (newestPressure == kInvalidValue || oldestPressure == kInvalidValue) {
        return 0;
    }
    return newestPressure - oldestPressure;
}

bool WeatherStation::formatFixedStream(char* buffer, size_t bufferSize) const noexcept {
    if (buffer == nullptr || bufferSize < kFixedStreamBufferSize) {
        return false;
    }

    formatFixedField(latest_.primaryTemperatureCentiC(), &buffer[0], 4U);
    formatFixedField(latest_.humidityCentiPct, &buffer[4], 4U);
    formatFixedField(latest_.pressurePa, &buffer[8], 6U);
    buffer[14] = '\0';
    return true;
}

int32_t WeatherStation::extractChannel(const WeatherSample& sample, Channel channel) noexcept {
    switch (channel) {
        case Channel::PrimaryTemperature:
            return sample.primaryTemperatureCentiC();
        case Channel::Humidity:
            return sample.humidityCentiPct;
        case Channel::Pressure:
            return sample.pressurePa;
    }
    return kInvalidValue;
}

void WeatherStation::formatFixedField(int32_t value, char* dst, size_t width) noexcept {
    if (value == kInvalidValue) {
        for (size_t i = 0; i < width; ++i) {
            dst[i] = '-';
        }
        return;
    }

    uint32_t mag = 0;
    size_t startIdx = 0;
    if (value < 0) {
        dst[0] = '-';
        startIdx = 1U;
        mag = static_cast<uint32_t>(-(value + 1)) + 1UL;
    } else {
        mag = static_cast<uint32_t>(value);
    }

    for (size_t i = width; i > startIdx; --i) {
        dst[i - 1U] = static_cast<char>('0' + (mag % 10UL));
        mag /= 10UL;
    }
}

ChannelStats WeatherStation::computeStats(Channel channel) const noexcept {
    ChannelStats stats{};
    int32_t sum = 0;
    const size_t count = history_.size();

    for (size_t age = 0; age < count; ++age) {
        WeatherSample item{};
        if (!historyAt(age, item)) {
            continue;
        }
        const int32_t val = extractChannel(item, channel);
        if (val == kInvalidValue) {
            continue;
        }

        if (stats.validCount == 0) {
            stats.min = val;
            stats.max = val;
        } else {
            if (val < stats.min) {
                stats.min = val;
            }
            if (val > stats.max) {
                stats.max = val;
            }
        }
        sum += val;
        ++stats.validCount;
    }

    if (stats.validCount > 0) {
        const int32_t countSigned = static_cast<int32_t>(stats.validCount);
        const int32_t half = countSigned / 2;
        stats.avg = (sum >= 0) ? ((sum + half) / countSigned) : ((sum - half) / countSigned);
    }

    return stats;
}

}  // namespace pb