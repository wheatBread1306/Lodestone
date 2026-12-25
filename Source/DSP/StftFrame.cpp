#include "StftFrame.h"

#include "../Util/ApproxMath.h"

#include <algorithm>

namespace Lodestone
{
    namespace
    {
        void multiply(const float* const __restrict a, const float* const __restrict b, float* const __restrict dest,
                      const int num) noexcept
        {
            for (int i = 0; i < num; ++i)
                dest[i] = a[i] * b[i];
        }

        void multiplyScaled(const float* const __restrict a, const float* const __restrict b, const float scale,
                            float* const __restrict dest, const int num) noexcept
        {
            for (int i = 0; i < num; ++i)
                dest[i] = a[i] * (b[i] * scale);
        }

        void addMultiplyScaled(const float* const __restrict a, const float* const __restrict b, const float scale,
                               float* const __restrict dest, const int num) noexcept
        {
            for (int i = 0; i < num; ++i)
                dest[i] += a[i] * (b[i] * scale);
        }

        // The next four read the input before overwriting it.
        // delayed: the dry signal, or nullptr if it is the old value of input.
        void exchangeWet(float* const __restrict host, float* const __restrict input,
                         const float* const __restrict wet, const float wetGain, const int num) noexcept
        {
            for (int i = 0; i < num; ++i)
            {
                input[i] = host[i];
                host[i] = wet[i] * wetGain;
            }
        }

        template <bool separate>
        void exchangeDry(float* const __restrict host, float* const __restrict input,
                         const float* const __restrict delayed, const float dryGain, const int num) noexcept
        {
            for (int i = 0; i < num; ++i)
            {
                const float dry = separate ? delayed[i] : input[i];
                input[i] = host[i];
                host[i] = dry * dryGain;
            }
        }

        template <bool separate>
        void exchangeBoth(float* const __restrict host, float* const __restrict input,
                          const float* const __restrict delayed, const float* const __restrict wet, const float wetGain, const float dryGain,
                          const int num) noexcept
        {
            for (int i = 0; i < num; ++i)
            {
                const float dry = separate ? delayed[i] : input[i];
                input[i] = host[i];
                host[i] = wet[i] * wetGain + dry * dryGain;
            }
        }

        template <bool separate>
        void exchangeRamped(float* const __restrict host, float* const __restrict input,
                            const float* const __restrict delayed, const float* const __restrict wet, const float* const __restrict ramp,
                            const StftFrame::Gains from, const StftFrame::Gains step, const int num) noexcept
        {
            for (int i = 0; i < num; ++i)
            {
                const float dry = separate ? delayed[i] : input[i];
                input[i] = host[i];
                host[i] = wet[i] * (from.wet + step.wet * ramp[i]) + dry * (from.dry + step.dry * ramp[i]);
            }
        }

        // Split Z = L + jR by conjugate symmetry, k = 1..half-1
        void unpackStereo(const float* const __restrict zr, const float* const __restrict zi, const int size,
                          const float scale, Spectrum& left, Spectrum& right) noexcept
        {
            const float* const __restrict mr = zr + size;
            const float* const __restrict mi = zi + size;
            float* const __restrict lr = left.re.data();
            float* const __restrict li = left.im.data();
            float* const __restrict rr = right.re.data();
            float* const __restrict ri = right.im.data();
            const float half = 0.5f * scale;
            for (int k = 1; k < size / 2; ++k)
            {
                lr[k] = (zr[k] + mr[-k]) * half;
                li[k] = (zi[k] - mi[-k]) * half;
                rr[k] = (zi[k] + mi[-k]) * half;
                ri[k] = (mr[-k] - zr[k]) * half;
            }
            for (const int k : {0, size / 2})
            {
                lr[k] = zr[k] * scale;
                rr[k] = zi[k] * scale;
                li[k] = ri[k] = 0.0f;
            }
        }

        // Z = L + jR and its negative frequencies; mr and mi are written backwards.
        // Separate pointers tell the compiler the halves do not overlap.
        void packStereo(const Spectrum& left, const Spectrum& right, const int size,
                        float* const __restrict zr, float* const __restrict zi,
                        float* const __restrict mr, float* const __restrict mi) noexcept
        {
            const float* const __restrict lr = left.re.data();
            const float* const __restrict li = left.im.data();
            const float* const __restrict rr = right.re.data();
            const float* const __restrict ri = right.im.data();
            for (int k = 1; k < size / 2; ++k)
            {
                zr[k] = lr[k] - ri[k];
                zi[k] = li[k] + rr[k];
                mr[-k] = lr[k] + ri[k];
                mi[-k] = rr[k] - li[k];
            }
            // DC and Nyquist are real
            for (const int k : {0, size / 2})
            {
                zr[k] = lr[k];
                zi[k] = rr[k];
            }
        }

