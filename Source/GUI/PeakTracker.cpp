#include "PeakTracker.h"
#include "../Util/ApproxMath.h"

#include <algorithm>
#include <cmath>

namespace Gui
{
    namespace
    {
        // one-pole coefficient for dt
        [[nodiscard]] float approach(const float dt, const float seconds) noexcept
        {
            return 1.0f - ApproxMath::precise_exp2(-1.442695f * dt / seconds);
        }

        constexpr float hiddenDb = PeakTracker::floorDb - 6.0f;     // removed below this
        constexpr float stoppedAfter = 0.2f;                        // no frames for this long = stopped
    }

    void PeakTracker::findPeaks(const Lodestone::SpectrumFrame& frame)
    {
        const float* const __restrict power = frame.snapInput.data();
        const int bins = frame.layout.bins();
        const float floorPower = ApproxMath::precise_exp2(floorDb * 0.33219281f);
        peaks.clear();
        for (int k = 2; k < bins - 6; ++k)
        {
            const float p = power[k];
            if (p < floorPower || p <= power[k - 1] || p <= power[k - 2] || p < power[k + 1] || p < power[k + 2])
                continue;

            // Ignore the window skirts of loud peaks (Hann starts at -31 dB)
            const float around = *std::max_element(power + std::max(k - 6, 0), power + k + 7);
            if (p < around * 0.004f)
                continue;

            // Parabola vertex on log power
            const float a = ApproxMath::precise_log2(std::max(power[k - 1], 1.0e-20f));
            const float b = ApproxMath::precise_log2(p);
            const float c = ApproxMath::precise_log2(std::max(power[k + 1], 1.0e-20f));
            const float curve = a - 2.0f * b + c;
            const float offset = curve < 0.0f ? std::clamp(0.5f * (a - c) / curve, -0.5f, 0.5f) : 0.0f;
            const float hz = (static_cast<float>(k) + offset) * frame.layout.binHz;
            peaks.push_back({69.0f + 12.0f * ApproxMath::precise_log2(hz * (1.0f / 440.0f)), b * 3.0103f});
        }

        if (peaks.size() > static_cast<size_t>(maxTracks))
        {
            std::nth_element(peaks.begin(), peaks.begin() + maxTracks, peaks.end(),
                             [](const Peak& x, const Peak& y) { return x.decibels > y.decibels; });
            peaks.resize(static_cast<size_t>(maxTracks));
        }
        std::sort(peaks.begin(), peaks.end(), [](const Peak& x, const Peak& y) { return x.decibels > y.decibels; });
    }

    void PeakTracker::observe(const Lodestone::SpectrumFrame& frame)
    {
        findPeaks(frame);
        sinceFrame = 0.0f;
        for (auto& t : active)
            t.matched = false;

        // Loudest first
        for (const auto& peak : peaks)
        {
            Track* nearest = nullptr;
            float distance = 0.6f;
            for (auto& t : active)
            {
                const float d = std::abs(t.goalNote - peak.note);
                if (!t.matched && d < distance)
                {
                    distance = d;
                    nearest = &t;
                }
            }
            if (nearest == nullptr)
            {
                if (active.size() >= static_cast<size_t>(2 * maxTracks))
                    continue;
                active.push_back({.note = peak.note, .decibels = hiddenDb});
                nearest = &active.back();
            }
            nearest->goalNote = peak.note;
            nearest->goalDecibels = peak.decibels;
            nearest->matched = true;
        }
        for (auto& t : active)
            if (!t.matched)
                t.goalDecibels = hiddenDb - 40.0f;
    }

    void PeakTracker::advance(const float seconds, const Settings& settings)
    {
        sinceFrame += seconds;
        if (sinceFrame > stoppedAfter)
            for (auto& t : active)
                t.goalDecibels = hiddenDb - 40.0f;

        const float follow = approach(seconds, 0.05f), rise = approach(seconds, 0.03f), fall = approach(seconds, 0.3f);
        const float lowest = 69.0f + 12.0f * ApproxMath::precise_log2(settings.lowHz * (1.0f / 440.0f));
        const float highest = 69.0f + 12.0f * ApproxMath::precise_log2(settings.highHz * (1.0f / 440.0f));
        for (auto& t : active)
        {
            t.note += (t.goalNote - t.note) * follow;
            t.decibels += (t.goalDecibels - t.decibels) * (t.goalDecibels > t.decibels ? rise : fall);
            t.correction = t.note >= lowest && t.note <= highest ? Lodestone::NoteTarget::correction(t.note, settings.mask) : 0.0f;
            t.moved += (t.correction * settings.amount - t.moved) * follow;
        }
        std::erase_if(active, [](const Track& t) { return t.decibels < hiddenDb && t.goalDecibels < hiddenDb; });
    }
}
