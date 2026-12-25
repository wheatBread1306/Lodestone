#include "PitchSnapper.h"

#include "../Util/ApproxMath.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace Lodestone
{
    namespace
    {
        FORCE_INLINE float wrapCycles(const float x) noexcept { return x - std::floor(x + 0.5f); }

        void computePower(const float* const __restrict re, const float* const __restrict im,
                          float* const __restrict power, const int bins) noexcept
        {
            for (int k = 0; k < bins; ++k)
                power[k] = re[k] * re[k] + im[k] * im[k];
        }

        // Greater than reach bins on each side; leftmost wins ties
        template <int reach>
        void flagPeaks(const float* const __restrict power, std::uint8_t* const __restrict flags,
                       const int bins) noexcept
        {
            for (int k = reach; k < bins - reach; ++k)
            {
                const float before = std::max(power[k - reach], power[k - 1]);
                const float after = std::max(power[k + 1], power[k + reach]);
                flags[k] = static_cast<std::uint8_t>((power[k] > before) & (power[k] >= after));
            }
            for (int edge = 0; edge < 2 * reach; ++edge)
            {
                const int k = edge < reach ? edge : bins - 2 * reach + edge;
                bool peak = power[k] > 0.0f;
                for (int other = std::max(k - reach, 0); other <= std::min(k + reach, bins - 1); ++other)
                    peak = peak && (other < k ? power[k] > power[other] : power[k] >= power[other]);
                flags[k] = static_cast<std::uint8_t>(peak);
            }
        }

        int findMinimum(const float* const __restrict power, const int begin, const int end) noexcept
        {
            int best = begin;
            float lowest = power[begin];
            for (int k = begin + 1; k < end; ++k)
            {
                const bool lower = power[k] < lowest;
                best = lower ? k : best;
                lowest = lower ? power[k] : lowest;
            }
            return best;
        }

        // One bin advances 1/stepsPerFrame cycles between the two frames. A frequency far from its peak is noise: use the peak.
        void computeFrequencies(const float* const __restrict cross, const float* const __restrict dot,
                                const int* const __restrict peaks, float* const __restrict frequency,
                                float* const __restrict note, const float binsToA4, const int stepsPerFrame, const int num) noexcept
        {
            const auto steps = static_cast<float>(stepsPerFrame);
            const float perStep = 1.0f / steps;
            for (int r = 0; r < num; ++r)
            {
                const float advance = ApproxMath::fast_atan2(cross[r], dot[r]) * 0.1591549431f;
                const float expected = static_cast<float>(peaks[r] & (stepsPerFrame - 1)) * perStep;
                const float difference = steps * wrapCycles(advance - expected);
                const float f = static_cast<float>(peaks[r]) + (difference * difference < 6.25f ? difference : 0.0f);
                frequency[r] = f;
                note[r] = 69.0f + 12.0f * ApproxMath::precise_log2(std::max(f * binsToA4, 1.0e-6f));
            }
        }

        // semitones -> bins
        void semitonesToShifts(const float* const __restrict frequency, float* const __restrict semitones,
                               const int num) noexcept
        {
            for (int r = 0; r < num; ++r)
                semitones[r] = frequency[r] * (ApproxMath::precise_exp2(semitones[r] * (1.0f / 12.0f)) - 1.0f);
        }

        struct Placement final
        {
            int begin, end;
            int offset;             // output bin k reads input k - offset + t, 0 <= t < 1
            float cm1, c0, c1, c2;  // 4-point cubic Lagrange
            float cosine, sine;
        };

        // Widen to multiples of 8 and add 0 outside, so no scalar tail is needed
        void addRegion(const float* const __restrict inRe, const float* const __restrict inIm,
                       float* const __restrict outRe, float* const __restrict outIm, const Placement& p) noexcept
        {
            const auto [begin, end, offset, cm1, c0, c1, c2, cosine, sine] = p;
            const int start = begin & ~7;
            const int count = (end - start + 7) & ~7;
            const auto skipped = static_cast<unsigned>(begin - start);
            const auto width = static_cast<unsigned>(end - begin);
            const float* const __restrict xr = inRe + (start - offset);
            const float* const __restrict xi = inIm + (start - offset);
            float* const __restrict yr = outRe + start;
            float* const __restrict yi = outIm + start;
            for (int i = 0; i < count; ++i)
            {
                const float re = cm1 * xr[i - 1] + c0 * xr[i] + c1 * xr[i + 1] + c2 * xr[i + 2];
                const float im = cm1 * xi[i - 1] + c0 * xi[i] + c1 * xi[i + 1] + c2 * xi[i + 2];
                const bool inside = static_cast<unsigned>(i) - skipped < width;
                yr[i] += inside ? re * cosine - im * sine : 0.0f;
                yi[i] += inside ? re * sine + im * cosine : 0.0f;
            }
        }

        void addUnchanged(const float* const __restrict in, float* const __restrict out, const int begin,
                          const int end) noexcept
        {
            for (int k = begin; k < end; ++k)
                out[k] += in[k];
        }
    }

    void PitchSnapper::prepare(const FftLayout& newLayout) noexcept
    {
        layout = newLayout;
        baseline = layout.quality == Quality::live ? 2 : 1;
        for (Frame& frame : frames)
        {
            frame.re.fill(0.0f);
            frame.im.fill(0.0f);
        }
        peakFlags.fill(0);      // scanned 8 at a time
        reset();
    }

    void PitchSnapper::reset() noexcept { framesSeen = 0; }

    void PitchSnapper::process(Spectrum& spectrum, const Settings& settings) noexcept
    {
        const int bins = layout.bins();
        const auto before = [this](const int hops) { return (currentFrame + frames.size() - static_cast<size_t>(hops)) % frames.size(); };
        currentFrame = (currentFrame + 1) % frames.size();
        Frame& current = frames[currentFrame];
        std::copy_n(spectrum.re.data(), bins, current.re.data() + guard);
        std::copy_n(spectrum.im.data(), bins, current.im.data() + guard);

        // Keep frames while idle; otherwise correction resumes one hop late
        if (framesSeen < baseline || settings.mask == 0 || settings.amount == 0.0f)
        {
            current.regions[0] = {.begin = 0, .end = bins};
            current.numRegions = 1;
            framesSeen = std::min(framesSeen + 1, baseline);
            return;
        }

        findRegions(current);
        if (chooseShifts(current, frames[before(1)], frames[before(baseline)], settings))
            render(current, spectrum);
    }

    void PitchSnapper::findRegions(Frame& frame) noexcept
    {
        const int bins = layout.bins();
        computePower(frame.re.data() + guard, frame.im.data() + guard, power.data(), bins);
        // live: finer regions follow noise better (70 % on key instead of 61 %)
        if (layout.quality == Quality::live)
            flagPeaks<1>(power.data(), peakFlags.data(), bins);
        else
            flagPeaks<2>(power.data(), peakFlags.data(), bins);

        int count = 0;
        for (int base = 0; base < bins; base += 8)
        {
            std::uint64_t bits = 0;
            std::memcpy(&bits, peakFlags.data() + base, sizeof(bits));
            for (; bits != 0; bits &= bits - 1)
            {
                const int peak = base + std::countr_zero(bits) / 8;
                int begin = 0;
                if (count > 0)
                {
                    Region& last = frame.regions[static_cast<size_t>(count - 1)];
                    begin = findMinimum(power.data(), last.peak + 1, peak);
                    last.end = begin;
                }
                frame.regions[static_cast<size_t>(count++)] = {.begin = begin, .end = bins, .peak = peak};
            }
        }
        if (count == 0)
            frame.regions[static_cast<size_t>(count++)] = {.begin = 0, .end = bins};
        frame.numRegions = count;
    }

    bool PitchSnapper::chooseShifts(Frame& current, const Frame& previous, const Frame& earlier, const Settings& settings) noexcept
    {
        const float* const __restrict re = current.re.data() + guard;
        const float* const __restrict im = current.im.data() + guard;
        const float* const __restrict oldRe = earlier.re.data() + guard;
        const float* const __restrict oldIm = earlier.im.data() + guard;
        float* const __restrict cross = peakCross.data();
        float* const __restrict dot = peakDot.data();
        int* const __restrict peaks = peakBins.data();
        const int num = current.numRegions;

        // Pack the peaks so the math vectorizes
        for (int r = 0; r < num; ++r)
        {
            const int k = current.regions[static_cast<size_t>(r)].peak;
            peaks[r] = k;
            cross[r] = im[k] * oldRe[k] - re[k] * oldIm[k];
            dot[r] = re[k] * oldRe[k] + im[k] * oldIm[k];
        }

        float* const __restrict frequency = peakFrequency.data();
        float* const __restrict shift = peakShift.data();
        computeFrequencies(cross, dot, peaks, frequency, shift, layout.binHz / 440.0f, layout.hopsPerFrame() / baseline, num);

        const float lowest = std::max(settings.lowBin, 1.0e-3f);
        const float highest = settings.highBin;
        for (int r = 0; r < num; ++r)
        {
            const bool inside = (frequency[r] >= lowest) & (frequency[r] <= highest);
            const float semitones = settings.amount * NoteTarget::correction(shift[r], settings.mask);
            shift[r] = inside ? semitones : 0.0f;
        }
        semitonesToShifts(frequency, shift, num);

        // Regions are sorted and cover every bin, so the previous frame's can be walked in order
        bool anyShift = false;
        const float cyclesPerBin = 1.0f / static_cast<float>(layout.hopsPerFrame());
        const Region* previousRegion = previous.regions.data();
        for (int r = 0; r < num; ++r)
        {
            Region& region = current.regions[static_cast<size_t>(r)];
            while (previousRegion->end <= region.peak)
                ++previousRegion;
            const bool moves = shift[r] != 0.0f;
            const float rotation = previousRegion->rotation + shift[r] * cyclesPerBin;
            region.shift = shift[r];
            region.rotation = moves ? wrapCycles(rotation) : 0.0f;
            anyShift |= moves;
        }
        return anyShift;
    }

    void PitchSnapper::render(const Frame& source, Spectrum& dest) const noexcept
    {
        const int bins = layout.bins();
        const float* const __restrict inRe = source.re.data() + guard;
        const float* const __restrict inIm = source.im.data() + guard;
        float* const __restrict outRe = dest.re.data();
        float* const __restrict outIm = dest.im.data();
        std::fill_n(outRe, bins, 0.0f);
        std::fill_n(outIm, bins, 0.0f);

        for (int r = 0; r < source.numRegions; ++r)
        {
            const Region& region = source.regions[static_cast<size_t>(r)];
            if (region.shift == 0.0f)
            {
                addUnchanged(inRe, outRe, region.begin, region.end);
                addUnchanged(inIm, outIm, region.begin, region.end);
                continue;
            }

            const float whole = std::ceil(region.shift);
            const float t = whole - region.shift;
            const int offset = static_cast<int>(whole);
            const Placement placement{
                .begin = std::max(region.begin + offset, 0),
                .end = std::min(region.end + offset, bins),
                .offset = offset,
                .cm1 = -t * (t - 1.0f) * (t - 2.0f) * (1.0f / 6.0f),
                .c0 = (t + 1.0f) * (t - 1.0f) * (t - 2.0f) * 0.5f,
                .c1 = -(t + 1.0f) * t * (t - 2.0f) * 0.5f,
                .c2 = (t + 1.0f) * t * (t - 1.0f) * (1.0f / 6.0f),
                .cosine = ApproxMath::precise_cos_cycle(region.rotation),
                .sine = ApproxMath::precise_sin_cycle(region.rotation)
            };
            if (placement.begin < placement.end)
                addRegion(inRe, inIm, outRe, outIm, placement);
        }
    }
}
