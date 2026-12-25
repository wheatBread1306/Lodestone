#pragma once

#include <array>
#include <cstddef>

namespace Lodestone
{
    inline constexpr int minFftOrder = 12;                      // 4096
    inline constexpr int maxFftOrder = 14;                      // 16384
    inline constexpr int maxFftSize = 1 << maxFftOrder;
    inline constexpr int overlap = 4;
    inline constexpr int maxHopSize = maxFftSize / overlap;
    inline constexpr int maxBins = maxFftSize / 2 + 1;
    inline constexpr int maxChannels = 2;

    // Rounded up to a multiple of 8 to avoid scalar tails
    [[nodiscard]] constexpr int padded(const int n) noexcept { return (n + 7) & ~7; }

    // FFT size per sample rate: keeps window length and bin width roughly constant
    struct FftLayout final
    {
        int order = minFftOrder;
        float binHz = 0.0f;

        [[nodiscard]] static constexpr FftLayout forSampleRate(const double sampleRate) noexcept
        {
            const int order = sampleRate <= 50000.0 ? 12 : sampleRate <= 100000.0 ? 13 : 14;
            return {order, static_cast<float>(sampleRate / static_cast<double>(1 << order))};
        }

        [[nodiscard]] constexpr int size() const noexcept { return 1 << order; }
        [[nodiscard]] constexpr int hop() const noexcept { return size() / overlap; }
        [[nodiscard]] constexpr int bins() const noexcept { return size() / 2 + 1; }
        [[nodiscard]] constexpr int latency() const noexcept { return size(); }
        [[nodiscard]] constexpr float hopSeconds() const noexcept
        {
            return 1.0f / (binHz * static_cast<float>(overlap));
        }
    };

    // Outputs what the stage removed (before - after). Comp excludes makeup. Same order as Stage from 1.
    enum class Delta { off, gate, comp, sat };

    // [begin, end); bins outside are left untouched
    struct BinRange final
    {
        int begin = 0, end = 0;
    };

    struct alignas(32) BinArray final
    {
        std::array<float, static_cast<size_t>(padded(maxBins))> v{};

        [[nodiscard]] float* data() noexcept { return v.data(); }
        [[nodiscard]] const float* data() const noexcept { return v.data(); }
    };

    /**
     * One channel; the first FftLayout::bins() entries are valid.
     * Magnitude: a 0 dBFS sine peaks at |X| = 1.
     * Phase: relative to the frame centre, so neighbouring bins can be interpolated.
     */
    struct Spectrum final
    {
        BinArray re, im;
    };

    using ChannelSpectra = std::array<Spectrum, static_cast<size_t>(maxChannels)>;
}
