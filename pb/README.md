# pb – C++ library for sensors and measurement buffers

Project for the Object-Oriented Programming course. Author: PB (namespace `pb`).

The library is meant for embedded use (ATmega328PB / ATmega328) and also compiles on a PC for unit tests and examples.
It models the sensor buses/groups of the PiSzNo weather station and stores measurements in a compile-time ring buffer.

TODO: 1–2 sentences about possible uses outside this project.

## Classes

Implemented: `Measurement<T>`, `RingBuffer<T, N>`, the bus interfaces and `Sensors`. Planned: `I2c`, `OneWire`,
`WeatherStation`.

| Class | Role |
|---|---|
| `Sensors` | Abstract base class for sensor groups: `init()`, `read()`, `readings()` (polymorphic access to results), `name()` |
| `I2c` | Subclass handling I2C sensors (`BMP280` atmospheric pressure, fixed-point ×100) |
| `OneWire` | Subclass handling 1-Wire / single-pin sensors (`DS18B20` and `DHT11` on separate pins, fixed-point ×100) |
| `I2cBus`, `OneWireBus`, `DigitalPin` | Interfaces to the hardware; the microcontroller implements them, PC tests use mock buses |
| `Measurement<T>` | One measurement value with optional timestamp; sensors use `Measurement<int32_t>` (×100) |
| `RingBuffer<T, N>` | Ring buffer with size known at compile time; a full buffer overwrites the oldest element |
| `WeatherStation` | Collects `Sensors` instances and holds the measurement buffer |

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