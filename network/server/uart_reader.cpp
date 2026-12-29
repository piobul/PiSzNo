#include "uart_reader.hpp"

#include <fcntl.h>
#include <termios.h>
#include <unistd.h>

#include <cctype>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <utility>

namespace piszno::net {

namespace {

std::string trim(const std::string& s) {
    size_t start = 0U;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])) != 0) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1U])) != 0) {
        --end;
    }
    return s.substr(start, end - start);
}

bool startsWith(const std::string& s, const char* prefix) noexcept {
    const size_t prefixLen = std::strlen(prefix);
    return s.size() >= prefixLen && s.compare(0U, prefixLen, prefix) == 0;
}

bool stripSuffix(std::string& s, const char* suffix) {
    const size_t suffixLen = std::strlen(suffix);
    if (s.size() >= suffixLen && s.compare(s.size() - suffixLen, suffixLen, suffix) == 0) {
        s.erase(s.size() - suffixLen);
        s = trim(s);
        return true;
    }
    return false;
}

bool isTimestampBracketTag(const std::string& tag) noexcept {
    if (tag.empty()) {
        return false;
    }
    for (char c : tag) {
        const unsigned char uc = static_cast<unsigned char>(c);
        if (std::isdigit(uc) == 0 && c != '-' && c != ':' && c != ' ') {
            return false;
        }
    }
    return true;
}

bool parseTempField(const std::string& raw, int32_t& outX100) {
    std::string s = trim(raw);
    if (s.empty() || s == "BLAD") {
        return false;
    }
    if (!stripSuffix(s, "\xC2\xB0" "C")) {
        stripSuffix(s, "C");
    }
    return UartReader::parseFixedX100(s, outX100);
}

bool parseHumidityField(const std::string& raw, int32_t& outX100) {
    std::string s = trim(raw);
    if (s.empty() || s == "BLAD") {
        return false;
    }
    if (!stripSuffix(s, "%RH")) {
        stripSuffix(s, "%");
    }
    if (!UartReader::parseFixedX100(s, outX100)) {
        return false;
    }
    return outX100 >= 0 && outX100 <= 10000;
}

bool parsePressureField(const std::string& raw, int32_t& outPa) {
    std::string s = trim(raw);
    if (s.empty() || s == "BLAD") {
        return false;
    }
    stripSuffix(s, "hPa");
    if (!UartReader::parseFixedX100(s, outPa)) {
        return false;
    }
    return outPa > 0 && outPa <= 120000;
}

bool baudToTermios(uint32_t baudRate, speed_t& outSpeed) noexcept {
    switch (baudRate) {
        case 9600U:
            outSpeed = B9600;
            return true;
        case 19200U:
            outSpeed = B19200;
            return true;
        case 38400U:
            outSpeed = B38400;
            return true;
        case 57600U:
            outSpeed = B57600;
            return true;
        case 115200U:
            outSpeed = B115200;
            return true;
        default:
            return false;
    }
}

}  // namespace

UartReader::~UartReader() noexcept { close(); }

UartReader::UartReader(UartReader&& other) noexcept
    : fd_(other.fd_),
      ownsFd_(other.ownsFd_),
      mockMode_(other.mockMode_),
      discardingOverlongLine_(other.discardingOverlongLine_),
      lineBuffer_(std::move(other.lineBuffer_)),
      mockStep_(other.mockStep_) {
    other.fd_ = -1;
    other.ownsFd_ = false;
    other.mockMode_ = false;
    other.discardingOverlongLine_ = false;
}

UartReader& UartReader::operator=(UartReader&& other) noexcept {
    if (this != &other) {
        close();
        fd_ = other.fd_;
        ownsFd_ = other.ownsFd_;
        mockMode_ = other.mockMode_;
        discardingOverlongLine_ = other.discardingOverlongLine_;
        lineBuffer_ = std::move(other.lineBuffer_);
        mockStep_ = other.mockStep_;
        other.fd_ = -1;
        other.ownsFd_ = false;
        other.mockMode_ = false;
        other.discardingOverlongLine_ = false;
    }
    return *this;
}

bool UartReader::configureTermios(int fd, uint32_t baudRate) noexcept {
    if (::isatty(fd) == 0) {
        return true;
    }

    speed_t speed = B9600;
    if (!baudToTermios(baudRate, speed)) {
        return false;
    }

    struct termios tty{};
    if (::tcgetattr(fd, &tty) != 0) {
        return false;
    }

    ::cfsetispeed(&tty, speed);
    ::cfsetospeed(&tty, speed);

    // 8N1, local line, enable receiver, disable HUPCL (do not drop DTR/RTS on close).
    tty.c_cflag &= ~static_cast<tcflag_t>(PARENB | CSTOPB | CSIZE | HUPCL);
    tty.c_cflag |= static_cast<tcflag_t>(CS8 | CREAD | CLOCAL);
#ifdef CRTSCTS
    tty.c_cflag &= ~static_cast<tcflag_t>(CRTSCTS);
#endif

    // Raw non-canonical mode with software flow control and echo disabled.
    tty.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO | ECHOE | ECHONL | ISIG);
    tty.c_iflag &=
        ~static_cast<tcflag_t>(IXON | IXOFF | IXANY | IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL);
    tty.c_oflag &= ~static_cast<tcflag_t>(OPOST | ONLCR);

    tty.c_cc[VMIN] = 1;
    tty.c_cc[VTIME] = 0;

    return ::tcsetattr(fd, TCSANOW, &tty) == 0;
}

