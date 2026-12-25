#pragma once

#include "../DSP/Contour.h"
#include "../Util/ApproxMath.h"

#include <array>

namespace Gui
{
    namespace ToneScale
    {
        inline constexpr float spanDb = 48.0f;
        inline constexpr float minHz = KeySnap::Contour::minHz, maxHz = 20000.0f;
        inline constexpr float outsideRangeGain = 0.45f;            // brightness outside Low / High
        inline constexpr float selectedHalfWidth = 1.25f, otherHalfWidth = 0.7f;    // base size

        [[nodiscard]] inline float positionOf(const float hz) noexcept
        {
            return ApproxMath::precise_log2(hz / minHz) / KeySnap::Contour::log2Range;
        }
        [[nodiscard]] inline float hzAt(const float position) noexcept
        {
            return minHz * ApproxMath::precise_exp2(position * KeySnap::Contour::log2Range);
        }

        [[nodiscard]] constexpr float heightOf(const float db) noexcept { return 0.5f - db * (0.5f / spanDb); }
        [[nodiscard]] constexpr float decibelsAt(const float height) noexcept { return (0.5f - height) * (2.0f * spanDb); }
    }

    // Shared by the GPU and JUCE renderers. Coordinates are 0..1 of the graph.
    struct ToneState final
    {
        static constexpr int numLevels = 240;
        using Levels = std::array<float, static_cast<size_t>(numLevels)>;

        enum class Tint { aboveLine, belowLine, aboveZero };

        Levels levels{};
        KeySnap::Contours contours{};
        KeySnap::Stage selected = KeySnap::Stage::comp;
        Tint tint = Tint::aboveLine;
        float low = 0.0f, high = 1.0f;  // low <= high
        float uiScale = 1.0f;
    };
}
