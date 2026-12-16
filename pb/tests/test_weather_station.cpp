#undef NDEBUG
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "mock_buses.hpp"
#include "pb/i2c.hpp"
#include "pb/one_wire.hpp"
#include "pb/weather_station.hpp"

namespace {

class FakeOneWireSensor : public pb::Sensor {
   public:
    FakeOneWireSensor() noexcept : Sensor("OneWire") {}

    bool init() override { return initOk_; }
    bool read() override { return readOk_; }

    size_t readings(pb::Measurement<int32_t>* out, size_t capacity) const override {
        if (out == nullptr || capacity == 0) {
            return 0;
        }
        out[0] = pb::Measurement<int32_t>(dsTemp_);
        if (capacity == 1) {
            return 1;
        }
        out[1] = pb::Measurement<int32_t>(dhtTemp_);
        if (capacity == 2) {
            return 2;
        }
        out[2] = pb::Measurement<int32_t>(humidity_);
        return 3;
    }

    void setReadOk(bool ok) noexcept { readOk_ = ok; }
    void setSlots(int32_t dsTemp, int32_t dhtTemp, int32_t humidity) noexcept {
        dsTemp_ = dsTemp;
        dhtTemp_ = dhtTemp;
        humidity_ = humidity;
    }

   private:
    bool initOk_ = true;
    bool readOk_ = true;
    int32_t dsTemp_ = pb::kInvalidValue;
    int32_t dhtTemp_ = pb::kInvalidValue;
    int32_t humidity_ = pb::kInvalidValue;
};

class FakeBarometerSensor : public pb::Sensor {
   public:
    FakeBarometerSensor() noexcept : Sensor("BMP280") {}

    bool init() override { return initOk_; }
    bool read() override { return readOk_; }

    size_t readings(pb::Measurement<int32_t>* out, size_t capacity) const override {
        if (out == nullptr || capacity == 0) {
            return 0;
        }
        out[0] = pb::Measurement<int32_t>(pressurePa_);
        return 1;
    }

    void setReadOk(bool ok) noexcept { readOk_ = ok; }
    void setPressure(int32_t pressurePa) noexcept { pressurePa_ = pressurePa; }

