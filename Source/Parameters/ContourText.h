#pragma once

#include "../DSP/Contour.h"
#include "PluginParameters.h"

#include <algorithm>
#include <array>

namespace ContourText
{
    // Lodestone::Stage order
    inline constexpr std::array<const char*, static_cast<size_t>(Lodestone::numStages)> properties{
        "gateContour", "compContour", "satContour"
    };

    // "position:dB;position:dB;..."
    [[nodiscard]] inline juce::String print(const Lodestone::Contour& contour)
    {
        juce::StringArray items;
        for (int i = 0; i < contour.count; ++i)
        {
            const auto& p = contour.points[static_cast<size_t>(i)];
            items.add(juce::String(p.position, 6) + ":" + juce::String(p.decibels, 3));
        }
        return items.joinIntoString(";");
    }

    // Clamps bad values. Flat if there are fewer than two points.
    [[nodiscard]] inline Lodestone::Contour parse(const juce::String& text, const Lodestone::Stage stage)
    {
        using Lodestone::Contour;
        const auto read = [](const juce::String& s, const float low, const float high)
        {
            return std::clamp(Parameters::parseFloat(s), low, high);
        };
        const auto items = juce::StringArray::fromTokens(text, ";", {});
        if (items.size() < 2)
            return {};

        Contour contour;
        contour.count = std::min(items.size(), Contour::maxPoints);
        const float limit = Lodestone::contourLimit(stage);
        float previous = 0.0f;
        for (int i = 0; i < contour.count; ++i)
        {
            const float position = i == contour.count - 1
                                       ? 1.0f
                                       : read(items[i].upToFirstOccurrenceOf(":", false, false), previous, 1.0f);
            previous = i == 0 ? 0.0f : std::max(position, previous);
            contour.points[static_cast<size_t>(i)] = {
                previous, read(items[i].fromFirstOccurrenceOf(":", false, false), -limit, limit)
            };
        }
        return contour;
    }
}
