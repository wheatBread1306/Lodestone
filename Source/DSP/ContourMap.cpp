#include "ContourMap.h"

#include "../Util/ApproxMath.h"
#include "SpectralGate.h"

#include <algorithm>

namespace Lodestone
{
    void ContourMap::prepare(const FftLayout& layout) noexcept
    {
        numBins = layout.bins();
        float* const __restrict dest = position.data();
        for (int i = 0; i < numBins; ++i)
        {
            const float ratio = std::max(static_cast<float>(i) * layout.binHz / Contour::minHz, 1.0f);
            dest[i] = std::min(ApproxMath::precise_log2(ratio) / Contour::log2Range, 1.0f);
        }
        stale = true;
    }

    void ContourMap::evaluate(const Contour& contour, BinArray& dest) const noexcept
    {
        const float* const __restrict x = position.data();
        float* const __restrict out = dest.data();
        int begin = 0;
        for (int p = 1; p < contour.count; ++p)
        {
            const auto &a = contour.points[static_cast<size_t>(p - 1)], &b = contour.points[static_cast<size_t>(p)];
            const int end = static_cast<int>(std::lower_bound(x + begin, x + numBins, b.position) - x);
            if (end == begin)
                continue;
            const float slope = (b.decibels - a.decibels) / (b.position - a.position);
            for (int i = begin; i < end; ++i)
                out[i] = a.decibels + slope * (x[i] - a.position);
            begin = end;
        }
        std::fill(out + begin, out + numBins, contour.points[static_cast<size_t>(contour.count - 1)].decibels);
    }

    void ContourMap::update(const Contours& contours, const float gateDb, const float driveDb) noexcept
    {
        const auto changed = [&](const Stage stage)
        {
            const auto i = static_cast<size_t>(stage);
            return stale || contours[i] != current[i];
        };
        const bool gateMoved = changed(Stage::gate), compMoved = changed(Stage::comp), satMoved = changed(Stage::sat);

        if (gateMoved)
            evaluate(contours[static_cast<size_t>(Stage::gate)], gateOffset);
        if (compMoved)
            evaluate(contours[static_cast<size_t>(Stage::comp)], comp);
        if (satMoved)
            evaluate(contours[static_cast<size_t>(Stage::sat)], driveOffset);

        if (gateMoved || gateDb != currentGateDb)
        {
            const float* const __restrict offset = gateOffset.data();
            float* const __restrict out = gate.data();
            for (int i = 0; i < numBins; ++i)
            {
                // 10^(dB/10). fastDecibelsToGain does not cover values below -100 dB.
                const float db = gateDb + offset[i];
                const float power = ApproxMath::precise_exp2(db * 0.3321928095f);
                out[i] = db > SpectralGate::offDecibels ? power : 0.0f;
            }
        }
        if (satMoved || driveDb != currentDriveDb)
        {
            const float* const __restrict offset = driveOffset.data();
            float* const __restrict out = driveGain.data();
            for (int i = 0; i < numBins; ++i)
                out[i] = ApproxMath::fast_osc_exp2(std::clamp(driveDb + offset[i], 0.0f, maxDriveDb) * 0.1660964047f);
        }

        current = contours;
        currentGateDb = gateDb;
        currentDriveDb = driveDb;
        stale = false;
    }
}
