#undef NDEBUG
#include <assert.h>
#include <stddef.h>
#include <stdint.h>

#include "mock_buses.hpp"
#include "pb/i2c.hpp"
#include "pb/one_wire.hpp"
#include "pb/weather_station.hpp"

namespace {

class FakeSensor : public pb::Sensor {
   public:
    explicit FakeSensor(const char* sensorName) noexcept : Sensor(sensorName) {}

    bool init() override { return initOk_; }
    bool read() override { return readOk_; }

    size_t readings(pb::Measurement<int32_t>* out, size_t capacity) const override {
        if (out == nullptr || capacity == 0) {
            return 0;
        }
        out[0] = pb::Measurement<int32_t>(slot0_);
        if (capacity < 2) {
            return 1;
        }
        out[1] = pb::Measurement<int32_t>(slot1_);
        return 2;
    }

    void setInitOk(bool ok) noexcept { initOk_ = ok; }
    void setReadOk(bool ok) noexcept { readOk_ = ok; }
    void setSlots(int32_t s0, int32_t s1) noexcept {
        slot0_ = s0;
        slot1_ = s1;
    }

   private:
    bool initOk_ = true;
    bool readOk_ = true;
    int32_t slot0_ = pb::WeatherStation::kInvalidValue;
    int32_t slot1_ = pb::WeatherStation::kInvalidValue;
};

void testFusionPriorityAndBarometerTempFallback() {
    FakeSensor oneWire("OneWire");
    FakeSensor baro("BMP280");

    pb::WeatherStation station(oneWire, baro);
    assert(station.init());
    assert(station.historyCount() == 0);
    assert(!station.latest().isValid());

    // 1) Both sensors valid -> OneWire temp wins (2350), humidity from OneWire (5600), pressure from Baro (101325)
    oneWire.setSlots(2350, 5600);
    baro.setSlots(2410, 101325);
    assert(station.sample());
    assert(station.historyCount() == 1);
    assert(station.latest().temperatureCentiC == 2350);
    assert(station.latest().humidityCentiPct == 5600);
    assert(station.latest().pressurePa == 101325);

    // 2) OneWire fails completely -> fallback to Baro temperature (2280), humidity becomes kInvalidValue
    oneWire.setReadOk(false);
    baro.setSlots(2280, 101400);
    assert(station.sample());
    assert(station.historyCount() == 2);
    assert(station.latest().temperatureCentiC == 2280);
    assert(!station.latest().hasHumidity());
    assert(station.latest().pressurePa == 101400);

    // 3) Both sensors fail -> sample() returns false and history count remains 2
    baro.setReadOk(false);
    assert(!station.sample());
    assert(station.historyCount() == 2);
}

void testRingBufferWrapAroundAndStats() {
    FakeSensor oneWire("OneWire");
    FakeSensor baro("BMP280");
    pb::WeatherStation station(oneWire, baro);
    assert(station.init());

    // Push 20 samples into a 16-slot ring buffer (oldest 4 samples 0..3 must be overwritten)
    for (int32_t i = 0; i < 20; ++i) {
        const int32_t temp = 2000 + i * 10;  // 2000 .. 2190 (kept: 2040 .. 2190)
        // Make humidity invalid every 4th sample to test partial-channel averaging
        const int32_t hum = (i % 4 == 0) ? pb::WeatherStation::kInvalidValue : (5000 + i * 10);
        const int32_t press = 100000 + i * 50;  // kept: 100200 .. 100950
        oneWire.setSlots(temp, hum);
        baro.setSlots(temp, press);
        assert(station.sample());
    }

    assert(station.historyCount() == pb::WeatherStation::kHistoryCapacity);

    // Check ordering: age 0 = newest (i = 19), age 15 = oldest retained (i = 4)
    pb::WeatherSample newest{};
    pb::WeatherSample oldest{};
    assert(station.historyAt(0, newest));
    assert(station.historyAt(15, oldest));
    assert(!station.historyAt(16, oldest));
    assert(newest.temperatureCentiC == 2190);
    assert(oldest.temperatureCentiC == 2040);

    // Temperature stats over 2040..2190 (16 samples): min=2040, max=2190, avg=2115
    const pb::ChannelStats tStats = station.temperatureStats();
    assert(tStats.isValid());
    assert(tStats.validCount == 16);
    assert(tStats.min == 2040);
    assert(tStats.max == 2190);
    assert(tStats.avg == 2115);

    // Humidity stats: i = 4, 8, 12, 16 were kInvalidValue -> 12 valid samples
    const pb::ChannelStats hStats = station.humidityStats();
    assert(hStats.isValid());
    assert(hStats.validCount == 12);
    assert(hStats.min == 5050);  // i = 5
    assert(hStats.max == 5190);  // i = 19

    // Pressure trend: newest (100950) - oldest (100200) = +750 Pa
    assert(station.pressureTrendPa() == 750);
}

void testIntegrationWithRealOneWireAndI2cDrivers() {
    pb::test::MockOneWireBus owBus;
    owBus.setPresent(true);
    pb::OneWire oneWire(owBus);

    pb::test::MockI2cBus i2cBus;
    pb::I2c bmp280(i2cBus);

    pb::WeatherStation station(oneWire, bmp280);
    // OneWire initializes cleanly even if MockI2cBus has default chip ID 0x00
    assert(station.init());

    // Prepare DS18B20 scratchpad for +24.50 C (0x0188 = 392 -> 392 * 100 / 16 = 2450)
    uint8_t rx[10]{};
    rx[0] = 0x01;
    const uint16_t rawTemp = 0x0188;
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
    assert(station.latest().temperatureCentiC == 2450);
    assert(!station.latest().hasHumidity());
}

}  // namespace

int main() {
    testFusionPriorityAndBarometerTempFallback();
    testRingBufferWrapAroundAndStats();
    testIntegrationWithRealOneWireAndI2cDrivers();
    return 0;
}