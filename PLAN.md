# PiSzNo – project plan

Update the checkboxes as work is done.

Deadlines: Network Programming outline on UPEL by 18 December 2026, final submission on UPEL by 28 January 2027
(from the 2026 grading rules). TODO: dates for Computer Measurement Systems and Object-Oriented Programming.

## Phase 0 – decisions and foundation

- [x] Repository restructured (`firmware/`, `pb/`, `network/`, `labview/`, `hardware/`, `design-lab/`, `docs/`)
- [x] New root README and `pb/README.md`
- [x] PlatformIO firmware builds the library from `../pb` (tested on Windows)
- [x] Decision: board talks to the server over UART (no Ethernet module)
- [x] `docs/decyzje_projektowe.md` and `docs/protocol.md` added to the repo
- [x] Root `.gitignore` cleaned up
- [x] Instructors consulted: shared project accepted by Object-Oriented Programming (while that part is done by
  one person) and by Network Programming (team of three)
- [x] Decision: UART carries parseable text lines (like `design-lab/week-3`), not TLV; the Linux server converts measurements to TLV frames for `network/`
- [x] Decision: `TlvFrame` moves out of `pb` into `network/`; `pb` is only for firmware and OOP tests/examples (not a dependency of server/client)
- [x] Decision: `pb` sensor hierarchy uses `Sensor` as base class with `I2c` (`BMP280`) and `OneWire` (`DS18B20`, `DHT11` on separate pins) subclasses holding individual sensor (instead of `TemperatureSensor`/`PressureSensor` classes)
- [x] Decision: LabVIEW is a universal TCP client of the server (can run on the client PC or on the server PC) and covers visualization for both Computer Measurement Systems and Design Lab
- [x] Fill `pb/library.json`
- [x] Decision: `Measurement` is a template (`Measurement<T>`)
- [x] Decision: final sensor set is `DHT11` (air temperature + humidity), `DS18B20` (1-Wire probe temperature), and `BMP280` (I2C pressure; internal temp used only for compensation)
- [x] Decision: `Measurement<int32_t>` fixed-point ×100 (for example `2137` = `21.37` °C, `101325` = `1013.25` hPa)
- [x] C++17 works on the AVR toolchain with `-std=gnu++17` (tested on a test project)
- [x] Decision: CMake generating Makefiles; the instructor accepts either CMake or Make
- [x] Decision: shared server configuration (`MEASURE_INTERVAL_MS` and alarm thresholds) + server-side history ring buffer + optional CSV persistence + Unix timestamp from Linux server
- [x] Decision: TCP uses Request–Response (pull) model (`MEASURE_GET`, `HISTORY_GET`, `CONFIG_GET`, `CONFIG_SET`), not server push
- [x] Decision: UART text format extends `design-lab/week-3` line with `BMP280: <press> hPa`

## Phase 1 – `pb` library (Object-Oriented Programming)

Work happens on the branch `JPO_pb_library`; merge it into `main` when the classes are ready.
Decisions for this phase are in `docs/decyzje_projektowe.md` (section "`pb` library").

- [x] Skeleton: `CMakeLists.txt`, `.clang-format` check, `examples/main.cpp`
- [x] `Measurement<T>` (constructors, comparison operators, `test_measurement.cpp`)
  - [ ] Remove the blank line between the Doxygen block and `template`
- [x] `RingBuffer<T, N>` with tests (`push` returns `false` on overwrite, checked `get()`, conditional wrap)
- [x] Hardware interfaces `I2cBus`, `OneWireBus`, `DigitalPin` (`bus.hpp`) with mock buses in
  `pb/tests/mock_buses.hpp`
  - [ ] Ask the instructor whether pure interfaces need two constructors; describe it in the report
- [x] `Sensor` abstract base class (`init`, `read`, `readings`, `name`), tested with `DummySensor`
- [x] `pb/verify.sh`: Debug and Release tests, sanitizers and an AVR build in one step
  - [ ] Make the AVR build in `verify.sh` really use `I2c`, `OneWire` and `WeatherStation`: the linker drops
    unused code, so the reported size says nothing about them now
- [ ] Fix the AVR link error in the firmware: the empty `operator delete(void*)` and
  `operator delete(void*, unsigned int)` exist only in `verify.sh`; add them to `firmware/` and build it with a `pb`
  class that has a vtable
- [x] `I2c` subclass (BMP280, pressure in Pa) with tests on `MockI2cBus` (test vector confirmed by an independent
  calculation)
  - [ ] `readBmp280Pressure`: treat the raw value `0x80000` as "no measurement yet" and return `false`; return
    `false` (not pressure 0) when the compensation hits `var1 == 0`
  - [ ] Add tests for a bus error inside `read()`, the `0x80000` case and `readings()` before the first `read()`
  - [ ] Doxygen of the constructor with an address: "0x76 or 0x77"
