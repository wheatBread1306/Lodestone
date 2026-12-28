#include "LodestoneEngine.h"

#include "../Util/ApproxMath.h"

#include <algorithm>
#include <cmath>

namespace Lodestone
{
    namespace
    {
        void writeGain(const BinArray& gain, const size_t channel, const int bins, BinArray& dest) noexcept
        {
            const float* const __restrict in = gain.data();
            float* const __restrict out = dest.data();
            if (channel == 0)
                std::copy_n(in, bins, out);
            else
                for (int i = 0; i < bins; ++i)
                    out[i] = std::min(out[i], in[i]);
        }

        void writePower(const Spectrum& spectrum, const size_t channel, const int bins, BinArray& dest) noexcept
        {
            const float* const __restrict re = spectrum.re.data();
            const float* const __restrict im = spectrum.im.data();
            float* const __restrict out = dest.data();
            if (channel == 0)
                for (int i = 0; i < bins; ++i)
                    out[i] = re[i] * re[i] + im[i] * im[i];
            else
                for (int i = 0; i < bins; ++i)
                    out[i] = std::max(out[i], re[i] * re[i] + im[i] * im[i]);
        }

        // Nothing is removed outside the range, so a delta is silent there
        void clearOutside(Spectrum& spectrum, const BinRange range, const int bins) noexcept
        {
            for (float* const x : {spectrum.re.data(), spectrum.im.data()})
            {
                std::fill(x, x + range.begin, 0.0f);
                std::fill(x + range.end, x + bins, 0.0f);
            }
        }
    }

    void LodestoneEngine::prepare(const double sampleRate, const int numChannels) noexcept
    {
        layout = FftLayout::forSampleRate(sampleRate, settings.quality);
        channels = static_cast<size_t>(std::clamp(numChannels, 1, maxChannels));
        stft.prepare(layout, static_cast<int>(channels));
        applyLayout();
        contourMap.prepare(layout);
        reset();
    }

    void LodestoneEngine::applyLayout() noexcept
    {
        for (size_t c = 0; c < channels; ++c)
        {
            snappers[c].prepare(layout);
            gates[c].prepare(layout);
            compressors[c].prepare(layout);
        }
    }

    void LodestoneEngine::flush() noexcept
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
        samplesToDisplay = 0;
    }

    void LodestoneEngine::reset() noexcept
    {
        flush();
        noteTarget.allNotesOff();
        heldHistory.fill(0);
        displayMask.store(0, std::memory_order_relaxed);
    }

    BinRange LodestoneEngine::currentRange() const noexcept
    {
        const float low = std::min(settings.lowHz, settings.highHz) / layout.binHz;
        const float high = std::max(settings.lowHz, settings.highHz) / layout.binHz;
        const int bins = layout.bins();
        const int begin = std::clamp(static_cast<int>(std::ceil(low)), 0, bins);
        const int end = std::clamp(static_cast<int>(std::floor(high)) + 1, begin, bins);
        return {begin, end};
    }

    StftFrame::Gains LodestoneEngine::targetGains() const noexcept
    {
        const float output = ApproxMath::fastDecibelsToGain(settings.outputDb);
        return {.wet = output * settings.mix, .dry = output * (1.0f - settings.mix)};
    }

    void LodestoneEngine::updateGainGoal() noexcept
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
            rampRemaining = rampLength();
        }
        gainGoal = target;
    }

    void LodestoneEngine::advanceGains(const int numSamples) noexcept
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

    void LodestoneEngine::process(const Block& block) noexcept
    {
        if (settings.quality != layout.quality)
        {
            layout.quality = settings.quality;
            stft.setQuality(layout.quality);
            applyLayout();
            flush();
        }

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

    void LodestoneEngine::processFrame(const bool sidechainConnected) noexcept
    {
        const int bins = layout.bins();
        const BinRange range = currentRange();
        stft.analyseMain(mainSpectra);

        // The GUI gets the same frame rate for both qualities
        samplesToDisplay -= layout.hop();
        const bool display = samplesToDisplay <= 0;
        if (display)
            samplesToDisplay = layout.size() / overlap;
        SpectrumFrame* const shown = display && spectrumFeed.isActive() ? &spectrumFeed.writeBuffer() : nullptr;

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
            const Spectrum& detector = useSidechain ? sidechainSpectra[c] : spectrum;
            if (shown != nullptr)
                writePower(spectrum, c, bins, shown->gateInput);
            gates[c].process(spectrum, contourMap.gatePower(), gateRange, settings.gateDelta);
            if (settings.gateDelta)
                clearOutside(spectrum, gateRange, bins);
            if (shown != nullptr)
                writePower(spectrum, c, bins, shown->snapInput);
            snappers[c].process(spectrum, snap);
            if (shown != nullptr)
                writePower(spectrum, c, bins, shown->compInput);
            if (settings.compOn)
            {
                if (!compWasOn)
                    compressors[c].reset();
                compressors[c].process(spectrum, detector, settings.comp, contourMap.compOffset(), range);
                if (settings.comp.delta)
                    clearOutside(spectrum, range, bins);
                if (shown != nullptr)
                    writeGain(compressors[c].gains(), c, bins, shown->compGain);
            }
            if (shown != nullptr)
                writePower(spectrum, c, bins, shown->compOutput);
            if (settings.satOn)
            {
                BinSaturator::process(spectrum, contourMap.drive(), settings.satShape, settings.satLevelDb, range, settings.satDelta);
                if (settings.satDelta)
                    clearOutside(spectrum, range, bins);
            }
            if (shown != nullptr)
                writePower(spectrum, c, bins, shown->satOutput);
        }
        compWasOn = settings.compOn;

        if (shown != nullptr)
        {
            if (!settings.compOn)
                std::fill_n(shown->compGain.data(), bins, 1.0f);
            shown->satDelta = settings.satOn && settings.satDelta;
            shown->layout = layout;
            spectrumFeed.publish();
        }

        stft.synthesise(mainSpectra);
    }
}
