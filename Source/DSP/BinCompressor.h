#pragma once

#include "SpectralTypes.h"

namespace Lodestone
{
    // Per-bin RMS compressor, one channel, 6 dB knee
    class BinCompressor final
    {
    public:
        static constexpr float kneeDecibels = 6.0f;

        struct Settings final
        {
            float thresholdDb = 0.0f;
            float ratio = 4.0f;
            float attackMs = 20.0f;
            float releaseMs = 150.0f;
            float makeupDb = 0.0f;
            bool delta = false;         // makeup still applies
        };

        void prepare(const FftLayout& newLayout) noexcept;
        void reset() noexcept;

        // detector: the main spectrum itself or the sidechain. Gain is 1 outside range.
        // thresholdOffset: dB per bin, added to thresholdDb
        void process(Spectrum& spectrum, const Spectrum& detector, const Settings& settings,
                     const BinArray& thresholdOffset, BinRange range) noexcept;

        // linear, <= 1, without makeup and delta
        [[nodiscard]] const BinArray& gains() const noexcept { return gain; }

    private:
        void clearBins(int begin, int end) noexcept;

        FftLayout layout{};
        BinRange activeRange{};     // range of the last process()
        BinArray meanSquare;
        BinArray gain;
    };
}
