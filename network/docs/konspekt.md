# Konspekt projektu – Programowanie Sieciowe

**Temat:** PiSzNo – sieciowy serwer akwizycji danych ze stacji pogodowej i klient konsolowy  
**Zespół:** Piotr B., Szczepan P., Norbert S.  
**Środowisko:** Linux (Ubuntu), C++17, CMake, gniazda POSIX  

## 1. Cel i funkcjonalność

Mikrokontroler ATmega328PB mierzy temperaturę (DS18B20, DHT11), wilgotność (DHT11) i ciśnienie (BMP280) i wysyła je przez UART jako linie tekstowe. Serwer-demon na Linuksie odczytuje te linie, nadaje im znacznik czasu, przechowuje historię pomiarów i udostępnia dane oraz wspólną konfigurację (interwał pomiaru, progi alarmowe) wielu klientom jednocześnie: klientowi konsolowemu w C++ oraz panelowi LabVIEW (część innego przedmiotu, łączy się jak zwykły klient TCP). Projekt jest częścią stacji pogodowej realizowanej także na innych przedmiotach, za zgodą prowadzących.

```text
[ATmega328PB] --UART (linie tekstowe)--> [serwer-demon (Linux)]
[serwer-demon] <--multicast (DISCOVER/ANNOUNCE) + TCP (TLV)--> [klient konsolowy C++], [panel LabVIEW]
```

## 2. Realizacja wymagań

- **Serwer współbieżny:** proces nadrzędny (poll: UART, multicast, nasłuch TCP) tworzy dla każdego klienta proces potomny (fork). Sygnały: SIGCHLD (waitpid, brak procesów zombie), SIGPIPE (ignorowany), SIGINT/SIGTERM (czyste zamknięcie). Limity czasu gniazd (SO_RCVTIMEO, SO_SNDTIMEO) i limit liczby klientów chronią serwer przed zablokowaniem.
- **Multicast i unicast:** klient wysyła DISCOVER na grupę multicast (239.255.42.99:5555), serwer odpowiada ANNOUNCE z portem TCP; dalsza komunikacja to TCP unicast w modelu zapytanie–odpowiedź.
- **Dane binarne:** komunikaty to spakowane struktury C przesyłane w ramkach TLV (Type–Length–Value), liczby w porządku sieciowym. Typy: MEASURE_GET/REPLY, HISTORY_GET/REPLY, CONFIG_GET/SET/REPLY, ERROR, DISCOVER, ANNOUNCE.
- **Demon:** fork, setsid, chdir, umask, przekierowanie deskryptorów, plik PID, opcja --foreground; zdarzenia (start, stop, klienci, błędy, zmiany konfiguracji) trafiają do syslog.
- **DNS:** getaddrinfo po stronie serwera (AI_PASSIVE) i klienta (nazwa lub adres, IPv4 i IPv6).
- **Koordynacja dostępu:** pomiary, bufor kołowy historii i konfiguracja leżą w pamięci współdzielonej (mmap, MAP_SHARED) chronionej mutexem z PTHREAD_PROCESS_SHARED; klienci zmieniają konfigurację (CONFIG_SET) pod blokadą.
- **Odczyt UART:** termios, tryb nieblokujący, parser linii; tryb testowy bez sprzętu (--mock-uart, FIFO).

## 3. Podział prac (równy)

| Osoba | Zakres |
|---|---|
| **Norbert S.** | demon (daemonizacja, PID, syslog, sygnały), serwer TCP (getaddrinfo, poll, fork, limity czasu, obsługa żądań), odpowiedzi multicast |
| **Piotr B.** | moduł TLV (kodowanie, dekodowanie, walidacja), odczyt i parser UART z trybem testowym, pamięć współdzielona (mmap, mutex, historia, konfiguracja) |
| **Szczepan P.** | klient konsolowy (wykrywanie serwera, getaddrinfo, podgląd pomiarów i historii, zmiana konfiguracji), CMake, testy integracyjne |

Wspólnie: specyfikacja protokołu. Każdy testuje i opisuje własny zakres w dokumentacji końcowej.

## 4. Testy

Kompilacja w Ubuntu (CMake, -Wall -Wextra -Wpedantic). Serwer i klienci na maszynach wirtualnych; konwerter USB-UART albo tryb --mock-uart. Ruch i gniazda obserwowane przez tcpdump/Wireshark oraz ss/netstat; testy wielu klientów jednocześnie, klienta zrywającego połączenie i klienta wysyłającego niepełne dane.
