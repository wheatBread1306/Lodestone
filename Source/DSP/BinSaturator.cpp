#include "BinSaturator.h"

#include "../Util/ApproxMath.h"

#include <cmath>

namespace KeySnap
{
    void BinSaturator::process(Spectrum& spectrum, const float driveDb, const BinRange range) noexcept
    {
        const float drive = ApproxMath::fastDecibelsToGain(driveDb);
        float* const __restrict re = spectrum.re.data();
        float* const __restrict im = spectrum.im.data();
        for (int i = range.begin; i < range.end; ++i)
        {
            const float magnitude = std::sqrt(re[i] * re[i] + im[i] * im[i]);
            const float gain = drive / (1.0f + drive * magnitude);
            re[i] *= gain;
            im[i] *= gain;
        }
    }
}
