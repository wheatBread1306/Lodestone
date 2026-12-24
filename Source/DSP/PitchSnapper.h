#pragma once

#include "NoteTarget.h"
#include "SpectralTypes.h"

namespace KeySnap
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
            BinRange range{};
        };

        void prepare(const FftLayout& newLayout) noexcept;
        void reset() noexcept;

        // In place. Bit-exact passthrough when mask == 0 or amount == 0.
        void process(Spectrum& spectrum, const Settings& settings) noexcept;

    private:
        struct Region final
        {
            int begin = 0, end = 0, peak = 0;   // [begin, end)
        };

        FftLayout layout{};
        bool hasPrevious = false;
        int numRegions = 0;
        std::array<Region, static_cast<size_t>(maxBins)> regions{};
        BinArray power;
        BinArray phase, previousPhase;
        BinArray rotation, previousRotation;
        Spectrum shifted;
    };
}
