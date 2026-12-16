# Architektura warstwy sieciowej (`network/`)

Dokument opisuje architekturę serwera-demona oraz klienta konsolowego dla przedmiotu **Programowanie sieciowe** w ramach projektu **PiSzNo**.

> **Założenia kluczowe:**
> 1. Warstwa `network/` jest niezależna od biblioteki `pb/` (przedmiot Programowanie obiektowe).
> 2. Mikrokontroler wysyła po UART czytelne linie tekstowe, a serwer na Linuksie parsuje je, nadaje timestamp `time(nullptr)`, buforuje historię pomiarów oraz obsługuje klientów po **TCP w modelu Request–Response (na żądanie)** za pomocą ramek binarnych **TLV**.

---

## 1. Architektura wysokiego poziomu

```text
[ATmega328PB]
   │  UART 9600 8N1 (linie tekstowe: DHT11, DS18B20, BMP280 ciśnienie)
   ▼
┌────────────────────────────────────────────────────────────────────┐
│                   piszno_server (demon Linux, C++)                 │
│                                                                    │
│  Proces główny (poll):                                             │
│   ├─ uart_fd       ──► parser linii ──► [SharedState (mmap)]       │
│   │                                       ├─ latest (ostatni)      │
│   │                                       ├─ history[512] (ring)   │
│   │                                       ├─ config (wspólna)      │
│   │                                       └─ pthread_mutex_t       │
│   │                                      (opcjonalny zapis CSV)    │
│   ├─ mcast_fd      ──► DISCOVER -> ANNOUNCE                        │
│   └─ tcp_listen_fd ──► accept() + fork()                           │
│                                                                    │
│  Procesy potomne (1 proces = 1 klient TCP, Request–Response):      │
│   ├─ MEASURE_GET / HISTORY_GET / CONFIG_GET / CONFIG_SET           │
│   └─ odczyt/zapis SharedState pod blokadą -> odpowiedź TLV         │
└────────────────┬───────────────────────────────┬───────────────────┘
                 │ TCP (TLV) + UDP multicast     │ TCP (TLV) + UDP multicast
                 ▼                               ▼
        [piszno_client (C++)]         [Panel LabVIEW (TCP)]
```

---

## 2. Struktura katalogów

```text
network/
├── CMakeLists.txt           # docelowa konfiguracja budowania dla Linuksa
├── common/                  # współdzielony moduł TLV i definicje protokołu
│   ├── protocol_defs.hpp    # typy ramek, ID czujników, klucze config, kody błędów
│   ├── tlv.hpp / tlv.cpp    # serializacja/deserializacja TLV, read_exact / write_all
├── server/
│   ├── main.cpp             # parsowanie argumentów, start demona, pętla główna
│   ├── daemon.hpp / .cpp    # daemonize(), plik PID, logowanie syslog()
│   ├── shared_state.hpp/.cpp# pamięć współdzielona (mmap) + ring buffer historii + CSV
│   ├── uart_reader.hpp/.cpp # konfiguracja termios, buforowanie linii, parser pomiarów
│   ├── multicast.hpp/.cpp   # obsługa grupy UDP multicast (DISCOVER -> ANNOUNCE)
│   └── tcp_server.hpp/.cpp  # gniazdo TCP (getaddrinfo), fork(), timeouty, obsługa TLV
├── client/
│   ├── main.cpp             # CLI klienta konsolowego
│   ├── discovery.hpp/.cpp   # wykrywanie serwera przez UDP multicast + fallback IP
│   └── client.hpp/.cpp      # połączenie TCP (getaddrinfo), pomiary, historia, config
└── docs/
    └── architecture.md      # niniejszy dokument
```

---

## 3. Model współbieżności, pamięć historii i IPC na Linuksie

Ponieważ serwer obsługuje klientów TCP przez **procesy potomne (`fork()`)**, bieżące pomiary, bufor historii i konfiguracja nie mogą leżeć na zwykłej stercie procesu.

1. **Pamięć współdzielona (`mmap`):**
   - Przed pierwszym `fork()` proces główny alokuje strukturę `SharedState` przez:
     `mmap(nullptr, sizeof(SharedState), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0)`.
   - `SharedState` przechowuje:
     - `latest`: ostatni komplet pomiarów (`DHT11_TEMP`, `DHT11_HUM`, `DS18B20_TEMP`, `BMP280_PRESS`, flagi poprawności, timestamp `uint32_t`).
     - `history`: **bufor kołowy o stałym rozmiarze (np. 512 snapshotów)** — pozwala każdemu nowo podłączonemu klientowi (szczególnie LabVIEW) pobrać od razu dotychczasowy wykres od momentu startu serwera.
     - `config`: aktualną współdzieloną konfigurację (`MEASURE_INTERVAL_MS` oraz progi alarmowe).
