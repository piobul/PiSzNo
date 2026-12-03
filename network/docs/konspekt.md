# Konspekt projektu – Programowanie sieciowe

**Temat:** PiSzNo – sieciowy serwer akwizycji danych ze stacji pogodowej oraz klient konsolowy (C++ / Linux)  
**Zespół:** Piotr B., Szczepan P., Norbert S.  
**Środowisko docelowe:** Linux (Ubuntu), C++17, CMake (Makefiles), POSIX Sockets / IPC

---

## 1. Cel i założenia projektu

Celem projektu jest stworzenie wieloprocesowego serwera-demona w języku C++ działającego w systemie Linux oraz współpracującego z nim klienta konsolowego. Serwer odbiera po porcie szeregowym (UART) pomiary środowiskowe z mikrokontrolera `ATmega328PB` (temperatura powietrza i wilgotność z `DHT11`, temperatura sondy z `DS18B20`, ciśnienie atmosferyczne z `BMP280`), przechowuje historię odczytów oraz udostępnia dane i współdzieloną konfigurację wielu klientom sieciowym jednocześnie (klientowi konsolowemu w C++ oraz zewnętrznemu panelowi wizualizacji w LabVIEW).

```text
[ATmega328PB] --(UART: tekst)--> [piszno_server (demon Linux)] <--(UDP multicast + TCP TLV)--> [piszno_client (C++)]
                                                               <--(UDP multicast + TCP TLV)--> [Panel LabVIEW]
```

---

## 2. Architektura i wykorzystywane mechanizmy sieciowe oraz systemowe

1. **Praca jako demon systemowy:**
   - Uruchamianie w tle (`fork()`, `setsid()`, `chdir("/")`, `umask(0)`, przekierowanie deskryptorów `0/1/2` do `/dev/null`) oraz opcjonalny tryb `--foreground` do diagnostyki.
   - Zapisywanie identyfikatora procesu do pliku PID i usuwanie go przy zamykaniu demona.
   - Logowanie zdarzeń (start/stop, połączenia klientów, błędy UART/gniazd, zmiany konfiguracji, przekroczenia progów) za pomocą `syslog()`.
2. **Obsługa UART, pamięć współdzielona i synchronizacja (IPC):**
   - Proces główny monitoruje port szeregowy (`termios`, `O_NONBLOCK` + `poll()`), parsuje linie tekstowe z mikrokontrolera i nadaje im znacznik czasu (`time(nullptr)`).
   - Ze względu na architekturę wieloprocesową (`fork()`), bieżące pomiary, bufor kołowy historii (umożliwiający klientom odczyt wcześniejszych danych od razu po połączeniu) oraz współdzielona konfiguracja (interwał próbkowania i progi alarmowe) umieszczone są w pamięci współdzielonej **`mmap(MAP_SHARED | MAP_ANONYMOUS)`**.
   - Dostęp do danych współdzielonych chroniony jest muteksem **`pthread_mutex_t`** z atrybutem **`PTHREAD_PROCESS_SHARED`**.
3. **Współbieżny serwer TCP (model Request–Response):**
   - Proces główny używa `getaddrinfo()` (`AI_PASSIVE`) i `poll()` do jednoczesnej obsługi UART, gniazda multicast oraz nasłuchu TCP.
   - Każde zaakceptowane połączenie TCP (`accept()`) obsługiwane jest przez osobny proces potomny (`fork()`).
   - Obsługa sygnałów przez `sigaction()`: `SIGCHLD` (usuwanie procesów zombie przez `waitpid(..., WNOHANG)`), `SIGINT`/`SIGTERM` (bezpieczne zamknięcie zasobów), `SIGPIPE` (`SIG_IGN`).
   - Zabezpieczenie połączeń timeoutami gniazd (`SO_RCVTIMEO`, `SO_SNDTIMEO`).
4. **Odkrywanie serwera (UDP Multicast) i `getaddrinfo()`:**
   - Klient wysyła żądanie `DISCOVER` na adres grupy multicast (np. `239.255.42.99:5555`). Serwer odpowiada unicastem ramką `ANNOUNCE` zawierającą numer portu TCP.
   - Klient rozpoznaje adres serwera z `recvfrom()` (lub z opcjonalnych parametrów `--host`/`--port`) i nawiązuje połączenie TCP z użyciem `getaddrinfo()`.
5. **Własny protokół aplikacyjny (TLV):**
   - Komunikacja TCP oraz discovery UDP wykorzystują jednolity format binarny **TLV** (*Type–Length–Value*, kolejność bajtów *big-endian*):
     - `MEASURE_GET` / `MEASURE_REPLY` – pobranie aktualnych pomiarów,
     - `HISTORY_GET` / `HISTORY_REPLY` – pobranie buforowanej historii dla wykresów,
     - `CONFIG_GET` / `CONFIG_SET` / `CONFIG_REPLY` – odczyt i zmiana współdzielonej konfiguracji pod blokadą,
     - `ERROR` – sygnalizacja błędów protokołu lub walidacji,
     - `DISCOVER` / `ANNOUNCE` – wykrywanie serwera w sieci lokalnej.

---

## 3. Planowany podział prac w zespole

| Osoba | Zakres odpowiedzialności |
|---|---|
| **Piotr B.** | Współdzielony moduł protokołu TLV (`network/common`), szkielet demona (`syslog`, PID), `SharedState` (`mmap`, mutex międzyprocesowy, bufor historii) oraz parser UART. |
| **Norbert S.** | Wieloprocesowy serwer TCP (`getaddrinfo`, `poll`, `fork`, sygnały, timeouty) oraz obsługa UDP multicast (`DISCOVER` / `ANNOUNCE`). |
| **Szczepan P.** | Klient konsolowy C++ (wykrywanie serwera, podgląd pomiarów/historii, zmiana konfiguracji), konfiguracja CMake, testy integracyjne i dokumentacja końcowa. |

---

## 4. Zakres testów i uruchomienie

- Kompilacja w systemie Linux (Ubuntu) przy użyciu **CMake** generującego `Makefile` (`-Wall -Wextra -Wpedantic`).
- Testy wielomaszynowe na dwóch maszynach wirtualnych Ubuntu (serwer + klient) z przekazanym konwerterem USB-UART oraz tryb testowy (`--mock-uart` / FIFO) umożliwiający weryfikację komunikacji bez podłączonego sprzętu.
