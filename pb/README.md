# pb – C++ library for sensors and measurement buffers

Project for the Object-Oriented Programming course. Author: PB (namespace `pb`).

The library is meant for embedded use (ATmega328PB / ATmega328) and also compiles on a PC for unit tests and examples.
It models the sensor buses/groups of the PiSzNo weather station and stores measurements in a compile-time ring buffer.

TODO: 1–2 sentences about possible uses outside this project.

## Classes

Implemented: `Measurement<T>`, `RingBuffer<T, N>`, the bus interfaces, `Sensor`, `I2c` and `OneWire`.
In progress: `WeatherStation` (header only, not built yet).

| Class | Role |
|---|---|
| `Sensor` | Abstract base class of all sensor drivers: `init()`, `read()`, `readings()` (polymorphic access to results), `name()` |
| `I2c` | Driver of the BMP280 barometer on I2C: atmospheric pressure in Pa (32-bit integer compensation from the datasheet) |
| `OneWire` | Driver of the DS18B20 thermometer (1-Wire, CRC8) and the DHT11 sensor (single pin, pulse widths); values ×100 |
| `I2cBus`, `OneWireBus`, `DigitalPin` | Interfaces to the hardware; the microcontroller implements them, PC tests use mock buses |
| `Measurement<T>` | One measurement value with optional timestamp; sensors use `Measurement<int32_t>` (×100) |
| `RingBuffer<T, N>` | Ring buffer with size known at compile time; a full buffer overwrites the oldest element |
| `WeatherStation` | Combines a 1-Wire and an I2C sensor, keeps a history of samples and computes min, max, average and the pressure trend |

Class diagram: `docs/class_diagram.puml`.

## Design rules

- All classes live in `namespace pb`.
- Classes never print or read from standard input; output is done only in `examples/main.cpp`.
- No exceptions and no STL on the microcontroller; setters return `bool`.
- No microcontroller-specific headers inside the core library logic; hardware access is isolated so it can be tested on PC.
- Doxygen comments only in `.hpp` files.
- The firmware does not use the Arduino core, so it must define empty `operator delete(void*)` and
  `operator delete(void*, unsigned int)` (needed by the virtual destructors; there is no heap).

## Building

- **On a PC** (from the repository root; needs CMake and a C++17 compiler):

  ```
  cmake -S . -B build
  cmake --build build
  ```

  All checks in one step (Debug and Release tests, sanitizers, AVR build; needs `avr-gcc` for the last one):

  ```
  bash pb/verify.sh
  ```
- **On the microcontroller:** the firmware in `firmware/` uses the library through
  `lib_deps = symlink://../pb` in its `platformio.ini`.

## Usage example

TODO: short example, see `examples/main.cpp`.

## Tests

From the repository root, after building:

```
cd build && ctest
```

Tests use plain `assert` and mock buses from `tests/mock_buses.hpp`.

## Report

TODO: link to the PDF report in `docs/`.