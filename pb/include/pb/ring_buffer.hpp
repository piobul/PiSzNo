#pragma once

#include <stddef.h>

namespace pb {

/**
 * @brief Fixed-capacity circular buffer (FIFO) backed by a static array
 *
 * Designed for memory-constrained microcontrollers (no heap allocation, no STL,
 * no exceptions). When the buffer is full, pushing a new element overwrites the
 * oldest stored element.
 *
 * @tparam T Type of stored elements (must be default-constructible and assignable).
 * @tparam N Maximum number of elements in the buffer (must be greater than 0).
 */
template <typename T, size_t N>
class RingBuffer {
    static_assert(N > 0, "RingBuffer capacity N must be greater than 0");

   public:
    /**
     * @brief Constructs an empty ring buffer.
     */
    constexpr RingBuffer() noexcept = default;

    /**
     * @brief Constructs a ring buffer initialized from an existing array.
     *
     * Elements are inserted in order from index 0 to count - 1. If count exceeds N,
     * the oldest elements are overwritten so the newest N elements remain.
     *
     * @param items Pointer to the source array (ignored if nullptr).
     * @param count Number of elements to copy from the source array.
     */
    RingBuffer(const T* items, size_t count) {
        if (items == nullptr) {
            return;
        }
        for (size_t i = 0; i < count; ++i) {
            push(items[i]);
        }
    }

    /**
     * @brief Inserts a new element at the back of the buffer.
     *
     * If the buffer is already full (size() == N), the oldest element is
     * overwritten and the read head advances to the next oldest element.
     *
     * @param item Element to insert into the buffer.
     * @return true if stored without loss, false if the oldest element was overwritten.
     */
    bool push(const T& item) {
        buffer_[tail_] = item;
        if (++tail_ == N) {
            tail_ = 0;
        }

        if (count_ == N) {
            if (++head_ == N) {
                head_ = 0;
            }
            return false;
        }

        ++count_;
        return true;
    }

    /**
     * @brief Removes and retrieves the oldest element from the front of the buffer.
     *
     * @param out Reference where the removed element will be written on success.
     * @return true if an element was retrieved, false if the buffer was empty.
     */
    bool pop(T& out) {
        if (count_ == 0) {
            return false;
        }

        out = buffer_[head_];
        if (++head_ == N) {
            head_ = 0;
        }
        --count_;

        return true;
    }

    /**
     * @brief Safely reads an element by logical age without removing it.
     *
     * @param index Logical offset from the oldest element (0 <= index < size()).
     * @param out Reference where the element is copied on success.
     * @return true if index < size() and @p out was written, false otherwise.
     */
    bool get(size_t index, T& out) const noexcept {
        if (index >= count_) {
            return false;
        }

        size_t pos = head_ + index;
        if (pos >= N) {
            pos -= N;
        }

        out = buffer_[pos];
        return true;
    }

    /**
     * @brief Accesses an element by logical age without removing it.
     *
     * Index 0 refers to the oldest element currently in the buffer, and
     * index size() - 1 refers to the most recently pushed element.
     * Caller must ensure index < size().
     *
     * @param index Logical offset from the oldest element (0 <= index < size()).
     * @return Mutable reference to the requested element.
     */
    T& operator[](size_t index) {
        size_t pos = head_ + index;
        if (pos >= N) {
            pos -= N;
        }
        return buffer_[pos];
    }

    /**
     * @brief Read-only access to an element by logical age without removing it.
     *
     * Index 0 refers to the oldest element currently in the buffer, and
     * index size() - 1 refers to the most recently pushed element.
     * Caller must ensure index < size().
     *
     * @param index Logical offset from the oldest element (0 <= index < size()).
     * @return Const reference to the requested element.
     */
    const T& operator[](size_t index) const {
        size_t pos = head_ + index;
        if (pos >= N) {
            pos -= N;
        }
        return buffer_[pos];
    }

    /**
     * @brief Returns the number of elements currently stored in the buffer.
     * @return Current element count in range [0, N].
     */
    constexpr size_t size() const noexcept { return count_; }

    /**
     * @brief Returns the maximum number of elements the buffer can hold.
     * @return Compile-time capacity N.
     */
    constexpr size_t capacity() const noexcept { return N; }

    /**
     * @brief Checks whether the buffer contains no elements.
     * @return true if size() == 0, false otherwise.
     */
    constexpr bool empty() const noexcept { return count_ == 0; }

    /**
     * @brief Checks whether the buffer has reached its maximum capacity.
     * @return true if size() == N, false otherwise.
     */
    constexpr bool full() const noexcept { return count_ == N; }

    /**
     * @brief Resets the buffer to an empty state.
     */
    void clear() noexcept {
        head_ = 0;
        tail_ = 0;
        count_ = 0;
    }

   private:
    T buffer_[N]{};
    size_t head_ = 0;
    size_t tail_ = 0;
    size_t count_ = 0;
};

}  // namespace pb