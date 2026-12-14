#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

CXXFLAGS=(-std=c++17 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wnon-virtual-dtor -Woverloaded-virtual)
SRC_FILES=(pb/src/*.cpp)

echo "=== [1/4] CMake Debug + CTest ==="
cmake -S . -B /tmp/pb_debug -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/pb_debug
ctest --test-dir /tmp/pb_debug --output-on-failure

echo "=== [2/4] CMake Release + CTest ==="
cmake -S . -B /tmp/pb_release -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/pb_release
ctest --test-dir /tmp/pb_release --output-on-failure

echo "=== [3/4] Address + UndefinedBehavior Sanitizers ==="
mkdir -p /tmp/pb_san
for test_file in pb/tests/test_*.cpp; do
    bin_name="/tmp/pb_san/$(basename "${test_file%.cpp}")"
    g++ "${CXXFLAGS[@]}" -fsanitize=address,undefined -Ipb/include -Ipb/tests \
        "${SRC_FILES[@]}" "$test_file" -o "$bin_name"
    "$bin_name"
done

echo "=== [4/4] AVR (atmega328p) build + size ==="
cat << 'EOF' > /tmp/pb_avr_check.cpp
#include <stddef.h>
#include <stdint.h>

#include "pb/bus.hpp"
#include "pb/measurement.hpp"
#include "pb/ring_buffer.hpp"
#include "pb/sensor.hpp"

void operator delete(void*) noexcept {}
void operator delete(void*, size_t) noexcept {}

class AvrProbe : public pb::Sensor {
  public:
    AvrProbe() : pb::Sensor("AvrProbe") {}
    bool init() override { return true; }
    bool read() override {
        history_.push(pb::Measurement<int32_t>(2137));
        return true;
    }
    size_t readings(pb::Measurement<int32_t>* out, size_t capacity) const override {
        if (out == nullptr || capacity == 0 || history_.empty()) {
            return 0;
        }
        return history_.get(history_.size() - 1, out[0]) ? 1 : 0;
    }

  private:
    pb::RingBuffer<pb::Measurement<int32_t>, 4> history_;
};

int main() {
    AvrProbe probe;
    pb::Sensor* s = &probe;
    s->init();
    s->read();
    pb::Measurement<int32_t> m;
    s->readings(&m, 1);
    return (m.value() == 2137) ? 0 : 1;
}
EOF

avr-g++ -mmcu=atmega328p -std=gnu++17 -Os -Wall -Wextra -Wpedantic -fno-exceptions -fno-rtti \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -Ipb/include "${SRC_FILES[@]}" /tmp/pb_avr_check.cpp -o /tmp/pb_avr_check.elf
avr-size --format=avr --mcu=atmega328p /tmp/pb_avr_check.elf

echo "=== ALL CHECKS PASSED ==="