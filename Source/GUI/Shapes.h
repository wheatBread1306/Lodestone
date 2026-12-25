#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// WGSL on Gpu::Canvas, rows or columns of rects elsewhere. No juce::Path.
namespace Gui
{
    // Horizontal, thickness and alpha interpolated from left to right
    struct Taper final
    {
        float left = 0.0f, right = 0.0f, centreY = 0.0f;
        float leftHalf = 0.0f, rightHalf = 0.0f;
        float leftAlpha = 1.0f, rightAlpha = 1.0f;

        [[nodiscard]] juce::Rectangle<float> bounds() const noexcept
        {
            const float half = (leftHalf > rightHalf ? leftHalf : rightHalf) + 1.0f;
            return {left, centreY - half, right - left, half * 2.0f};
        }
    };

    void fillRounded(juce::Graphics& g, juce::Rectangle<float> r, float radius);
    void fillCircle(juce::Graphics& g, juce::Point<float> centre, float radius);
    // Also sets the current colour
    void fillTaper(juce::Graphics& g, const Taper& taper, juce::Colour colour);

    // Points down
    void fillArrow(juce::Graphics& g, juce::Rectangle<float> r);
}
