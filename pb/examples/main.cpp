#include <iostream>
#include <pb/measurement.hpp>

int main() {
    constexpr pb::Measurement<int32_t> empty;                  // value 0, timestamp 0
    constexpr pb::Measurement<int32_t> temperature(2137);      // 21.37 degrees as fixed point
    constexpr pb::Measurement<float> pressure(1013.25F, 42U);  // value and timestamp
    constexpr pb::Measurement<int32_t> t1(-550, 10U);
    constexpr pb::Measurement<int32_t> t2(2137, 20U);

    static_assert(temperature.value() == 2137, "checked at compile time");
    static_assert(t1 != t2, "checked at compile time");
    static_assert(t1 < t2, "checked at compile time");

    std::cout << "empty: " << empty.value() << " at " << empty.timestamp() << std::endl;
    std::cout << "temperature: " << temperature.value() << " at " << temperature.timestamp() << std::endl;
    std::cout << "pressure: " << pressure.value() << " at " << pressure.timestamp() << std::endl;
    std::cout << "t1: " << t1.value() << " at " << t1.timestamp() << std::endl;
    std::cout << "t2: " << t2.value() << " at " << t2.timestamp() << std::endl;

    return 0;
}