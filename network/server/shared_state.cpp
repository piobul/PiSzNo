#include "shared_state.hpp"

#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <utility>

namespace piszno::net {

namespace {

constexpr int32_t kMinAllowedTempThresholdX100 = -5500;
constexpr int32_t kMaxAllowedTempThresholdX100 = 12500;
constexpr uint32_t kMinAllowedPressThresholdX100 = 30000U;
constexpr uint32_t kMaxAllowedPressThresholdX100 = 110000U;
constexpr uint32_t kMaxAllowedHumThresholdX100 = 10000U;

bool parseCsvLine(const std::string& line, MeasurementSnapshot& out) noexcept {
    if (line.empty() || line[0] == '#' || line.rfind("timestamp,", 0) == 0) {
        return false;
    }

    std::stringstream ss(line);
    std::string token;
    long long fields[6]{};

    for (size_t i = 0; i < 6U; ++i) {
        if (!std::getline(ss, token, ',')) {
            return false;
        }
        char* endPtr = nullptr;
        errno = 0;
        const long long val = std::strtoll(token.c_str(), &endPtr, 10);
        if (errno == ERANGE || endPtr == token.c_str() || *endPtr != '\0') {
            return false;
        }
        fields[i] = val;
    }

    if (fields[0] < 0 || fields[0] > 0xFFFFFFFFLL || fields[1] < 0 || fields[1] > 0xFFLL) {
        return false;
    }

    out.timestamp = static_cast<uint32_t>(fields[0]);
    out.validMask = static_cast<uint8_t>(fields[1]);
    out.dht11TempX100 = static_cast<int32_t>(fields[2]);
    out.dht11HumX100 = static_cast<int32_t>(fields[3]);
    out.ds18b20TempX100 = static_cast<int32_t>(fields[4]);
    out.bmp280PressPa = static_cast<int32_t>(fields[5]);
    return out.validMask != 0U;
}

}  // namespace

SharedMemoryStore::~SharedMemoryStore() noexcept { destroy(); }

SharedMemoryStore::SharedMemoryStore(SharedMemoryStore&& other) noexcept
    : block_(other.block_), ownerPid_(other.ownerPid_), csvPath_(std::move(other.csvPath_)) {
    other.block_ = nullptr;
    other.ownerPid_ = -1;
}

SharedMemoryStore& SharedMemoryStore::operator=(SharedMemoryStore&& other) noexcept {
    if (this != &other) {
        destroy();
        block_ = other.block_;
        ownerPid_ = other.ownerPid_;
        csvPath_ = std::move(other.csvPath_);
        other.block_ = nullptr;
        other.ownerPid_ = -1;
    }
    return *this;
}

bool SharedMemoryStore::init(const std::string& csvPath) {
    destroy();

    void* mem = ::mmap(nullptr, sizeof(SharedStateBlock), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) {
        return false;
    }

    auto* blk = static_cast<SharedStateBlock*>(mem);
    std::memset(blk, 0, sizeof(SharedStateBlock));
    blk->config = SharedConfigData{};

    pthread_mutexattr_t attr{};
    if (::pthread_mutexattr_init(&attr) != 0) {
        ::munmap(mem, sizeof(SharedStateBlock));
        return false;
    }
    if (::pthread_mutexattr_setpshared(&attr, PTHREAD_PROCESS_SHARED) != 0) {
        ::pthread_mutexattr_destroy(&attr);
        ::munmap(mem, sizeof(SharedStateBlock));
        return false;
    }
    if (::pthread_mutex_init(&blk->mutex, &attr) != 0) {
        ::pthread_mutexattr_destroy(&attr);
        ::munmap(mem, sizeof(SharedStateBlock));
        return false;
    }
    ::pthread_mutexattr_destroy(&attr);

    block_ = blk;
    ownerPid_ = ::getpid();
    csvPath_ = csvPath;

    if (!csvPath_.empty()) {
        loadFromCsv();
    }
    return true;
}

void SharedMemoryStore::destroy() noexcept {
    if (block_ != nullptr) {
        if (::getpid() == ownerPid_) {
            ::pthread_mutex_destroy(&block_->mutex);
        }
        ::munmap(block_, sizeof(SharedStateBlock));
        block_ = nullptr;
        ownerPid_ = -1;
    }
}

bool SharedMemoryStore::submitMeasurement(const MeasurementSnapshot& snapshot, uint64_t nowMonoMs, bool* outRecorded,
                                          std::vector<std::string>* outAlarms) {
    if (block_ == nullptr || snapshot.validMask == 0U) {
        if (outRecorded != nullptr) {
            *outRecorded = false;
        }
        return false;
    }

    bool shouldRecord = false;
    ::pthread_mutex_lock(&block_->mutex);

    const uint64_t intervalMs = static_cast<uint64_t>(block_->config.measureIntervalMs);
    if (!block_->hasLatest || block_->lastSampleMonoMs == 0U ||
        (nowMonoMs >= block_->lastSampleMonoMs && (nowMonoMs - block_->lastSampleMonoMs) >= intervalMs)) {
        shouldRecord = true;
        block_->latest = snapshot;
        block_->hasLatest = true;
        block_->lastSampleMonoMs = nowMonoMs;
        pushHistoryLocked(snapshot);

        if (outAlarms != nullptr) {
            outAlarms->clear();
            evaluateAlarmsLocked(snapshot, *outAlarms);
        }
    }

    ::pthread_mutex_unlock(&block_->mutex);

    if (shouldRecord && !csvPath_.empty()) {
        appendToCsv(snapshot);
    }

    if (outRecorded != nullptr) {
        *outRecorded = shouldRecord;
    }
    return true;
}

bool SharedMemoryStore::getLatest(MeasurementSnapshot& outSnapshot) const {
    if (block_ == nullptr) {
        return false;
    }

    ::pthread_mutex_lock(&block_->mutex);
    const bool ok = block_->hasLatest;
    if (ok) {
        outSnapshot = block_->latest;
    }
    ::pthread_mutex_unlock(&block_->mutex);
    return ok;
}

std::vector<MeasurementSnapshot> SharedMemoryStore::getHistory(uint32_t sinceTs, uint16_t maxSnapshots) const {
    std::vector<MeasurementSnapshot> result;
    if (block_ == nullptr) {
        return result;
    }

    ::pthread_mutex_lock(&block_->mutex);

    const size_t count = block_->historyCount;
    const size_t cap = SharedStateBlock::kHistoryCapacity;
    const size_t oldestIdx = (block_->historyHead + cap - count) % cap;

    result.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        const size_t idx = (oldestIdx + i) % cap;
        const MeasurementSnapshot& snap = block_->history[idx];
        if (snap.timestamp >= sinceTs) {
            result.push_back(snap);
        }
    }

