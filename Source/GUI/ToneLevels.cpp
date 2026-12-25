#include "ToneLevels.h"

#include <algorithm>
#include <cmath>

namespace Gui
{
    void ToneLevels::observe(const KeySnap::SpectrumFrame& frame, const KeySnap::Stage stage)
    {
        using KeySnap::Stage;
        sinceFrame = 0.0f;
        const int count = frame.layout.bins();
        bins.resize(static_cast<size_t>(count));
        const auto& source = stage == Stage::gate ? frame.gateInput : stage == Stage::comp ? frame.compInput : frame.satInput;
        const float* const __restrict power = source.data();
        float* const __restrict db = bins.data();
        for (int i = 0; i < count; ++i)
            db[i] = 3.0103f * ApproxMath::precise_log2(std::max(power[i], 1.0e-14f));

        const auto last = static_cast<float>(count - 1);
        const auto at = [db, count](const float bin)
        {
            const int i = std::min(static_cast<int>(bin), count - 2);
            return db[i] + (db[i + 1] - db[i]) * (bin - static_cast<float>(i));
        };
        constexpr float halfBand = 1.0594631f;
        ToneState::Levels peak;
        for (int n = 0; n < ToneState::numLevels; ++n)
        {
            const float centre = ToneScale::hzAt(static_cast<float>(n) / static_cast<float>(ToneState::numLevels - 1)) / frame.layout.binHz;
            const float from = std::min(centre / halfBand, last), to = std::min(centre * halfBand, last);
            float best = std::max(at(from), at(to));
            for (int i = static_cast<int>(from) + 1; i <= static_cast<int>(to); ++i)
                best = std::max(best, db[i]);
            peak[static_cast<size_t>(n)] = best;
        }

        for (int n = 0; n < ToneState::numLevels; ++n)
        {
            const auto p = [&peak](const int i) { return peak[static_cast<size_t>(std::clamp(i, 0, ToneState::numLevels - 1))]; };
            goal[static_cast<size_t>(n)] = (p(n - 2) + p(n + 2) + 2.0f * (p(n - 1) + p(n + 1)) + 3.0f * p(n)) * (1.0f / 9.0f);
        }
    }

    void ToneLevels::advance(const float seconds)
    {
        sinceFrame += seconds;
        if (sinceFrame > 0.2f)      // stopped
            goal.fill(floorDb);
        const float rise = 1.0f - ApproxMath::precise_exp2(-1.442695f * seconds / 0.03f);
        const float fall = 1.0f - ApproxMath::precise_exp2(-1.442695f * seconds / 0.3f);
        float largest = 0.0f;
        for (size_t i = 0; i < current.size(); ++i)
        {
            const float difference = goal[i] - current[i];
            current[i] += difference * (difference > 0.0f ? rise : fall);
            largest = std::max(largest, std::abs(difference));
        }
        moving = largest > 0.05f;
    }
}
