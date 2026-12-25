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
        inline constexpr float minHz = KeySnap::Contour::minHz, maxHz = 20000.0f;
        inline constexpr float outsideRangeGain = 0.45f;            // brightness outside Low / High
        inline constexpr float lineHalfWidth = 1.25f;               // base size
        inline constexpr float bandEdge = 1.5f;                     // base size

        [[nodiscard]] inline float positionOf(const float hz) noexcept
        {
            return ApproxMath::precise_log2(hz / minHz) / KeySnap::Contour::log2Range;
        }
        [[nodiscard]] inline float hzAt(const float position) noexcept
        {
            return minHz * ApproxMath::precise_exp2(position * KeySnap::Contour::log2Range);
        }

        [[nodiscard]] constexpr float heightOf(const float db) noexcept { return db * (-1.0f / rangeDb); }
    }

    // Shared by the GPU and JUCE renderers. Coordinates are 0..1 of the graph.
    struct ToneState final
    {
        static constexpr int numLevels = 240;
        using Levels = std::array<float, static_cast<size_t>(numLevels)>;

        Levels input{}, kept{};
        Levels reduction{};

        KeySnap::Contour line{};        // y in dB
        float lineZero = 0.0f;
        bool showZero = false;
        float low = 0.0f, high = 1.0f;  // low <= high
        float uiScale = 1.0f;

        bool operator==(const ToneState&) const = default;

        [[nodiscard]] constexpr float lineHeightOf(const float db) const noexcept
        {
            return std::clamp(lineZero + ToneScale::heightOf(db), 0.0f, 1.0f);
        }
        [[nodiscard]] constexpr float lineDecibelsAt(const float height) const noexcept { return (lineZero - height) * ToneScale::rangeDb; }
    };
}