    ::pthread_mutex_unlock(&block_->mutex);

    if (maxSnapshots > 0U && result.size() > static_cast<size_t>(maxSnapshots)) {
        const size_t dropCount = result.size() - static_cast<size_t>(maxSnapshots);
        result.erase(result.begin(), result.begin() + static_cast<std::ptrdiff_t>(dropCount));
    }

    return result;
}

SharedConfigData SharedMemoryStore::getConfig() const {
    SharedConfigData copy{};
    if (block_ == nullptr) {
        return copy;
    }

    ::pthread_mutex_lock(&block_->mutex);
    copy = block_->config;
    ::pthread_mutex_unlock(&block_->mutex);
    return copy;
}

bool SharedMemoryStore::setConfig(ConfigKey key, uint32_t rawValue, ErrorCode& outError,
                                  SharedConfigData* outNewConfig) {
    if (block_ == nullptr) {
        outError = ErrorCode::ErrInvalidFrame;
        return false;
    }

    ::pthread_mutex_lock(&block_->mutex);

    bool ok = false;
    switch (key) {
        case ConfigKey::MeasureIntervalMs:
            if (rawValue >= kMinMeasureIntervalMs && rawValue <= kMaxMeasureIntervalMs) {
                block_->config.measureIntervalMs = rawValue;
                ok = true;
            } else {
                outError = ErrorCode::ErrInvalidConfigValue;
            }
            break;

        case ConfigKey::TempMaxX100: {
            const int32_t signedVal = static_cast<int32_t>(rawValue);
            if (signedVal >= kMinAllowedTempThresholdX100 && signedVal <= kMaxAllowedTempThresholdX100 &&
                signedVal > block_->config.tempMinX100) {
                block_->config.tempMaxX100 = signedVal;
                ok = true;
            } else {
                outError = ErrorCode::ErrInvalidConfigValue;
            }
            break;
        }

        case ConfigKey::TempMinX100: {
            const int32_t signedVal = static_cast<int32_t>(rawValue);
            if (signedVal >= kMinAllowedTempThresholdX100 && signedVal <= kMaxAllowedTempThresholdX100 &&
                signedVal < block_->config.tempMaxX100) {
                block_->config.tempMinX100 = signedVal;
                ok = true;
            } else {
                outError = ErrorCode::ErrInvalidConfigValue;
            }
            break;
        }

        case ConfigKey::PressMinX100:
            if (rawValue >= kMinAllowedPressThresholdX100 && rawValue <= kMaxAllowedPressThresholdX100) {
                block_->config.pressMinX100 = rawValue;
                ok = true;
            } else {
                outError = ErrorCode::ErrInvalidConfigValue;
            }
            break;

        case ConfigKey::HumMaxX100:
            if (rawValue <= kMaxAllowedHumThresholdX100) {
                block_->config.humMaxX100 = rawValue;
                ok = true;
            } else {
                outError = ErrorCode::ErrInvalidConfigValue;
            }
            break;

        default:
            outError = ErrorCode::ErrUnknownConfigKey;
            break;
    }

    if (ok && outNewConfig != nullptr) {
        *outNewConfig = block_->config;
    }

    ::pthread_mutex_unlock(&block_->mutex);
    return ok;
}

