#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <syslog.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iostream>
#include <string>
#include <vector>

#include "protocol_defs.hpp"
#include "shared_state.hpp"
#include "tlv.hpp"
#include "uart_reader.hpp"

namespace {

using namespace piszno::net;

volatile sig_atomic_t gStopRequested = 0;
bool gForeground = false;

enum class InputMode {
    Serial,
    Fifo,
    Mock,
};

struct ServerOptions {
    InputMode mode = InputMode::Serial;
    std::string uartPath = "/dev/ttyACM0";
    std::string fifoPath{};
    uint32_t baudRate = UartReader::kDefaultBaudRate;
    uint16_t tcpPort = kDefaultTcpPort;
    uint16_t mcastPort = kMulticastPort;
    std::string pidFile = "/tmp/piszno_server.pid";
    std::string historyFile{};
    bool foreground = false;
};

void logMsg(int priority, const std::string& msg) {
    ::syslog(priority, "%s", msg.c_str());
    if (gForeground) {
        if (priority <= LOG_WARNING) {
            std::cerr << msg << std::endl;
        } else {
            std::cout << msg << std::endl;
        }
    }
}

void handleStopSignal(int) { gStopRequested = 1; }

void handleSigChld(int) {
    const int savedErrno = errno;
    while (::waitpid(-1, nullptr, WNOHANG) > 0) {
    }
    errno = savedErrno;
}

bool installSignalHandlers() {
    struct sigaction saStop{};
    saStop.sa_handler = handleStopSignal;
    sigemptyset(&saStop.sa_mask);
    saStop.sa_flags = 0;
    if (::sigaction(SIGINT, &saStop, nullptr) != 0 || ::sigaction(SIGTERM, &saStop, nullptr) != 0) {
        return false;
    }

    struct sigaction saChld{};
    saChld.sa_handler = handleSigChld;
    sigemptyset(&saChld.sa_mask);
    saChld.sa_flags = SA_RESTART | SA_NOCLDSTOP;
    if (::sigaction(SIGCHLD, &saChld, nullptr) != 0) {
        return false;
    }

    struct sigaction saPipe{};
    saPipe.sa_handler = SIG_IGN;
    sigemptyset(&saPipe.sa_mask);
    saPipe.sa_flags = 0;
    return ::sigaction(SIGPIPE, &saPipe, nullptr) == 0;
}

uint64_t monotonicMs() noexcept {
    struct timespec ts{};
    ::clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1000ULL + static_cast<uint64_t>(ts.tv_nsec / 1000000L);
}

bool parseUintInRange(const char* text, uint32_t minVal, uint32_t maxVal, uint32_t& out) {
    if (text == nullptr || text[0] == '\0' || text[0] == '-') {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const unsigned long val = std::strtoul(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || val < minVal || val > maxVal) {
        return false;
    }
    out = static_cast<uint32_t>(val);
    return true;
}

std::string makeAbsolutePath(const std::string& path) {
    if (path.empty() || path[0] == '/') {
        return path;
    }
    char cwd[4096];
    if (::getcwd(cwd, sizeof(cwd)) == nullptr) {
        return path;
    }
    return std::string(cwd) + "/" + path;
}

void printUsage(const char* prog) {
    std::cout << "Uzycie: " << prog << " [opcje]\n"
              << "  --uart <sciezka>         Port szeregowy (domyslnie: /dev/ttyACM0)\n"
              << "  --baud <predkosc>        Predkosc UART (domyslnie: 9600)\n"
              << "  --fifo <sciezka>         Czytaj z nazwanego potoku FIFO zamiast UART\n"
              << "  --mock-uart              Generator testowy bez plytki\n"
              << "  --port <port>            Port TCP serwera (domyslnie: " << kDefaultTcpPort << ")\n"
              << "  --mcast-port <port>      Port UDP multicast (domyslnie: " << kMulticastPort << ")\n"
              << "  --pid-file, -p <sciezka> Plik PID (domyslnie: /tmp/piszno_server.pid)\n"
              << "  --history-file <sciezka> Opcjonalny plik CSV dla historii\n"
              << "  --foreground, -f         Praca w terminalu (bez demonizacji)\n"
              << "  --help, -h               Pomoc\n";
}

bool parseArgs(int argc, char* argv[], ServerOptions& opts, bool& outHelp) {
    outHelp = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            outHelp = true;
            return true;
        } else if (arg == "--foreground" || arg == "-f") {
            opts.foreground = true;
        } else if (arg == "--mock-uart") {
            opts.mode = InputMode::Mock;
        } else if (arg == "--uart" && i + 1 < argc) {
            opts.mode = InputMode::Serial;
            opts.uartPath = argv[++i];
        } else if (arg == "--fifo" && i + 1 < argc) {
            opts.mode = InputMode::Fifo;
            opts.fifoPath = argv[++i];
        } else if (arg == "--baud" && i + 1 < argc) {
            if (!parseUintInRange(argv[++i], 1200U, 115200U, opts.baudRate)) {
                std::cerr << "Nieprawidlowa wartosc --baud.\n";
                return false;
            }
        } else if (arg == "--port" && i + 1 < argc) {
            uint32_t port = 0U;
            if (!parseUintInRange(argv[++i], 1U, 65535U, port)) {
                std::cerr << "Nieprawidlowy --port.\n";
                return false;
            }
            opts.tcpPort = static_cast<uint16_t>(port);
        } else if (arg == "--mcast-port" && i + 1 < argc) {
            uint32_t port = 0U;
            if (!parseUintInRange(argv[++i], 1U, 65535U, port)) {
                std::cerr << "Nieprawidlowy --mcast-port.\n";
                return false;
            }
            opts.mcastPort = static_cast<uint16_t>(port);
        } else if ((arg == "--pid-file" || arg == "-p") && i + 1 < argc) {
            opts.pidFile = argv[++i];
        } else if (arg == "--history-file" && i + 1 < argc) {
            opts.historyFile = argv[++i];
        } else {
            std::cerr << "Nieznany lub niekompletny argument: " << arg << "\n";
            return false;
        }
    }
    return true;
}

