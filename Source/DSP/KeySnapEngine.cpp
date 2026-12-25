#include "KeySnapEngine.h"

#include "../Util/ApproxMath.h"

#include <algorithm>
#include <cmath>

namespace KeySnap
{
    namespace
    {
        void writeMagnitudes(const ChannelSpectra& spectra, const size_t channels, const int bins,
                             BinArray& dest) noexcept
        {
            const float* const __restrict lr = spectra[0].re.data();
            const float* const __restrict li = spectra[0].im.data();
            const float* const __restrict rr = spectra[channels - 1].re.data();
            const float* const __restrict ri = spectra[channels - 1].im.data();
            float* const __restrict out = dest.data();
            for (int i = 0; i < bins; ++i)
                out[i] = std::sqrt(std::max(lr[i] * lr[i] + li[i] * li[i], rr[i] * rr[i] + ri[i] * ri[i]));
        }

        void writeMinimum(const BinArray& a, const BinArray& b, const int bins, BinArray& dest) noexcept
        {
            const float* const __restrict x = a.data();
            const float* const __restrict y = b.data();
            float* const __restrict out = dest.data();
            for (int i = 0; i < bins; ++i)
                out[i] = std::min(x[i], y[i]);
        }
    }

    void KeySnapEngine::prepare(const double sampleRate, const int numChannels) noexcept
    {
        layout = FftLayout::forSampleRate(sampleRate);
        channels = static_cast<size_t>(std::clamp(numChannels, 1, maxChannels));
        stft.prepare(layout, static_cast<int>(channels));
        for (size_t c = 0; c < channels; ++c)
        {
            snappers[c].prepare(layout);
            gates[c].prepare(layout);
            compressors[c].prepare(layout);
        }
        contourMap.prepare(layout);
        reset();
    }

    void KeySnapEngine::flush() noexcept
    {
        stft.reset();
        for (size_t c = 0; c < channels; ++c)
        {
            snappers[c].reset();
            gates[c].reset();
            compressors[c].reset();
        }
        snapGains = true;
        compWasOn = false;
    }

    void KeySnapEngine::reset() noexcept
    {
        flush();
        noteTarget.allNotesOff();
        heldHistory.fill(0);
        displayMask.store(0, std::memory_order_relaxed);
    }

    BinRange KeySnapEngine::currentRange() const noexcept
    {
        const float low = std::min(settings.lowHz, settings.highHz) / layout.binHz;
        const float high = std::max(settings.lowHz, settings.highHz) / layout.binHz;
        const int bins = layout.bins();
        const int begin = std::clamp(static_cast<int>(std::ceil(low)), 0, bins);
        const int end = std::clamp(static_cast<int>(std::floor(high)) + 1, begin, bins);
        return {begin, end};
    }

    StftFrame::Gains KeySnapEngine::targetGains() const noexcept
    {
        const float output = ApproxMath::fastDecibelsToGain(settings.outputDb);
        return {.wet = output * settings.mix, .dry = output * (1.0f - settings.mix)};
    }

    void KeySnapEngine::updateGainGoal() noexcept
    {
        const StftFrame::Gains target = targetGains();
        if (snapGains)
        {
            gains = target;
            rampRemaining = 0;
            snapGains = false;
        }
        else if (target.wet != gainGoal.wet || target.dry != gainGoal.dry)
        {
            rampRemaining = layout.hop();
        }
        gainGoal = target;
    }

    void KeySnapEngine::advanceGains(const int numSamples) noexcept
    {
        if (numSamples >= rampRemaining)
        {
            gains = gainGoal;
            rampRemaining = 0;
            return;
        }
        const float fraction = static_cast<float>(numSamples) / static_cast<float>(rampRemaining);
        gains.wet += (gainGoal.wet - gains.wet) * fraction;
        gains.dry += (gainGoal.dry - gains.dry) * fraction;
        rampRemaining -= numSamples;
    }

    void KeySnapEngine::process(const Block& block) noexcept
    {
        const bool sidechainConnected = block.sidechain[0] != nullptr;
        updateGainGoal();

        for (int offset = 0; offset < block.numSamples;)
        {
            StftFrame::Io io;
            io.numSamples = std::min(block.numSamples - offset, stft.samplesUntilFrame());
            if (rampRemaining > 0)
                io.numSamples = std::min(io.numSamples, rampRemaining);
            for (size_t c = 0; c < channels; ++c)
            {
                io.host[c] = block.main[c] + offset;
                io.sidechain[c] = sidechainConnected ? block.sidechain[c] + offset : nullptr;
            }
            io.from = gains;
            advanceGains(io.numSamples);
            io.to = gains;

            if (stft.exchange(io))
                processFrame(sidechainConnected);
            offset += io.numSamples;
        }

        displayMask.store(noteTarget.heldMask(), std::memory_order_relaxed);
    }

    void KeySnapEngine::processFrame(const bool sidechainConnected) noexcept
    {
        const int bins = layout.bins();
        const BinRange range = currentRange();
        stft.analyseMain(mainSpectra);

        const bool showing = spectrumFeed.isActive();
        if (showing)
            writeMagnitudes(mainSpectra, channels, bins, spectrumFeed.writeBuffer().input);

        const NoteMask held = heldHistory[0];
        heldHistory[0] = heldHistory[1];
        heldHistory[1] = noteTarget.heldMask();
        const PitchSnapper::Settings snap{
            .mask = settings.mode == TargetMode::key ? settings.keyMask : held,
            .amount = settings.amount,
            .lowBin = std::min(settings.lowHz, settings.highHz) / layout.binHz,
            .highBin = std::max(settings.lowHz, settings.highHz) / layout.binHz
        };

        const bool useSidechain = settings.compOn && settings.compSidechain && sidechainConnected;
        if (useSidechain)
            stft.analyseSidechain(sidechainSpectra);

        static_cast<void>(contourFeed.pull());
        contourMap.update(contourFeed.readBuffer(), settings.gateDb, settings.driveDb);
        const BinRange gateRange = settings.gateDb > SpectralGate::offDecibels ? range : BinRange{};

        for (size_t c = 0; c < channels; ++c)
        {
            Spectrum& spectrum = mainSpectra[c];
            gates[c].process(spectrum, contourMap.gatePower(), gateRange);
            snappers[c].process(spectrum, snap);
            if (settings.compOn)
            {
                if (!compWasOn)
                    compressors[c].reset();
                compressors[c].process(spectrum, useSidechain ? sidechainSpectra[c] : spectrum, settings.comp,
                                       contourMap.compOffset(), range);
            }
            if (settings.satOn)
                BinSaturator::process(spectrum, contourMap.drive(), settings.satShape, settings.satLevelDb, range);
        }
        compWasOn = settings.compOn;

        if (showing)
        {
            SpectrumFrame& frame = spectrumFeed.writeBuffer();
            writeMagnitudes(mainSpectra, channels, bins, frame.output);
            writeMinimum(gates[0].gains(), gates[channels - 1].gains(), bins, frame.gateGain);
            if (settings.compOn)
                writeMinimum(compressors[0].gains(), compressors[channels - 1].gains(), bins, frame.compGain);
            else
                frame.compGain.v.fill(1.0f);
            if (useSidechain)
                writeMagnitudes(sidechainSpectra, channels, bins, frame.sidechain);
            frame.sidechainActive = useSidechain;
            frame.layout = layout;
            spectrumFeed.publish();
        }

        stft.synthesise(mainSpectra);
    }
}
