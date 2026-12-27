// Replaces Source/aeolus/ringbuffer.h, whose origin has no licence.

#pragma once

#include "aeolus/globals.h"

#include <array>
#include <atomic>

AEOLUS_NAMESPACE_BEGIN

/** Queue without locks for one thread that sends and one that receives. Holds Size - 1 items. */
template <typename T, size_t Size>
class RingBuffer final
{
public:
    RingBuffer() = default;
    RingBuffer(const RingBuffer&) = delete;
    RingBuffer& operator=(const RingBuffer&) = delete;

    /// Returns false if the queue is full.
    bool send(const T& item) noexcept
    {
        const auto tail = _tail.load(std::memory_order_relaxed);
        const auto next = after(tail);

        if (next == _head.load(std::memory_order_acquire))
            return false;

        _items[tail] = item;
        _tail.store(next, std::memory_order_release);
        return true;
    }

    /// Returns false if the queue is empty.
    bool receive(T& item) noexcept
    {
        const auto head = _head.load(std::memory_order_relaxed);

        if (head == _tail.load(std::memory_order_acquire))
            return false;

        item = _items[head];
        _head.store(after(head), std::memory_order_release);
        return true;
    }

private:
    static constexpr size_t after(size_t i) noexcept { return i + 1 == Size ? 0 : i + 1; }

    std::array<T, Size> _items{};
    std::atomic<size_t> _head{0}, _tail{0};
};

AEOLUS_NAMESPACE_END
