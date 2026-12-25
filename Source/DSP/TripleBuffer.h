#pragma once

#include <array>
#include <atomic>
#include <cstddef>

namespace Lodestone
{
    // Latest value from one writer to one reader, wait-free
    template <typename T>
    class TripleBuffer final
    {
    public:
        // Writer: fill writeBuffer(), then publish()
        [[nodiscard]] T& writeBuffer() noexcept { return buffers[static_cast<size_t>(writeIndex)]; }
        void publish() noexcept
        {
            writeIndex = shared.exchange(writeIndex | freshBit, std::memory_order_acq_rel) & indexMask;
        }

        // Reader: true if there is a new value. readBuffer() is stable until then.
        [[nodiscard]] bool pull() noexcept
        {
            if ((shared.load(std::memory_order_relaxed) & freshBit) == 0)
                return false;
            readIndex = shared.exchange(readIndex, std::memory_order_acq_rel) & indexMask;
            return true;
        }
        [[nodiscard]] const T& readBuffer() const noexcept { return buffers[static_cast<size_t>(readIndex)]; }

    private:
        static constexpr int indexMask = 3, freshBit = 4;

        std::array<T, 3> buffers{};
        std::atomic<int> shared{1};
        int writeIndex = 0;     // writer only
        int readIndex = 2;      // reader only
    };
}
