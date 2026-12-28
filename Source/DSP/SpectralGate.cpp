#include "SpectralGate.h"

#include "../Util/ApproxMath.h"

#include <algorithm>

namespace Lodestone
{
    namespace
    {
        constexpr float timeConstantSeconds = 0.02f;

        void gateBins(float* const __restrict re, float* const __restrict im, float* const __restrict gain,
                      const float* const __restrict thresholdPower, const float smoothing, const DeltaGain delta,
                      const BinRange range) noexcept
        {
            for (int i = range.begin; i < range.end; ++i)
            {
                const float power = re[i] * re[i] + im[i] * im[i];
                const float target = power >= thresholdPower[i] ? 1.0f : 0.0f;
                const float g = gain[i] + smoothing * (target - gain[i]);
                gain[i] = g;
                const float applied = delta.offset + delta.sign * g;
                re[i] *= applied;
                im[i] *= applied;
            }
        }
    }

    void SpectralGate::prepare(const FftLayout& newLayout) noexcept
    {
        layout = newLayout;
        smoothing = 1.0f - ApproxMath::precise_exp(-layout.hopSeconds() / timeConstantSeconds);
        reset();
    }

    void SpectralGate::reset() noexcept
    {
        gain.v.fill(1.0f);
        activeRange = {};
    }

    void SpectralGate::process(Spectrum& spectrum, const BinArray& thresholdPower, const BinRange range,
                               const bool delta) noexcept
    {
        // reset only bins that left the range since the last frame
        float* const __restrict g = gain.data();
        if (activeRange.begin < range.begin)
            std::fill(g + activeRange.begin, g + std::min(activeRange.end, range.begin), 1.0f);
        if (activeRange.end > range.end)
            std::fill(g + std::max(activeRange.begin, range.end), g + activeRange.end, 1.0f);
        activeRange = range;

        gateBins(spectrum.re.data(), spectrum.im.data(), g, thresholdPower.data(), smoothing, DeltaGain(delta), range);
    }
}
