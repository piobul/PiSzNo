#undef NDEBUG

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "pb/sensors.hpp"

namespace {

class DummySensor : public pb::Sensors {
   public:
    DummySensor() : pb::Sensors("Dummy") {}
    DummySensor(const char* customName, int32_t initialValue) : pb::Sensors(customName), value_(initialValue) {}

    bool init() override {
        initialized_ = true;
        return true;
    }

    bool read() override {
        if (!initialized_) {
            return false;
        }
        value_ += 100;
        hasReading_ = true;
        return true;
    }

    size_t readings(pb::Measurement<int32_t>* out, size_t capacity) const override {
        if (!hasReading_ || out == nullptr || capacity == 0) {
            return 0;
        }
        out[0] = pb::Measurement<int32_t>(value_);
        return 1;
    }

   private:
    int32_t value_ = 2000;
    bool initialized_ = false;
    bool hasReading_ = false;
};

void testPolymorphicSensorInterface() {
    DummySensor concrete("TestProbe", 2100);
    pb::Sensors* sensor = &concrete;

    assert(strcmp(sensor->name(), "TestProbe") == 0);

    pb::Measurement<int32_t> buffer[2];
    assert(!sensor->read());
    assert(sensor->readings(buffer, 2) == 0);

    assert(sensor->init());
    assert(sensor->read());
    assert(sensor->readings(buffer, 2) == 1);
    assert(buffer[0].value() == 2200);
    assert(sensor->readings(buffer, 0) == 0);
}

}  // namespace

int main() {
    testPolymorphicSensorInterface();
    return 0;
}