// C API for driving the DSP from Python (ctypes)
#include "DSP/LodestoneEngine.h"
#include "GUI/PeakTracker.h"
#include "GUI/ToneLevels.h"
#include "Util/FiniteCheck.h"

#include <algorithm>
#include <cmath>
#include <memory>

#if defined(_WIN32)
#define LODESTONE_API extern "C" __declspec(dllexport)
#else
#define LODESTONE_API extern "C" __attribute__((visibility("default")))
#endif

using namespace Lodestone;

// Matches the ctypes.Structure in lodestone.py
struct ApiSettings final
{
    int mode, root, scale;
    float amount, lowHz, highHz, gateDb;
    int compOn, compSidechain;
    float compThresholdDb, compRatio, compAttackMs, compReleaseMs, compMakeupDb;
    int satOn;
    float driveDb;
    int satShape;
    float satLevelDb, mix, outputDb;
    int gateDelta, compDelta, satDelta, quality;
};

LODESTONE_API LodestoneEngine* ks_create(const double sampleRate, const int numChannels)
{
    auto engine = std::make_unique<LodestoneEngine>();
    engine->prepare(sampleRate, numChannels);
    return engine.release();
}

LODESTONE_API void ks_destroy(LodestoneEngine* e) { delete e; }
LODESTONE_API int ks_latency(const LodestoneEngine* e) { return e->fftLayout().latency(); }
LODESTONE_API void ks_flush(LodestoneEngine* e) { e->flush(); }
LODESTONE_API void ks_reset(LodestoneEngine* e) { e->reset(); }
LODESTONE_API void ks_note_on(LodestoneEngine* e, const int note) { e->notes().noteOn(note); }
LODESTONE_API void ks_note_off(LodestoneEngine* e, const int note) { e->notes().noteOff(note); }
LODESTONE_API int ks_held_mask(const LodestoneEngine* e) { return e->heldMask(); }

LODESTONE_API void ks_settings(LodestoneEngine* e, const ApiSettings* s)
{
    e->setSettings({
        .quality = static_cast<Quality>(s->quality),
        .mode = static_cast<TargetMode>(s->mode),
        .keyMask = NoteTarget::scaleMask(s->root, static_cast<Scale>(s->scale)),
        .amount = s->amount,
        .lowHz = s->lowHz,
        .highHz = s->highHz,
        .gateDb = s->gateDb,
        .gateDelta = s->gateDelta != 0,
        .compOn = s->compOn != 0,
        .compSidechain = s->compSidechain != 0,
        .comp = {s->compThresholdDb, s->compRatio, s->compAttackMs, s->compReleaseMs, s->compMakeupDb, s->compDelta != 0},
        .satOn = s->satOn != 0,
        .driveDb = s->driveDb,
        .satShape = static_cast<SaturatorShape>(s->satShape),
        .satLevelDb = s->satLevelDb,
        .satDelta = s->satDelta != 0,
        .mix = s->mix,
        .outputDb = s->outputDb
    });
}

// counts: points per stage. points: maxPoints (position, dB) pairs per stage.
LODESTONE_API void ks_contours(LodestoneEngine* e, const int* counts, const float* points)
{
    Contours contours;
    for (auto& contour : contours)
    {
        contour.count = *counts++;
        for (auto& p : contour.points)
        {
            p = {points[0], points[1]};
            points += 2;
        }
    }
    e->setContours(contours);
}

LODESTONE_API void ks_process(LodestoneEngine* e, float* left, float* right, const float* scLeft, const float* scRight,
                            const int numSamples)
{
    e->process({.main = {left, right}, .sidechain = {scLeft, scRight}, .numSamples = numSamples});
}

LODESTONE_API void ks_feed_active(LodestoneEngine* e, const int active) { e->feed().setActive(active != 0); }

// which: 0 input, 1 output, 2 comp input, 3 gate gain, 4 comp gain. Returns the count written.
LODESTONE_API int ks_feed_read(LodestoneEngine* e, const int which, float* dest)
{
    static_cast<void>(e->feed().pull());
    const auto& f = e->feed().readBuffer();
    const size_t last = e->channelCount() - 1;
    for (int i = 0; i < f.layout.bins(); ++i)
    {
        const auto k = static_cast<size_t>(i);
        const auto magnitude = [&](const size_t c) { return std::hypot(e->spectrum(c).re.v[k], e->spectrum(c).im.v[k]); };
        const auto smaller = [&](const BinArray& a, const BinArray& b) { return std::min(a.v[k], b.v[k]); };
        dest[i] = which == 0   ? std::sqrt(f.gateInput.v[k])
                  : which == 1 ? std::max(magnitude(0), magnitude(last))
                  : which == 2 ? std::sqrt(f.compInput.v[k])
                  : which == 3 ? smaller(e->gateGains(0), e->gateGains(last))
                               : smaller(e->compGains(0), e->compGains(last));
    }
    return f.layout.bins();
}

// Runs PeakTracker for 1 s on the last frame. Writes (note, correction, moved, dB), returns the count.
LODESTONE_API int ks_track_peaks(LodestoneEngine* e, const int mask, const float amount, const float lowHz, const float highHz, float* dest)
{
    static_cast<void>(e->feed().pull());
    Gui::PeakTracker tracker;
    for (int i = 0; i < 60; ++i)
    {
        tracker.observe(e->feed().readBuffer());
        tracker.advance(1.0f / 60.0f, {.mask = static_cast<NoteMask>(mask), .amount = amount, .lowHz = lowHz, .highHz = highHz});
    }
    for (const auto& t : tracker.tracks())
        for (const float v : {t.note, t.correction, t.moved, t.decibels})
            *dest++ = v;
    return static_cast<int>(tracker.tracks().size());
}

// Runs ToneLevels for 1 s on the last frame. 240 values each: input, gated, comp in, comp out, sat out, reduction.
LODESTONE_API void ks_tone_levels(LodestoneEngine* e, float* dest)
{
    static_cast<void>(e->feed().pull());
    Gui::ToneLevels levels;
    for (int i = 0; i < 120; ++i)
    {
        levels.observe(e->feed().readBuffer());
        levels.advance(1.0f / 60.0f);
    }
    for (const auto* v : {&levels.input(), &levels.kept(), &levels.compInput(), &levels.compOutput(), &levels.satOutput(), &levels.reduction()})
        dest = std::copy(v->begin(), v->end(), dest);
}

LODESTONE_API int ks_scale_mask(const int root, const int scale)
{
    return NoteTarget::scaleMask(root, static_cast<Scale>(scale));
}

LODESTONE_API float ks_correction(const float note, const int mask)
{
    return NoteTarget::correction(note, static_cast<NoteMask>(mask));
}

LODESTONE_API int ks_has_non_finite(const float* samples, const int numSamples)
{
    return FiniteCheck::hasNonFinite(samples, numSamples) ? 1 : 0;
}

LODESTONE_API void ks_fft(float* re, float* im, const int order, const int inverse)
{
    const auto fft = std::make_unique<Fft>();
    const auto buffer = std::make_unique<Fft::Buffer>();
    fft->prepare(order);
    std::copy_n(re, 1 << order, buffer->re.data());
    std::copy_n(im, 1 << order, buffer->im.data());
    if (inverse != 0)
        fft->inverse(*buffer);
    else
        fft->forward(*buffer);
    std::copy_n(buffer->re.data(), 1 << order, re);
    std::copy_n(buffer->im.data(), 1 << order, im);
}
