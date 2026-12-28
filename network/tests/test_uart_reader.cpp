#undef NDEBUG
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "../server/uart_reader.hpp"

namespace {

void writeAllExact(int fd, const std::string& data) {
    const ssize_t rc = ::write(fd, data.data(), data.size());
    assert(rc == static_cast<ssize_t>(data.size()));
}

void testFixedPointParser() {
    int32_t val = 0;
    assert(piszno::net::UartReader::parseFixedX100("23.0", val) && val == 2300);
    assert(piszno::net::UartReader::parseFixedX100("45", val) && val == 4500);
    assert(piszno::net::UartReader::parseFixedX100("21.56", val) && val == 2156);
    assert(piszno::net::UartReader::parseFixedX100("1013.25", val) && val == 101325);
    assert(piszno::net::UartReader::parseFixedX100("-4.25", val) && val == -425);
    assert(piszno::net::UartReader::parseFixedX100("-0.5", val) && val == -50);
    assert(piszno::net::UartReader::parseFixedX100("21.999", val) && val == 2200);

    // Invalid inputs must fail cleanly
    assert(!piszno::net::UartReader::parseFixedX100("", val));
    assert(!piszno::net::UartReader::parseFixedX100("23.", val));
    assert(!piszno::net::UartReader::parseFixedX100(".5", val));
    assert(!piszno::net::UartReader::parseFixedX100("23.5x", val));
    assert(!piszno::net::UartReader::parseFixedX100("99999999", val));
}

void testMeasurementLineParsing() {
    piszno::net::MeasurementSnapshot snap{};

    // Full protocol.md line
    assert(piszno::net::UartReader::parseMeasurementLine(
        "[2026-11-15 12:00:02] DHT11: 23.0 C, 45% | Sonda: 21.56 C | BMP280: 1013.25 hPa", 1731672002U, snap));
    assert(snap.timestamp == 1731672002U);
    assert(snap.validMask == (piszno::net::kValidDht11Temp | piszno::net::kValidDht11Hum |
                              piszno::net::kValidDs18b20Temp | piszno::net::kValidBmp280Press));
    assert(snap.dht11TempX100 == 2300);
    assert(snap.dht11HumX100 == 4500);
    assert(snap.ds18b20TempX100 == 2156);
    assert(snap.bmp280PressPa == 101325);

    // Partial failure with BLAD and negative probe temperature
    assert(piszno::net::UartReader::parseMeasurementLine(
        "[2026-11-15 12:00:04] DHT11: BLAD, 52% | Sonda: -4.25 C | BMP280: BLAD", 1731672004U, snap));
    assert(snap.validMask == (piszno::net::kValidDht11Hum | piszno::net::kValidDs18b20Temp));
    assert(snap.dht11HumX100 == 5200);
    assert(snap.ds18b20TempX100 == -425);

    // Whole DHT11 BLAD
    assert(piszno::net::UartReader::parseMeasurementLine(
        "[2026-11-15 12:00:06] DHT11: BLAD | Sonda: BLAD | BMP280: 998.5 hPa", 1731672006U, snap));
    assert(snap.validMask == piszno::net::kValidBmp280Press);
    assert(snap.bmp280PressPa == 99850);

    // Lines that must be ignored
    assert(!piszno::net::UartReader::parseMeasurementLine(
        "[2026-11-15 12:00:08] DHT11: BLAD | Sonda: BLAD | BMP280: BLAD", 100U, snap));
    assert(!piszno::net::UartReader::parseMeasurementLine("[SD] Saved 10 records", 100U, snap));
    assert(!piszno::net::UartReader::parseMeasurementLine("[BTN] Pressed SW0", 100U, snap));
    assert(!piszno::net::UartReader::parseMeasurementLine("random noise", 100U, snap));
}

void testNonBlockingPipeChunkedAndOverlongLines() {
    int fds[2]{-1, -1};
    assert(::pipe(fds) == 0);
    const int flags = ::fcntl(fds[0], F_GETFL, 0);
    assert(flags >= 0);
    assert(::fcntl(fds[0], F_SETFL, flags | O_NONBLOCK) == 0);

    piszno::net::UartReader reader;
    reader.attachFd(fds[0], true);
    assert(reader.isOpen());
    assert(reader.fd() == fds[0]);

    // First half of line -> no completed snapshot yet
    writeAllExact(fds[1], "[2026-11-15 12:00:02] DHT11: 24.5 C, ");
    std::vector<piszno::net::MeasurementSnapshot> out;
    assert(reader.readAvailable(out, 5000U) == piszno::net::IoStatus::Ok);
    assert(out.empty());

    // Remainder + event log + overlong garbage line + valid line
    std::string garbage(piszno::net::UartReader::kMaxLineLength + 50U, 'X');
    writeAllExact(fds[1],
                  "50% | Sonda: 22.10 C | BMP280: 1012.00 hPa\r\n"
                  "[SD] OK\r\n" +
                      garbage +
                      "\r\n"
                      "DHT11: 25.0 C, 40% | Sonda: 23.00 C | BMP280: 1010.50 hPa\r\n");

    assert(reader.readAvailable(out, 5002U) == piszno::net::IoStatus::Ok);
    assert(out.size() == 2U);
    assert(out[0].dht11TempX100 == 2450);
    assert(out[0].ds18b20TempX100 == 2210);
    assert(out[0].bmp280PressPa == 101200);
    assert(out[1].dht11TempX100 == 2500);
    assert(out[1].bmp280PressPa == 101050);

    ::close(fds[1]);
    assert(reader.readAvailable(out, 5004U) == piszno::net::IoStatus::Eof);
}

void testFifoAndMockMode() {
    const std::string fifoPath = "/tmp/piszno_test_uart_" + std::to_string(::getpid()) + ".fifo";
    std::remove(fifoPath.c_str());
    assert(::mkfifo(fifoPath.c_str(), 0600) == 0);

    piszno::net::UartReader reader;
    assert(reader.openFifo(fifoPath));

    const int writerFd = ::open(fifoPath.c_str(), O_WRONLY | O_NONBLOCK);
    assert(writerFd >= 0);
    writeAllExact(writerFd, "[2026-11-15 12:00:10] DHT11: 22.0 C, 48% | Sonda: 21.00 C | BMP280: 1009.25 hPa\n");
    ::close(writerFd);

    std::vector<piszno::net::MeasurementSnapshot> out;
    assert(reader.readAvailable(out, 7000U) == piszno::net::IoStatus::Ok);
    assert(out.size() == 1U);
    assert(out[0].timestamp == 7000U);
    assert(out[0].bmp280PressPa == 100925);

    reader.close();
    std::remove(fifoPath.c_str());

    // Mock mode check
    reader.enableMockMode();
    assert(reader.isMockMode());
    const auto m1 = reader.nextMockMeasurement(8000U);
    const auto m2 = reader.nextMockMeasurement(8002U);
    assert(m1.timestamp == 8000U && m2.timestamp == 8002U);
    assert(m1.validMask == (piszno::net::kValidDht11Temp | piszno::net::kValidDht11Hum |
                            piszno::net::kValidDs18b20Temp | piszno::net::kValidBmp280Press));
    assert(m2.dht11TempX100 > m1.dht11TempX100);
}

}  // namespace

int main() {
    testFixedPointParser();
    testMeasurementLineParsing();
    testNonBlockingPipeChunkedAndOverlongLines();
    testFifoAndMockMode();
    return 0;
}