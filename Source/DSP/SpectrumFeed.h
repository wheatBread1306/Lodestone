#pragma once

#include "SpectralTypes.h"

#include <array>
#include <atomic>

namespace KeySnap
{
    struct SpectrumFrame final
    {
        BinArray input;
        BinArray output;
        BinArray sidechain;
        BinArray gateGain;      // 0..1
        BinArray compGain;      // 0..1
        FftLayout layout{};
        bool sidechainActive = false;
    };

    class SpectrumFeed final
    {
    public:
        // GUI: true only while visible
        void setActive(const bool shouldBeActive) noexcept { active.store(shouldBeActive, std::memory_order_relaxed); }

        // Audio: skip writing when inactive
        [[nodiscard]] bool isActive() const noexcept { return active.load(std::memory_order_relaxed); }
        [[nodiscard]] SpectrumFrame& writeBuffer() noexcept { return frames[static_cast<size_t>(writeIndex)]; }
        void publish() noexcept
        {
            writeIndex = shared.exchange(writeIndex | freshBit, std::memory_order_acq_rel) & indexMask;
        }

        [[nodiscard]] bool pull() noexcept
        {
            if ((shared.load(std::memory_order_relaxed) & freshBit) == 0)
                return false;
            readIndex = shared.exchange(readIndex, std::memory_order_acq_rel) & indexMask;
            return true;
        }
        [[nodiscard]] const SpectrumFrame& readBuffer() const noexcept { return frames[static_cast<size_t>(readIndex)]; }

    private:
        static constexpr int indexMask = 3, freshBit = 4;

        std::array<SpectrumFrame, 3> frames{};
        std::atomic<bool> active{false};
        std::atomic<int> shared{1};
        int writeIndex = 0;
        int readIndex = 2;
    };
}