bool setNonBlocking(int fd) noexcept {
    const int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags < 0) {
        return false;
    }
    return ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

void setSocketTimeouts(int fd, int seconds) noexcept {
    struct timeval tv{};
    tv.tv_sec = seconds;
    tv.tv_usec = 0;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
}

bool daemonizeProcess() {
    const pid_t pid = ::fork();
    if (pid < 0) {
        return false;
    }
    if (pid > 0) {
        ::_exit(0);
    }
    if (::setsid() < 0) {
        return false;
    }
    ::umask(0);
    if (::chdir("/") != 0) {
        return false;
    }

    const int devNull = ::open("/dev/null", O_RDWR);
    if (devNull < 0) {
        return false;
    }
    ::dup2(devNull, STDIN_FILENO);
    ::dup2(devNull, STDOUT_FILENO);
    ::dup2(devNull, STDERR_FILENO);
    if (devNull > STDERR_FILENO) {
        ::close(devNull);
    }
    return true;
}

bool writePidFile(const std::string& path) {
    if (path.empty()) {
        return true;
    }
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        return false;
    }
    const std::string content = std::to_string(::getpid()) + "\n";
    const ssize_t written = ::write(fd, content.data(), content.size());
    ::close(fd);
    return written == static_cast<ssize_t>(content.size());
}

int createTcpListener(uint16_t port) {
    struct addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    const std::string portStr = std::to_string(port);
    struct addrinfo* res = nullptr;
    if (::getaddrinfo(nullptr, portStr.c_str(), &hints, &res) != 0) {
        return -1;
    }

    int listenFd = -1;
    for (struct addrinfo* it = res; it != nullptr; it = it->ai_next) {
        const int fd = ::socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd < 0) {
            continue;
        }
        int reuse = 1;
        ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
        if (::bind(fd, it->ai_addr, it->ai_addrlen) == 0 && ::listen(fd, 16) == 0) {
            listenFd = fd;
            break;
        }
        ::close(fd);
    }
    ::freeaddrinfo(res);

    if (listenFd >= 0 && !setNonBlocking(listenFd)) {
        ::close(listenFd);
        return -1;
    }
    return listenFd;
}

