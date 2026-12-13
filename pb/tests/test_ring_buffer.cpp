#undef NDEBUG

#include <assert.h>
#include <stdint.h>

#include "pb/measurement.hpp"
#include "pb/ring_buffer.hpp"

namespace {

void testDefaultAndEmptyState() {
    pb::RingBuffer<int32_t, 4> buf;
    assert(buf.capacity() == 4);
    assert(buf.size() == 0);
    assert(buf.empty());
    assert(!buf.full());

    int32_t out = 0;
    assert(!buf.pop(out));
    assert(!buf.get(0, out));
}

void testPushPopAndIndexing() {
    pb::RingBuffer<int32_t, 3> buf;
    assert(buf.push(10));
    assert(buf.push(20));
    assert(buf.size() == 2);
    assert(!buf.full());
    assert(buf[0] == 10);
    assert(buf[1] == 20);

    assert(buf.push(30));
    assert(buf.size() == 3);
    assert(buf.full());

    int32_t out = 0;
    assert(buf.pop(out));
    assert(out == 10);
    assert(buf.size() == 2);
    assert(buf[0] == 20);
    assert(buf[1] == 30);

    // Modify through non-const operator[]
    buf[0] = 25;
    const pb::RingBuffer<int32_t, 3>& constRef = buf;
    assert(constRef[0] == 25);
}

void testOverwriteWhenFull() {
    pb::RingBuffer<int32_t, 3> buf;
    buf.push(1);
    buf.push(2);
    buf.push(3);
    assert(buf.full());

    // Overflow: 4 overwrites 1; order should now be [2, 3, 4]
    assert(!buf.push(4));
    assert(buf.size() == 3);
    assert(buf.full());
    assert(buf[0] == 2);
    assert(buf[1] == 3);
    assert(buf[2] == 4);

    // Second overflow: 5 overwrites 2; order should now be [3, 4, 5]
    assert(!buf.push(5));
    assert(buf[0] == 3);
    assert(buf[1] == 4);
    assert(buf[2] == 5);

    int32_t out = 0;
    assert(buf.pop(out) && out == 3);
    assert(buf.pop(out) && out == 4);
    assert(buf.pop(out) && out == 5);
    assert(buf.empty());
}

void testGet() {
    pb::RingBuffer<int32_t, 3> buf;
    int32_t out = -1;
    assert(!buf.get(0, out));

    buf.push(10);
    buf.push(20);
    buf.push(30);
    buf.push(40);  // overwrites 10 -> [20, 30, 40]

    assert(buf.get(0, out) && out == 20);
    assert(buf.get(1, out) && out == 30);
    assert(buf.get(2, out) && out == 40);

    out = 99;
    assert(!buf.get(3, out));
    assert(out == 99);
}

void testArrayConstructorAndMeasurements() {
    const pb::Measurement<int32_t> samples[4] = {
        pb::Measurement<int32_t>(2100, 100), pb::Measurement<int32_t>(2150, 200), pb::Measurement<int32_t>(2200, 300),
        pb::Measurement<int32_t>(2250, 400)};

    // Capacity 3 with 4 initial item -> keeps newest 3 (2150, 2200, 2250)
    pb::RingBuffer<pb::Measurement<int32_t>, 3> history(samples, 4);
    assert(history.size() == 3);
    assert(history[0].value() == 2150);
    assert(history[1].value() == 2200);
    assert(history[2].value() == 2250);

    history.clear();
    assert(history.empty());
    assert(history.size() == 0);
}

}  // namespace

int main() {
    testDefaultAndEmptyState();
    testPushPopAndIndexing();
    testOverwriteWhenFull();
    testGet();
    testArrayConstructorAndMeasurements();
    return 0;
}