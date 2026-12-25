#pragma once

#include "Fft.h"
#include "SpectralTypes.h"

namespace Lodestone
{
    /**
     * Ring buffers, periodic Hann analysis / synthesis, overlap-add and dry/wet mix.
     * Stereo is packed as re + im into one complex FFT; mono uses im = 0.
     * An unchanged spectrum returns the input delayed by exactly latency().
     * The dry signal is the ring value about to be overwritten, latency() samples old.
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

        void analyse(const Ring& ring, ChannelSpectra& dest) noexcept;

        FftLayout layout{};
        int channels = maxChannels;
        int position = 0;
        int sidechainStale = 0;         // samples not yet zeroed after disconnecting
        Fft fft;
        Fft::Buffer work;
        alignas(32) std::array<float, static_cast<size_t>(maxFftSize)> window{};
        alignas(32) std::array<float, static_cast<size_t>(maxHopSize)> ramp{};      // 1, 2, 3, …
        Ring inputRing, sidechainRing, outputRing;
    };
}
