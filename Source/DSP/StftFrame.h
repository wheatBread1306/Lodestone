#pragma once

#include "Fft.h"
#include "SpectralTypes.h"

namespace Lodestone
{
    /**
     * Ring buffers, windowed analysis / synthesis, overlap-add and dry/wet mix.
     * hq: periodic Hann for both. live: a long analysis window that falls over the last latency() / 2 samples,
     * and a short synthesis window that makes the product a Hann.
     * Stereo is packed as re + im into one complex FFT; mono uses im = 0.
     * An unchanged spectrum returns the input delayed by exactly latency().
     * The dry signal is read from the input ring; for hq it is the value about to be overwritten.
     */
    class StftFrame final
    {
    public:
        struct Gains final
        {
            float wet = 1.0f, dry = 0.0f;
        };

        // sidechain is nullptr when not connected
        struct Io final
        {
            std::array<float*, static_cast<size_t>(maxChannels)> host{};            // read, then overwritten
            std::array<const float*, static_cast<size_t>(maxChannels)> sidechain{};
            Gains from{}, to{};                                                     // at the start and end of the block
            int numSamples = 0;
        };

        // Not real-time safe
        void prepare(const FftLayout& newLayout, int numChannels) noexcept;

        // Real-time safe. Same FFT size as prepared; clears the signal.
        void setQuality(Quality quality) noexcept;
        void reset() noexcept;

        // 1..hop
        [[nodiscard]] int samplesUntilFrame() const noexcept;

        // Needs io.numSamples <= samplesUntilFrame(). True when a frame is ready: analyseMain, then synthesise.
        [[nodiscard]] bool exchange(const Io& io) noexcept;

        void analyseMain(ChannelSpectra& dest) noexcept;
        void analyseSidechain(ChannelSpectra& dest) noexcept;
        void synthesise(const ChannelSpectra& source) noexcept;

    private:
        struct alignas(32) Ring final
        {
            std::array<std::array<float, static_cast<size_t>(maxFftSize)>, static_cast<size_t>(maxChannels)> v{};
        };

        struct Windows final
        {
            alignas(32) std::array<float, static_cast<size_t>(maxFftSize)> analysis{}, synthesis{};
            float analysisScale = 1.0f, synthesisScale = 1.0f;
        };

        void makeHann(Windows& dest) const noexcept;
        void makeLowLatency(Windows& dest) const noexcept;
        [[nodiscard]] const Windows& windows() const noexcept { return windowSets[static_cast<size_t>(layout.quality)]; }
        void analyse(const Ring& ring, ChannelSpectra& dest) noexcept;

        FftLayout layout{};
        int channels = maxChannels;
        int position = 0;
        int sidechainStale = 0;         // samples not yet zeroed after disconnecting
        Fft fft;
        Fft::Buffer work;
        std::array<Windows, 2> windowSets;      // indexed by Quality
        alignas(32) std::array<float, static_cast<size_t>(maxHopSize)> ramp{};      // 1, 2, 3, …
        Ring inputRing, sidechainRing, outputRing;
    };
}
