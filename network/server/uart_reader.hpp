#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "tlv.hpp"

namespace piszno::net {

/**
 * @brief Non-blocking UART / FIFO reader and fixed-point x100 measurement line parser.
 *
 * Parses lines matching docs/protocol.md section 1:
 *   [2026-11-15 12:00:02] DHT11: 23.0 C, 45% | Sonda: 21.56 C | BMP280: 1013.25 hPa
 *
 * Also supports Linux FIFO testing (without hardware) and a deterministic mock generator.
 */
class UartReader {
  public:
    static constexpr size_t kMaxLineLength = 512U;
    static constexpr uint32_t kDefaultBaudRate = 9600U;

    UartReader() noexcept = default;
    ~UartReader() noexcept;

    UartReader(const UartReader&) = delete;
    UartReader& operator=(const UartReader&) = delete;

    UartReader(UartReader&& other) noexcept;
    UartReader& operator=(UartReader&& other) noexcept;

    /**
     * @brief Opens a serial device (e.g. /dev/ttyUSB0 or /dev/ttyACM0) non-blockingly at 8N1.
     */
    bool openDevice(const std::string& devicePath, uint32_t baudRate = kDefaultBaudRate);

    /**
     * @brief Opens a Linux named pipe (FIFO) for hardware-free testing.
     *
     * Uses O_RDWR | O_NONBLOCK so external writers (e.g. `echo ... > fifo`) can connect and
     * close repeatedly without triggering spurious EOF/POLLHUP on Linux.
     */
    bool openFifo(const std::string& fifoPath);

    /**
     * @brief Attaches an already opened descriptor (e.g. a pipe in unit tests).
     */
    void attachFd(int fd, bool takeOwnership = true) noexcept;

    /**
     * @brief Enables software mock mode (no hardware or file descriptor required).
     */
    void enableMockMode() noexcept;

    /**
     * @brief Closes the underlying file descriptor if owned and clears buffered partial data.
     */
    void close() noexcept;

    bool isOpen() const noexcept { return fd_ >= 0; }
    bool isMockMode() const noexcept { return mockMode_; }
    int fd() const noexcept { return fd_; }

    /**
     * @brief Drains currently available bytes non-blockingly and parses all completed lines.
     *
     * Incomplete trailing bytes remain buffered for subsequent calls.
     *
     * @param outSnapshots Appends successfully parsed measurement snapshots.
     * @param timestampNow Unix epoch seconds to stamp snapshots (0 = use current time(nullptr)).
     * @return IoStatus::Ok when drained (including EAGAIN), IoStatus::Eof on peer close, or Error.
     */
    IoStatus readAvailable(std::vector<MeasurementSnapshot>& outSnapshots,
                           uint32_t timestampNow = 0U);

    /**
     * @brief Generates the next deterministic mock measurement snapshot (--mock-uart mode).
     *
     * @param timestampNow Unix epoch seconds to stamp the snapshot (0 = use current time(nullptr)).
     */
    MeasurementSnapshot nextMockMeasurement(uint32_t timestampNow = 0U) noexcept;

    /**
     * @brief Parses a single UART text line into a MeasurementSnapshot (fixed-point x100).
     *
     * Event log lines (e.g. [SD], [BTN]), malformed lines, and lines where every sensor reports
     * BLAD return false.
     */
    static bool parseMeasurementLine(const std::string& line, uint32_t timestamp,
                                     MeasurementSnapshot& outSnapshot);

    /**
     * @brief Parses a decimal numeric string strictly into integer fixed-point x100.
     *
     * Supports optional leading sign and fractional digits (rounds the 3rd digit half-up).
     */
    static bool parseFixedX100(const std::string& text, int32_t& outValue) noexcept;

  private:
    static bool configureTermios(int fd, uint32_t baudRate) noexcept;
    void handleCompletedLine(const std::string& line, uint32_t timestamp,
                             std::vector<MeasurementSnapshot>& outSnapshots) const;

    int fd_ = -1;
    bool ownsFd_ = false;
    bool mockMode_ = false;
    bool discardingOverlongLine_ = false;
    std::string lineBuffer_{};
    uint32_t mockStep_ = 0U;
};

}  // namespace piszno::net