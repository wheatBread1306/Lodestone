#pragma once

#include "../DSP/NoteTarget.h"
#include "../DSP/SpectrumFeed.h"

#include <array>
#include <span>
#include <vector>

namespace Gui
{
    /**
     * Finds spectral peaks for the Snap page and tracks them between frames. JUCE-free.
     * Estimates pitch independently of the DSP, so it also works with Amount at 0.
     */
    class PeakTracker final
    {
    public:
        struct Settings final
        {
            Lodestone::NoteMask mask = 0;
            float amount = 1.0f;                        // 0..1
            float lowHz = 20.0f, highHz = 20000.0f;     // low <= high
        };

        struct Track final
        {
            float note = 0.0f;          // input pitch, fractional MIDI note
            float correction = 0.0f;    // semitones to the target, before Amount
            float moved = 0.0f;         // semitones actually moved
            float decibels = 0.0f;

            [[nodiscard]] float target() const noexcept { return note + correction; }

            float goalNote = 0.0f, goalDecibels = 0.0f;
            bool matched = false;
        };

        static constexpr int maxTracks = 48;
        static constexpr float floorDb = -72.0f;

        void observe(const Lodestone::SpectrumFrame& frame);      // once per new frame
        void advance(float seconds, const Settings& settings);  // once per repaint

        [[nodiscard]] std::span<const Track> tracks() const noexcept { return active; }

    private:
        struct Peak final
        {
            float note, decibels;
        };

        void findPeaks(const Lodestone::SpectrumFrame& frame);

        std::vector<Peak> peaks;
        std::vector<Track> active;
        float sinceFrame = 0.0f;
    };
}
