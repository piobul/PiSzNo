#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#include "protocol_defs.hpp"
#include "tlv.hpp"

namespace {

using namespace piszno::net;

uint64_t monotonicMs() noexcept {
    struct timespec ts{};
    ::clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000ULL +
           static_cast<uint64_t>(ts.tv_nsec / 1000000L);
}

void sleepMs(uint32_t ms) noexcept {
    struct timespec req{};
    req.tv_sec = static_cast<time_t>(ms / 1000U);
    req.tv_nsec = static_cast<long>(ms % 1000U) * 1000000L;
    while (::nanosleep(&req, &req) != 0 && errno == EINTR) {
    }
}

std::string formatScaled100(int32_t value) {
    const bool neg = (value < 0);
    const uint64_t mag = neg ? static_cast<uint64_t>(-static_cast<int64_t>(value))
                             : static_cast<uint64_t>(value);
    std::ostringstream oss;
    if (neg) {
        oss << '-';
    }
    oss << (mag / 100ULL) << '.' << std::setw(2) << std::setfill('0') << (mag % 100ULL);
    return oss.str();
}

std::string formatTimestamp(uint32_t ts) {
    const time_t t = static_cast<time_t>(ts);
    struct tm tmBuf{};
    if (::localtime_r(&t, &tmBuf) == nullptr) {
        return std::to_string(ts);
    }
    char out[32]{};
    std::strftime(out, sizeof(out), "%Y-%m-%d %H:%M:%S", &tmBuf);
    return out;
}

const char* errorCodeName(ErrorCode code) {
    switch (code) {
        case ErrorCode::ErrInvalidFrame:
            return "ERR_INVALID_FRAME";
        case ErrorCode::ErrUnknownConfigKey:
            return "ERR_UNKNOWN_CONFIG_KEY";
        case ErrorCode::ErrInvalidConfigValue:
            return "ERR_INVALID_CONFIG_VALUE";
        case ErrorCode::ErrNoData:
            return "ERR_NO_DATA";
    }
    return "ERR_UNKNOWN";
}

void printErrorFrame(const TlvFrame& frame) {
    ErrorCode code = ErrorCode::ErrInvalidFrame;
    if (parseErrorPayload(frame.value, code)) {
        std::cerr << "Blad serwera: " << errorCodeName(code) << " ("
                  << static_cast<unsigned>(code) << ")\n";
    } else {
        std::cerr << "Blad serwera (niepoprawna ramka ERROR).\n";
    }
}

void printRecordsGrouped(const std::vector<SensorRecord>& records) {
    if (records.empty()) {
        std::cout << "(brak rekordow)\n";
        return;
    }

    size_t i = 0U;
    while (i < records.size()) {
        const uint32_t ts = records[i].timestamp;
        std::cout << "[" << formatTimestamp(ts) << "]";
        while (i < records.size() && records[i].timestamp == ts) {
            const SensorRecord& r = records[i];
            std::cout << " | ";
            switch (r.sensorId) {
                case SensorId::Dht11Temp:
                    std::cout << "DHT11_T=" << formatScaled100(r.valueX100) << " C";
                    break;
                case SensorId::Dht11Hum:
                    std::cout << "DHT11_H=" << formatScaled100(r.valueX100) << " %";
                    break;
                case SensorId::Ds18b20Temp:
                    std::cout << "DS18B20=" << formatScaled100(r.valueX100) << " C";
                    break;
                case SensorId::Bmp280Press:
                    std::cout << "BMP280=" << formatScaled100(r.valueX100) << " hPa";
                    break;
            }
            ++i;
        }
        std::cout << "\n";
    }
}

void printConfig(const SharedConfigData& cfg) {
    std::cout << "measure_interval_ms = " << cfg.measureIntervalMs << " ms  (klucz: interval)\n"
              << "temp_max_x100       = " << cfg.tempMaxX100 << " ("
              << formatScaled100(cfg.tempMaxX100) << " C)  (klucz: temp_max)\n"
              << "temp_min_x100       = " << cfg.tempMinX100 << " ("
              << formatScaled100(cfg.tempMinX100) << " C)  (klucz: temp_min)\n"
              << "press_min_x100      = " << cfg.pressMinX100 << " ("
              << formatScaled100(static_cast<int32_t>(cfg.pressMinX100))
              << " hPa)  (klucz: press_min)\n"
              << "hum_max_x100        = " << cfg.humMaxX100 << " ("
              << formatScaled100(static_cast<int32_t>(cfg.humMaxX100))
              << " %)  (klucz: hum_max)\n";
}

bool parseConfigKey(const std::string& name, ConfigKey& outKey) {
    if (name == "interval" || name == "measure_interval_ms") {
        outKey = ConfigKey::MeasureIntervalMs;
        return true;
    }
    if (name == "temp_max" || name == "temp_max_x100") {
        outKey = ConfigKey::TempMaxX100;
        return true;
    }
    if (name == "temp_min" || name == "temp_min_x100") {
        outKey = ConfigKey::TempMinX100;
        return true;
    }
    if (name == "press_min" || name == "press_min_x100") {
        outKey = ConfigKey::PressMinX100;
        return true;
    }
    if (name == "hum_max" || name == "hum_max_x100") {
        outKey = ConfigKey::HumMaxX100;
        return true;
    }
    return false;
}

bool parseConfigValue(ConfigKey key, const std::string& text, uint32_t& outRaw) {
    if (text.empty()) {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    if (key == ConfigKey::TempMaxX100 || key == ConfigKey::TempMinX100) {
        const long long v = std::strtoll(text.c_str(), &end, 10);
        if (errno != 0 || end == text.c_str() || *end != '\0' ||
            v < std::numeric_limits<int32_t>::min() || v > std::numeric_limits<int32_t>::max()) {
            return false;
        }
        outRaw = static_cast<uint32_t>(static_cast<int32_t>(v));
        return true;
    }
    if (text[0] == '-') {
        return false;
    }
    const unsigned long long v = std::strtoull(text.c_str(), &end, 10);
    if (errno != 0 || end == text.c_str() || *end != '\0' ||
        v > std::numeric_limits<uint32_t>::max()) {
        return false;
    }
    outRaw = static_cast<uint32_t>(v);
    return true;
}

bool parseU32(const char* text, uint32_t& out) {
    if (text == nullptr || text[0] == '\0' || text[0] == '-') {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const unsigned long long v = std::strtoull(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || v > std::numeric_limits<uint32_t>::max()) {
        return false;
    }
    out = static_cast<uint32_t>(v);
    return true;
}

bool discoverServer(uint16_t mcastPort, std::string& outHost, uint16_t& outTcpPort,
                    uint32_t timeoutMs = 1500U) {
    const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        return false;
    }

    struct timeval tv{};
    tv.tv_sec = 0;
    tv.tv_usec = 400000;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    struct sockaddr_in dst{};
    dst.sin_family = AF_INET;
    dst.sin_port = htons(mcastPort);
    if (::inet_pton(AF_INET, kMulticastGroup, &dst.sin_addr) != 1) {
        ::close(fd);
        return false;
    }

    const TlvFrame discover = makeEmptyFrame(FrameType::Discover);
    std::vector<uint8_t> wire;
    if (!encodeFrame(discover.type, discover.value, wire)) {
        ::close(fd);
        return false;
    }

    if (::sendto(fd, wire.data(), wire.size(), 0,
                 reinterpret_cast<const struct sockaddr*>(&dst), sizeof(dst)) < 0) {
        ::close(fd);
        return false;
    }

    const uint64_t deadline = monotonicMs() + timeoutMs;
    while (monotonicMs() < deadline) {
        uint8_t buf[128]{};
        struct sockaddr_in src{};
        socklen_t srcLen = sizeof(src);
        const ssize_t n = ::recvfrom(fd, buf, sizeof(buf), 0,
                                     reinterpret_cast<struct sockaddr*>(&src), &srcLen);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                continue;
            }
            break;
        }

        TlvFrame reply{};
        size_t consumed = 0U;
        uint16_t tcpPort = 0U;
        if (decodeFrame(buf, static_cast<size_t>(n), reply, &consumed) &&
            reply.type == FrameType::Announce && parseAnnouncePayload(reply.value, tcpPort)) {
            char ipBuf[INET_ADDRSTRLEN]{};
            if (::inet_ntop(AF_INET, &src.sin_addr, ipBuf, sizeof(ipBuf)) != nullptr) {
                outHost = ipBuf;
                outTcpPort = tcpPort;
                ::close(fd);
                return true;
            }
        }
    }