2. **Trwałość historii na dysku (opcjonalny plik CSV):**
   - Aby wykres w LabVIEW miał dane nawet po restarcie serwera, proces główny przy dopisaniu nowego snapshotu do bufora kołowego może dopisywać linię do pliku CSV (np. `/var/lib/piszno/history.csv` lub ścieżki z flagi `--history-file`).
   - Przy starcie serwera ostatnie maksymalnie `512` poprawnych wierszy z CSV wczytuje się z powrotem do `history` w `SharedState`.
   - Zapis do CSV robi wyłącznie proces główny (czytelnik UART), dzięki czemu nie ma konfliktów zapisu między procesami potomnymi.
3. **Synchronizacja międzyprocesowa:**
   - Wewnątrz `SharedState` znajduje się `pthread_mutex_t` zainicjalizowany z atrybutem **`PTHREAD_PROCESS_SHARED`**.
   - Zarówno proces główny (zapis z UART), jak i procesy potomne (odczyt pomiarów/historii, odczyt/zapis konfiguracji) zamykają muteks tylko na czas krótkiego kopiowania danych.
4. **Multipleksowanie w procesie głównym (`poll()`):**
   - Proces główny obserwuje 3 deskryptory:
     - `uart_fd` — nieblokujący odczyt linii z UART; jeśli od ostatniego zapisu minęło co najmniej `MEASURE_INTERVAL_MS`, nowy pomiar aktualizuje `latest`, trafia do `history` (oraz opcjonalnie CSV) i jest sprawdzany pod kątem progów alarmowych (`syslog`).
     - `mcast_fd` — gniazdo UDP multicast; odebranie `DISCOVER` powoduje odesłanie `ANNOUNCE` z portem TCP serwera.
     - `tcp_listen_fd` — po `accept()` proces główny wywołuje `fork()`. Proces potomny zamyka niepotrzebne deskryptory (`uart_fd`, `mcast_fd`, `tcp_listen_fd`) i obsługuje żądania klienta.
5. **Sygnały (`sigaction`) i timeouty:**
   - `SIGCHLD` — `waitpid(-1, nullptr, WNOHANG)` w pętli (brak procesów zombie).
   - `SIGINT`, `SIGTERM` — czyste zamknięcie deskryptorów, zwolnienie `mmap`, usunięcie pliku PID i `closelog()`.
   - `SIGPIPE` — `SIG_IGN`.
   - `SO_RCVTIMEO` / `SO_SNDTIMEO` (np. 15 s) na gnieździe klienta w procesie potomnym.

---

## 4. Praca jako demon i logowanie

- **Demonizacja:** standardowy schemat (`fork()`, `setsid()`, `chdir("/")`, `umask(0)`, przekierowanie `0/1/2` na `/dev/null`) + opcja `--foreground` do testów w terminalu.
- **Plik PID:** zapisywany np. do `/tmp/piszno_server.pid` (lub flaga `-p`), usuwany przy zamknięciu.
- **Logowanie (`syslog`):** `openlog("piszno_server", LOG_PID, LOG_DAEMON)` — start/stop, połączenia klientów, zmiany konfiguracji, błędy UART/gniazd, przekroczenia progów alarmowych.

---

## 5. Rozwiązywanie nazw i odkrywanie serwera (`getaddrinfo` + Multicast)

- **Serwer (`tcp_listen_fd`):** `getaddrinfo(nullptr, port_str, &hints, &res)` z `AI_PASSIVE` i `SO_REUSEADDR`.
- **UDP Multicast Discovery:**
  - Grupa: `239.255.42.99`, port UDP: `5555`.
  - Klient wysyła `DISCOVER` (`0x10`); serwer odpowiada unicastem `ANNOUNCE` (`0x11`) zawierającym `tcp_port` (`u16`).
  - Klient odczytuje IP nadawcy z `recvfrom()` i port z ramki `ANNOUNCE`, a następnie łączy się przez `getaddrinfo()`.
- **Tryb bezpośredni:** klient obsługuje też `--host <adres> --port <port>` (np. `127.0.0.1` na tym samym hoście lub gdy multicast jest zablokowany).

---

## 6. Model komunikacji TCP: Request–Response (na żądanie) + historia dla LabVIEW

Zamiast rozsyłania ramek „w ciemno”, serwer **odpowiada wyłącznie na żądania klienta**. Każde żądanie TCP daje **dokładnie jedną ramkę odpowiedzi TLV** (pełna specyfikacja w [docs/protocol.md](../../docs/protocol.md)), co maksymalnie upraszcza zarówno klienta C++, jak i kod w LabVIEW (`TCP Write` → `TCP Read 3 B` → `TCP Read Length B`):

