#pragma once

#include "../Util/ApproxMath.h"

namespace Gui
{
    namespace SpectrumScale
    {
        inline constexpr float minHz = 20.0f, maxHz = 20000.0f;
        inline constexpr float log2Range = 9.965784284662087f;      // log2(maxHz / minHz)
        inline constexpr float minDb = -120.0f;
        inline constexpr float lineHalfWidth = 0.75f;
        inline constexpr float inactiveLineAlpha = 0.4f;
        inline constexpr float outsideRangeGain = 0.35f;            // brightness outside Low / High

        [[nodiscard]] inline float positionOf(const float hz) noexcept
        {
            return ApproxMath::precise_log2(hz / minHz) / log2Range;
        }
    }

    struct SpectrumState final
    {
        float lowHz = SpectrumScale::minHz, highHz = SpectrumScale::maxHz;     // low <= high
        float gateDb = SpectrumScale::minDb;
        float compDb = 0.0f;
        bool gateOn = false;
        bool compOn = false;
        float uiScale = 1.0f;
    };
}
