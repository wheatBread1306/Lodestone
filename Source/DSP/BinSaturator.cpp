#include "BinSaturator.h"

#include "../Util/ApproxMath.h"

#include <juce_dsp/maths/juce_FastMathApproximations.h>

#include <algorithm>
#include <cmath>

namespace Lodestone
{
    namespace
    {
        // Athanor LinearFoldAmpModel::linearFolder
        [[nodiscard]] FORCE_INLINE float linearFolder(const float input) noexcept
        {
            const float x = (input - 1.0f) * 0.25f;
            const float t = (x - ApproxMath::floor(x)) * 4.0f;
            return std::abs(t - 2.0f) - 1.0f;
        }

        // Athanor SinFoldAmpModel::sinFolder, with 1/4 instead of 1/2pi so it folds at 1
        [[nodiscard]] FORCE_INLINE float sinFolder(const float input) noexcept
        {
            const float scaled = input * 0.25f;
            return ApproxMath::fastSin_minimal(scaled - ApproxMath::floor(scaled));
        }

        // u = drive * magnitude, >= 0
        template <SaturatorShape shape>
        [[nodiscard]] FORCE_INLINE float transfer(const float u) noexcept
        {
            if constexpr (shape == SaturatorShape::soft)
                return u / (1.0f + u);
            else if constexpr (shape == SaturatorShape::tanh)
                return juce::dsp::FastMathApproximations::tanh(std::min(u, 5.0f));     // exceeds 1 above 5
            else if constexpr (shape == SaturatorShape::hard)
                return std::min(u, 1.0f);
            else if constexpr (shape == SaturatorShape::linear)
                return linearFolder(u);
            else
                return sinFolder(u);
        }

        // f'(0)
        template <SaturatorShape shape>
        inline constexpr float slopeAtZero = shape == SaturatorShape::sine ? 2.0f : 1.0f;

        template <SaturatorShape shape, bool delta>
        void shapeBins(float* const __restrict re, float* const __restrict im, const float* const __restrict drive,
                       const float level, const BinRange range) noexcept
        {
            for (int i = range.begin; i < range.end; ++i)
            {
                const float u = drive[i] * std::sqrt(re[i] * re[i] + im[i] * im[i]);
                const float ratio = transfer<shape>(u) / std::max(u, 1.0e-12f);
                const float gain = delta ? (1.0f - ratio * (1.0f / slopeAtZero<shape>)) * level : ratio * drive[i] * level;
                re[i] *= gain;
                im[i] *= gain;
            }
        }
    }

    float BinSaturator::shape(const float u, const SaturatorShape shape) noexcept
    {
        switch (shape)
        {
            case SaturatorShape::soft: return transfer<SaturatorShape::soft>(u);
            case SaturatorShape::tanh: return transfer<SaturatorShape::tanh>(u);
            case SaturatorShape::hard: return transfer<SaturatorShape::hard>(u);
            case SaturatorShape::linear: return transfer<SaturatorShape::linear>(u);
            case SaturatorShape::sine: return transfer<SaturatorShape::sine>(u);
        }
        return 0.0f;
    }

    void BinSaturator::process(Spectrum& spectrum, const BinArray& drive, const SaturatorShape shape,
                               const float levelDb, const BinRange range, const bool delta) noexcept
    {
        const float level = ApproxMath::fastDecibelsToGain(levelDb);
        const auto run = [&]<SaturatorShape s>()
        {
            delta ? shapeBins<s, true>(spectrum.re.data(), spectrum.im.data(), drive.data(), level, range)
                  : shapeBins<s, false>(spectrum.re.data(), spectrum.im.data(), drive.data(), level, range);
        };
        switch (shape)
        {
            case SaturatorShape::soft: run.template operator()<SaturatorShape::soft>(); break;
            case SaturatorShape::tanh: run.template operator()<SaturatorShape::tanh>(); break;
            case SaturatorShape::hard: run.template operator()<SaturatorShape::hard>(); break;
            case SaturatorShape::linear: run.template operator()<SaturatorShape::linear>(); break;
            case SaturatorShape::sine: run.template operator()<SaturatorShape::sine>(); break;
        }
    }
}