int createMulticastSocket(uint16_t mcastPort) {
    const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        return -1;
    }

    int reuse = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(mcastPort);

    if (::bind(fd, reinterpret_cast<const struct sockaddr*>(&addr), sizeof(addr)) != 0) {
        ::close(fd);
        return -1;
    }

    struct ip_mreq mreq{};
    if (::inet_pton(AF_INET, kMulticastGroup, &mreq.imr_multiaddr) != 1) {
        ::close(fd);
        return -1;
    }
    mreq.imr_interface.s_addr = htonl(INADDR_ANY);

    if (::setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) != 0) {
        ::close(fd);
        return -1;
    }

    if (!setNonBlocking(fd)) {
        ::close(fd);
        return -1;
    }
    return fd;
}

void handleMulticastRequests(int mcastFd, uint16_t tcpPort) {
    while (true) {
        uint8_t buf[128]{};
        struct sockaddr_in src{};
        socklen_t srcLen = sizeof(src);
        const ssize_t n = ::recvfrom(mcastFd, buf, sizeof(buf), 0, reinterpret_cast<struct sockaddr*>(&src), &srcLen);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (n == 0) {
            continue;
        }

        TlvFrame req{};
        size_t consumed = 0U;
        if (!decodeFrame(buf, static_cast<size_t>(n), req, &consumed)) {
            continue;
        }
        if (req.type != FrameType::Discover || !req.value.empty()) {
            continue;
        }

        const TlvFrame reply = makeAnnounceFrame(tcpPort);
        std::vector<uint8_t> wire;
        if (encodeFrame(reply.type, reply.value, wire)) {
            ::sendto(mcastFd, wire.data(), wire.size(), 0, reinterpret_cast<const struct sockaddr*>(&src), srcLen);
        }
    }
}

void storeAndLogSnapshot(SharedMemoryStore& store, const MeasurementSnapshot& snap, uint64_t nowMs) {
    bool recorded = false;
    std::vector<std::string> alarms;
    if (!store.submitMeasurement(snap, nowMs, &recorded, &alarms)) {
        logMsg(LOG_WARNING, "[STATE] Nie udalo sie zapisac pomiaru.");
        return;
    }
    if (recorded) {
        logMsg(LOG_INFO, "[UART] Zapisano probke ts=" + std::to_string(snap.timestamp) + " mask=0x" +
                             std::to_string(snap.validMask) + " (historia=" + std::to_string(store.historyCount()) +
                             ")");
    }
    for (const std::string& alarm : alarms) {
        logMsg(LOG_WARNING, "[ALARM] " + alarm);
    }
}

bool openInputSource(UartReader& reader, const ServerOptions& opts) {
    switch (opts.mode) {
        case InputMode::Serial:
            return reader.openDevice(opts.uartPath, opts.baudRate);
        case InputMode::Fifo:
            return reader.openFifo(opts.fifoPath);
        case InputMode::Mock:
            reader.enableMockMode();
            return true;
    }
    return false;
}

