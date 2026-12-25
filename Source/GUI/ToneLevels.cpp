#include "ToneLevels.h"

#include <algorithm>

namespace Gui
{
    namespace
    {
        // scale: 3.0103 for power -> dB, -6.0206 for gain -> reduction
        void toDecibels(const float* const __restrict in, float* const __restrict out, const float scale, const float floor, const int count) noexcept
        {
            for (int i = 0; i < count; ++i)
                out[i] = scale * ApproxMath::precise_log2(std::max(in[i], floor));
        }
    }

    void ToneLevels::observe(const Lodestone::SpectrumFrame& frame)
    {
        sinceFrame = 0.0f;
        const int count = frame.layout.bins();
        bins.resize(static_cast<size_t>(count));
        const auto power = [&](const Lodestone::BinArray& source, Track& track)
        {
            toDecibels(source.data(), bins.data(), 3.0103f, 1.0e-14f, count);
            spread(frame.layout, track.goal);
        };
        power(frame.gateInput, inputTrack);
        power(frame.snapInput, keptTrack);
        power(frame.compInput, compInputTrack);
        power(frame.compOutput, compOutputTrack);
        power(frame.satOutput, satOutputTrack);
        currentDelta = frame.delta;
        if (currentDelta != Lodestone::Delta::off)
            power(frame.deltaOutput, deltaTrack);
        else
            deltaTrack.goal.fill(deltaTrack.rest);

        toDecibels(frame.compGain.data(), bins.data(), -6.0206f, 1.0e-7f, count);
        spread(frame.layout, reductionTrack.goal);
    }

    void ToneLevels::spread(const Lodestone::FftLayout& layout, ToneState::Levels& dest) const
    {
        const int count = layout.bins();
        const float* const __restrict db = bins.data();
        const auto last = static_cast<float>(count - 1);
        const auto at = [db, count](const float bin)
        {
            const int i = std::min(static_cast<int>(bin), count - 2);
            return db[i] + (db[i + 1] - db[i]) * (bin - static_cast<float>(i));
        };
        constexpr float halfBand = 1.0755f;     // over 2.5 points, so each peak spans the 5-point average below
        ToneState::Levels peak;
        for (int n = 0; n < ToneState::numLevels; ++n)
        {
            const float centre = ToneScale::hzAt(static_cast<float>(n) / static_cast<float>(ToneState::numLevels - 1)) / layout.binHz;
            const float from = std::min(centre / halfBand, last), to = std::min(centre * halfBand, last);
            float best = std::max(at(from), at(to));
            for (int i = static_cast<int>(from) + 1; i <= static_cast<int>(to); ++i)
                best = std::max(best, db[i]);
            peak[static_cast<size_t>(n)] = best;
        }

        for (int n = 0; n < ToneState::numLevels; ++n)
        {
            const auto p = [&peak](const int i) { return peak[static_cast<size_t>(std::clamp(i, 0, ToneState::numLevels - 1))]; };
            dest[static_cast<size_t>(n)] = (p(n - 2) + p(n + 2) + 2.0f * (p(n - 1) + p(n + 1)) + 3.0f * p(n)) * (1.0f / 9.0f);
        }
    }

    void ToneLevels::Track::advance(const float seconds) noexcept
    {
        const float rise = 1.0f - ApproxMath::precise_exp2(-1.442695f * seconds / riseSeconds);
        const float fall = 1.0f - ApproxMath::precise_exp2(-1.442695f * seconds / fallSeconds);
        for (size_t i = 0; i < current.size(); ++i)
        {
            const float difference = goal[i] - current[i];
            // Settle, so repaints stop
            current[i] = difference < 0.02f && difference > -0.02f ? goal[i] : current[i] + difference * (difference > 0.0f ? rise : fall);
        }
    }

    void ToneLevels::advance(const float seconds)
    {
        sinceFrame += seconds;
        for (auto* track : {&inputTrack, &keptTrack, &compInputTrack, &compOutputTrack, &satOutputTrack, &deltaTrack, &reductionTrack})
        {
            if (sinceFrame > 0.2f)      // stopped
                track->goal.fill(track->rest);
            track->advance(seconds);
        }
    }
}
