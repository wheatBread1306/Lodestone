#pragma once

#include "BinCompressor.h"
#include "BinSaturator.h"
#include "ContourMap.h"
#include "NoteTarget.h"
#include "PitchSnapper.h"
#include "SpectralGate.h"
#include "SpectrumFeed.h"
#include "StftFrame.h"

#include <array>
#include <atomic>

namespace Lodestone
{
    // Whole signal path, JUCE-free. Too large for the stack.
    class LodestoneEngine final
    {
    public:
        struct Settings final
        {
            Quality quality = Quality::hq;              // changing it clears the signal
            TargetMode mode = TargetMode::key;
            NoteMask keyMask = 0;
            float amount = 1.0f;
            float lowHz = 20.0f, highHz = 20000.0f;     // either order
            float gateDb = SpectralGate::offDecibels;
            bool compOn = false;
            bool compSidechain = false;
            BinCompressor::Settings comp{};
            bool satOn = false;
            float driveDb = 0.0f;
            SaturatorShape satShape = SaturatorShape::soft;
            float satLevelDb = 0.0f;
            Delta delta = Delta::off;                   // ignores Mix unless off
            float mix = 1.0f;
            float outputDb = 0.0f;
        };

        // Mono uses [0] only. sidechain is nullptr when not connected.
        struct Block final
        {
            std::array<float*, static_cast<size_t>(maxChannels)> main{};
            std::array<const float*, static_cast<size_t>(maxChannels)> sidechain{};
            int numSamples = 0;
        };

        void prepare(double sampleRate, int numChannels) noexcept;

        // Clears signal state, keeps held notes
        void flush() noexcept;

        // flush() and clears held notes
        void reset() noexcept;

        void setSettings(const Settings& newSettings) noexcept { settings = newSettings; }
        void process(const Block& block) noexcept;

        // Callable off the audio thread, one caller at a time. Applies from the next frame.
        void setContours(const Contours& contours) noexcept
        {
            contourFeed.writeBuffer() = contours;
            contourFeed.publish();
        }

        // Call between process() calls, at the event position
        NoteTarget& notes() noexcept { return noteTarget; }

        SpectrumFeed& feed() noexcept { return spectrumFeed; }
        [[nodiscard]] const FftLayout& fftLayout() const noexcept { return layout; }

        // Tests only: read while the audio thread is stopped
        [[nodiscard]] size_t channelCount() const noexcept { return channels; }
        [[nodiscard]] const Spectrum& spectrum(const size_t channel) const noexcept { return mainSpectra[channel]; }
        [[nodiscard]] const BinArray& gateGains(const size_t channel) const noexcept { return gates[channel].gains(); }
        [[nodiscard]] const BinArray& compGains(const size_t channel) const noexcept { return compressors[channel].gains(); }

        [[nodiscard]] NoteMask heldMask() const noexcept { return displayMask.load(std::memory_order_relaxed); }

    private:
        void applyLayout() noexcept;
        [[nodiscard]] int rampLength() const noexcept { return layout.size() / overlap; }
        void processFrame(bool sidechainConnected) noexcept;
        [[nodiscard]] BinRange currentRange() const noexcept;
        [[nodiscard]] StftFrame::Gains targetGains() const noexcept;
        void updateGainGoal() noexcept;
        void advanceGains(int numSamples) noexcept;

        Settings settings{};
        FftLayout layout{};
        size_t channels = static_cast<size_t>(maxChannels);

        StftFrame stft;
        NoteTarget noteTarget;
        std::array<PitchSnapper, static_cast<size_t>(maxChannels)> snappers;
        std::array<SpectralGate, static_cast<size_t>(maxChannels)> gates;
        std::array<BinCompressor, static_cast<size_t>(maxChannels)> compressors;
        ChannelSpectra mainSpectra, sidechainSpectra;
        Spectrum deltaSpectrum;     // reused per channel

        TripleBuffer<Contours> contourFeed;
        ContourMap contourMap;

        // Output is centred 2 hops back, so notes are delayed to match
        std::array<NoteMask, 2> heldHistory{};

        // Mix and Output ramp over rampLength() samples
        StftFrame::Gains gains{}, gainGoal{};
        int rampRemaining = 0;
        int samplesToDisplay = 0;   // until the next frame for the GUI
        bool snapGains = true;      // next process() starts without a ramp
        bool compWasOn = false;

        SpectrumFeed spectrumFeed;
        std::atomic<NoteMask> displayMask{0};
    };
}
