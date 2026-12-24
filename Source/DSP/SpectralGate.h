#pragma once

#include "SpectralTypes.h"

namespace KeySnap
{
    // Mutes bins below the threshold, 20 ms smoothing. One channel.
    class SpectralGate final
    {
    public:
        static constexpr float offDecibels = -120.0f;

        void prepare(const FftLayout& newLayout) noexcept;
        void reset() noexcept;

        void process(Spectrum& spectrum, float thresholdDb, BinRange range) noexcept;

        [[nodiscard]] const BinArray& gains() const noexcept { return gain; }

    private:
        FftLayout layout{};
        float smoothing = 1.0f;
        BinRange activeRange{};     // bins whose gain may differ from 1
        BinArray gain;
    };
}
