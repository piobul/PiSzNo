# Design decisions (decyzje projektowe)

Last update: 2026-12-03. Move an item to "Decided" when the team agrees.

## Decided

- One repository for the whole system. Folders: `pb/`, `firmware/`, `network/`, `labview/`, `hardware/`,
  `design-lab/`, `docs/`.
- Weekly Design Lab programs stay in `design-lab/week-N/`; the final firmware is in `firmware/`.
- Firmware is built with PlatformIO, opened from the `firmware/` folder.
- The firmware uses `pb` through `lib_deps = symlink://../pb` (tested on Windows).
- PC code (`pb`, server, client) is built with CMake, which generates Makefiles (root `CMakeLists.txt` still
  to cover `network/`). The Object-Oriented Programming instructor accepts either CMake or Make.
- `Measurement` in `pb` is a template (`Measurement<T>`).
- The project uses C++17. On the AVR toolchain it needs `build_unflags = -std=gnu++11` and
  `build_flags = -std=gnu++17` in `platformio.ini` (tested on a test project).
- The Object-Oriented Programming part (`pb/`) is a separate project for the microcontroller and PC tests/examples;
  `network/` (server and console client) does not depend on `pb`.
- `pb` sensor hierarchy (after OOP instructor feedback): `Sensors` base class with `I2c` (`BMP280`) and `OneWire`
  (`DS18B20` and `DHT11` as single-wire/1-pin sensors on separate GPIO pins) subclasses handling individual sensors
  internally (no separate `TemperatureSensor` / `PressureSensor` classes and no `TlvFrame` in `pb`).
- Server is written in C++ and runs on Linux (Ubuntu VM with USB-UART passthrough).
- Board and server communicate over UART using easy-to-parse text lines (based on `design-lab/week-3`), not TLV.
  The Ethernet (RJ45) module is dropped.
- The Linux server parses incoming UART lines and packages measurements into binary TLV frames (`network/`) for
  Network Programming clients.
- LabVIEW is a universal TCP client of the server (using TLV frames). It can run both on the client computer
  (via server IP / multicast discovery) and on the server computer (`127.0.0.1`), and covers visualization for
  both Computer Measurement Systems and Design Lab.
- Idea for LabVIEW: send configuration commands automatically (for example measurement interval).
- `monitor_port` in `platformio.ini` is set by hand for now; automatic selection is a later goal.
- Instructors (as reported by PB): a shared project is accepted by Object-Oriented Programming while that part
  is done by one person, and by Network Programming for a team of three.
- Hardware/peripherals baseline (breadboard prototype on `ATmega328PB Xplained Mini`): `DHT11` (air temperature & humidity),
  `DS18B20` (1-Wire temperature probe), `BMP280` (I2C atmospheric pressure only; internal temperature used only for compensation),
  `LCD 16x2 HD44780`, `SD card` via SPI/FatFs, `SW0` button, plus supporting discrete parts (LCD contrast pot, pull-ups, 3.3 V / I2C level check).
- KiCad schematic and PCB (`hardware/kicad/`) are a separate Design Lab deliverable (not physically fabricated) and do not have to match the breadboard module list 1:1.
- Sensor numeric type: `Measurement<int32_t>` using fixed-point ×100 (avoids AVR FPU overhead and matches TLV `i32`).
- Timestamp source: Linux server Unix time (`time(nullptr)`) assigned on UART line receipt (no RTC on board).
- UART text line format: extends `design-lab/week-3` with `BMP280: <press> hPa` (`[YYYY-MM-DD HH:MM:SS] DHT11: ... | Sonda: ... | BMP280: ... hPa`).
- TCP communication model: strict Request–Response (pull) initiated by clients (`MEASURE_GET`, `HISTORY_GET`, `CONFIG_GET`, `CONFIG_SET`), one TLV reply frame per request.
- History retention for LabVIEW charts: server keeps a ring buffer in `SharedState` (`mmap`) plus optional CSV file persistence across server restarts.
- Shared server configuration: `MEASURE_INTERVAL_MS`, `TEMP_MAX_X100`, `TEMP_MIN_X100`, `PRESS_MIN_X100`, `HUM_MAX_X100` (see `docs/protocol.md`).

## To be decided later

| Topic | Note |
|---|---|
| Automatic serial port | later; options: no `monitor_port`, per-user file, USB identifiers |

## Questions still open

- **Network Programming:** confirm the exact deadlines on UPEL (outline and final submission; the final one
  is remembered as about 22 January 2027).

## If the TLV format changes, update

`network/` TLV module, server, console client, LabVIEW parser, `docs/protocol.md`,
Network Programming documentation.