    ::close(fd);
    return false;
}

int connectTcp(const std::string& host, uint16_t port) {
    struct addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    const std::string portStr = std::to_string(port);
    struct addrinfo* res = nullptr;
    if (::getaddrinfo(host.c_str(), portStr.c_str(), &hints, &res) != 0) {
        return -1;
    }

    int sockFd = -1;
    for (struct addrinfo* it = res; it != nullptr; it = it->ai_next) {
        const int fd = ::socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd < 0) {
            continue;
        }
        struct timeval tv{};
        tv.tv_sec = 5;
        tv.tv_usec = 0;
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        if (::connect(fd, it->ai_addr, it->ai_addrlen) == 0) {
            sockFd = fd;
            break;
        }
        ::close(fd);
    }

    ::freeaddrinfo(res);
    return sockFd;
}

bool sendAndReceive(int fd, const TlvFrame& req, TlvFrame& resp) {
    if (sendFrame(fd, req.type, req.value) != IoStatus::Ok) {
        std::cerr << "Blad wysylania ramki TCP.\n";
        return false;
    }
    const IoStatus st = recvFrame(fd, resp);
    if (st != IoStatus::Ok) {
        std::cerr << "Blad odbierania odpowiedzi TCP.\n";
        return false;
    }
    return true;
}