- **`0x01 MEASURE_GET` → `0x02 MEASURE_REPLY`:** pobranie najnowszych wartości ze wszystkich dostępnych czujników.
- **`0x03 HISTORY_GET` → `0x04 HISTORY_REPLY`:** pobranie buforowanej historii od zadanego `since_ts` (lub `0` = cała historia).
- **`0x05 CONFIG_GET` → `0x06 CONFIG_REPLY`:** odczyt całej współdzielonej konfiguracji.
- **`0x07 CONFIG_SET` → `0x06 CONFIG_REPLY` / `0x08 ERROR`:** zmiana wybranego parametru konfiguracji pod blokadą.

### Typowy cykl pracy panelu LabVIEW (i klienta konsolowego)
1. Odnalezienie serwera (multicast `DISCOVER` lub adres ręczny / `127.0.0.1`) i połączenie TCP.
2. Pobranie konfiguracji (`CONFIG_GET`) — odczyt aktualnego `MEASURE_INTERVAL_MS` i progów.
3. Pobranie historii (`HISTORY_GET` z `since_ts = 0`) — natychmiastowe narysowanie dotychczasowego wykresu temperatury, wilgotności i ciśnienia.
4. Pętla odświeżania co `MEASURE_INTERVAL_MS`:
   - wysłanie `MEASURE_GET` (lub `HISTORY_GET` z ostatnim znanym timestampem, żeby nie zgubić żadnego punktu) i dopisanie nowych punktów do wykresu,
   - opcjonalne automatyczne wysłanie `CONFIG_SET` zgodnie z założeniami KSP (np. zmiana interwału pomiarowego).

### Współdzielona konfiguracja (`SharedConfig`)

| Klucz (`u8`) | Nazwa | Jednostka / format (`u32`) | Domyślnie | Znaczenie |
|---|---|---|---|---|
| `0x01` | `MEASURE_INTERVAL_MS` | milisekundy (`500..60000`) | `2000` | Co ile ms serwer zapisuje snapshot z UART do historii (i jak często odpytuje LabVIEW) |
| `0x02` | `TEMP_MAX_X100` | `int32_t` × 100 | `3000` (30.00 °C) | Górny próg alarmowy temperatury |
| `0x03` | `TEMP_MIN_X100` | `int32_t` × 100 | `500` (5.00 °C) | Dolny próg alarmowy temperatury |
| `0x04` | `PRESS_MIN_X100` | `uint32_t` × 100 (hPa) | `98000` (980.00 hPa) | Dolny próg ciśnienia (`BMP280`) |
| `0x05` | `HUM_MAX_X100` | `uint32_t` × 100 (%) | `8000` (80.00 %) | Górny próg wilgotności (`DHT11`) |

---

## 7. Parser UART i tryb testowy (bez płytki)

- **Format linii z mikrokontrolera (rozszerzenie `design-lab/week-3`):**
  ```text
  [2026-11-15 12:00:02] DHT11: 23.0 C, 45% | Sonda: 21.56 C | BMP280: 1013.25 hPa
  ```
  (`BMP280` wystawia na zewnątrz tylko ciśnienie — temperatura wewnętrzna służy jedynie do kompensacji pomiaru ciśnienia).
- **Tryb bez sprzętu (`--mock-uart` / FIFO):** do testów na Linuksie bez podłączonej płytki serwer może czytać z nazwanego potoku (`mkfifo`) albo generować przykładowe pomiary w trybie testowym.

---

## 8. Podział prac (zespół 3-osobowy – Programowanie sieciowe)

Podział jest równy i taki sam jak w konspekcie (`konspekt.md`):

1. **Norbert S.** – demon (daemonizacja, PID, `syslog`, sygnały), serwer TCP (`getaddrinfo`, `poll`, `fork`,
   `SIGCHLD`, limity czasu, obsługa żądań `MEASURE_GET` / `HISTORY_GET` / `CONFIG_*`), odpowiedzi multicast
   (`DISCOVER` → `ANNOUNCE`).
2. **Piotr B.** – moduł TLV (`network/common`: `tlv`, `protocol_defs`), odczyt i parser UART z trybem testowym
   (`uart_reader`), pamięć współdzielona (`shared_state`: `mmap`, mutex międzyprocesowy, bufor historii, konfiguracja).
3. **Szczepan P.** – klient konsolowy (`network/client/`: wykrywanie serwera, `getaddrinfo`, podgląd pomiarów
   i historii, zmiana konfiguracji), `CMakeLists.txt`, testy integracyjne.

Wspólnie: specyfikacja protokołu (`docs/protocol.md`). Każdy testuje i opisuje własny zakres w dokumentacji końcowej.
