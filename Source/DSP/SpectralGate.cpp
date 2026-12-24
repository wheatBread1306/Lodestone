#include "SpectralGate.h"

#include "../Util/ApproxMath.h"

#include <algorithm>

namespace KeySnap
{
    namespace
    {
        constexpr float timeConstantSeconds = 0.02f;

        void gateBins(float* const __restrict re, float* const __restrict im, float* const __restrict gain,
                      const float thresholdPower, const float smoothing, const BinRange range) noexcept
        {
            for (int i = range.begin; i < range.end; ++i)
            {
                const float power = re[i] * re[i] + im[i] * im[i];
                const float target = power >= thresholdPower ? 1.0f : 0.0f;
                const float g = gain[i] + smoothing * (target - gain[i]);
                gain[i] = g;
                re[i] *= g;
                im[i] *= g;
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

    void SpectralGate::process(Spectrum& spectrum, const float thresholdDb, const BinRange range) noexcept
    {
        const BinRange wanted = thresholdDb <= offDecibels ? BinRange{} : range;

        // reset only bins that left the range since the last frame
        float* const __restrict g = gain.data();
        if (activeRange.begin < wanted.begin)
            std::fill(g + activeRange.begin, g + std::min(activeRange.end, wanted.begin), 1.0f);
        if (activeRange.end > wanted.end)
            std::fill(g + std::max(activeRange.begin, wanted.end), g + activeRange.end, 1.0f);
        activeRange = wanted;

        const float thresholdPower = ApproxMath::precise_exp2(thresholdDb * 0.3321928095f);
        gateBins(spectrum.re.data(), spectrum.im.data(), g, thresholdPower, smoothing, wanted);
    }
}
