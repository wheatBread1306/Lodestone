#pragma once

#include "NoteTarget.h"
#include "SpectralTypes.h"

namespace Lodestone
{
    /**
     * Estimates each peak's frequency from phase differences and moves its region to the nearest allowed note.
     * One channel. Fractional shifts use 4-point cubic interpolation; phases stay continuous between frames.
     */
    class PitchSnapper final
    {
    public:
        struct Settings final
        {
            NoteMask mask = 0;      // 0 = off
            float amount = 1.0f;    // 0..1
            float lowBin = 0.0f, highBin = 0.0f;    // bins; applies to the peak's original frequency
        };

        void prepare(const FftLayout& newLayout) noexcept;
        void reset() noexcept;

        // In place. Bit-exact passthrough when mask == 0 or amount == 0.
        void process(Spectrum& spectrum, const Settings& settings) noexcept;

    private:
        static constexpr int guard = 16;        // zero padding read by the interpolation

        struct Region final
        {
            int begin = 0, end = 0, peak = 0;   // [begin, end)
            float shift = 0.0f;                 // bins
            float rotation = 0.0f;              // accumulated, in cycles; 0 for regions that do not move
        };

        struct Frame final
        {
            alignas(32) std::array<float, static_cast<size_t>(guard + padded(maxBins) + guard)> re{};
            alignas(32) std::array<float, static_cast<size_t>(guard + padded(maxBins) + guard)> im{};
            std::array<Region, static_cast<size_t>(maxBins)> regions{};
            int numRegions = 0;
        };

        void findRegions(Frame& frame) noexcept;
        [[nodiscard]] bool chooseShifts(Frame& current, const Frame& previous, const Frame& earlier, const Settings& settings) noexcept;
        void render(const Frame& source, Spectrum& dest) const noexcept;

        FftLayout layout{};
        int baseline = 1;                       // hops between the two frames compared for frequency
        int framesSeen = 0;                     // since reset, up to baseline
        size_t currentFrame = 0;
        std::array<Frame, 3> frames;
        BinArray power;
        std::array<std::uint8_t, static_cast<size_t>(padded(maxBins))> peakFlags{};

        // Packed by region index
        std::array<int, static_cast<size_t>(padded(maxBins))> peakBins{};
        BinArray peakCross, peakDot, peakFrequency, peakShift;
    };
}
