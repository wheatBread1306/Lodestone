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

        static constexpr int numWords = maxBins / 64 + 1;
        using BinBits = std::array<std::uint64_t, static_cast<size_t>(numWords)>;

        struct Frame final
        {
            alignas(32) std::array<float, static_cast<size_t>(guard + padded(maxBins) + guard)> re{};
            alignas(32) std::array<float, static_cast<size_t>(guard + padded(maxBins) + guard)> im{};

            // Regions cover every bin. A set bit starts one; rank counts the bits in earlier words.
            BinBits starts{};
            std::array<int, static_cast<size_t>(numWords)> rank{};
            BinArray rotation;                  // per region: accumulated, in cycles; 0 if it does not move

            [[nodiscard]] int regionAt(int bin) const noexcept;
        };

        // Interpolation and rotation per region. Output bin k reads input k - offset + t, 0 <= t < 1.
        struct Placements final
        {
            std::array<int, static_cast<size_t>(padded(maxBins))> offset{};
            BinArray cm1, c0, c1, c2;           // 4-point cubic Lagrange
            BinArray cosine, sine;
        };

        template <bool fine>
        void findRegions(Frame& frame) noexcept;
        [[nodiscard]] bool chooseShifts(Frame& current, const Frame& previous, const Frame& earlier, const Settings& settings) noexcept;
        void render(const Frame& source, Spectrum& dest) noexcept;

        FftLayout layout{};
        int baseline = 1;                       // hops between the two frames compared for frequency
        int framesSeen = 0;                     // since reset, up to baseline
        size_t currentFrame = 0;
        std::array<Frame, 3> frames;
        BinArray power;
        std::array<std::uint8_t, static_cast<size_t>(numWords * 64)> flags{};

        // The current frame, by region index
        int numRegions = 0;
        std::array<int, static_cast<size_t>(padded(maxBins) + 8)> regionBegins{};       // one more than regions
        std::array<int, static_cast<size_t>(padded(maxBins))> peakBins{};
        Placements placements;
        BinArray peakCross, peakDot, peakFrequency, peakShift;
    };
}
