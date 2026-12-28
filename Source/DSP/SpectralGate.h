#pragma once

#include "SpectralTypes.h"

namespace Lodestone
{
    // Mutes bins below the threshold, 20 ms smoothing. One channel.
    class SpectralGate final
    {
    public:
        static constexpr float offDecibels = -120.0f;     // off at or below this

        void prepare(const FftLayout& newLayout) noexcept;
        void reset() noexcept;

        // thresholdPower: magnitude squared per bin. Bit-exact passthrough for an empty range.
        void process(Spectrum& spectrum, const BinArray& thresholdPower, BinRange range, bool delta) noexcept;

        // without delta
        [[nodiscard]] const BinArray& gains() const noexcept { return gain; }

    private:
        FftLayout layout{};
        float smoothing = 1.0f;
        BinRange activeRange{};     // bins whose gain may differ from 1
        BinArray gain;
    };
}