- [x] `OneWire` subclass (DS18B20 and DHT11) with tests on `MockOneWireBus` and `MockDigitalPin`
  - [ ] Decide the layout of `readings()`: now two slots (temperature, humidity), but the UART line needs both
    temperatures, so three slots (DS18B20 temperature, DHT11 temperature, DHT11 humidity) are proposed; update code,
    tests and Doxygen
  - [ ] DS18B20 conversion wait: `kMaxConversionPolls = 1000` is about 0.5-0.6 s of byte reads, shorter than the
    750 ms maximum conversion time at 12 bits; raise the limit (for example to 2000) or use a time-based timeout
  - [ ] Document that the DHT11 needs at least 1 s between reads and that the firmware must run the pulse timing
    with interrupts disabled
- [ ] `WeatherStation`: the header `weather_station.hpp` exists, but there is no `.cpp`, it is not built and not tested
  - [ ] Write `src/weather_station.cpp` and add it to the `pb` library in `pb/CMakeLists.txt`
  - [ ] Store the history in `RingBuffer<WeatherSample, kHistoryCapacity>` instead of its own array, `head_` and
    `count_` (decided earlier; also shows the template with a user type)
  - [ ] The Doxygen says the barometer gives a backup temperature, but `I2c` returns only pressure: remove the
    sentence or expose the temperature
  - [ ] One shared constant for the invalid-value marker (now three copies: `OneWire`, `WeatherSample`,
    `WeatherStation`)
  - [ ] Write `pb/tests/test_weather_station.cpp`: fallback, statistics, pressure trend, history order
  - [ ] Fix the typos `sensory only` and `calid`
- [x] A second constructor in every class (`I2c`, `OneWire`, `WeatherStation`, `Sensor`, `RingBuffer`)
- [ ] Unit tests on PC (all classes except `WeatherStation` are covered; `#undef NDEBUG` and the `foreach` in CMake
  are done)
- [ ] Doxygen comments in headers, lines up to 120 characters
  - [ ] Fix the remaining typos: `ocured` (`bus.hpp:106`, should be `occurred`), `forumlas` and `kDefaultAdress`
    (`i2c.hpp`), `drivber` (`one_wire.hpp:25`)
- [x] Class diagram matches the code (`pb/docs/class_diagram.puml`, updated 2026-12-14; check it again after
  `WeatherStation` changes)
- [x] Update `pb/README.md` (class table, build and test commands)
- [ ] Extend `examples/main.cpp` to show the sensors and `WeatherStation` (with simple fake buses)
- [ ] Library runs on the microcontroller (live demo or recording)
- [ ] Report (PDF, two minutes to read)

## Phase 2 – firmware

- [x] Add the C++17 flags to `firmware/platformio.ini`
- [ ] Migrate working `design-lab/week-3` modules (DHT11, DS18B20, HD44780 LCD 16x2, SD card/FatFs, SW0 button, Timer0) into `firmware/`
- [ ] Integrate `pb` classes (`Sensor`, `I2c`, `OneWire`, `RingBuffer`, `Measurement`, `WeatherStation`)
- [ ] Add `BMP280` (I2C) pressure/temperature sensor driver
- [ ] Send parseable text measurement lines over UART (for the Linux server)

## Phase 3 – server (Network Programming)

- [ ] Outline (1 page A4) uploaded to UPEL by 18 December 2026 and approved
- [ ] Shared TLV frame module in `network/` (encode, decode, length/validation)
- [ ] Daemon skeleton (background process, PID file, syslog)
- [ ] Read UART text lines, parse measurements, stamp with Unix time and store in shared history (ring buffer + optional CSV)
- [ ] Shared data (`latest`, `history`, `config`) with synchronised access (`mmap` + `PTHREAD_PROCESS_SHARED` mutex)
- [ ] Concurrent TCP server (Request–Response, child processes `fork()`, signals, timeouts)
- [ ] Multicast discovery
- [ ] Name resolution with `getaddrinfo`
- [ ] Documentation (1–2 pages A4, contribution of each person)

## Phase 4 – console client

- [ ] Find the server by multicast (or direct address)
- [ ] Show current measurements (using `network/` TLV module)
- [ ] Change the shared configuration

## Phase 5 – LabVIEW panel (Computer Measurement Systems + Design Lab visualization)

- [ ] Universal TCP connection to the server (works on server PC via `127.0.0.1` and on client PC via multicast/IP), TLV Request–Response parsing
- [ ] Load initial chart history via `HISTORY_GET`, then poll `MEASURE_GET` and plot temperature, humidity and pressure (`DHT11`, `DS18B20`, `BMP280`)
- [ ] Automatic configuration commands (for example measurement interval)
- [ ] User manual (`.pdf` or `.docx`)

## Phase 6 – hardware (breadboard + KiCad)

- [ ] Breadboard wiring & passive components (LCD contrast potentiometer, backlight resistor, 1-Wire/DHT11 pull-ups, BMP280 3.3 V / I2C level check, SD pull-ups/decoupling)
- [x] Initial KiCad schematics and PCB layouts (`hardware/kicad/Week 3`, `Week 4`)
- [ ] Finalize KiCad schematic and PCB layout for Design Lab submission (separate non-fabricated deliverable)

## Phase 7 – handover

- [ ] Repository without executables and build output
- [ ] Instructors have access to the repository
- [ ] Documentation of each course submitted