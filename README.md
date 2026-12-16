# PiSzNo – weather station

PiSzNo is a single weather-station system built to satisfy the requirements of three courses:
Network Programming, Computer Measurement Systems and Design Lab.
A microcontroller board measures temperature and pressure, a Linux server collects and shares the data,
and two clients (console and LabVIEW) display it and change the shared configuration.

The repository also contains `pb`, a standalone C++17 library for sensors (`Sensors`, `I2c`, `OneWire`) and a ring buffer (`RingBuffer`, `Measurement`).
It is a separate project for the Object-Oriented Programming course and is described in `pb/README.md`.
The firmware is planned to use it; network programs (`network/`) do not depend on `pb`.

TODO: add 1–2 sentences about the goal of the project in the team's own words.

## Courses

| Course | Part of the system |
|---|---|
| Network Programming (Programowanie sieciowe) | Server daemon and console client (`network/`) |
| Computer Measurement Systems (Komputerowe systemy pomiarowe) | LabVIEW measurement panel (`labview/`) |
| Design Lab | Hardware: PCB designed in KiCad, firmware on the microcontroller, and measurement visualization (covered by the LabVIEW panel) |

## Architecture

```
[ATmega328PB / ATmega328: DHT11, DS18B20, BMP280, SD card, LCD 16x2, button]
        |  parseable text lines over UART
        v
[Linux server (daemon, C++)]  <-- parses UART, packages data into TLV frames
        ^   multicast discovery + TCP (TLV frames)
        |
        +-- [console client (C++)]
        +-- [LabVIEW panel (universal TCP client: client PC or server PC)]
```

- **Firmware** reads the sensors and sends measurements as easy-to-parse text lines over UART (similar to the existing `design-lab/week-3` format).
- **Server** runs as a daemon (logging to syslog), reads and parses UART lines from the board, converts measurements into binary TLV frames (`network/`), serves many clients concurrently and keeps a shared configuration that clients can change under synchronisation.
- **Clients** find the server with a multicast request (or direct IP/`127.0.0.1`) and talk to it over TCP using TLV frames (`docs/protocol.md`).
  The LabVIEW panel serves as the visualization for both Computer Measurement Systems and Design Lab, and is planned to send configuration commands automatically (for example to change the measurement interval).
- **TLV protocol** is used on the network side (`network/` server, console client and LabVIEW), defined in `docs/protocol.md`.

TODO: describe the shared configuration (which values clients can change).

## Repository layout

| Folder | Content |
|---|---|
| `pb/` | Standalone C++ library (see `pb/README.md`) |
| `firmware/` | Final microcontroller firmware (PlatformIO) |
| `network/` | `server/` (daemon), `client/` (console client), `docs/` |
| `labview/` | LabVIEW panel and its user manual |
| `hardware/` | KiCad schematic and PCB, `datasheets/` |
| `design-lab/` | Weekly Design Lab programs (`week-1/`, `week-2/`, ...) and their notes |
| `docs/` | Design decisions and the TLV protocol specification |

`PiSzNo.code-workspace` opens `firmware/`, `pb/` and the whole repository
in one VS Code window. `PLAN.md` holds the task list.

## Status

Snapshot, see `PLAN.md` for the task list.

| Component | State |
|---|---|
| `firmware/` | Prototype from `design-lab/week-2/` (counter, LED bar, UART); working sensor/LCD/SD code is in `design-lab/week-3/` awaiting migration + `pb` integration |
| `pb/` | Skeleton only (`CMakeLists.txt`, `library.json`, `class_diagram.puml`, partial `Measurement<T>`) |
| Server and client | Not started |
| LabVIEW panel | Not started |
| Hardware | KiCad schematics and PCBs in `hardware/kicad/` (`Week 3` and `Week 4`), datasheets collected |

## Building

- **Firmware:** open the `firmware/` folder in VS Code with the PlatformIO extension and run Build.
  See `firmware/README.md`.
- **Network programs:** TODO: add CMake commands (the server needs Linux).
- **LabVIEW panel:** TODO: add LabVIEW version and required packages.
- **Hardware:** TODO: add KiCad version.
- **`pb` library:** see `pb/README.md`.

## Documentation

- `docs/decyzje_projektowe.md` – design decisions, open questions
- `docs/protocol.md` – UART text format and network TLV protocol (draft)
- `network/docs/architecture.md` – Network Programming architecture (`piszno_server`, `piszno_client`, IPC, TLV)
- `labview/` – user manual (TODO)
- `pb/README.md` – the `pb` library

## Authors

- Piotr B. - programming
- Szczepan P. - repositorium & docs
- Norbert S. - schematics & PCB