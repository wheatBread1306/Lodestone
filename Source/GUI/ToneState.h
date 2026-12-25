#pragma once

#include "../DSP/Contour.h"
#include "../Util/ApproxMath.h"

#include <algorithm>
#include <array>

namespace Gui
{
    // 0 dB at the top, -rangeDb at the bottom
    namespace ToneScale
    {
        inline constexpr float rangeDb = 96.0f;
        inline constexpr float minHz = Lodestone::Contour::minHz, maxHz = 20000.0f;
        inline constexpr float outsideRangeGain = 0.45f;            // brightness outside Low / High
        inline constexpr float lineHalfWidth = 1.25f;               // base size
        inline constexpr float outlineHalfWidth = 0.75f;           // base size
        inline constexpr float bandEdge = 1.5f;                     // base size

        [[nodiscard]] inline float positionOf(const float hz) noexcept
        {
            return ApproxMath::precise_log2(hz / minHz) / Lodestone::Contour::log2Range;
        }
        [[nodiscard]] inline float hzAt(const float position) noexcept
        {
            return minHz * ApproxMath::precise_exp2(position * Lodestone::Contour::log2Range);
        }

        // Comp reserves the top third for gain reduction
        struct Lane final
        {
            float top, height;

            [[nodiscard]] constexpr float heightOf(const float db) const noexcept { return top - height * db / rangeDb; }

            // +/-48 dB around the centre; independent of Threshold and Drive
            [[nodiscard]] constexpr float lineHeightOf(const float db) const noexcept { return top + height * (0.5f - db / rangeDb); }
            [[nodiscard]] constexpr float lineDecibelsAt(const float y) const noexcept { return (0.5f - (y - top) / height) * rangeDb; }
        };
        inline constexpr float bandHeight = 1.0f / 3.0f;
        [[nodiscard]] constexpr Lane laneOf(const Lodestone::Stage stage) noexcept
        {
            return stage == Lodestone::Stage::comp ? Lane{bandHeight, 1.0f - bandHeight} : Lane{0.0f, 1.0f};
        }

        // Clamped at maxReductionDb
        inline constexpr float maxReductionDb = 36.0f;
        [[nodiscard]] constexpr float bandBottomOf(const float reductionDb) noexcept
        {
            return bandHeight * std::min(reductionDb / maxReductionDb, 1.0f);
        }
    }

    // Shared by the GPU and JUCE renderers. Coordinates are 0..1 of the graph.
    struct ToneState final
    {
        static constexpr int numLevels = 240;
        using Levels = std::array<float, static_cast<size_t>(numLevels)>;

        // Comp and Sat outline the input only
        Levels input{}, shape{};
        Levels reduction{};             // Comp only, from the top
        Lodestone::Stage stage = Lodestone::Stage::comp;
        bool delta = false;             // shape holds the delta instead of the output

        Lodestone::Contour line{};        // y in dB
        float low = 0.0f, high = 1.0f;  // low <= high
        float uiScale = 1.0f;

        bool operator==(const ToneState&) const = default;
    };
}