bool UartReader::openDevice(const std::string& devicePath, uint32_t baudRate) {
    close();

    const int fd = ::open(devicePath.c_str(), O_RDONLY | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        return false;
    }
    if (!configureTermios(fd, baudRate)) {
        ::close(fd);
        return false;
    }

    fd_ = fd;
    ownsFd_ = true;
    mockMode_ = false;
    return true;
}

bool UartReader::openFifo(const std::string& fifoPath) {
    close();

    const int fd = ::open(fifoPath.c_str(), O_RDWR | O_NONBLOCK);
    if (fd < 0) {
        return false;
    }

    fd_ = fd;
    ownsFd_ = true;
    mockMode_ = false;
    return true;
}

void UartReader::attachFd(int fd, bool takeOwnership) noexcept {
    close();
    fd_ = fd;
    ownsFd_ = takeOwnership;
    mockMode_ = false;
}

void UartReader::enableMockMode() noexcept {
    close();
    mockMode_ = true;
    mockStep_ = 0U;
}

void UartReader::close() noexcept {
    if (fd_ >= 0 && ownsFd_) {
        ::close(fd_);
    }
    fd_ = -1;
    ownsFd_ = false;
    mockMode_ = false;
    discardingOverlongLine_ = false;
    lineBuffer_.clear();
}

void UartReader::handleCompletedLine(const std::string& line, uint32_t timestamp,
                                     std::vector<MeasurementSnapshot>& outSnapshots) const {
    MeasurementSnapshot snapshot{};
    if (parseMeasurementLine(line, timestamp, snapshot)) {
        outSnapshots.push_back(snapshot);
    }
}

IoStatus UartReader::readAvailable(std::vector<MeasurementSnapshot>& outSnapshots, uint32_t timestampNow) {
    if (fd_ < 0) {
        return IoStatus::Error;
    }

    const uint32_t ts = (timestampNow == 0U) ? static_cast<uint32_t>(std::time(nullptr)) : timestampNow;

    char chunk[256];
    while (true) {
        const ssize_t rc = ::read(fd_, chunk, sizeof(chunk));
        if (rc > 0) {
            for (ssize_t i = 0; i < rc; ++i) {
                const char c = chunk[i];
                if (c == '\n') {
                    if (!discardingOverlongLine_) {
                        if (!lineBuffer_.empty() && lineBuffer_.back() == '\r') {
                            lineBuffer_.pop_back();
                        }
                        handleCompletedLine(lineBuffer_, ts, outSnapshots);
                    }
                    lineBuffer_.clear();
                    discardingOverlongLine_ = false;
                } else if (!discardingOverlongLine_) {
                    if (lineBuffer_.size() < kMaxLineLength) {
                        lineBuffer_.push_back(c);
                    } else {
                        lineBuffer_.clear();
                        discardingOverlongLine_ = true;
                    }
                }
            }
        } else if (rc == 0) {
            // Na porcie tty 0 moze oznaczac brak kolejnych bajtow zamiast EOF.
            // Fizyczne odpiecie USB zglosza POLLHUP/POLLERR lub errno=EIO/ENODEV.
            if (::isatty(fd_) != 0) {
                return IoStatus::Ok;
            }
            return IoStatus::Eof;
        } else {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return IoStatus::Ok;
            }
            return IoStatus::Error;
        }
    }
}

MeasurementSnapshot UartReader::nextMockMeasurement(uint32_t timestampNow) noexcept {
    const uint32_t phase = mockStep_ % 20U;
    const int32_t tri = (phase <= 10U) ? static_cast<int32_t>(phase) : static_cast<int32_t>(20U - phase);
    ++mockStep_;

    MeasurementSnapshot snap{};
    snap.timestamp = (timestampNow == 0U) ? static_cast<uint32_t>(std::time(nullptr)) : timestampNow;
    snap.validMask = static_cast<uint8_t>(kValidDht11Temp | kValidDht11Hum | kValidDs18b20Temp | kValidBmp280Press);
    snap.dht11TempX100 = 2100 + tri * 40;     // 21.00 .. 25.00 C
    snap.dht11HumX100 = 4500 + tri * 150;     // 45.00 .. 60.00 %RH
    snap.ds18b20TempX100 = 2050 + tri * 35;   // 20.50 .. 24.00 C
    snap.bmp280PressPa = 100800 + tri * 100;  // 1008.00 .. 1018.00 hPa
    return snap;
}

