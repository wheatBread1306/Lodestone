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

    // Saved by index: append only
    enum class Quality { hq, live };

    /**
     * FFT size per sample rate: keeps window length and bin width roughly constant.
     * Output is overlap-added from the newest latency() samples of each frame:
     * the whole frame for hq, 1/8 of it for live.
     */
    struct FftLayout final
    {
        int order = minFftOrder;
        float binHz = 0.0f;
        Quality quality = Quality::hq;

        [[nodiscard]] static constexpr FftLayout forSampleRate(const double sampleRate, const Quality quality) noexcept
        {
            const int order = sampleRate <= 50000.0 ? 12 : sampleRate <= 100000.0 ? 13 : 14;
            return {order, static_cast<float>(sampleRate / static_cast<double>(1 << order)), quality};
        }

        [[nodiscard]] constexpr int size() const noexcept { return 1 << order; }
        [[nodiscard]] constexpr int hop() const noexcept { return latency() / overlap; }
        [[nodiscard]] constexpr int hopsPerFrame() const noexcept { return size() / hop(); }
        [[nodiscard]] constexpr int bins() const noexcept { return size() / 2 + 1; }
        [[nodiscard]] constexpr int latency() const noexcept { return quality == Quality::live ? size() / 8 : size(); }
        [[nodiscard]] constexpr float hopSeconds() const noexcept
        {
            return 1.0f / (binHz * static_cast<float>(hopsPerFrame()));
        }
    };

    // [begin, end); bins outside are left untouched
    struct BinRange final
    {
        int begin = 0, end = 0;
    };

    // Applied gain = offset + sign * gain. With delta on, a stage outputs what it would remove.
    struct DeltaGain final
    {
        float offset, sign;

        explicit constexpr DeltaGain(const bool delta) noexcept : offset(delta ? 1.0f : 0.0f), sign(delta ? -1.0f : 1.0f) {}
    };

    struct alignas(32) BinArray final
    {
        std::array<float, static_cast<size_t>(padded(maxBins) + 8)> v{};     // PitchSnapper writes 16 at a time

        [[nodiscard]] float* data() noexcept { return v.data(); }
        [[nodiscard]] const float* data() const noexcept { return v.data(); }
    };

    /**
     * One channel; the first FftLayout::bins() entries are valid.
     * Magnitude: a 0 dBFS sine peaks at |X| = 1.
     * Phase: relative to the output's centre, latency() / 2 before the frame's end. Interpolating bins is most accurate there.
     */
    struct Spectrum final
    {
        BinArray re, im;
    };

    using ChannelSpectra = std::array<Spectrum, static_cast<size_t>(maxChannels)>;
}
