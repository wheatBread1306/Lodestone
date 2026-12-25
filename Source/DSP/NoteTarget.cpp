#include "NoteTarget.h"

#include <cmath>

namespace Lodestone
{
    namespace
    {
        constexpr NoteMask allNotes = 0x0FFF;

        constexpr NoteMask maskOf(const std::initializer_list<int> intervals) noexcept
        {
            unsigned mask = 0;
            for (const int interval : intervals)
                mask |= 1u << interval;
            return static_cast<NoteMask>(mask);
        }

        constexpr NoteMask intervalsOf(const Scale scale) noexcept
        {
            switch (scale)
            {
                case Scale::major:           return maskOf({0, 2, 4, 5, 7, 9, 11});
                case Scale::minor:           return maskOf({0, 2, 3, 5, 7, 8, 10});
                case Scale::harmonicMinor:   return maskOf({0, 2, 3, 5, 7, 8, 11});
                case Scale::majorPentatonic: return maskOf({0, 2, 4, 7, 9});
                case Scale::minorPentatonic: return maskOf({0, 3, 5, 7, 10});
                case Scale::chromatic:       return allNotes;
            }
            return allNotes;
        }

        constexpr int pitchClass(const int note) noexcept { return ((note % 12) + 12) % 12; }

        // Only below, below - 1, above + 1 and above + 2 can be within limit.
        // octaves: the mask twice, 12 bits apart. Branchless, so corrections() vectorizes.
        inline float correctionOf(const float note, const unsigned octaves) noexcept
        {
            constexpr float limit = 1.0f + NoteTarget::tolerance;
            const float below = std::floor(note);
            const float fraction = note - below;

            // Pitch class of below - 1. The half keeps multiples of 12 clear of rounding.
            const float octave = std::floor((below - 0.5f) * (1.0f / 12.0f));
            const unsigned nearby = octaves >> static_cast<unsigned>(static_cast<int>(below - 1.0f - 12.0f * octave));
            const float lower = (nearby & 1u) != 0 ? fraction + 1.0f : 4.0f;
            const float down = (nearby & 2u) != 0 ? fraction : lower;
            const float upper = (nearby & 8u) != 0 ? 2.0f - fraction : 4.0f;
            const float up = (nearby & 4u) != 0 ? 1.0f - fraction : upper;

            const float reachableUp = up <= limit ? up : 0.0f;
            const bool goesDown = (down <= limit) & (down <= up + NoteTarget::tolerance);
            return goesDown ? -down : reachableUp;
        }

        constexpr unsigned twoOctaves(const NoteMask mask) noexcept { return mask | (static_cast<unsigned>(mask) << 12); }
    }

    NoteMask NoteTarget::scaleMask(const int root, const Scale scale) noexcept
    {
        const unsigned intervals = intervalsOf(scale);
        const int shift = pitchClass(root);
        return static_cast<NoteMask>(((intervals << shift) | (intervals >> (12 - shift))) & allNotes);
    }

    void NoteTarget::noteOn(const int note) noexcept
    {
        if (note >= 0 && note < static_cast<int>(held.size()) && held[static_cast<size_t>(note)] < 0xFFFF)
            ++held[static_cast<size_t>(note)];
    }

    void NoteTarget::noteOff(const int note) noexcept
    {
        if (note >= 0 && note < static_cast<int>(held.size()) && held[static_cast<size_t>(note)] > 0)
            --held[static_cast<size_t>(note)];
    }

    void NoteTarget::allNotesOff() noexcept { held.fill(0); }

    NoteMask NoteTarget::heldMask() const noexcept
    {
        unsigned mask = 0;
        for (size_t note = 0; note < held.size(); ++note)
            mask |= static_cast<unsigned>(held[note] != 0) << (note % 12);
        return static_cast<NoteMask>(mask);
    }

    float NoteTarget::correction(const float note, const NoteMask mask) noexcept
    {
        return correctionOf(note, twoOctaves(mask));
    }

    void NoteTarget::corrections(float* const notes, const NoteMask mask, const int count) noexcept
    {
        const unsigned octaves = twoOctaves(mask);
        for (int i = 0; i < count; ++i)
            notes[i] = correctionOf(notes[i], octaves);
    }
}
