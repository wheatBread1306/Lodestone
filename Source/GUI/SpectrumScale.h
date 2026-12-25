#pragma once

#include "../DSP/Contour.h"
#include "../Util/ApproxMath.h"

#include <array>

namespace Gui
{
    namespace SpectrumScale
    {
        inline constexpr float minHz = KeySnap::Contour::minHz, maxHz = 20000.0f;
        inline constexpr float log2Range = KeySnap::Contour::log2Range;
        inline constexpr float minDb = -120.0f;
        inline constexpr float lineHalfWidth = 0.75f;
        inline constexpr float unselectedLineAlpha = 0.4f;
        inline constexpr float driveSpanDb = 72.0f;
        inline constexpr float outsideRangeGain = 0.35f;            // brightness outside Low / High

        [[nodiscard]] inline float positionOf(const float hz) noexcept
        {
            return ApproxMath::precise_log2(hz / minHz) / log2Range;
        }

        [[nodiscard]] constexpr float heightPerDb(const KeySnap::Stage stage) noexcept
        {
            return stage == KeySnap::Stage::sat ? -0.5f / driveSpanDb : 1.0f / minDb;
        }
        [[nodiscard]] constexpr float heightOf(const KeySnap::Stage stage, const float db) noexcept
        {
            return (stage == KeySnap::Stage::sat ? 0.5f : 0.0f) + db * heightPerDb(stage);
        }
    }

    struct ContourLine final
    {
        struct Point final
        {
            float x = 0.0f, y = 0.0f;
        };
        std::array<Point, static_cast<size_t>(KeySnap::Contour::maxPoints)> points{};
        int count = 0;
        float alpha = 0.0f;
    };

    struct SpectrumState final
    {
        float lowHz = SpectrumScale::minHz, highHz = SpectrumScale::maxHz;     // low <= high
        std::array<ContourLine, static_cast<size_t>(KeySnap::numStages)> lines{};
        float uiScale = 1.0f;
    };
}
