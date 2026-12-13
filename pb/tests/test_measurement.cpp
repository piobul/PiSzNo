#undef NDEBUG
#include <assert.h>
#include <stdint.h>

#include "pb/measurement.hpp"

namespace {

void testConstructors() {
    constexpr pb::Measurement<int32_t> defaultMeas;
    static_assert(defaultMeas.value() == 0, "Default value must be 0");
    static_assert(defaultMeas.timestamp() == 0, "Default timestamp must be 0");
    assert(defaultMeas.value() == 0);
    assert(defaultMeas.timestamp() == 0);

    constexpr pb::Measurement<int32_t> valueOnly(2137);
    static_assert(valueOnly.value() == 2137, "Value must match constructor argument");
    static_assert(valueOnly.timestamp() == 0, "Timestamp must default to 0");
    assert(valueOnly.value() == 2137);
    assert(valueOnly.timestamp() == 0);

    constexpr pb::Measurement<int32_t> fullMeas(101325, 42000);
    static_assert(fullMeas.value() == 101325, "Value must match constructor argument");
    static_assert(fullMeas.timestamp() == 42000, "Timestamp must match constructor argument");
    assert(fullMeas.value() == 101325);
    assert(fullMeas.timestamp() == 42000);
}

void testComparisonOperators() {
    constexpr pb::Measurement<int32_t> tempA(2137, 100);
    constexpr pb::Measurement<int32_t> tempASameValueDiffTime(2137, 999);
    constexpr pb::Measurement<int32_t> tempHigher(2500, 100);

    // Equality ignores timestamp
    static_assert(tempA == tempASameValueDiffTime, "Equal values should compare equal");
    static_assert(!(tempA != tempASameValueDiffTime), "Equal values should not be unequal");
    assert(tempA == tempASameValueDiffTime);
    assert(!(tempA != tempASameValueDiffTime));

    // Inequality and ordering
    assert(tempA != tempHigher);
    assert(tempA < tempHigher);
    assert(tempHigher > tempA);
    assert(tempA <= tempHigher);
    assert(tempA <= tempASameValueDiffTime);
    assert(tempHigher >= tempA);
    assert(tempA >= tempASameValueDiffTime);
    assert(!(tempHigher < tempA));
    assert(!(tempA > tempHigher));
}

}  // namespace

int main() {
    testConstructors();
    testComparisonOperators();
    return 0;
}