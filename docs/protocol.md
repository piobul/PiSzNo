# Communication protocol (agreed draft for implementation)

The system uses two layers:
1. **UART (board -> Linux server):** human-readable, line-based text output easy to parse on the PC.
2. **Network (Linux server <-> C++ console client and LabVIEW):** binary TLV frames in a strict **Request–Response (pull)** model over TCP, plus UDP multicast discovery (`network/`).

## 1. UART format (board to server)

- Transport: 9600 baud (8N1), `\r\n`-terminated lines (no binary TLV on UART).
- Format based on `design-lab/week-3`, extended with `BMP280` pressure:
  ```text
  [2026-11-15 12:00:02] DHT11: 23.0 C, 45% | Sonda: 21.56 C | BMP280: 1013.25 hPa
  ```
  (with `BLAD` when a sensor read fails, and `[SD]` / `[BTN]` prefixes for event logs).
- `BMP280` exposes atmospheric pressure only (internal temperature is used only for sensor compensation, avoiding 3 redundant temperature readings alongside `DHT11` and `DS18B20`).
- The server ignores event log lines, parses measurement lines, stamps them with Linux server Unix time (`time(nullptr)`), and stores snapshots in shared history.

## 2. Network TLV Frame (`network/`)

| Field | Size | Meaning |
|---|---|---|
| Type | 1 byte | message type |
| Length | 2 bytes | number of bytes in Value |
| Value | Length bytes | payload |

All multi-byte numbers are in network byte order (big-endian).

### Transports

- **TCP (server and clients):** strict **Request–Response** (every client request receives exactly one TLV reply frame). The receiver rejects frames longer than `32768` bytes (`MAX_FRAME_PAYLOAD`, large enough for full history batches).
- **UDP multicast (discovery):** one frame per datagram (group `239.255.42.99`, port `5555`).

### Message types

| Type | Name | Direction | Value |
|---|---|---|---|
| `0x01` | `MEASURE_GET` | Client -> Server | empty |
| `0x02` | `MEASURE_REPLY` | Server -> Client | `count (u8)` + `count` × `[sensor_id (u8), value (i32, ×100), timestamp (u32)]` |
| `0x03` | `HISTORY_GET` | Client -> Server | `since_ts (u32, 0 = all)` + `max_snapshots (u16, 0 = default/all)` |
| `0x04` | `HISTORY_REPLY` | Server -> Client | `count (u16)` + `count` × `[sensor_id (u8), value (i32, ×100), timestamp (u32)]` |
| `0x05` | `CONFIG_GET` | Client -> Server | empty |
| `0x06` | `CONFIG_REPLY` | Server -> Client | `count (u8)` + `count` × `[key (u8), value (u32)]` |
| `0x07` | `CONFIG_SET` | Client -> Server | `key (u8)`, `value (u32)` |
| `0x08` | `ERROR` | Server -> Client | `code (u8)` |
| `0x10` | `DISCOVER` | Client -> Multicast | empty |
| `0x11` | `ANNOUNCE` | Server -> Client (UDP) | `tcp_port (u16)` |

### Values

- Measurement value is a fixed-point `int32_t` (value × 100), matching `pb::Measurement<int32_t>`:
  - `21.37` °C → `2137`
  - `45` % RH → `4500`
  - `1013.25` hPa → `101325`
- Timestamp is a `uint32_t` Unix timestamp (UTC seconds from Linux server `time(nullptr)`).

#### Sensor IDs (`u8`)

| ID | Name | Source | Unit (before ×100) |
|---|---|---|---|
| `0x01` | `DHT11_TEMP` | DHT11 air temperature | °C |
| `0x02` | `DHT11_HUM` | DHT11 relative humidity | % |
| `0x03` | `DS18B20_TEMP` | DS18B20 probe temperature | °C |
| `0x04` | `BMP280_PRESS` | BMP280 atmospheric pressure | hPa |

#### Configuration Keys (`u8`)

| Key | Name | Value (`u32`) | Default |
|---|---|---|---|
| `0x01` | `MEASURE_INTERVAL_MS` | sampling/logging interval in ms (`500..60000`) | `2000` |
| `0x02` | `TEMP_MAX_X100` | high temp threshold (`i32` × 100) | `3000` (30.00 °C) |
| `0x03` | `TEMP_MIN_X100` | low temp threshold (`i32` × 100) | `500` (5.00 °C) |
| `0x04` | `PRESS_MIN_X100` | low pressure threshold (`u32` × 100) | `98000` (980.00 hPa) |
| `0x05` | `HUM_MAX_X100` | high humidity threshold (`u32` × 100) | `8000` (80.00 %) |

#### Error Codes (`u8`)

- `0x01`: `ERR_INVALID_FRAME` (bad length, unknown type, or oversized payload)
- `0x02`: `ERR_UNKNOWN_CONFIG_KEY`
- `0x03`: `ERR_INVALID_CONFIG_VALUE` (out of range)
- `0x04`: `ERR_NO_DATA` (no valid measurement available yet)

## Checklist after a TLV change

Update the `network/` TLV module, server, console client, LabVIEW parser, this file,
and Network Programming documentation.