void handleClient(int clientFd, SharedMemoryStore& store) {
    setSocketTimeouts(clientFd, 15);

    while (!gStopRequested) {
        TlvFrame req{};
        const IoStatus st = recvFrame(clientFd, req);
        if (st == IoStatus::Eof || st == IoStatus::Error) {
            break;
        }

        TlvFrame resp{};
        switch (req.type) {
            case FrameType::MeasureGet: {
                if (!req.value.empty()) {
                    resp = makeErrorFrame(ErrorCode::ErrInvalidFrame);
                    break;
                }
                MeasurementSnapshot latest{};
                if (store.getLatest(latest)) {
                    resp = makeMeasureReplyFrame(latest);
                } else {
                    resp = makeErrorFrame(ErrorCode::ErrNoData);
                }
                break;
            }
            case FrameType::HistoryGet: {
                uint32_t sinceTs = 0U;
                uint16_t maxSnapshots = 0U;
                if (!parseHistoryGetPayload(req.value, sinceTs, maxSnapshots)) {
                    resp = makeErrorFrame(ErrorCode::ErrInvalidFrame);
                    break;
                }
                resp = makeHistoryReplyFrame(store.getHistory(sinceTs, maxSnapshots));
                break;
            }
            case FrameType::ConfigGet: {
                if (!req.value.empty()) {
                    resp = makeErrorFrame(ErrorCode::ErrInvalidFrame);
                    break;
                }
                resp = makeConfigReplyFrame(store.getConfig());
                break;
            }
            case FrameType::ConfigSet: {
                ConfigKey key = ConfigKey::MeasureIntervalMs;
                uint32_t rawVal = 0U;
                if (!parseConfigSetPayload(req.value, key, rawVal)) {
                    resp = makeErrorFrame(ErrorCode::ErrInvalidFrame);
                    break;
                }
                ErrorCode err = ErrorCode::ErrInvalidFrame;
                SharedConfigData updated{};
                if (!store.setConfig(key, rawVal, err, &updated)) {
                    resp = makeErrorFrame(err);
                } else {
                    logMsg(LOG_INFO, "[CONFIG] Zmiana klucza=" + std::to_string(static_cast<unsigned>(key)) +
                                         " wartosc=" + std::to_string(rawVal));
                    resp = makeConfigReplyFrame(updated);
                }
                break;
            }
            default:
                resp = makeErrorFrame(ErrorCode::ErrInvalidFrame);
                break;
        }

        if (sendFrame(clientFd, resp.type, resp.value) != IoStatus::Ok) {
            break;
        }
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    ServerOptions opts{};
    bool showHelp = false;
    if (!parseArgs(argc, argv, opts, showHelp)) {
        printUsage(argv[0]);
        return 1;
    }
    if (showHelp) {
        printUsage(argv[0]);
        return 0;
    }

    gForeground = opts.foreground;
    opts.pidFile = makeAbsolutePath(opts.pidFile);
    opts.historyFile = makeAbsolutePath(opts.historyFile);
    if (opts.mode == InputMode::Fifo) {
        opts.fifoPath = makeAbsolutePath(opts.fifoPath);
    }

    if (!opts.foreground && !daemonizeProcess()) {
        std::cerr << "Blad demonizacji: " << std::strerror(errno) << "\n";
        return 1;
    }

    ::openlog("piszno_server", LOG_PID, LOG_DAEMON);

    if (!installSignalHandlers()) {
        logMsg(LOG_ERR, "Nie udalo sie zainstalowac obslugi sygnalow.");
        ::closelog();
        return 1;
    }

    SharedMemoryStore store;
    if (!store.init(opts.historyFile)) {
        logMsg(LOG_ERR, "Nie udalo sie zainicjalizowac SharedMemoryStore (mmap/mutex).");
        ::closelog();
        return 1;
    }

    const int tcpListenFd = createTcpListener(opts.tcpPort);
    if (tcpListenFd < 0) {
        logMsg(LOG_ERR, "Nie udalo sie uruchomic nasluchu TCP na porcie " + std::to_string(opts.tcpPort) + ": " +
                            std::strerror(errno));
        store.destroy();
        ::closelog();
        return 1;
    }

    const int mcastFd = createMulticastSocket(opts.mcastPort);
    if (mcastFd < 0) {
        logMsg(LOG_WARNING, "UDP multicast niedostepny (" + std::string(std::strerror(errno)) + ") - dziala samo TCP.");
    }

    UartReader uartReader;
    uint64_t nextUartRetryMs = 0ULL;
    uint64_t lastMockMs = 0ULL;
    if (!openInputSource(uartReader, opts)) {
        logMsg(LOG_WARNING, "Nie udalo sie otworzyc zrodla pomiarow (" + std::string(std::strerror(errno)) +
                                ") - ponowie probe co 2 s.");
        nextUartRetryMs = monotonicMs() + 2000ULL;
    }

    if (!writePidFile(opts.pidFile)) {
        logMsg(LOG_WARNING, "Nie udalo sie zapisac pliku PID: " + opts.pidFile);
    }

    logMsg(LOG_INFO,
           "Start piszno_server: TCP=" + std::to_string(opts.tcpPort) + ", MCAST=" + kMulticastGroup + ":" +
               std::to_string(opts.mcastPort) +
               (opts.mode == InputMode::Mock ? ", zrodlo=MOCK"
                                             : (opts.mode == InputMode::Fifo ? ", zrodlo=FIFO:" + opts.fifoPath
                                                                             : ", zrodlo=UART:" + opts.uartPath)));

    while (!gStopRequested) {
        const uint64_t nowMs = monotonicMs();

        if (opts.mode == InputMode::Mock) {
            const uint32_t intervalMs = store.getConfig().measureIntervalMs;
            if (lastMockMs == 0ULL || nowMs - lastMockMs >= intervalMs) {
                lastMockMs = nowMs;
                storeAndLogSnapshot(store, uartReader.nextMockMeasurement(), nowMs);
            }
        } else if (!uartReader.isOpen() && nowMs >= nextUartRetryMs) {
            if (openInputSource(uartReader, opts)) {
                logMsg(LOG_INFO, "[UART] Podlaczono zrodlo danych.");
            } else {
                nextUartRetryMs = nowMs + 2000ULL;
            }
        }

        struct pollfd fds[3]{};
        fds[0].fd = tcpListenFd;
        fds[0].events = POLLIN;
        fds[1].fd = mcastFd;
        fds[1].events = POLLIN;
        fds[2].fd = (opts.mode != InputMode::Mock && uartReader.isOpen()) ? uartReader.fd() : -1;
        fds[2].events = POLLIN;

        const int rc = ::poll(fds, 3, 250);
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            logMsg(LOG_ERR, std::string("Blad poll(): ") + std::strerror(errno));
            break;
        }
        if (rc == 0) {
            continue;
        }

        if (mcastFd >= 0 && (fds[1].revents & POLLIN) != 0) {
            handleMulticastRequests(mcastFd, opts.tcpPort);
        }

        if (fds[2].fd >= 0) {
            if ((fds[2].revents & POLLIN) != 0) {
                std::vector<MeasurementSnapshot> snapshots;
                const IoStatus st = uartReader.readAvailable(snapshots);
                const uint64_t sampleMs = monotonicMs();
                for (const MeasurementSnapshot& snap : snapshots) {
                    storeAndLogSnapshot(store, snap, sampleMs);
                }
                if (st == IoStatus::Eof || st == IoStatus::Error) {
                    logMsg(LOG_WARNING, "[UART] Rozlaczono lub blad odczytu - ponowie probe.");
                    uartReader.close();
                    nextUartRetryMs = monotonicMs() + 2000ULL;
                }
            } 
            if (uartReader.isOpen() &&
                (fds[2].revents & (POLLHUP | POLLERR | POLLNVAL)) != 0) {
                logMsg(LOG_WARNING, "[UART] Utracono urzadzenie - ponowie probe.");
                uartReader.close();
                nextUartRetryMs = monotonicMs() + 2000ULL;
            }
        }

        if ((fds[0].revents & POLLIN) != 0) {
            while (!gStopRequested) {
                struct sockaddr_in clientAddr{};
                socklen_t clientLen = sizeof(clientAddr);
                const int clientFd = ::accept(tcpListenFd, reinterpret_cast<struct sockaddr*>(&clientAddr), &clientLen);
                if (clientFd < 0) {
                    if (errno == EINTR) {
                        continue;
                    }
                    break;
                }

                char ipBuf[INET_ADDRSTRLEN]{};
                ::inet_ntop(AF_INET, &clientAddr.sin_addr, ipBuf, sizeof(ipBuf));
                logMsg(LOG_INFO, std::string("[TCP] Nowe polaczenie: ") + ipBuf);

                std::fflush(nullptr);
                const pid_t childPid = ::fork();
                if (childPid == 0) {
                    ::close(tcpListenFd);
                    if (mcastFd >= 0) {
                        ::close(mcastFd);
                    }
                    uartReader.close();
                    handleClient(clientFd, store);
                    ::close(clientFd);
                    store.destroy();
                    ::closelog();
                    ::_exit(0);
                }
                if (childPid < 0) {
                    logMsg(LOG_ERR, std::string("Blad fork(): ") + std::strerror(errno));
                }
                ::close(clientFd);
            }
        }
    }

    logMsg(LOG_INFO, "Zatrzymywanie piszno_server...");
    uartReader.close();
    if (mcastFd >= 0) {
        ::close(mcastFd);
    }
    ::close(tcpListenFd);
    store.destroy();
    if (!opts.pidFile.empty()) {
        ::unlink(opts.pidFile.c_str());
    }
    ::closelog();
    return 0;
}