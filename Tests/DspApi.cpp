// C API for driving the DSP from Python (ctypes)
#include "DSP/KeySnapEngine.h"
#include "Util/FiniteCheck.h"

#include <algorithm>
#include <memory>

#if defined(_WIN32)
#define KEYSNAP_API extern "C" __declspec(dllexport)
#else
#define KEYSNAP_API extern "C" __attribute__((visibility("default")))
#endif

using namespace KeySnap;

// Matches the ctypes.Structure in keysnap.py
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
};

KEYSNAP_API KeySnapEngine* ks_create(const double sampleRate, const int numChannels)
{
    auto engine = std::make_unique<KeySnapEngine>();
    engine->prepare(sampleRate, numChannels);
    return engine.release();
}

KEYSNAP_API void ks_destroy(KeySnapEngine* e) { delete e; }
KEYSNAP_API int ks_latency(const KeySnapEngine* e) { return e->fftLayout().latency(); }
KEYSNAP_API void ks_flush(KeySnapEngine* e) { e->flush(); }
KEYSNAP_API void ks_reset(KeySnapEngine* e) { e->reset(); }
KEYSNAP_API void ks_note_on(KeySnapEngine* e, const int note) { e->notes().noteOn(note); }
KEYSNAP_API void ks_note_off(KeySnapEngine* e, const int note) { e->notes().noteOff(note); }
KEYSNAP_API int ks_held_mask(const KeySnapEngine* e) { return e->heldMask(); }

KEYSNAP_API void ks_settings(KeySnapEngine* e, const ApiSettings* s)
{
    e->setSettings({
        .mode = static_cast<TargetMode>(s->mode),
        .keyMask = NoteTarget::scaleMask(s->root, static_cast<Scale>(s->scale)),
        .amount = s->amount,
        .lowHz = s->lowHz,
        .highHz = s->highHz,
        .gateDb = s->gateDb,
        .compOn = s->compOn != 0,
        .compSidechain = s->compSidechain != 0,
        .comp = {s->compThresholdDb, s->compRatio, s->compAttackMs, s->compReleaseMs, s->compMakeupDb},
        .satOn = s->satOn != 0,
        .driveDb = s->driveDb,
        .satShape = static_cast<SaturatorShape>(s->satShape),
        .satLevelDb = s->satLevelDb,
        .mix = s->mix,
        .outputDb = s->outputDb
    });
}

// counts: points per stage. points: maxPoints (position, dB) pairs per stage.
KEYSNAP_API void ks_contours(KeySnapEngine* e, const int* counts, const float* points)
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

KEYSNAP_API void ks_process(KeySnapEngine* e, float* left, float* right, const float* scLeft, const float* scRight,
                            const int numSamples)
{
    e->process({.main = {left, right}, .sidechain = {scLeft, scRight}, .numSamples = numSamples});
}

KEYSNAP_API void ks_feed_active(KeySnapEngine* e, const int active) { e->feed().setActive(active != 0); }

KEYSNAP_API int ks_feed_read(KeySnapEngine* e, const int which, float* dest)
{
    static_cast<void>(e->feed().pull());
    const auto& f = e->feed().readBuffer();
    const std::array<const BinArray*, 5> arrays{&f.input, &f.output, &f.sidechain, &f.gateGain, &f.compGain};
    std::copy_n(arrays[static_cast<size_t>(which)]->data(), f.layout.bins(), dest);
    return f.layout.bins();
}

KEYSNAP_API int ks_scale_mask(const int root, const int scale)
{
    return NoteTarget::scaleMask(root, static_cast<Scale>(scale));
}

KEYSNAP_API float ks_correction(const float note, const int mask)
{
    return NoteTarget::correction(note, static_cast<NoteMask>(mask));
}

KEYSNAP_API int ks_has_non_finite(const float* samples, const int numSamples)
{
    return FiniteCheck::hasNonFinite(samples, numSamples) ? 1 : 0;
}

KEYSNAP_API void ks_fft(float* re, float* im, const int order, const int inverse)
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