size_t SharedMemoryStore::historyCount() const {
    if (block_ == nullptr) {
        return 0U;
    }

    ::pthread_mutex_lock(&block_->mutex);
    const size_t count = block_->historyCount;
    ::pthread_mutex_unlock(&block_->mutex);
    return count;
}

void SharedMemoryStore::pushHistoryLocked(const MeasurementSnapshot& snapshot) noexcept {
    constexpr size_t cap = SharedStateBlock::kHistoryCapacity;
    block_->history[block_->historyHead] = snapshot;
    block_->historyHead = (block_->historyHead + 1U) % cap;
    if (block_->historyCount < cap) {
        ++block_->historyCount;
    }
}

void SharedMemoryStore::evaluateAlarmsLocked(const MeasurementSnapshot& snapshot,
                                             std::vector<std::string>& outAlarms) const {
    const SharedConfigData& cfg = block_->config;

    if ((snapshot.validMask & kValidDht11Temp) != 0U) {
        if (snapshot.dht11TempX100 > cfg.tempMaxX100) {
            outAlarms.push_back("DHT11_TEMP above TEMP_MAX_X100");
        } else if (snapshot.dht11TempX100 < cfg.tempMinX100) {
            outAlarms.push_back("DHT11_TEMP below TEMP_MIN_X100");
        }
    }

    if ((snapshot.validMask & kValidDs18b20Temp) != 0U) {
        if (snapshot.ds18b20TempX100 > cfg.tempMaxX100) {
            outAlarms.push_back("DS18B20_TEMP above TEMP_MAX_X100");
        } else if (snapshot.ds18b20TempX100 < cfg.tempMinX100) {
            outAlarms.push_back("DS18B20_TEMP below TEMP_MIN_X100");
        }
    }

    if ((snapshot.validMask & kValidBmp280Press) != 0U && snapshot.bmp280PressPa > 0 &&
        static_cast<uint32_t>(snapshot.bmp280PressPa) < cfg.pressMinX100) {
        outAlarms.push_back("BMP280_PRESS below PRESS_MIN_X100");
    }

    if ((snapshot.validMask & kValidDht11Hum) != 0U && snapshot.dht11HumX100 > 0 &&
        static_cast<uint32_t>(snapshot.dht11HumX100) > cfg.humMaxX100) {
        outAlarms.push_back("DHT11_HUM above HUM_MAX_X100");
    }
}

void SharedMemoryStore::loadFromCsv() {
    std::ifstream in(csvPath_);
    if (!in.is_open()) {
        return;
    }

    std::vector<MeasurementSnapshot> loaded;
    std::string line;
    while (std::getline(in, line)) {
        MeasurementSnapshot snap{};
        if (parseCsvLine(line, snap)) {
            loaded.push_back(snap);
        }
    }

    if (loaded.empty()) {
        return;
    }

    constexpr size_t cap = SharedStateBlock::kHistoryCapacity;
    const size_t startIdx = (loaded.size() > cap) ? (loaded.size() - cap) : 0U;

    ::pthread_mutex_lock(&block_->mutex);
    for (size_t i = startIdx; i < loaded.size(); ++i) {
        pushHistoryLocked(loaded[i]);
        block_->latest = loaded[i];
        block_->hasLatest = true;
    }
    ::pthread_mutex_unlock(&block_->mutex);
}

void SharedMemoryStore::appendToCsv(const MeasurementSnapshot& snapshot) const {
    bool needsHeader = false;
    struct stat st{};
    if (::stat(csvPath_.c_str(), &st) != 0 || st.st_size == 0) {
        needsHeader = true;
    }

    std::FILE* fp = std::fopen(csvPath_.c_str(), "a");
    if (fp == nullptr) {
        return;
    }

    if (needsHeader) {
        std::fprintf(fp, "timestamp,valid_mask,dht11_temp_x100,dht11_hum_x100,ds18b20_temp_x100,bmp280_press_pa\n");
    }
    std::fprintf(fp, "%u,%u,%d,%d,%d,%d\n", snapshot.timestamp, static_cast<unsigned int>(snapshot.validMask),
                 snapshot.dht11TempX100, snapshot.dht11HumX100, snapshot.ds18b20TempX100, snapshot.bmp280PressPa);
    std::fclose(fp);
}

}  // namespace piszno::net