bool UartReader::parseFixedX100(const std::string& text, int32_t& outValue) noexcept {
    const std::string s = trim(text);
    if (s.empty()) {
        return false;
    }

    size_t idx = 0U;
    bool negative = false;
    if (s[idx] == '-' || s[idx] == '+') {
        negative = (s[idx] == '-');
        ++idx;
    }

    int64_t intPart = 0;
    size_t intDigits = 0U;
    while (idx < s.size() && std::isdigit(static_cast<unsigned char>(s[idx])) != 0) {
        const int64_t digit = static_cast<int64_t>(s[idx] - '0');
        if (intPart > (20000000LL - digit) / 10LL) {
            return false;
        }
        intPart = intPart * 10LL + digit;
        ++intDigits;
        ++idx;
    }
    if (intDigits == 0U) {
        return false;
    }

    int64_t fracPart = 0;
    bool roundUp = false;
    if (idx < s.size() && s[idx] == '.') {
        ++idx;
        size_t fracDigits = 0U;
        while (idx < s.size() && std::isdigit(static_cast<unsigned char>(s[idx])) != 0) {
            const int64_t digit = static_cast<int64_t>(s[idx] - '0');
            ++fracDigits;
            if (fracDigits == 1U) {
                fracPart += digit * 10LL;
            } else if (fracDigits == 2U) {
                fracPart += digit;
            } else if (fracDigits == 3U && digit >= 5LL) {
                roundUp = true;
            }
            ++idx;
        }
        if (fracDigits == 0U) {
            return false;
        }
    }

    if (idx != s.size()) {
        return false;
    }

    int64_t combined = intPart * 100LL + fracPart + (roundUp ? 1LL : 0LL);
    if (negative) {
        combined = -combined;
    }
    outValue = static_cast<int32_t>(combined);
    return true;
}

bool UartReader::parseMeasurementLine(const std::string& line, uint32_t timestamp, MeasurementSnapshot& outSnapshot) {
    const std::string trimmed = trim(line);
    if (trimmed.empty()) {
        return false;
    }

    std::string body = trimmed;
    if (body[0] == '[') {
        const size_t closePos = body.find(']');
        if (closePos == std::string::npos) {
            return false;
        }
        const std::string tag = body.substr(1U, closePos - 1U);
        if (!isTimestampBracketTag(tag)) {
            return false;
        }
        body = trim(body.substr(closePos + 1U));
    }

    MeasurementSnapshot parsed{};
    parsed.timestamp = timestamp;

    size_t start = 0U;
    while (start <= body.size()) {
        const size_t sep = body.find('|', start);
        const size_t end = (sep == std::string::npos) ? body.size() : sep;
        const std::string segment = trim(body.substr(start, end - start));

        if (startsWith(segment, "DHT11:")) {
            const std::string rest = trim(segment.substr(6U));
            if (!rest.empty() && rest != "BLAD") {
                const size_t comma = rest.find(',');
                if (comma != std::string::npos) {
                    int32_t tVal = 0;
                    if (parseTempField(rest.substr(0U, comma), tVal)) {
                        parsed.dht11TempX100 = tVal;
                        parsed.validMask = static_cast<uint8_t>(parsed.validMask | kValidDht11Temp);
                    }
                    int32_t hVal = 0;
                    if (parseHumidityField(rest.substr(comma + 1U), hVal)) {
                        parsed.dht11HumX100 = hVal;
                        parsed.validMask = static_cast<uint8_t>(parsed.validMask | kValidDht11Hum);
                    }
                } else {
                    int32_t tVal = 0;
                    if (parseTempField(rest, tVal)) {
                        parsed.dht11TempX100 = tVal;
                        parsed.validMask = static_cast<uint8_t>(parsed.validMask | kValidDht11Temp);
                    }
                }
            }
        } else if (startsWith(segment, "Sonda:")) {
            int32_t sVal = 0;
            if (parseTempField(segment.substr(6U), sVal)) {
                parsed.ds18b20TempX100 = sVal;
                parsed.validMask = static_cast<uint8_t>(parsed.validMask | kValidDs18b20Temp);
            }
        } else if (startsWith(segment, "BMP280:")) {
            int32_t pVal = 0;
            if (parsePressureField(segment.substr(7U), pVal)) {
                parsed.bmp280PressPa = pVal;
                parsed.validMask = static_cast<uint8_t>(parsed.validMask | kValidBmp280Press);
            }
        }

        if (sep == std::string::npos) {
            break;
        }
        start = sep + 1U;
    }

    if (parsed.validMask == 0U) {
        return false;
    }

    outSnapshot = parsed;
    return true;
}

}  // namespace piszno::net