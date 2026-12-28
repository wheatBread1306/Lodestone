#include "BinCompressor.h"

#include "../Util/ApproxMath.h"

#include <algorithm>

namespace Lodestone
{
    namespace
    {
        constexpr float powerFloor = 1.0e-20f;      // -200 dB, avoids log2(0)

        struct Curve final
        {
            float attack, release;      // per hop
            float kneeStartDb;          // threshold - knee / 2
            float log2GainPerDb;        // log2 gain per dB over, negative
        };

        // detector may alias the spectrum: read all bins before writing
        void computeGains(const float* const re, const float* const im, float* const __restrict meanSquare,
                          float* const __restrict gain, const float* const __restrict thresholdOffset,
                          const Curve& curve, const BinRange range) noexcept
        {
            constexpr float knee = BinCompressor::kneeDecibels;
            const auto [attack, release, kneeStartDb, log2GainPerDb] = curve;
            for (int i = range.begin; i < range.end; ++i)
            {
                const float power = re[i] * re[i] + im[i] * im[i];
                const float previous = meanSquare[i];
                const float coefficient = power > previous ? attack : release;
                const float mean = previous + coefficient * (power - previous);
                meanSquare[i] = mean;

                // quadratic knee + linear part
                const float x = ApproxMath::fastPowerToDecibels(std::max(mean, powerFloor)) - (kneeStartDb + thresholdOffset[i]);
                const float bend = std::clamp(x, 0.0f, knee);
                const float over = bend * bend * (0.5f / knee) + std::max(x - knee, 0.0f);
                gain[i] = ApproxMath::fast_osc_exp2(log2GainPerDb * over);
            }
        }

        void applyGains(float* const __restrict re, float* const __restrict im, const float* const __restrict gain,
                        const float makeup, const DeltaGain delta, const BinRange range) noexcept
        {
            for (int i = range.begin; i < range.end; ++i)
            {
                const float g = (delta.offset + delta.sign * gain[i]) * makeup;
                re[i] *= g;
                im[i] *= g;
            }
        }
    }

    void BinCompressor::prepare(const FftLayout& newLayout) noexcept
    {
        layout = newLayout;
        reset();
    }

    void BinCompressor::reset() noexcept
    {
        meanSquare.v.fill(0.0f);
        gain.v.fill(1.0f);
        activeRange = {};
    }

    void BinCompressor::clearBins(const int begin, const int end) noexcept
    {
        if (begin >= end)
            return;
        std::fill(meanSquare.data() + begin, meanSquare.data() + end, 0.0f);
        std::fill(gain.data() + begin, gain.data() + end, 1.0f);
    }

    void BinCompressor::process(Spectrum& spectrum, const Spectrum& detector, const Settings& settings,
                                const BinArray& thresholdOffset, const BinRange range) noexcept
    {
        // reset only bins that left the range since the last frame
        clearBins(activeRange.begin, std::min(activeRange.end, range.begin));
        clearBins(std::max(activeRange.begin, range.end), activeRange.end);
        activeRange = range;

        const float hopMs = layout.hopSeconds() * 1000.0f;
        const Curve curve{
            .attack = 1.0f - ApproxMath::precise_exp(-hopMs / std::max(settings.attackMs, 0.001f)),
            .release = 1.0f - ApproxMath::precise_exp(-hopMs / std::max(settings.releaseMs, 0.001f)),
            .kneeStartDb = settings.thresholdDb - 0.5f * kneeDecibels,
            .log2GainPerDb = (1.0f / std::max(settings.ratio, 1.0f) - 1.0f) * 0.1660964047f
        };
        computeGains(detector.re.data(), detector.im.data(), meanSquare.data(), gain.data(),
                     thresholdOffset.data(), curve, range);
        applyGains(spectrum.re.data(), spectrum.im.data(), gain.data(),
                   ApproxMath::fastDecibelsToGain(settings.makeupDb), DeltaGain(settings.delta), range);
    }
}