void printUsage(const char* prog) {
    std::cout << "Uzycie: " << prog << " [--host IP] [--port PORT] [--mcast-port PORT] [komenda]\n"
              << "Komendy:\n"
              << "  measure                        Pobierz ostatni pomiar (domyslnie)\n"
              << "  watch [ile]                    Odpytuj cyklicznie (0 = bez limitu)\n"
              << "  history [since_ts] [max]       Pobierz historie pomiarow\n"
              << "  config                         Wyswietl konfiguracje\n"
              << "  set <klucz> <wartosc>          Ustaw parametr (interval, temp_max, temp_min, press_min, hum_max)\n";
}

}  // namespace

int main(int argc, char* argv[]) {
    std::string host{};
    uint16_t port = kDefaultTcpPort;
    uint16_t mcastPort = kMulticastPort;
    std::vector<std::string> cmdArgs;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            printUsage(argv[0]);
            return 0;
        } else if (arg == "--host" && i + 1 < argc) {
            host = argv[++i];
        } else if (arg == "--port" && i + 1 < argc) {
            uint32_t p = 0U;
            if (!parseU32(argv[++i], p) || p == 0U || p > 65535U) {
                std::cerr << "Nieprawidlowy --port.\n";
                return 1;
            }
            port = static_cast<uint16_t>(p);
        } else if (arg == "--mcast-port" && i + 1 < argc) {
            uint32_t p = 0U;
            if (!parseU32(argv[++i], p) || p == 0U || p > 65535U) {
                std::cerr << "Nieprawidlowy --mcast-port.\n";
                return 1;
            }
            mcastPort = static_cast<uint16_t>(p);
        } else {
            cmdArgs.push_back(arg);
        }
    }

    const std::string cmd = cmdArgs.empty() ? "measure" : cmdArgs[0];

    if (host.empty()) {
        std::cout << "Szukam serwera przez multicast " << kMulticastGroup << ":" << mcastPort
                  << "...\n";
        if (!discoverServer(mcastPort, host, port)) {
            std::cerr << "Nie wykryto serwera przez multicast (uzyj --host 127.0.0.1 --port "
                      << kDefaultTcpPort << ").\n";
            return 1;
        }
        std::cout << "Znaleziono serwer: " << host << ":" << port << "\n";
    }

    const int fd = connectTcp(host, port);
    if (fd < 0) {
        std::cerr << "Nie udalo sie polaczyc z " << host << ":" << port << ".\n";
        return 1;
    }

    int exitCode = 0;
    if (cmd == "measure") {
        TlvFrame resp{};
        if (!sendAndReceive(fd, makeEmptyFrame(FrameType::MeasureGet), resp)) {
            exitCode = 1;
        } else if (resp.type == FrameType::Error) {
            printErrorFrame(resp);
            exitCode = 1;
        } else if (resp.type == FrameType::MeasureReply) {
            std::vector<SensorRecord> records;
            if (parseMeasureReplyPayload(resp.value, records)) {
                printRecordsGrouped(records);
            } else {
                std::cerr << "Blad parsowania MEASURE_REPLY.\n";
                exitCode = 1;
            }
        }
    } else if (cmd == "watch") {
        uint32_t count = 0U;
        if (cmdArgs.size() >= 2U && !parseU32(cmdArgs[1].c_str(), count)) {
            std::cerr << "Nieprawidlowa liczba probek.\n";
            exitCode = 1;
        } else {
            uint32_t intervalMs = kDefaultMeasureIntervalMs;
            TlvFrame cfgResp{};
            if (sendAndReceive(fd, makeEmptyFrame(FrameType::ConfigGet), cfgResp) &&
                cfgResp.type == FrameType::ConfigReply) {
                SharedConfigData cfg{};
                if (parseConfigReplyPayload(cfgResp.value, cfg)) {
                    intervalMs = cfg.measureIntervalMs;
                }
            }

            uint32_t done = 0U;
            while (count == 0U || done < count) {
                TlvFrame resp{};
                if (!sendAndReceive(fd, makeEmptyFrame(FrameType::MeasureGet), resp)) {
                    exitCode = 1;
                    break;
                }
                if (resp.type == FrameType::MeasureReply) {
                    std::vector<SensorRecord> records;
                    if (parseMeasureReplyPayload(resp.value, records)) {
                        printRecordsGrouped(records);
                    }
                } else if (resp.type == FrameType::Error) {
                    ErrorCode code = ErrorCode::ErrInvalidFrame;
                    if (parseErrorPayload(resp.value, code) && code == ErrorCode::ErrNoData) {
                        std::cout << "(brak danych - czekam na pierwszy pomiar)\n";
                    } else {
                        printErrorFrame(resp);
                        exitCode = 1;
                        break;
                    }
                }
                ++done;
                if (count == 0U || done < count) {
                    sleepMs(intervalMs);
                }
            }
        }
    } else if (cmd == "history") {
        uint32_t sinceTs = 0U;
        uint32_t maxSnaps = 0U;
        if (cmdArgs.size() >= 2U && !parseU32(cmdArgs[1].c_str(), sinceTs)) {
            std::cerr << "Nieprawidlowy since_ts.\n";
            exitCode = 1;
        } else if (cmdArgs.size() >= 3U &&
                   (!parseU32(cmdArgs[2].c_str(), maxSnaps) || maxSnaps > 65535U)) {
            std::cerr << "Nieprawidlowy max_snapshots.\n";
            exitCode = 1;
        } else {
            TlvFrame resp{};
            if (!sendAndReceive(fd, makeHistoryGetFrame(sinceTs, static_cast<uint16_t>(maxSnaps)),
                                resp)) {
                exitCode = 1;
            } else if (resp.type == FrameType::Error) {
                printErrorFrame(resp);
                exitCode = 1;
            } else if (resp.type == FrameType::HistoryReply) {
                std::vector<SensorRecord> records;
                if (parseHistoryReplyPayload(resp.value, records)) {
                    printRecordsGrouped(records);
                } else {
                    std::cerr << "Blad parsowania HISTORY_REPLY.\n";
                    exitCode = 1;
                }
            }
        }
    } else if (cmd == "config") {
        TlvFrame resp{};
        if (!sendAndReceive(fd, makeEmptyFrame(FrameType::ConfigGet), resp)) {
            exitCode = 1;
        } else if (resp.type == FrameType::Error) {
            printErrorFrame(resp);
            exitCode = 1;
        } else if (resp.type == FrameType::ConfigReply) {
            SharedConfigData cfg{};
            if (parseConfigReplyPayload(resp.value, cfg)) {
                printConfig(cfg);
            } else {
                std::cerr << "Blad parsowania CONFIG_REPLY.\n";
                exitCode = 1;
            }
        }
    } else if (cmd == "set") {
        if (cmdArgs.size() < 3U) {
            std::cerr << "Uzycie: set <klucz> <wartosc>\n";
            exitCode = 1;
        } else {
            ConfigKey key = ConfigKey::MeasureIntervalMs;
            uint32_t rawVal = 0U;
            if (!parseConfigKey(cmdArgs[1], key)) {
                std::cerr << "Nieznany klucz: " << cmdArgs[1] << "\n";
                exitCode = 1;
            } else if (!parseConfigValue(key, cmdArgs[2], rawVal)) {
                std::cerr << "Nieprawidlowa wartosc: " << cmdArgs[2] << "\n";
                exitCode = 1;
            } else {
                TlvFrame resp{};
                if (!sendAndReceive(fd, makeConfigSetFrame(key, rawVal), resp)) {
                    exitCode = 1;
                } else if (resp.type == FrameType::Error) {
                    printErrorFrame(resp);
                    exitCode = 1;
                } else if (resp.type == FrameType::ConfigReply) {
                    SharedConfigData cfg{};
                    if (parseConfigReplyPayload(resp.value, cfg)) {
                        printConfig(cfg);
                    } else {
                        std::cerr << "Blad parsowania CONFIG_REPLY.\n";
                        exitCode = 1;
                    }
                }
            }
        }
    } else {
        std::cerr << "Nieznana komenda: " << cmd << "\n";
        printUsage(argv[0]);
        exitCode = 1;
    }

    ::close(fd);
    return exitCode;
}