#pragma once

#include <array>
#include <cstddef>

namespace Lodestone
{
    // Offset in dB, piecewise linear over log frequency
    struct Contour final
    {
        static constexpr int maxPoints = 16;
        static constexpr float minHz = 20.0f;
        static constexpr float log2Range = 9.965784284662087f;     // log2(20000 / 20)

        struct Point final
        {
            float position = 0.0f;      // 0 = 20 Hz, 1 = 20 kHz
            float decibels = 0.0f;
            bool operator==(const Point&) const = default;
        };

        // ascending; first is 0, last is 1
        std::array<Point, static_cast<size_t>(maxPoints)> points{{{0.0f, 0.0f}, {1.0f, 0.0f}}};
        int count = 2;

        bool operator==(const Contour&) const = default;

        [[nodiscard]] float at(const float position) const noexcept
        {
            for (int i = 1; i < count; ++i)
            {
                const auto &a = points[static_cast<size_t>(i - 1)], &b = points[static_cast<size_t>(i)];
                if (position < b.position)
                    return a.decibels + (b.decibels - a.decibels) * (position - a.position) / (b.position - a.position);
            }
            return points[static_cast<size_t>(count - 1)].decibels;
        }
    };

    enum class Stage { gate, comp, sat };
    inline constexpr int numStages = 3;
    using Contours = std::array<Contour, static_cast<size_t>(numStages)>;

    // +/- dB
    [[nodiscard]] constexpr float contourLimit(const Stage stage) noexcept
    {
        return stage == Stage::sat ? 24.0f : 48.0f;
    }
}
