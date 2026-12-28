#undef NDEBUG
#include <sys/wait.h>
#include <unistd.h>

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "../server/shared_state.hpp"

namespace {

piszno::net::MeasurementSnapshot makeSnap(uint32_t ts, int32_t dhtTemp, int32_t hum, int32_t dsTemp, int32_t press) {
    piszno::net::MeasurementSnapshot s{};
    s.timestamp = ts;
    s.validMask = piszno::net::kValidDht11Temp | piszno::net::kValidDht11Hum | piszno::net::kValidDs18b20Temp |
                  piszno::net::kValidBmp280Press;
    s.dht11TempX100 = dhtTemp;
    s.dht11HumX100 = hum;
    s.ds18b20TempX100 = dsTemp;
    s.bmp280PressPa = press;
    return s;
}

void testRingBufferFilteringAndAlarms() {
    piszno::net::SharedMemoryStore store;
    assert(store.init());

    piszno::net::MeasurementSnapshot latest{};
    assert(!store.getLatest(latest));

    // Push 600 samples into a 512-capacity ring buffer -> oldest 88 (0..87) overwritten
    for (uint32_t i = 0U; i < 600U; ++i) {
        bool recorded = false;
        const auto s = makeSnap(1000U + i, 2200, 5000, 2150, 101300);
        assert(store.submitMeasurement(s, 10000ULL + i * 2000ULL, &recorded));
        assert(recorded);
    }

    assert(store.historyCount() == piszno::net::SharedStateBlock::kHistoryCapacity);
    assert(store.getLatest(latest));
    assert(latest.timestamp == 1599U);

    // Full history starts at timestamp 1088 and ends at 1599
    const auto all = store.getHistory(0U, 0U);
    assert(all.size() == 512U);
    assert(all.front().timestamp == 1088U);
    assert(all.back().timestamp == 1599U);

    // Filter by sinceTs = 1590 with maxSnapshots = 5 -> returns 1595..1599
    const auto filtered = store.getHistory(1590U, 5U);
    assert(filtered.size() == 5U);
    assert(filtered.front().timestamp == 1595U);
    assert(filtered.back().timestamp == 1599U);

    // Interval throttling: sample arriving only 500 ms later must be skipped when interval is 2000 ms
    bool recordedFast = true;
    assert(store.submitMeasurement(makeSnap(1600U, 2200, 5000, 2150, 101300), 10000ULL + 599ULL * 2000ULL + 500ULL,
                                   &recordedFast));
    assert(!recordedFast);
    assert(store.historyCount() == 512U);

    // Alarm thresholds check (default: tempMax=3000, tempMin=500, pressMin=98000, humMax=8000)
    std::vector<std::string> alarms;
    bool recordedAlarm = false;
    assert(store.submitMeasurement(makeSnap(1605U, 3150, 8500, 400, 97500), 10000ULL + 605ULL * 2000ULL, &recordedAlarm,
                                   &alarms));
    assert(recordedAlarm);
    assert(alarms.size() == 4U);
}

void testConfigValidationAndMultiProcessForkIpc() {
    piszno::net::SharedMemoryStore store;
    assert(store.init());

    piszno::net::ErrorCode err{};
    // Out of range interval (< 500 ms) must fail
    assert(!store.setConfig(piszno::net::ConfigKey::MeasureIntervalMs, 100U, err));
    assert(err == piszno::net::ErrorCode::ErrInvalidConfigValue);

    // TempMax <= TempMin (default 500) must fail
    assert(!store.setConfig(piszno::net::ConfigKey::TempMaxX100, 400U, err));
    assert(err == piszno::net::ErrorCode::ErrInvalidConfigValue);

    // Fork a child process that updates config and submits a measurement under PTHREAD_PROCESS_SHARED
    const pid_t pid = ::fork();
    assert(pid >= 0);
    if (pid == 0) {
        piszno::net::ErrorCode childErr{};
        const bool cfgOk = store.setConfig(piszno::net::ConfigKey::MeasureIntervalMs, 1500U, childErr);
        const bool measOk = store.submitMeasurement(makeSnap(2000U, 2450, 5200, 2400, 101500), 50000ULL);
        ::_exit((cfgOk && measOk) ? 0 : 1);
    }

    int status = 0;
    assert(::waitpid(pid, &status, 0) == pid);
    assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);

    // Parent sees changes made by the forked child process
    const auto cfg = store.getConfig();
    assert(cfg.measureIntervalMs == 1500U);

    piszno::net::MeasurementSnapshot latest{};
    assert(store.getLatest(latest));
    assert(latest.timestamp == 2000U);
    assert(latest.dht11TempX100 == 2450);
}

void testCsvPersistenceReload() {
    const std::string csvFile = "/tmp/piszno_test_history_" + std::to_string(::getpid()) + ".csv";
    std::remove(csvFile.c_str());

    {
        piszno::net::SharedMemoryStore writerStore;
        assert(writerStore.init(csvFile));
        assert(writerStore.submitMeasurement(makeSnap(3000U, 2100, 4800, 2080, 101100), 1000ULL));
        assert(writerStore.submitMeasurement(makeSnap(3002U, 2120, 4850, 2090, 101120), 3000ULL));
    }

    {
        piszno::net::SharedMemoryStore reloadedStore;
        assert(reloadedStore.init(csvFile));
        assert(reloadedStore.historyCount() == 2U);

        piszno::net::MeasurementSnapshot latest{};
        assert(reloadedStore.getLatest(latest));
        assert(latest.timestamp == 3002U);
        assert(latest.bmp280PressPa == 101120);
    }

    std::remove(csvFile.c_str());
}

}  // namespace

int main() {
    testRingBufferFilteringAndAlarms();
    testConfigValidationAndMultiProcessForkIpc();
    testCsvPersistenceReload();
    return 0;
}