        void packMono(const Spectrum& source, const int size,
                      float* const __restrict zr, float* const __restrict zi,
                      float* const __restrict mr, float* const __restrict mi) noexcept
        {
            const float* const __restrict re = source.re.data();
            const float* const __restrict im = source.im.data();
            for (int k = 1; k < size / 2; ++k)
            {
                zr[k] = re[k];
                zi[k] = im[k];
                mr[-k] = re[k];
                mi[-k] = -im[k];
            }
            for (const int k : {0, size / 2})
            {
                zr[k] = re[k];
                zi[k] = 0.0f;
            }
        }
    }

    void StftFrame::prepare(const FftLayout& newLayout, const int numChannels) noexcept
    {
        layout = newLayout;
        channels = std::clamp(numChannels, 1, maxChannels);
        fft.prepare(layout.order);

        makeHann(windowSets[static_cast<size_t>(Quality::hq)]);
        makeLowLatency(windowSets[static_cast<size_t>(Quality::live)]);
        for (int i = 0; i < maxHopSize; ++i)
            ramp[static_cast<size_t>(i)] = static_cast<float>(i + 1);
        reset();
    }

    void StftFrame::makeHann(Windows& dest) const noexcept
    {
        const int size = layout.size();
        const float scale = 1.0f / static_cast<float>(size);
        for (int i = 0; i < size; ++i)
        {
            const float w = 0.5f - 0.5f * ApproxMath::precise_cos_cycle(static_cast<float>(i) * scale);
            dest.analysis[static_cast<size_t>(i)] = dest.synthesis[static_cast<size_t>(i)] = w;
        }
        dest.analysisScale = 4.0f * scale;
        dest.synthesisScale = 1.0f / 6.0f;      // 4 from analysis and the inverse FFT, 1.5 from the Hann^2 overlap
    }

    void StftFrame::makeLowLatency(Windows& dest) const noexcept
    {
        FftLayout live = layout;
        live.quality = Quality::live;
        const int size = live.size();
        const int length = live.latency();
        const int fall = length / 2;
        const int rise = size - fall;
        dest.synthesis.fill(0.0f);

        // sin^2 rise, cosine fall. Samples sit at half steps, so the divisor below is never 0.
        for (int i = 0; i < rise; ++i)
        {
            const float s = ApproxMath::precise_sin_cycle(0.25f * (static_cast<float>(i) + 0.5f) / static_cast<float>(rise));
            dest.analysis[static_cast<size_t>(i)] = s * s;
        }
        for (int i = 0; i < fall; ++i)
        {
            const float position = 0.25f * (static_cast<float>(i) + 0.5f) / static_cast<float>(fall);
            const float falling = ApproxMath::precise_cos_cycle(position);
            const float rising = ApproxMath::precise_sin_cycle(position);
            dest.analysis[static_cast<size_t>(rise + i)] = dest.synthesis[static_cast<size_t>(rise + i)] = falling;
            const auto before = static_cast<size_t>(rise - fall + i);
            dest.synthesis[before] = rising * rising / dest.analysis[before];
        }

        // Window sum: rise / 2 + fall * 2 / pi. The Hann product overlaps to 2.
        const float sum = 0.5f * static_cast<float>(rise) + 0.6366197724f * static_cast<float>(fall);
        dest.analysisScale = 2.0f / sum;
        dest.synthesisScale = 0.25f * sum / static_cast<float>(size);
    }

    void StftFrame::setQuality(const Quality quality) noexcept
    {
        layout.quality = quality;
        reset();
    }

    void StftFrame::reset() noexcept
    {
        position = 0;
        sidechainStale = 0;
        for (Ring* const ring : {&inputRing, &sidechainRing, &outputRing})
            for (auto& channel : ring->v)
                channel.fill(0.0f);
    }

    int StftFrame::samplesUntilFrame() const noexcept
    {
        return layout.hop() - (position & (layout.hop() - 1));
    }

