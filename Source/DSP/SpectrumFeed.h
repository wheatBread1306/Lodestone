#pragma once

#include "SpectralTypes.h"
#include "TripleBuffer.h"

#include <atomic>

namespace Lodestone
{
    // One frame for the GUI. Power per bin, louder of left and right. A stage with delta on outputs its delta.
    struct SpectrumFrame final
    {
        BinArray gateInput, snapInput;
        BinArray compInput, compOutput;     // output includes makeup
        BinArray satOutput;                 // includes level
        BinArray compGain;      // linear, without makeup, lower of left and right
        bool satDelta = false;
        FftLayout layout{};
    };

    // Audio thread -> message thread
    class SpectrumFeed final
    {
    public:
        // GUI: true only while visible
        void setActive(const bool shouldBeActive) noexcept { active.store(shouldBeActive, std::memory_order_relaxed); }

        // Audio: skip writing when inactive
        [[nodiscard]] bool isActive() const noexcept { return active.load(std::memory_order_relaxed); }
        [[nodiscard]] SpectrumFrame& writeBuffer() noexcept { return frames.writeBuffer(); }
        void publish() noexcept { frames.publish(); }

        [[nodiscard]] bool pull() noexcept { return frames.pull(); }
        [[nodiscard]] const SpectrumFrame& readBuffer() const noexcept { return frames.readBuffer(); }

    private:
        TripleBuffer<SpectrumFrame> frames;
        std::atomic<bool> active{false};
    };
}
