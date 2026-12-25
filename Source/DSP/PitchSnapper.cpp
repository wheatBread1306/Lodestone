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

        // Greater than the nearest reach bins on each side; leftmost wins ties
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

        // Smaller than the bin before and not larger than the one after
        void flagValleys(const float* const __restrict power, std::uint8_t* const __restrict flags, const int bins) noexcept
        {
            flags[0] = flags[bins - 1] = 0;
            for (int k = 1; k < bins - 1; ++k)
                flags[k] = static_cast<std::uint8_t>((power[k] < power[k - 1]) & (power[k] <= power[k + 1]));
        }

        // 64 flags (0 or 1) -> bits
        FORCE_INLINE std::uint64_t packFlags(const std::uint8_t* const flags) noexcept
        {
            std::uint64_t bits = 0;
            for (int i = 0; i < 8; ++i)
            {
                std::uint64_t bytes = 0;
                std::memcpy(&bytes, flags + 8 * i, sizeof(bytes));
                bits |= ((bytes * 0x0102040810204080u) >> 56) << (8 * i);
            }
            return bits;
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

        // rotation 0: exactly 1 and 0, so regions that do not move are copied exactly
        void placeRegions(const float* const __restrict shift, const float* const __restrict rotation,
                          int* const __restrict offset, float* const __restrict cm1, float* const __restrict c0,
                          float* const __restrict c1, float* const __restrict c2, float* const __restrict cosine,
                          float* const __restrict sine, const int num) noexcept
        {
            for (int r = 0; r < num; ++r)
            {
                const float whole = std::ceil(shift[r]);
                const float t = whole - shift[r];
                offset[r] = static_cast<int>(whole);
                cm1[r] = -t * (t - 1.0f) * (t - 2.0f) * (1.0f / 6.0f);
                c0[r] = (t + 1.0f) * (t - 1.0f) * (t - 2.0f) * 0.5f;
                c1[r] = -(t + 1.0f) * t * (t - 2.0f) * 0.5f;
                c2[r] = (t + 1.0f) * t * (t - 1.0f) * (1.0f / 6.0f);
                const float c = ApproxMath::precise_cos_cycle(rotation[r]);
                cosine[r] = rotation[r] != 0.0f ? c : 1.0f;
                sine[r] = ApproxMath::precise_sin_cycle(rotation[r]);
            }
        }

        struct Placement final
        {
            int begin, end, offset;
            float cm1, c0, c1, c2, cosine, sine;
        };

        // Covers whole multiples of 8 from start and adds 0 outside [begin, end), so no scalar tail is needed
        FORCE_INLINE void addBlocks(const float* const __restrict inRe, const float* const __restrict inIm,
                                    float* const __restrict outRe, float* const __restrict outIm,
                                    const Placement& p, const int start, const int count) noexcept
        {
            const auto [begin, end, offset, cm1, c0, c1, c2, cosine, sine] = p;
            const int skipped = begin - start;
            const int stop = end - start;
            const float* const __restrict xr = inRe + (start - offset);
            const float* const __restrict xi = inIm + (start - offset);
            float* const __restrict yr = outRe + start;
            float* const __restrict yi = outIm + start;
            for (int i = 0; i < count; ++i)
            {
                const float re = cm1 * xr[i - 1] + c0 * xr[i] + c1 * xr[i + 1] + c2 * xr[i + 2];
                const float im = cm1 * xi[i - 1] + c0 * xi[i] + c1 * xi[i + 1] + c2 * xi[i + 2];
                const bool inside = (i >= skipped) & (i < stop);
                yr[i] += inside ? re * cosine - im * sine : 0.0f;
                yi[i] += inside ? re * sine + im * cosine : 0.0f;
            }
        }
    }

    int PitchSnapper::Frame::regionAt(const int bin) const noexcept
    {
        const auto word = static_cast<size_t>(bin >> 6);
        return rank[word] + std::popcount(starts[word] << (63 - (bin & 63))) - 1;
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
        flags.fill(0);          // scanned 64 at a time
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
            current.starts.fill(0);
            current.starts[0] = 1;
            current.rank.fill(1);
            current.rank[0] = 0;
            current.rotation.v[0] = 0.0f;
            framesSeen = std::min(framesSeen + 1, baseline);
            return;
        }

        // live: finer regions follow noise better (70 % on key instead of 61 %)
        if (layout.quality == Quality::live)
            findRegions<true>(current);
        else
            findRegions<false>(current);
        if (chooseShifts(current, frames[before(1)], frames[before(baseline)], settings))
            render(current, spectrum);
    }

    template <bool fine>
    void PitchSnapper::findRegions(Frame& frame) noexcept
    {
        const int bins = layout.bins();
        const int words = bins / 64 + 1;
        computePower(frame.re.data() + guard, frame.im.data() + guard, power.data(), bins);

        BinBits peaks, valleys;
        flagPeaks<fine ? 1 : 2>(power.data(), flags.data(), bins);
        for (int w = 0; w < words; ++w)
            peaks[static_cast<size_t>(w)] = packFlags(flags.data() + 64 * w);
        if constexpr (fine)
        {
            // Without equal neighbours, exactly one valley lies between two peaks
            flagValleys(power.data(), flags.data(), bins);
            for (int w = 0; w < words; ++w)
                valleys[static_cast<size_t>(w)] = packFlags(flags.data() + 64 * w);
        }

        int count = 0, lastPeak = -1, lastValley = 0;
        for (int w = 0; w < words; ++w)
        {
            const int base = 64 * w;
            for (std::uint64_t bits = peaks[static_cast<size_t>(w)]; bits != 0; bits &= bits - 1)
            {
                const int peak = base + std::countr_zero(bits);
                int begin = 0;
                if constexpr (fine)
                {
                    const std::uint64_t below = valleys[static_cast<size_t>(w)] & ((bits & (0 - bits)) - 1);
                    const int valley = below != 0 ? base + 63 - std::countl_zero(below) : lastValley;
                    begin = std::max(valley, lastPeak + 1);
                }
                else
                    begin = findMinimum(power.data(), lastPeak + 1, peak);
                regionBegins[static_cast<size_t>(count)] = begin;
                peakBins[static_cast<size_t>(count++)] = peak;
                lastPeak = peak;
            }
            if constexpr (fine)
                if (const std::uint64_t all = valleys[static_cast<size_t>(w)]; all != 0)
                    lastValley = base + 63 - std::countl_zero(all);
        }
        if (count == 0)
            peakBins[static_cast<size_t>(count++)] = 0;
        regionBegins[0] = 0;
        regionBegins[static_cast<size_t>(count)] = bins;
        numRegions = count;

        frame.starts.fill(0);
        for (int r = 0; r < count; ++r)
        {
            const int begin = regionBegins[static_cast<size_t>(r)];
            frame.starts[static_cast<size_t>(begin >> 6)] |= std::uint64_t{1} << (begin & 63);
        }
        int total = 0;
        for (int w = 0; w < words; ++w)
        {
            frame.rank[static_cast<size_t>(w)] = total;
            total += std::popcount(frame.starts[static_cast<size_t>(w)]);
        }
    }

    bool PitchSnapper::chooseShifts(Frame& current, const Frame& previous, const Frame& earlier, const Settings& settings) noexcept
    {
        const float* const __restrict re = current.re.data() + guard;
        const float* const __restrict im = current.im.data() + guard;
        const float* const __restrict oldRe = earlier.re.data() + guard;
        const float* const __restrict oldIm = earlier.im.data() + guard;
        float* const __restrict cross = peakCross.data();
        float* const __restrict dot = peakDot.data();
        float* const __restrict rotation = current.rotation.data();
        const int* const __restrict peaks = peakBins.data();
        const int num = numRegions;

        // Pack the peaks so the math vectorizes
        for (int r = 0; r < num; ++r)
        {
            const int k = peaks[r];
            cross[r] = im[k] * oldRe[k] - re[k] * oldIm[k];
            dot[r] = re[k] * oldRe[k] + im[k] * oldIm[k];
            rotation[r] = previous.rotation.v[static_cast<size_t>(previous.regionAt(k))];
        }

        // Whole vectors: entries past num are computed but unused
        const int count = padded(num);
        float* const __restrict frequency = peakFrequency.data();
        float* const __restrict shift = peakShift.data();
        computeFrequencies(cross, dot, peaks, frequency, shift, layout.binHz / 440.0f, layout.hopsPerFrame() / baseline, count);
        NoteTarget::corrections(shift, settings.mask, count);

        const float lowest = std::max(settings.lowBin, 1.0e-3f);
        const float highest = settings.highBin;
        const float amount = settings.amount;
        for (int r = 0; r < count; ++r)
        {
            const bool inside = (frequency[r] >= lowest) & (frequency[r] <= highest);
            shift[r] = inside ? amount * shift[r] : 0.0f;
        }
        semitonesToShifts(frequency, shift, count);

        const float cyclesPerBin = 1.0f / static_cast<float>(layout.hopsPerFrame());
        for (int r = 0; r < count; ++r)
            rotation[r] = shift[r] != 0.0f ? wrapCycles(rotation[r] + shift[r] * cyclesPerBin) : 0.0f;

        bool anyShift = false;
        for (int r = 0; r < num; ++r)
            anyShift |= shift[r] != 0.0f;
        return anyShift;
    }

    void PitchSnapper::render(const Frame& source, Spectrum& dest) noexcept
    {
        const int bins = layout.bins();
        const int num = numRegions;
        placeRegions(peakShift.data(), source.rotation.data(), placements.offset.data(), placements.cm1.data(),
                     placements.c0.data(), placements.c1.data(), placements.c2.data(), placements.cosine.data(),
                     placements.sine.data(), padded(num));

        const float* const __restrict inRe = source.re.data() + guard;
        const float* const __restrict inIm = source.im.data() + guard;
        float* const __restrict outRe = dest.re.data();
        float* const __restrict outIm = dest.im.data();
        std::fill_n(outRe, bins, 0.0f);
        std::fill_n(outIm, bins, 0.0f);

        for (size_t r = 0; r < static_cast<size_t>(num); ++r)
        {
            const int offset = placements.offset[r];
            const Placement p{
                .begin = std::max(regionBegins[r] + offset, 0),
                .end = std::min(regionBegins[r + 1] + offset, bins),
                .offset = offset,
                .cm1 = placements.cm1.v[r],
                .c0 = placements.c0.v[r],
                .c1 = placements.c1.v[r],
                .c2 = placements.c2.v[r],
                .cosine = placements.cosine.v[r],
                .sine = placements.sine.v[r]
            };
            const int start = p.begin & ~7;
            const int width = p.end - p.begin;
            // Most regions are narrow: a fixed count avoids a mispredicted loop exit
            if (width > 0 && width <= 9)
                addBlocks(inRe, inIm, outRe, outIm, p, start, 16);
            else if (width > 0)
                addBlocks(inRe, inIm, outRe, outIm, p, start, padded(p.end - start));
        }
    }
}