    bool StftFrame::exchange(const Io& io) noexcept
    {
        const int num = io.numSamples;
        if (num <= 0)
            return false;

        const bool constant = io.from.wet == io.to.wet && io.from.dry == io.to.dry;
        const float perSample = 1.0f / static_cast<float>(num);
        const Gains step{.wet = (io.to.wet - io.from.wet) * perSample, .dry = (io.to.dry - io.from.dry) * perSample};

        for (size_t c = 0; c < static_cast<size_t>(channels); ++c)
        {
            float* const __restrict host = io.host[c];
            float* const __restrict input = inputRing.v[c].data() + position;
            const float* const __restrict wet = outputRing.v[c].data() + position;
            // hop() <= latency(), so this range never overlaps the one being written
            const float* const __restrict delayed = inputRing.v[c].data() + ((position - layout.latency()) & (layout.size() - 1));
            const bool separate = layout.latency() != layout.size();
            if (!constant)
                separate ? exchangeRamped<true>(host, input, delayed, wet, ramp.data(), io.from, step, num)
                         : exchangeRamped<false>(host, input, nullptr, wet, ramp.data(), io.from, step, num);
            else if (io.to.dry == 0.0f)
                exchangeWet(host, input, wet, io.to.wet, num);
            else if (io.to.wet == 0.0f)
                separate ? exchangeDry<true>(host, input, delayed, io.to.dry, num)
                         : exchangeDry<false>(host, input, nullptr, io.to.dry, num);
            else
                separate ? exchangeBoth<true>(host, input, delayed, wet, io.to.wet, io.to.dry, num)
                         : exchangeBoth<false>(host, input, nullptr, wet, io.to.wet, io.to.dry, num);
        }

        // Write zeros for one ring length after disconnecting
        if (io.sidechain[0] != nullptr)
        {
            for (size_t c = 0; c < static_cast<size_t>(channels); ++c)
                std::copy_n(io.sidechain[c], num, sidechainRing.v[c].data() + position);
            sidechainStale = layout.size();
        }
        else if (sidechainStale > 0)
        {
            for (size_t c = 0; c < static_cast<size_t>(channels); ++c)
                std::fill_n(sidechainRing.v[c].data() + position, num, 0.0f);
            sidechainStale -= num;
        }

        position = (position + num) & (layout.size() - 1);
        return (position & (layout.hop() - 1)) == 0;
    }

    void StftFrame::analyseMain(ChannelSpectra& dest) noexcept { analyse(inputRing, dest); }

    void StftFrame::analyseSidechain(ChannelSpectra& dest) noexcept { analyse(sidechainRing, dest); }

    void StftFrame::analyse(const Ring& ring, ChannelSpectra& dest) noexcept
    {
        const int size = layout.size();
        const int hop = layout.hop();
        const int centre = layout.latency() / 2;       // from the frame's end
        const float scale = windows().analysisScale;
        const float* const analysis = windows().analysis.data();

        // Rotate so phase is relative to the centre
        for (int start = 0; start < size; start += hop)
        {
            const float* const __restrict w = analysis + start;
            const int ringIndex = (position + start) & (size - 1);
            const int workIndex = (start + centre) & (size - 1);
            multiply(ring.v[0].data() + ringIndex, w, work.re.data() + workIndex, hop);
            if (channels > 1)
                multiply(ring.v[1].data() + ringIndex, w, work.im.data() + workIndex, hop);
        }

        if (channels > 1)
        {
            fft.forward(work);
            unpackStereo(work.re.data(), work.im.data(), size, scale, dest[0], dest[1]);
            return;
        }

        std::fill_n(work.im.data(), size, 0.0f);
        fft.forward(work);
        const int bins = layout.bins();
        const float* const __restrict zr = work.re.data();
        const float* const __restrict zi = work.im.data();
        float* const __restrict re = dest[0].re.data();
        float* const __restrict im = dest[0].im.data();
        for (int k = 0; k < bins; ++k)
        {
            re[k] = zr[k] * scale;
            im[k] = zi[k] * scale;
        }
    }

    void StftFrame::synthesise(const ChannelSpectra& source) noexcept
    {
        const int size = layout.size();
        const int hop = layout.hop();
        float* const re = work.re.data();
        float* const im = work.im.data();
        if (channels > 1)
            packStereo(source[0], source[1], size, re, im, re + size, im + size);
        else
            packMono(source[0], size, re, im, re + size, im + size);
        fft.inverse(work);

        const int length = layout.latency();
        const int skipped = size - length;             // only the newest part is output
        const float scale = windows().synthesisScale;
        const float* const synthesis = windows().synthesis.data();
        for (size_t c = 0; c < static_cast<size_t>(channels); ++c)
        {
            const float* const __restrict frame = c == 0 ? work.re.data() : work.im.data();
            float* const __restrict ring = outputRing.v[c].data();
            for (int start = skipped; start < size; start += hop)
            {
                const float* const __restrict x = frame + ((start + length / 2) & (size - 1));
                const float* const __restrict w = synthesis + start;
                float* const __restrict out = ring + ((position + start - skipped) & (size - 1));
                if (start + hop < size)
                    addMultiplyScaled(x, w, scale, out, hop);
                else
                    multiplyScaled(x, w, scale, out, hop);
            }
        }
    }
}
