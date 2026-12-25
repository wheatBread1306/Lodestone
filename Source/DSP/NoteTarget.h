#pragma once

#include <array>
#include <cstdint>

namespace Lodestone
{
    enum class TargetMode { key, midi };
    enum class Scale { major, minor, harmonicMinor, majorPentatonic, minorPentatonic, chromatic };

    // Pitch classes, bit 0 = C ... bit 11 = B
    using NoteMask = std::uint16_t;

    class NoteTarget final
    {
    public:
        [[nodiscard]] static NoteMask scaleMask(int root, Scale scale) noexcept;

        // All channels together; overlapping notes are counted
        void noteOn(int note) noexcept;
        void noteOff(int note) noexcept;
        void allNotesOff() noexcept;

        // 0 if nothing is held
        [[nodiscard]] NoteMask heldMask() const noexcept;

        /**
         * Correction in semitones for a pitch (fractional MIDI note, A4 = 440 Hz).
         * 0 if no allowed note is within 1 semitone (+ tolerance).
         * Near ties go down, so estimation noise cannot flip the direction.
         */
        [[nodiscard]] static float correction(float note, NoteMask mask) noexcept;

        // correction() for count values, in place
        static void corrections(float* notes, NoteMask mask, int count) noexcept;

        static constexpr float tolerance = 0.05f;   // semitones

    private:
        std::array<std::uint16_t, 128> held{};
    };
}
