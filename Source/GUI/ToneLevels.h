#pragma once

#include "../DSP/SpectrumFeed.h"
#include "ToneState.h"

#include <vector>

namespace Gui
{
    /**
     * Levels and gain reduction (dB) for the Tone graph. JUCE-free.
     * Takes the local maximum before smoothing, so peaks read against per-bin thresholds.
     */
    class ToneLevels final
    {
    public:
        static constexpr float floorDb = -140.0f;

        void observe(const Lodestone::SpectrumFrame& frame);
        void advance(float seconds);

        [[nodiscard]] const ToneState::Levels& input() const noexcept { return inputTrack.current; }
        [[nodiscard]] const ToneState::Levels& kept() const noexcept { return keptTrack.current; }              // after the gate
        [[nodiscard]] const ToneState::Levels& compInput() const noexcept { return compInputTrack.current; }
        [[nodiscard]] const ToneState::Levels& compOutput() const noexcept { return compOutputTrack.current; }  // includes makeup
        [[nodiscard]] const ToneState::Levels& satOutput() const noexcept { return satOutputTrack.current; }    // includes level
        [[nodiscard]] const ToneState::Levels& deltaOutput() const noexcept { return deltaTrack.current; }
        [[nodiscard]] Lodestone::Delta delta() const noexcept { return currentDelta; }
        [[nodiscard]] const ToneState::Levels& reduction() const noexcept { return reductionTrack.current; }    // >= 0

    private:
        struct Track final
        {
            float rest;                     // value when silent
            float riseSeconds, fallSeconds;
            ToneState::Levels goal = filled(rest), current = filled(rest);

            void advance(float seconds) noexcept;
        };

        [[nodiscard]] static ToneState::Levels filled(const float v)
        {
            ToneState::Levels levels;
            levels.fill(v);
            return levels;
        }

        // dB per bin -> evenly spaced points
        void spread(const Lodestone::FftLayout& layout, ToneState::Levels& dest) const;

        std::vector<float> bins;
        Track inputTrack{floorDb, 0.03f, 0.3f}, keptTrack{floorDb, 0.03f, 0.3f};
        Track compInputTrack{floorDb, 0.03f, 0.3f}, compOutputTrack{floorDb, 0.03f, 0.3f}, satOutputTrack{floorDb, 0.03f, 0.3f};
        Track deltaTrack{floorDb, 0.03f, 0.3f};
        Lodestone::Delta currentDelta = Lodestone::Delta::off;
        Track reductionTrack{0.0f, 0.015f, 0.06f};      // fast enough to show attack and release
        float sinceFrame = 0.0f;
    };
}
