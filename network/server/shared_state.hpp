#pragma once

#include <pthread.h>
#include <sys/types.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "protocol_defs.hpp"

namespace piszno::net {

/**
 * @brief Shared memory layout mapped via mmap(MAP_SHARED | MAP_ANONYMOUS) across forked processes.
 */
struct SharedStateBlock {
    static constexpr size_t kHistoryCapacity = 512U;

    pthread_mutex_t mutex{};
    bool hasLatest = false;
    MeasurementSnapshot latest{};
    MeasurementSnapshot history[kHistoryCapacity]{};
    size_t historyHead = 0U;
    size_t historyCount = 0U;
    uint64_t lastSampleMonoMs = 0U;
    SharedConfigData config{};
};

/**
 * @brief Process-safe RAII manager for SharedStateBlock, circular history, config, and CSV backup.
 */
class SharedMemoryStore {
   public:
    SharedMemoryStore() noexcept = default;
    ~SharedMemoryStore() noexcept;

    SharedMemoryStore(const SharedMemoryStore&) = delete;
    SharedMemoryStore& operator=(const SharedMemoryStore&) = delete;

    SharedMemoryStore(SharedMemoryStore&& other) noexcept;
    SharedMemoryStore& operator=(SharedMemoryStore&& other) noexcept;

    /**
     * @brief Allocates shared memory via mmap, initializes process-shared mutex, and loads CSV history.
     *
     * @param csvPath Optional path to persistent CSV history file (empty string disables CSV).
     * @return true if mmap and mutex initialization succeeded.
     */
    bool init(const std::string& csvPath = "");

    /**
     * @brief Unmaps shared memory (and destroys the mutex if called from the creator process).
     */
    void destroy() noexcept;

    bool isValid() const noexcept { return block_ != nullptr; }

    /**
     * @brief Submits a parsed UART measurement snapshot if MEASURE_INTERVAL_MS has elapsed.
     *
     * @param snapshot Parsed sensor values stamped with Unix epoch time.
     * @param nowMonoMs Monotonic timestamp in milliseconds used to enforce measureIntervalMs.
     * @param outRecorded Optional flag set to true if the sample was stored in history/CSV.
     * @param outAlarms Optional list of human-readable alarm messages triggered by thresholds.
     * @return true if the operation succeeded (even if skipped due to interval throttling).
     */
    bool submitMeasurement(const MeasurementSnapshot& snapshot, uint64_t nowMonoMs, bool* outRecorded = nullptr,
                           std::vector<std::string>* outAlarms = nullptr);

    /**
     * @brief Copies the latest recorded measurement snapshot under lock.
     *
     * @return true if at least one measurement exists, false if no data has been recorded yet.
     */
    bool getLatest(MeasurementSnapshot& outSnapshot) const;

    /**
     * @brief Retrieves historical snapshots ordered from oldest to newest.
     *
     * @param sinceTs Minimum Unix timestamp (0 = return all available snapshots).
     * @param maxSnapshots Maximum number of newest matching snapshots to return (0 = no cap).
     */
    std::vector<MeasurementSnapshot> getHistory(uint32_t sinceTs = 0U, uint16_t maxSnapshots = 0U) const;

    /**
     * @brief Returns a thread/process-safe copy of the shared configuration.
     */
    SharedConfigData getConfig() const;

    /**
     * @brief Validates and updates a single configuration parameter under lock.
     *
     * @param key Target configuration parameter key.
     * @param rawValue New raw 32-bit value (cast to int32_t for signed temperature keys).
     * @param outError Set to ErrUnknownConfigKey or ErrInvalidConfigValue on failure.
     * @param outNewConfig Optional pointer receiving the full updated configuration.
     * @return true if the parameter was valid and updated.
     */
    bool setConfig(ConfigKey key, uint32_t rawValue, ErrorCode& outError, SharedConfigData* outNewConfig = nullptr);

    /**
     * @brief Returns the number of snapshots currently buffered in shared history.
     */
    size_t historyCount() const;

   private:
    void pushHistoryLocked(const MeasurementSnapshot& snapshot) noexcept;
    void evaluateAlarmsLocked(const MeasurementSnapshot& snapshot, std::vector<std::string>& outAlarms) const;
    void loadFromCsv();
    void appendToCsv(const MeasurementSnapshot& snapshot) const;

    SharedStateBlock* block_ = nullptr;
    pid_t ownerPid_ = -1;
    std::string csvPath_{};
};

}  // namespace piszno::net