   private:
    bool initOk_ = true;
    bool readOk_ = true;
    int32_t pressurePa_ = pb::kInvalidValue;
};

void testThreeSlotFusionFallbackAndFixedStream() {
    FakeOneWireSensor oneWire;
    FakeBarometerSensor baro;

    pb::WeatherStation station(oneWire, baro);
    assert(station.init());
    assert(station.historyCount() == 0);
    assert(!station.latest().isValid());

    // 1) All channels valid: DS18B20 = 26.05 C, DHT11 = 24.80 C / 55.00 %RH, BMP280 = 1113.06 hPa
    oneWire.setSlots(2605, 2480, 5500);
    baro.setPressure(111306);
    assert(station.sample());
    assert(station.historyCount() == 1);
    assert(station.latest().ds18b20TempCentiC == 2605);
    assert(station.latest().dht11TempCentiC == 2480);
    assert(station.latest().primaryTemperatureCentiC() == 2605);
    assert(station.latest().humidityCentiPct == 5500);
    assert(station.latest().pressurePa == 111306);

    char stream[pb::WeatherStation::kFixedStreamBufferSize]{};
    assert(station.formatFixedStream(stream, sizeof(stream)));
    assert(strcmp(stream, "26055500111306") == 0);

    // 2) DS18B20 fails -> primary temperature falls back to DHT11 (2280)
    oneWire.setSlots(pb::kInvalidValue, 2280, 6100);
    baro.setPressure(101400);
    assert(station.sample());
    assert(station.historyCount() == 2);
    assert(!station.latest().hasDs18b20Temperature());
    assert(station.latest().primaryTemperatureCentiC() == 2280);
    assert(station.formatFixedStream(stream, sizeof(stream)));
    assert(strcmp(stream, "22806100101400") == 0);

    // 3) OneWire fails completely -> only pressure remains valid, temp & humidity formatted as '-'
    oneWire.setReadOk(false);
    baro.setPressure(99850);
    assert(station.sample());
    assert(station.historyCount() == 3);
    assert(!station.latest().hasTemperature());
    assert(!station.latest().hasHumidity());
    assert(station.latest().pressurePa == 99850);
    assert(station.formatFixedStream(stream, sizeof(stream)));
    assert(strcmp(stream, "--------099850") == 0);

    // 4) Both fail -> sample() returns false and history count remains 3
    baro.setReadOk(false);
    assert(!station.sample());
    assert(station.historyCount() == 3);
}

void testRingBufferWrapAroundAndStats() {
    FakeOneWireSensor oneWire;
    FakeBarometerSensor baro;
    pb::WeatherStation station(oneWire, baro);
    assert(station.init());

    // Push 20 samples into 16-slot RingBuffer (oldest 4 samples 0..3 must be overwritten)
    for (int32_t i = 0; i < 20; ++i) {
        const int32_t temp = 2000 + i * 10;  // 2000 .. 2190 (kept: 2040 .. 2190)
        const int32_t hum = (i % 4 == 0) ? pb::kInvalidValue : (5000 + i * 10);
        const int32_t press = 100000 + i * 50;  // kept: 100200 .. 100950
        oneWire.setSlots(temp, temp, hum);
        baro.setPressure(press);
        assert(station.sample());
    }

    assert(station.historyCount() == pb::WeatherStation::kHistoryCapacity);

    pb::WeatherSample newest{};
    pb::WeatherSample oldest{};
    assert(station.historyAt(0, newest));
    assert(station.historyAt(15, oldest));
    assert(!station.historyAt(16, oldest));
    assert(newest.primaryTemperatureCentiC() == 2190);
    assert(oldest.primaryTemperatureCentiC() == 2040);

    const pb::ChannelStats tStats = station.temperatureStats();
    assert(tStats.isValid());
    assert(tStats.validCount == 16);
    assert(tStats.min == 2040);
    assert(tStats.max == 2190);
    assert(tStats.avg == 2115);

    const pb::ChannelStats hStats = station.humidityStats();
    assert(hStats.isValid());
    assert(hStats.validCount == 12);
    assert(hStats.min == 5050);
    assert(hStats.max == 5190);

    assert(station.pressureTrendPa() == 750);
}

void testIntegrationWithRealOneWireAndI2cDrivers() {
    pb::test::MockOneWireBus owBus;
    owBus.setPresent(true);
    pb::OneWire oneWire(owBus);

    pb::test::MockI2cBus i2cBus;
    pb::I2c bmp280(i2cBus);

    pb::WeatherStation station(oneWire, bmp280);
    assert(station.init());

    uint8_t rx[10]{};
    rx[0] = 0x01;
    const uint16_t rawTemp = 0x0188;  // +24.50 C
    rx[1] = static_cast<uint8_t>(rawTemp & 0xFFU);
    rx[2] = static_cast<uint8_t>((rawTemp >> 8U) & 0xFFU);
    rx[3] = 0x4B;
    rx[4] = 0x46;
    rx[5] = 0x7F;
    rx[6] = 0xFF;
    rx[7] = 0x0C;
    rx[8] = 0x10;
    rx[9] = pb::OneWire::crc8Dallas(&rx[1], 8);
    owBus.setReadData(rx, sizeof(rx));

    assert(station.sample());
    assert(station.latest().ds18b20TempCentiC == 2450);
    assert(!station.latest().hasHumidity());
}

}  // namespace

int main() {
    testThreeSlotFusionFallbackAndFixedStream();
    testRingBufferWrapAroundAndStats();
    testIntegrationWithRealOneWireAndI2cDrivers();
    return 0;
}