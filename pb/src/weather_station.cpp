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
    int32_t backupBaroTemp = kInvalidValue;

    if (oneWireSensor_ != nullptr && oneWireSensor_->read()) {
        Measurement<int32_t> slots[2];
        const size_t n = oneWireSensor_->readings(slots, 2);
        if (n >= 1 && slots[0].value() != kInvalidValue) {
            current.temperatureCentiC = slots[0].value();
        }
        if (n >= 2 && slots[1].value() != kInvalidValue) {
            current.humidityCentiPct = slots[1].value();
        }
    }

    if (barometerSensor_ != nullptr && barometerSensor_->read()) {
        Measurement<int32_t> slots[2];
        const size_t n = barometerSensor_->readings(slots, 2);
        if (n >= 1 && slots[0].value() != kInvalidValue) {
            backupBaroTemp = slots[0].value();
        }
        if (n >= 2 && slots[1].value() != kInvalidValue) {
            current.pressurePa = slots[1].value();
        }
    }

    if (!current.hasHumidity() && backupBaroTemp != kInvalidValue) {
        current.temperatureCentiC = backupBaroTemp;
    }

    if (!current.isValid()) {
        return false;
    }

    latest_ = current;
    pushHistory(current);
    return true;
}

void WeatherStation::clearHistory() noexcept {
    head_ = 0;
    count_ = 0;
    latest_ = WeatherSample{};
}

bool WeatherStation::historyAt(size_t ageIndex, WeatherSample& out) const noexcept {
    if (ageIndex >= count_) {
        return false;
    }

    //  head_ points to the next write slot; (head_ - 1) is the newest entry.
    const size_t offsetFromNewest = ageIndex + 1U;
    const size_t index = (head_ + kHistoryCapacity - offsetFromNewest) % kHistoryCapacity;
    out = history_[index];
    return true;
}

ChannelStats WeatherStation::temperatureStats() const noexcept { return computeStats(Channel::Temperature); }

ChannelStats WeatherStation::humidityStats() const noexcept { return computeStats(Channel::Humidity); }

ChannelStats WeatherStation::pressureStats() const noexcept { return computeStats(Channel::Pressure); }

int32_t WeatherStation::pressureTrendPa() const noexcept {
    int32_t newestPressure = kInvalidValue;
    int32_t oldestPressure = kInvalidValue;

    for (size_t age = 0; age < count_; ++age) {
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

int32_t WeatherStation::extractChannel(const WeatherSample& sample, Channel channel) noexcept {
    switch (channel) {
        case Channel::Temperature:
            return sample.temperatureCentiC;
        case Channel::Humidity:
            return sample.humidityCentiPct;
        case Channel::Pressure:
            return sample.pressurePa;
    }
    return kInvalidValue;
}

ChannelStats WeatherStation::computeStats(Channel channel) const noexcept {
    ChannelStats stats{};
    int32_t sum = 0;

    for (size_t age = 0; age < count_; ++age) {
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

void WeatherStation::pushHistory(const WeatherSample& sample) noexcept {
    history_[head_] = sample;
    head_ = (head_ + 1U) % kHistoryCapacity;
    if (count_ < kHistoryCapacity) {
        ++count_;
    }
}

}  // namespace pb