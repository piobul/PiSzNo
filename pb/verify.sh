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
#include "pb/i2c.hpp"
#include "pb/one_wire.hpp"
#include "pb/weather_station.hpp"

void operator delete(void*) noexcept {}
void operator delete(void*, size_t) noexcept {}

class DummyI2c : public pb::I2cBus {
  public:
    bool writeRegister(uint8_t, uint8_t, uint8_t) override { return true; }
    bool readRegisters(uint8_t, uint8_t, uint8_t*, size_t) override { return false; }
};

class DummyOneWire : public pb::OneWireBus {
  public:
    bool reset() override { return true; }
    void writeByte(uint8_t) override {}
    uint8_t readByte() override { return 0xFF; }
};

int main() {
    DummyI2c i2cBus;
    DummyOneWire owBus;
    pb::I2c bmp(i2cBus);
    pb::OneWire ow(owBus);
    pb::WeatherStation station(ow, bmp);
    station.init();
    station.sample();
    char stream[pb::WeatherStation::kFixedStreamBufferSize]{};
    station.formatFixedStream(stream, sizeof(stream));
    return (stream[0] != '\0') ? 0 : 1;
}
EOF

avr-g++ -mmcu=atmega328p -std=gnu++17 -Os -Wall -Wextra -Wpedantic -fno-exceptions -fno-rtti \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -Ipb/include "${SRC_FILES[@]}" /tmp/pb_avr_check.cpp -o /tmp/pb_avr_check.elf
avr-size --format=avr --mcu=atmega328p /tmp/pb_avr_check.elf

echo "=== ALL CHECKS PASSED ==="